// runtime/src/cancel.cpp
// Portable cooperative cancellation tokens.

#include "nirqoba/runtime/cancel.h"
#include "nirqoba/runtime/fatal.h"

#include "cancel_internal.h"
#include "cancel_signal.h"
#include "runtime_shutdown.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;
using Callback = void (*)(void*);
using Release = void (*)(void*);

struct CancelRegistration {
  Callback callback = nullptr;
  void* context = nullptr;
  Release release = nullptr;

  bool has_callback() const { return callback != nullptr; }
};

struct CancelResource {
  std::mutex state;
  std::condition_variable cv;
  bool cancelled = false;
  bool closing = false;
  CancelRegistration registration;
  void* wait_signal = nullptr;
  // Threads currently parked in `cancel.wait` or in a native event wait using
  // this token's cancellation signal; explicit destroy rejects a token that is
  // still in use, matching futures and synchronization primitives.
  int64_t waiters = 0;
  // Threads currently executing a callback for this token. `destroy` waits for
  // every callback except one running on the calling thread, so a callback may
  // still destroy its own token without deadlocking.
  std::vector<std::thread::id> active_callbacks;

  CancelResource() : wait_signal(nirq::runtime::cancel_signal_create()) {}
  ~CancelResource() {
    nirq::runtime::cancel_signal_destroy(wait_signal);
  }
  CancelResource(const CancelResource&) = delete;
  CancelResource& operator=(const CancelResource&) = delete;
};

std::mutex registry_mutex;
std::vector<std::shared_ptr<CancelResource>> slots;
std::vector<uint32_t> generations;
uint32_t next_generation = 1;
std::atomic<int64_t> live_tokens{0};

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
// Test seam: runs after a lookup has taken its reference and released the
// registry lock, before the caller takes the token's state lock.
std::atomic<void (*)()> debug_lookup_hook{nullptr};

void run_lookup_hook() {
  auto hook = debug_lookup_hook.exchange(nullptr, std::memory_order_acq_rel);
  if (hook != nullptr) hook();
}
#else
// Inline so release builds at /Ob1 do not pay a call for the debug-only seam.
inline void run_lookup_hook() {}
#endif

bool decode_token(void* handle, uint32_t& index, uint32_t& generation) {
  const uintptr_t raw = reinterpret_cast<uintptr_t>(handle);
  const uint32_t encoded_index = static_cast<uint32_t>(raw & 0xffffffffu);
  generation = static_cast<uint32_t>(raw >> 32);
  if (encoded_index == 0 || generation == 0) return false;
  index = encoded_index - 1;
  return true;
}

std::shared_ptr<CancelResource> find_token(void* handle, const char* who) {
  uint32_t index = 0;
  uint32_t generation = 0;
  if (!decode_token(handle, index, generation)) nrq_runtime_fatal(who);
  std::shared_ptr<CancelResource> resource;
  {
    std::lock_guard<std::mutex> lock(registry_mutex);
    if (index >= slots.size() || generations[index] != generation || !slots[index])
      nrq_runtime_fatal(who);
    resource = slots[index];
  }
  run_lookup_hook();
  return resource;
}

void begin_callback_locked(CancelResource& resource) {
  resource.active_callbacks.push_back(std::this_thread::get_id());
}

void end_callback(CancelResource& resource) {
  bool wake_destroy = false;
  {
    std::lock_guard<std::mutex> lock(resource.state);
    const auto self = std::this_thread::get_id();
    for (auto it = resource.active_callbacks.begin();
         it != resource.active_callbacks.end(); ++it) {
      if (*it == self) {
        resource.active_callbacks.erase(it);
        break;
      }
    }
    wake_destroy = resource.closing;
  }
  // `clear_on_cancel` may be waiting for a callback on another thread to finish
  // before it lets the caller release a borrowed context.
  resource.cv.notify_all();
  (void)wake_destroy;
}

void run_tracked_callback(CancelResource& resource, Callback callback,
                          void* context) {
  callback(context);
  end_callback(resource);
}

void release_context(const CancelRegistration& registration) {
  if (registration.release != nullptr) registration.release(registration.context);
}

// Installs a cancellation registration, running it immediately when the token
// is already cancelled. A replaced pending registration is removed first and
// its owned context released outside the lock before the replacement is
// installed, so a release callback may destroy the token or register its own
// callback; the loop re-reads the state after every release.
void install_registration(CancelResource& resource, Callback callback,
                          void* context, Release release, const char* who) {
  for (;;) {
    CancelRegistration replaced;
    bool release_replaced = false;
    bool run_now = false;
    {
      std::lock_guard<std::mutex> lock(resource.state);
      if (resource.closing) nrq_runtime_fatal(who);
      if (resource.cancelled) {
        begin_callback_locked(resource);
        run_now = true;
      } else if (resource.registration.has_callback()) {
        replaced = resource.registration;
        resource.registration = CancelRegistration{};
        release_replaced = true;
      } else {
        resource.registration.callback = callback;
        resource.registration.context = context;
        resource.registration.release = release;
        return;
      }
    }
    if (release_replaced) {
      release_context(replaced);
      continue;
    }
    run_tracked_callback(resource, callback, context);
    // Ownership cleanup runs after the callback is no longer tracked, so a
    // release function may destroy the token without being mistaken for the
    // callback itself.
    if (release != nullptr) release(context);
    return;
  }
}

Clock::time_point deadline_from(int64_t milliseconds) {
  const Clock::time_point now = Clock::now();
  const int64_t limit = std::chrono::duration_cast<std::chrono::milliseconds>(
                            Clock::time_point::max() - now)
                            .count();
  if (milliseconds > limit) milliseconds = limit;
  return now + std::chrono::milliseconds(milliseconds);
}

}  // namespace

namespace nirq::runtime {

void release_cancel_resources(bool wait) noexcept {
  std::vector<std::shared_ptr<CancelResource>> doomed;
  {
    std::unique_lock<std::mutex> lock(registry_mutex, std::defer_lock);
    if (wait) {
      lock.lock();
      // Keep the registry entries alive on the waiting path until every waiter
      // has released its reference through `release_wait_signal`; that lookup
      // must still find the closing token to decrement its waiter count.
      for (auto& slot : slots) {
        if (slot) doomed.push_back(slot);
      }
    } else {
      if (!lock.try_lock()) return;
      for (auto& slot : slots) {
        if (slot) doomed.push_back(std::move(slot));
      }
      slots.clear();
      generations.clear();
    }
  }
  for (auto& resource : doomed) {
    CancelRegistration pending;
    {
      std::lock_guard<std::mutex> lock(resource->state);
      resource->closing = true;
      pending = resource->registration;
      resource->registration = CancelRegistration{};
    }
    // The normal shutdown path honors ownership transfer for a registration
    // that never ran. The forced-exit path documents that user release code is
    // not invoked; the OS reclaims the context.
    if (wait) release_context(pending);
    cancel_signal_set(resource->wait_signal);
    resource->cv.notify_all();
    if (wait) {
      std::unique_lock<std::mutex> lock(resource->state);
      const auto self = std::this_thread::get_id();
      // A callback that itself shuts the runtime down cannot wait for its own
      // return; every other running callback must finish before shutdown
      // returns and tears down the runtime it may still use.
      auto only_self = [&] {
        for (const auto& id : resource->active_callbacks) {
          if (id != self) return false;
        }
        return true;
      };
      if (!only_self() || resource->waiters != 0) {
        resource->cv.wait(lock, [&] {
          return only_self() && resource->waiters == 0;
        });
      }
    }
    live_tokens.fetch_sub(1, std::memory_order_relaxed);
  }
  if (wait) {
    std::lock_guard<std::mutex> lock(registry_mutex);
    slots.clear();
    generations.clear();
  }
}

}  // namespace nirq::runtime

extern "C" {

void* nrq_cancel_token_create(void) {
  try {
    auto resource = std::make_shared<CancelResource>();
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
    live_tokens.fetch_add(1, std::memory_order_relaxed);
    const uint64_t raw = (static_cast<uint64_t>(generations[index]) << 32) |
                         (static_cast<uint64_t>(index) + 1);
    return reinterpret_cast<void*>(static_cast<uintptr_t>(raw));
  } catch (...) {
    return nullptr;
  }
}

int32_t nrq_cancel_token_cancel(void* handle) {
  auto resource = find_token(handle, "cancel.cancel received an invalid or destroyed token");
  CancelRegistration registration;
  bool run_callback = false;
  bool notify = false;
  {
    std::lock_guard<std::mutex> lock(resource->state);
    if (resource->closing) nrq_runtime_fatal("cancel.cancel received a destroyed token");
    if (resource->cancelled) return 0;
    resource->cancelled = true;
    registration = resource->registration;
    resource->registration = CancelRegistration{};
    if (registration.has_callback()) {
      begin_callback_locked(*resource);
      run_callback = true;
    }
    notify = resource->waiters > 0;
  }
  // The native signal is set after the state transition, so any waiter woken by
  // it observes `cancelled` (or closing) when it takes the token lock again.
  nirq::runtime::cancel_signal_set(resource->wait_signal);
  if (notify) resource->cv.notify_all();
  if (run_callback) run_tracked_callback(*resource, registration.callback,
                                         registration.context);
  release_context(registration);
  return 1;
}

int32_t nrq_cancel_token_is_cancelled(void* handle) {
  auto resource = find_token(handle, "cancel.is_cancelled received an invalid or destroyed token");
  std::lock_guard<std::mutex> lock(resource->state);
  if (resource->closing) nrq_runtime_fatal("cancel.is_cancelled received a destroyed token");
  return resource->cancelled ? 1 : 0;
}

int32_t nrq_cancel_token_wait(void* handle, int64_t timeout_ms) {
  auto resource = find_token(handle, "cancel.wait received an invalid or destroyed token");
  std::unique_lock<std::mutex> lock(resource->state);
  auto done = [&] { return resource->closing || resource->cancelled; };
  if (!done()) {
    ++resource->waiters;
    if (timeout_ms < 0) {
      resource->cv.wait(lock, done);
    } else {
      resource->cv.wait_until(lock, deadline_from(timeout_ms), done);
    }
    --resource->waiters;
  }
  if (resource->closing) nrq_runtime_fatal("cancel.wait resumed on a destroyed token");
  return resource->cancelled ? 1 : 0;
}

void nrq_cancel_token_on_cancel(void* handle, void (*callback)(void* context),
                                void* context) {
  nrq_cancel_token_on_cancel_ctx(handle, callback, context);
}

void nrq_cancel_token_on_cancel_ctx(void* handle, void (*callback)(void* context),
                                    void* context) {
  auto resource = find_token(handle, "cancel.on_cancel received an invalid or destroyed token");
  if (callback == nullptr) nrq_runtime_fatal("cancel.on_cancel received a null callback");
  install_registration(*resource, callback, context, nullptr,
                       "cancel.on_cancel received a destroyed token");
}

void nrq_cancel_token_on_cancel_owned(void* handle,
                                      void (*callback)(void* context),
                                      void* context,
                                      void (*release)(void* context)) {
  auto resource = find_token(handle, "cancel.on_cancel_owned received an invalid or destroyed token");
  if (callback == nullptr)
    nrq_runtime_fatal("cancel.on_cancel_owned received a null callback");
  if (release == nullptr)
    nrq_runtime_fatal("cancel.on_cancel_owned received a null release function");
  install_registration(*resource, callback, context, release,
                       "cancel.on_cancel_owned received a destroyed token");
}

int32_t nrq_cancel_token_clear_on_cancel(void* handle) {
  auto resource = find_token(handle, "cancel.clear_on_cancel received an invalid or destroyed token");
  CancelRegistration removed;
  bool removed_pending = false;
  {
    std::unique_lock<std::mutex> lock(resource->state);
    if (resource->closing)
      nrq_runtime_fatal("cancel.clear_on_cancel received a destroyed token");
    if (resource->registration.has_callback()) {
      removed = resource->registration;
      resource->registration = CancelRegistration{};
      removed_pending = true;
    } else {
      // A callback has already been taken for execution. If it is running on
      // this thread, return 0 without waiting for our own return; if it is
      // running on another thread, wait for it before the caller frees the
      // borrowed context.
      const auto self = std::this_thread::get_id();
      auto only_self = [&] {
        for (const auto& id : resource->active_callbacks) {
          if (id != self) return false;
        }
        return true;
      };
      if (!only_self()) resource->cv.wait(lock, only_self);
    }
  }
  if (!removed_pending) return 0;
  release_context(removed);
  return 1;
}

void* nrq_cancel_token_acquire_wait_signal(void* handle) {
  auto resource = find_token(handle, "event wait received an invalid or destroyed cancellation token");
  std::lock_guard<std::mutex> lock(resource->state);
  if (resource->closing || resource->wait_signal == nullptr) return nullptr;
  ++resource->waiters;
  return resource->wait_signal;
}

void nrq_cancel_token_release_wait_signal(void* handle) {
  auto resource = find_token(handle, "event wait released an invalid or destroyed cancellation token");
  bool wake = false;
  bool was_waiter = false;
  {
    std::lock_guard<std::mutex> lock(resource->state);
    if (resource->waiters > 0) {
      --resource->waiters;
      was_waiter = true;
    }
    wake = resource->closing && was_waiter && resource->waiters == 0;
  }
  if (wake) resource->cv.notify_all();
}

void nrq_cancel_token_destroy(void* handle) {
  if (!handle) return;
  auto resource = find_token(handle, "cancel.destroy received an invalid or destroyed token");
  CancelRegistration pending;
  {
    std::unique_lock<std::mutex> lock(resource->state);
    if (resource->closing) nrq_runtime_fatal("cancel.destroy received a destroyed token");
    if (resource->waiters != 0)
      nrq_runtime_fatal("cancel.destroy cannot destroy a token with blocked waiters");
    resource->closing = true;
    pending = resource->registration;
    resource->registration = CancelRegistration{};
    // Wait for callbacks on other threads before returning. A callback running
    // on this thread is not waited on, preserving the documented ability for a
    // callback to destroy the token being cancelled.
    if (!resource->active_callbacks.empty()) {
      const auto self = std::this_thread::get_id();
      resource->cv.wait(lock, [&] {
        for (const auto& id : resource->active_callbacks) {
          if (id != self) return false;
        }
        return true;
      });
    }
  }
  release_context(pending);
  nirq::runtime::cancel_signal_set(resource->wait_signal);
  // Wake waiters so a thread parked in cancel.wait reports the destroyed token
  // instead of sleeping until its timeout (or forever). The resource stays alive
  // through the waiter's shared_ptr until the waiter wakes and takes its own
  // reference into account.
  resource->cv.notify_all();
  std::lock_guard<std::mutex> registry_lock(registry_mutex);
  uint32_t index = 0;
  uint32_t generation = 0;
  if (decode_token(handle, index, generation) && index < slots.size() &&
      generations[index] == generation && slots[index] == resource) {
    slots[index].reset();
    generations[index] = 0;
    live_tokens.fetch_sub(1, std::memory_order_relaxed);
  }
}

int64_t nrq_cancel_token_live_count(void) {
  return live_tokens.load(std::memory_order_relaxed);
}

int64_t nrq_cancel_token_internal_waiter_count(void* handle) {
  if (handle == nullptr) return 0;
  auto resource =
      find_token(handle, "cancel internal waiter probe received an invalid token");
  std::lock_guard<std::mutex> lock(resource->state);
  return resource->waiters;
}

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
int64_t nrq_debug_cancel_waiter_count(void* handle) {
  auto resource =
      find_token(handle, "cancel debug waiter count received an invalid token");
  std::lock_guard<std::mutex> lock(resource->state);
  return resource->waiters;
}

void nrq_debug_set_cancel_lookup_hook(void (*hook)(void)) {
  debug_lookup_hook.store(hook, std::memory_order_release);
}
#endif

}  // extern "C"
