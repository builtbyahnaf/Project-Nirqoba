// runtime/src/future.cpp
// Portable one-shot futures with a single continuation callback.

#include "nirqoba/runtime/future.h"
#include "nirqoba/runtime/fatal.h"

#include "runtime_shutdown.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

struct ContinuationRegistration {
  nrq_future_continuation_fn plain = nullptr;
  nrq_future_continuation_ctx_fn with_context = nullptr;
  void* context = nullptr;
  nrq_future_release_fn release = nullptr;

  bool has_callback() const {
    return plain != nullptr || with_context != nullptr;
  }
};

struct FutureResource {
  std::mutex state;
  std::condition_variable cv;
  int64_t status = NRQ_FUTURE_PENDING;
  int64_t value = 0;
  int64_t error = 0;
  int64_t waiters = 0;
  ContinuationRegistration continuation;
  int64_t active_continuations = 0;
  bool closing = false;
};

thread_local FutureResource* tls_continuation_resource = nullptr;
std::mutex registry_mutex;

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
// Test seam: runs after a lookup has taken its reference and released the
// registry lock, before the caller takes the future's state lock.
std::atomic<void (*)()> debug_lookup_hook{nullptr};

void run_lookup_hook() {
  auto hook = debug_lookup_hook.exchange(nullptr, std::memory_order_acq_rel);
  if (hook != nullptr) hook();
}
#else
// Inline so release builds at /Ob1 do not pay a call for the debug-only seam.
inline void run_lookup_hook() {}
#endif
std::vector<std::shared_ptr<FutureResource>> slots;
std::vector<uint32_t> generations;
uint32_t next_generation = 1;
std::atomic<int64_t> live_futures{0};

bool decode_token(void* handle, uint32_t& index, uint32_t& generation) {
  const uintptr_t raw = reinterpret_cast<uintptr_t>(handle);
  const uint32_t encoded_index = static_cast<uint32_t>(raw & 0xffffffffu);
  generation = static_cast<uint32_t>(raw >> 32);
  if (encoded_index == 0 || generation == 0) return false;
  index = encoded_index - 1;
  return true;
}

std::shared_ptr<FutureResource> find_future(void* handle, const char* who) {
  uint32_t index = 0;
  uint32_t generation = 0;
  if (!decode_token(handle, index, generation)) nrq_runtime_fatal(who);
  std::shared_ptr<FutureResource> resource;
  {
    std::lock_guard<std::mutex> lock(registry_mutex);
    if (index >= slots.size() || generations[index] != generation || !slots[index])
      nrq_runtime_fatal(who);
    resource = slots[index];
  }
  run_lookup_hook();
  return resource;
}

void* insert_future(std::shared_ptr<FutureResource> resource) {
  std::lock_guard<std::mutex> lock(registry_mutex);
  size_t index = 0;
  while (index < slots.size() && slots[index]) ++index;
  if (index == slots.size()) {
    slots.emplace_back();
    generations.push_back(0);
  }
  if (next_generation == 0) next_generation = 1;
  generations[index] = next_generation++;
  slots[index] = std::move(resource);
  live_futures.fetch_add(1, std::memory_order_relaxed);
  const uint64_t raw = (static_cast<uint64_t>(generations[index]) << 32) |
                       (static_cast<uint64_t>(index) + 1);
  return reinterpret_cast<void*>(static_cast<uintptr_t>(raw));
}

// Applies a settlement and extracts any continuation that must run outside the
// lock. Returns 0 when the future was already settled.
int32_t settle(FutureResource& resource, int64_t terminal_status, int64_t value,
               int64_t error, ContinuationRegistration& continuation) {
  bool notify = false;
  {
    std::lock_guard<std::mutex> lock(resource.state);
    if (resource.closing) nrq_runtime_fatal("future settled after destroy");
    if (resource.status != NRQ_FUTURE_PENDING) return 0;
    resource.status = terminal_status;
    resource.value = value;
    resource.error = error;
    continuation = resource.continuation;
    resource.continuation = ContinuationRegistration{};
    if (continuation.has_callback()) ++resource.active_continuations;
    notify = resource.waiters > 0;
  }
  if (notify) resource.cv.notify_all();
  return 1;
}

Clock::time_point deadline_from(int64_t milliseconds) {
  const Clock::time_point now = Clock::now();
  const int64_t limit = std::chrono::duration_cast<std::chrono::milliseconds>(
                            Clock::time_point::max() - now)
                            .count();
  if (milliseconds > limit) milliseconds = limit;
  return now + std::chrono::milliseconds(milliseconds);
}

void finish_continuation(FutureResource& resource) {
  bool wake = false;
  {
    std::lock_guard<std::mutex> lock(resource.state);
    if (resource.active_continuations > 0) --resource.active_continuations;
    wake = resource.closing && resource.active_continuations == 0;
  }
  resource.cv.notify_all();
  (void)wake;
}

void release_context(const ContinuationRegistration& registration) {
  if (registration.release != nullptr) registration.release(registration.context);
}

void run_tracked_continuation(FutureResource& resource,
                              const ContinuationRegistration& registration,
                              int64_t status, int64_t value) {
  if (!registration.has_callback()) return;
  FutureResource* previous = tls_continuation_resource;
  tls_continuation_resource = &resource;
  const int64_t callback_value = status == NRQ_FUTURE_COMPLETED ? value : 0;
  if (registration.plain != nullptr) {
    registration.plain(callback_value);
  } else {
    registration.with_context(callback_value, registration.context);
  }
  tls_continuation_resource = previous;
  finish_continuation(resource);
  // Ownership cleanup runs after the continuation is no longer tracked, so a
  // release function may destroy the now-idle future without being mistaken for
  // the continuation itself.
  release_context(registration);
}

// Installs a continuation, running it immediately when the future is already
// settled. A replaced pending registration is removed first and its owned
// context released outside the lock before the replacement is installed, so a
// release callback may safely settle the future or register its own
// continuation; the loop re-reads the state after every release.
void install_continuation(FutureResource& resource,
                          const ContinuationRegistration& replacement,
                          const char* who) {
  for (;;) {
    ContinuationRegistration replaced;
    bool release_replaced = false;
    int64_t settled_status = NRQ_FUTURE_PENDING;
    int64_t settled_value = 0;
    {
      std::lock_guard<std::mutex> lock(resource.state);
      if (resource.closing) nrq_runtime_fatal(who);
      if (resource.status != NRQ_FUTURE_PENDING) {
        settled_status = resource.status;
        settled_value = resource.value;
        ++resource.active_continuations;
      } else if (resource.continuation.has_callback()) {
        replaced = resource.continuation;
        resource.continuation = ContinuationRegistration{};
        release_replaced = true;
      } else {
        resource.continuation = replacement;
        return;
      }
    }
    if (release_replaced) {
      release_context(replaced);
      continue;
    }
    run_tracked_continuation(resource, replacement, settled_status,
                             settled_value);
    return;
  }
}

}  // namespace

namespace nirq::runtime {

void release_future_resources(bool wait) noexcept {
  std::vector<std::shared_ptr<FutureResource>> doomed;
  {
    std::unique_lock<std::mutex> lock(registry_mutex, std::defer_lock);
    if (wait) lock.lock();
    else if (!lock.try_lock()) return;
    for (auto& slot : slots) {
      if (slot) doomed.push_back(std::move(slot));
    }
    slots.clear();
    generations.clear();
  }
  for (auto& resource : doomed) {
    ContinuationRegistration pending;
    {
      std::lock_guard<std::mutex> lock(resource->state);
      resource->closing = true;
      pending = resource->continuation;
      resource->continuation = ContinuationRegistration{};
    }
    if (wait) release_context(pending);
    resource->cv.notify_all();
    if (wait) {
      std::unique_lock<std::mutex> lock(resource->state);
      // A continuation that itself shuts the runtime down cannot wait for its
      // own return; every other running continuation must finish before
      // shutdown returns and tears down the runtime it may still use.
      if (tls_continuation_resource != resource.get()) {
        resource->cv.wait(lock, [&] { return resource->active_continuations == 0; });
      }
    }
    live_futures.fetch_sub(1, std::memory_order_relaxed);
  }
}

}  // namespace nirq::runtime

extern "C" {

void* nrq_future_create(void) {
  try {
    return insert_future(std::make_shared<FutureResource>());
  } catch (...) {
    return nullptr;
  }
}

int32_t nrq_future_complete(void* handle, int64_t value) {
  auto resource = find_future(handle, "future.complete received an invalid or destroyed future");
  ContinuationRegistration continuation;
  const int32_t won = settle(*resource, NRQ_FUTURE_COMPLETED, value, 0, continuation);
  if (won && continuation.has_callback())
    run_tracked_continuation(*resource, continuation, NRQ_FUTURE_COMPLETED, value);
  return won;
}

int32_t nrq_future_fail(void* handle, int64_t error_code) {
  auto resource = find_future(handle, "future.fail received an invalid or destroyed future");
  ContinuationRegistration continuation;
  const int32_t won = settle(*resource, NRQ_FUTURE_FAILED, 0, error_code, continuation);
  if (won && continuation.has_callback())
    run_tracked_continuation(*resource, continuation, NRQ_FUTURE_FAILED, 0);
  return won;
}

int32_t nrq_future_cancel(void* handle) {
  auto resource = find_future(handle, "future.cancel received an invalid or destroyed future");
  ContinuationRegistration continuation;
  const int32_t won = settle(*resource, NRQ_FUTURE_CANCELLED, 0, 0, continuation);
  if (won && continuation.has_callback())
    run_tracked_continuation(*resource, continuation, NRQ_FUTURE_CANCELLED, 0);
  return won;
}

int32_t nrq_future_is_ready(void* handle) {
  auto resource = find_future(handle, "future.is_ready received an invalid or destroyed future");
  std::lock_guard<std::mutex> lock(resource->state);
  if (resource->closing) nrq_runtime_fatal("future.is_ready received a destroyed future");
  return resource->status != NRQ_FUTURE_PENDING ? 1 : 0;
}

int64_t nrq_future_status(void* handle) {
  auto resource = find_future(handle, "future.status received an invalid or destroyed future");
  std::lock_guard<std::mutex> lock(resource->state);
  if (resource->closing) nrq_runtime_fatal("future.status received a destroyed future");
  return resource->status;
}

int64_t nrq_future_error(void* handle) {
  auto resource = find_future(handle, "future.error received an invalid or destroyed future");
  std::lock_guard<std::mutex> lock(resource->state);
  if (resource->closing) nrq_runtime_fatal("future.error received a destroyed future");
  return resource->error;
}

int64_t nrq_future_wait(void* handle, int64_t timeout_ms) {
  auto resource = find_future(handle, "future.wait received an invalid or destroyed future");
  std::unique_lock<std::mutex> lock(resource->state);
  auto settled = [&] { return resource->closing || resource->status != NRQ_FUTURE_PENDING; };
  if (!settled()) {
    ++resource->waiters;
    if (timeout_ms < 0) {
      resource->cv.wait(lock, settled);
    } else {
      resource->cv.wait_until(lock, deadline_from(timeout_ms), settled);
    }
    --resource->waiters;
  }
  if (resource->closing) nrq_runtime_fatal("future.wait resumed on a destroyed future");
  return resource->status;
}

int64_t nrq_future_get(void* handle) {
  auto resource = find_future(handle, "future.get received an invalid or destroyed future");
  std::unique_lock<std::mutex> lock(resource->state);
  auto settled = [&] { return resource->closing || resource->status != NRQ_FUTURE_PENDING; };
  if (!settled()) {
    ++resource->waiters;
    resource->cv.wait(lock, settled);
    --resource->waiters;
  }
  if (resource->closing) nrq_runtime_fatal("future.get resumed on a destroyed future");
  return resource->status == NRQ_FUTURE_COMPLETED ? resource->value : 0;
}

int32_t nrq_future_then(void* handle, nrq_future_continuation_fn continuation) {
  auto resource = find_future(handle, "future.then received an invalid or destroyed future");
  if (continuation == nullptr) nrq_runtime_fatal("future.then received a null continuation");
  ContinuationRegistration replacement;
  replacement.plain = continuation;
  // Replacing a pending continuation is the documented contract: only the
  // latest registration runs, so a caller can chain on without a list.
  install_continuation(*resource, replacement,
                       "future.then received a destroyed future");
  return 1;
}

int32_t nrq_future_then_ctx(void* handle,
                            nrq_future_continuation_ctx_fn continuation,
                            void* context) {
  auto resource = find_future(handle, "future.then_ctx received an invalid or destroyed future");
  if (continuation == nullptr)
    nrq_runtime_fatal("future.then_ctx received a null continuation");
  ContinuationRegistration replacement;
  replacement.with_context = continuation;
  replacement.context = context;
  install_continuation(*resource, replacement,
                       "future.then_ctx received a destroyed future");
  return 1;
}

int32_t nrq_future_then_owned(void* handle,
                              nrq_future_continuation_ctx_fn continuation,
                              void* context, nrq_future_release_fn release) {
  auto resource = find_future(handle, "future.then_owned received an invalid or destroyed future");
  if (continuation == nullptr)
    nrq_runtime_fatal("future.then_owned received a null continuation");
  if (release == nullptr)
    nrq_runtime_fatal("future.then_owned received a null release function");
  ContinuationRegistration replacement;
  replacement.with_context = continuation;
  replacement.context = context;
  replacement.release = release;
  install_continuation(*resource, replacement,
                       "future.then_owned received a destroyed future");
  return 1;
}

int32_t nrq_future_clear_then(void* handle) {
  auto resource = find_future(handle, "future.clear_then received an invalid or destroyed future");
  ContinuationRegistration removed;
  bool removed_pending = false;
  {
    std::unique_lock<std::mutex> lock(resource->state);
    if (resource->closing)
      nrq_runtime_fatal("future.clear_then received a destroyed future");
    if (resource->continuation.has_callback()) {
      removed = resource->continuation;
      resource->continuation = ContinuationRegistration{};
      removed_pending = true;
    } else if (resource->active_continuations > 0) {
      // A continuation on another thread must finish before the caller may
      // free a borrowed context. Our own continuation returns 0 immediately.
      if (tls_continuation_resource != resource.get()) {
        resource->cv.wait(lock, [&] { return resource->active_continuations == 0; });
      }
    }
  }
  if (!removed_pending) return 0;
  release_context(removed);
  return 1;
}

void nrq_future_destroy(void* handle) {
  if (!handle) return;
  auto resource = find_future(handle, "future.destroy received an invalid or destroyed future");
  {
    std::unique_lock<std::mutex> lock(resource->state);
    if (resource->closing)
      nrq_runtime_fatal("future.destroy received an invalid or destroyed future");
    if (resource->status == NRQ_FUTURE_PENDING)
      nrq_runtime_fatal("future.destroy cannot destroy a pending future");
    if (resource->waiters != 0)
      nrq_runtime_fatal("future.destroy cannot destroy a future with blocked waiters");
    resource->closing = true;
    // A documented-contract violation by the callback itself would otherwise
    // deadlock here; report it rather than waiting forever.
    if (resource->active_continuations > 0) {
      if (tls_continuation_resource == resource.get()) {
        nrq_runtime_fatal("future.destroy cannot be called from its own continuation");
      }
      resource->cv.wait(lock, [&] { return resource->active_continuations == 0; });
    }
  }
  std::lock_guard<std::mutex> registry_lock(registry_mutex);
  uint32_t index = 0;
  uint32_t generation = 0;
  if (decode_token(handle, index, generation) && index < slots.size() &&
      generations[index] == generation && slots[index] == resource) {
    slots[index].reset();
    generations[index] = 0;
    live_futures.fetch_sub(1, std::memory_order_relaxed);
  }
}

int64_t nrq_future_live_count(void) {
  return live_futures.load(std::memory_order_relaxed);
}

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
void nrq_debug_set_future_lookup_hook(void (*hook)(void)) {
  debug_lookup_hook.store(hook, std::memory_order_release);
}
#endif

}  // extern "C"
