// runtime/src/event_windows.cpp
// Win32 kernel-event backend for the portable event API in event.h.
//
// Generation tokens keep stale handles from resolving to a newer event, and a
// per-event waiter count makes destroy-during-wait a deterministic fatal instead
// of a close on a handle another thread is blocked on. Wait-any and wait-all
// map directly to WaitForMultipleObjects, so auto-reset consumption and
// wait-all atomicity are the operating system's semantics, not an emulation.

#include "nirqoba/runtime/event.h"
#include "nirqoba/runtime/cancel.h"
#include "nirqoba/runtime/fatal.h"
#include "nirqoba/runtime/time_ops.h"

#include "runtime_shutdown.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace {

#ifdef _WIN32
constexpr int64_t kMaxFiniteWaitMs = 0xFFFFFFFELL;

struct EventResource {
  std::mutex state;
  std::condition_variable cv;
  HANDLE handle = nullptr;
  bool manual_reset = false;
  bool closing = false;
  int64_t waiters = 0;
};

std::mutex registry_mutex;
std::vector<std::shared_ptr<EventResource>> slots;
std::vector<uint32_t> generations;
uint32_t next_generation = 1;
std::atomic<int64_t> live_events{0};

bool decode_token(void* handle, uint32_t& index, uint32_t& generation) {
  const uintptr_t raw = reinterpret_cast<uintptr_t>(handle);
  const uint32_t encoded_index = static_cast<uint32_t>(raw & 0xffffffffu);
  generation = static_cast<uint32_t>(raw >> 32);
  if (encoded_index == 0 || generation == 0) return false;
  index = encoded_index - 1;
  return true;
}

// Non-fatal lookup: waits and queries report an explicit invalid result for a
// stale handle, while mutating operations that cannot report a failure code
// (destroy) raise the runtime fatal themselves.
std::shared_ptr<EventResource> find_event(void* handle) {
  uint32_t index = 0;
  uint32_t generation = 0;
  if (!decode_token(handle, index, generation)) return nullptr;
  std::lock_guard<std::mutex> lock(registry_mutex);
  if (index >= slots.size() || generations[index] != generation ||
      !slots[index]) {
    return nullptr;
  }
  return slots[index];
}

void unregister_event(void* handle, const std::shared_ptr<EventResource>& resource) {
  std::lock_guard<std::mutex> lock(registry_mutex);
  uint32_t index = 0;
  uint32_t generation = 0;
  if (decode_token(handle, index, generation) && index < slots.size() &&
      generations[index] == generation && slots[index] == resource) {
    slots[index].reset();
    generations[index] = 0;
    live_events.fetch_sub(1, std::memory_order_relaxed);
  }
}

bool acquire_waiter(const std::shared_ptr<EventResource>& resource) {
  std::lock_guard<std::mutex> lock(resource->state);
  if (resource->closing || resource->handle == nullptr) return false;
  ++resource->waiters;
  return true;
}

void release_waiter(const std::shared_ptr<EventResource>& resource) {
  bool wake = false;
  {
    std::lock_guard<std::mutex> lock(resource->state);
    if (resource->waiters > 0) --resource->waiters;
    wake = resource->closing && resource->waiters == 0;
  }
  if (wake) resource->cv.notify_all();
}

// Converts a monotonic deadline into the next finite Win32 wait chunk. Answers
// false when the deadline has already been reached (after which the caller
// performs a single zero-timeout check). `*is_deadline` stays true only when
// the result is the final chunk up to the deadline, not an intermediate
// 49-day chunk.
bool next_deadline_chunk_ms(int64_t deadline_ns, DWORD& timeout_ms) {
  const int64_t now = nrq_monotonic_ns();
  if (deadline_ns <= now) {
    timeout_ms = 0;
    return false;
  }
  const uint64_t remaining_ns =
      static_cast<uint64_t>(deadline_ns - now);
  const uint64_t remaining_ms = remaining_ns / 1000000ULL +
                                (remaining_ns % 1000000ULL != 0 ? 1ULL : 0ULL);
  const uint64_t max_ms = static_cast<uint64_t>(kMaxFiniteWaitMs);
  timeout_ms = static_cast<DWORD>(remaining_ms > max_ms ? max_ms : remaining_ms);
  return true;
}

int32_t wait_core(const void* const* handle_values, int64_t count,
                  bool wait_all, void* cancel_token, int64_t timeout_ms,
                  int64_t deadline_ns, bool has_deadline) {
  const bool cancel_aware = cancel_token != nullptr;
  const int64_t limit = cancel_aware ? (NRQ_EVENT_WAIT_MAX - 1)
                                     : NRQ_EVENT_WAIT_MAX;
  if (handle_values == nullptr || count <= 0) return NRQ_EVENT_INVALID;
  if (count > limit) return NRQ_EVENT_TOO_MANY;
  if (!has_deadline && (timeout_ms < -1 || timeout_ms > kMaxFiniteWaitMs))
    return NRQ_EVENT_INVALID;
  if (wait_all && cancel_aware) return NRQ_EVENT_INVALID;

  // Duplicate handles are rejected: WaitForMultipleObjects leaves auto-reset
  // behavior undefined when the same handle appears twice in one wait.
  for (int64_t i = 0; i < count; ++i) {
    if (handle_values[i] == nullptr) return NRQ_EVENT_INVALID;
    for (int64_t j = 0; j < i; ++j) {
      if (handle_values[j] == handle_values[i]) return NRQ_EVENT_INVALID;
    }
  }

  void* cancel_signal = nullptr;
  if (cancel_aware) {
    cancel_signal = nrq_cancel_token_acquire_wait_signal(cancel_token);
    if (cancel_signal == nullptr) return NRQ_EVENT_INVALID;
  }

  std::shared_ptr<EventResource> resources[NRQ_EVENT_WAIT_MAX];
  HANDLE handles[NRQ_EVENT_WAIT_MAX];
  int64_t acquired = 0;
  auto release_acquired = [&]() {
    for (int64_t i = 0; i < acquired; ++i) release_waiter(resources[i]);
    if (cancel_signal != nullptr)
      nrq_cancel_token_release_wait_signal(cancel_token);
  };

  // The cancellation signal sits at index 0 so WaitForMultipleObjects reports
  // cancellation ahead of any signaled event when both are ready. That makes a
  // cancel-aware wait deterministic: an already-cancelled token always reports
  // CANCELLED instead of consuming an auto-reset event first.
  int64_t native_count = 0;
  if (cancel_aware) handles[native_count++] = static_cast<HANDLE>(cancel_signal);
  for (int64_t i = 0; i < count; ++i) {
    auto resource = find_event(const_cast<void*>(handle_values[i]));
    if (!resource || !acquire_waiter(resource)) {
      release_acquired();
      return NRQ_EVENT_INVALID;
    }
    resources[acquired++] = std::move(resource);
    handles[native_count++] =
        resources[acquired - 1]->handle;
  }

  int32_t result_code = NRQ_EVENT_ERROR;
  for (;;) {
    DWORD wait_ms = 0;
    bool check_deadline_before_wait = false;
    if (has_deadline) {
      if (next_deadline_chunk_ms(deadline_ns, wait_ms)) {
        // Wait up to the remaining deadline or the 49-day Win32 chunk.
      } else {
        check_deadline_before_wait = true;
      }
    } else {
      wait_ms = timeout_ms == -1 ? INFINITE : static_cast<DWORD>(timeout_ms);
    }

    const DWORD raw = WaitForMultipleObjects(
        static_cast<DWORD>(native_count), handles, wait_all ? TRUE : FALSE,
        wait_ms);
    if (raw == WAIT_TIMEOUT) {
      if (has_deadline) {
        if (nrq_monotonic_ns() < deadline_ns) {
          // A capped 49-day chunk elapsed, or the OS woke early; keep waiting
          // while the caller's deadline is still ahead.
          continue;
        }
        result_code = NRQ_EVENT_TIMEOUT;
      } else {
        result_code = NRQ_EVENT_TIMEOUT;
      }
      break;
    }
    if (raw == WAIT_FAILED) {
      result_code = NRQ_EVENT_ERROR;
      break;
    }
    if (wait_all) {
      // bWaitAll only answers WAIT_OBJECT_0 on success.
      result_code = raw == WAIT_OBJECT_0 ? NRQ_EVENT_SIGNALED
                                         : NRQ_EVENT_ERROR;
      break;
    }
    if (raw >= WAIT_OBJECT_0 && raw < WAIT_OBJECT_0 + native_count) {
      const int64_t slot_index = static_cast<int64_t>(raw - WAIT_OBJECT_0);
      if (cancel_aware) {
        // Index 0 is the leading cancellation signal; event indexes follow.
        result_code = slot_index == 0
                          ? static_cast<int32_t>(NRQ_EVENT_CANCELLED)
                          : static_cast<int32_t>(slot_index - 1);
      } else {
        result_code = static_cast<int32_t>(slot_index);
      }
      break;
    }
    if (raw >= WAIT_ABANDONED_0 && raw < WAIT_ABANDONED_0 + native_count) {
      result_code = NRQ_EVENT_ERROR;
      break;
    }
    (void)check_deadline_before_wait;
    result_code = NRQ_EVENT_ERROR;
    break;
  }

  // A shutdown in progress marks the resource closing and signals it to wake
  // this wait; report the closed handle instead of a misleading signaled or
  // cancelled result.
  bool closing_any = false;
  for (int64_t i = 0; i < acquired; ++i) {
    {
      std::lock_guard<std::mutex> lock(resources[i]->state);
      closing_any = closing_any || resources[i]->closing;
    }
    release_waiter(resources[i]);
  }
  if (cancel_signal != nullptr)
    nrq_cancel_token_release_wait_signal(cancel_token);
  if (closing_any) return NRQ_EVENT_INVALID;
  return result_code;
}
#endif

}  // namespace

namespace nirq::runtime {

void release_event_resources(bool wait) noexcept {
#ifdef _WIN32
  std::vector<std::shared_ptr<EventResource>> doomed;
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
  // Mark every event closing first. No waiter can begin a new wait after its
  // event is closing, so the waiter counts below cover exactly the in-flight
  // waits.
  for (auto& resource : doomed) {
    std::lock_guard<std::mutex> lock(resource->state);
    resource->closing = true;
  }
  if (wait) {
    // A wait-all or wait-any waiter can span several events, so waking one
    // event's waiters before setting the others would stall the drain. Signal
    // every event that still has a waiter until all waiter counts reach zero.
    // Handles stay open for the whole drain and are closed afterwards.
    for (;;) {
      int64_t remaining = 0;
      for (auto& resource : doomed) {
        std::lock_guard<std::mutex> lock(resource->state);
        remaining += resource->waiters;
        if (resource->waiters > 0 && resource->handle != nullptr) {
          // Auto-reset events release one waiter per SetEvent; manual-reset
          // events keep the whole set released. Repeated passes cover both.
          SetEvent(resource->handle);
        }
      }
      if (remaining == 0) break;
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
  }
  for (auto& resource : doomed) {
    HANDLE handle = nullptr;
    {
      std::lock_guard<std::mutex> lock(resource->state);
      handle = resource->handle;
      resource->handle = nullptr;
    }
    if (handle != nullptr) CloseHandle(handle);
    resource->cv.notify_all();
    live_events.fetch_sub(1, std::memory_order_relaxed);
  }
#else
  (void)wait;
#endif
}

}  // namespace nirq::runtime

extern "C" {

void* nrq_event_create(int32_t manual_reset, int32_t initial_state) {
#ifdef _WIN32
  try {
    HANDLE handle = CreateEventW(nullptr, manual_reset != 0 ? TRUE : FALSE,
                                 initial_state != 0 ? TRUE : FALSE, nullptr);
    if (handle == nullptr) return nullptr;
    auto resource = std::make_shared<EventResource>();
    resource->handle = handle;
    resource->manual_reset = manual_reset != 0;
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
    live_events.fetch_add(1, std::memory_order_relaxed);
    const uint64_t raw = (static_cast<uint64_t>(generations[index]) << 32) |
                         (static_cast<uint64_t>(index) + 1);
    return reinterpret_cast<void*>(static_cast<uintptr_t>(raw));
  } catch (...) {
    return nullptr;
  }
#else
  (void)manual_reset;
  (void)initial_state;
  return nullptr;
#endif
}

int32_t nrq_event_set(void* handle) {
#ifdef _WIN32
  auto resource = find_event(handle);
  if (!resource) return 0;
  std::lock_guard<std::mutex> lock(resource->state);
  if (resource->closing || resource->handle == nullptr) return 0;
  return SetEvent(resource->handle) ? 1 : 0;
#else
  (void)handle;
  return 0;
#endif
}

int32_t nrq_event_reset(void* handle) {
#ifdef _WIN32
  auto resource = find_event(handle);
  if (!resource) return 0;
  std::lock_guard<std::mutex> lock(resource->state);
  if (resource->closing || resource->handle == nullptr) return 0;
  return ResetEvent(resource->handle) ? 1 : 0;
#else
  (void)handle;
  return 0;
#endif
}

int32_t nrq_event_is_set(void* handle) {
#ifdef _WIN32
  auto resource = find_event(handle);
  if (!resource) return -1;
  std::lock_guard<std::mutex> lock(resource->state);
  if (resource->closing || resource->handle == nullptr) return -1;
  if (!resource->manual_reset) return -1;
  return WaitForSingleObject(resource->handle, 0) == WAIT_OBJECT_0 ? 1 : 0;
#else
  (void)handle;
  return -1;
#endif
}

int32_t nrq_event_wait(void* handle, int64_t timeout_ms) {
#ifdef _WIN32
  const void* handles[1] = {handle};
  return wait_core(handles, 1, false, nullptr, timeout_ms, 0, false);
#else
  (void)handle;
  (void)timeout_ms;
  return NRQ_EVENT_UNSUPPORTED;
#endif
}

int32_t nrq_event_wait_cancel(void* handle, void* cancel_token,
                              int64_t timeout_ms) {
#ifdef _WIN32
  const void* handles[1] = {handle};
  return wait_core(handles, 1, false, cancel_token, timeout_ms, 0, false);
#else
  (void)handle;
  (void)cancel_token;
  (void)timeout_ms;
  return NRQ_EVENT_UNSUPPORTED;
#endif
}

int32_t nrq_event_wait_any(const void* const* handles, int64_t count,
                           int64_t timeout_ms) {
#ifdef _WIN32
  return wait_core(handles, count, false, nullptr, timeout_ms, 0, false);
#else
  (void)handles;
  (void)count;
  (void)timeout_ms;
  return NRQ_EVENT_UNSUPPORTED;
#endif
}

int32_t nrq_event_wait_any_cancel(const void* const* handles, int64_t count,
                                  void* cancel_token, int64_t timeout_ms) {
#ifdef _WIN32
  return wait_core(handles, count, false, cancel_token, timeout_ms, 0, false);
#else
  (void)handles;
  (void)count;
  (void)cancel_token;
  (void)timeout_ms;
  return NRQ_EVENT_UNSUPPORTED;
#endif
}

int32_t nrq_event_wait_all(const void* const* handles, int64_t count,
                           int64_t timeout_ms) {
#ifdef _WIN32
  return wait_core(handles, count, true, nullptr, timeout_ms, 0, false);
#else
  (void)handles;
  (void)count;
  (void)timeout_ms;
  return NRQ_EVENT_UNSUPPORTED;
#endif
}

int32_t nrq_event_wait_until(void* handle, int64_t deadline_ns) {
#ifdef _WIN32
  const void* handles[1] = {handle};
  return wait_core(handles, 1, false, nullptr, 0, deadline_ns, true);
#else
  (void)handle;
  (void)deadline_ns;
  return NRQ_EVENT_UNSUPPORTED;
#endif
}

int32_t nrq_event_wait_cancel_until(void* handle, void* cancel_token,
                                    int64_t deadline_ns) {
#ifdef _WIN32
  const void* handles[1] = {handle};
  return wait_core(handles, 1, false, cancel_token, 0, deadline_ns, true);
#else
  (void)handle;
  (void)cancel_token;
  (void)deadline_ns;
  return NRQ_EVENT_UNSUPPORTED;
#endif
}

int32_t nrq_event_wait_any_until(const void* const* handles, int64_t count,
                                 int64_t deadline_ns) {
#ifdef _WIN32
  return wait_core(handles, count, false, nullptr, 0, deadline_ns, true);
#else
  (void)handles;
  (void)count;
  (void)deadline_ns;
  return NRQ_EVENT_UNSUPPORTED;
#endif
}

int32_t nrq_event_wait_any_cancel_until(const void* const* handles,
                                        int64_t count, void* cancel_token,
                                        int64_t deadline_ns) {
#ifdef _WIN32
  return wait_core(handles, count, false, cancel_token, 0, deadline_ns, true);
#else
  (void)handles;
  (void)count;
  (void)cancel_token;
  (void)deadline_ns;
  return NRQ_EVENT_UNSUPPORTED;
#endif
}

int32_t nrq_event_wait_all_until(const void* const* handles, int64_t count,
                                 int64_t deadline_ns) {
#ifdef _WIN32
  return wait_core(handles, count, true, nullptr, 0, deadline_ns, true);
#else
  (void)handles;
  (void)count;
  (void)deadline_ns;
  return NRQ_EVENT_UNSUPPORTED;
#endif
}

void* nrq_event_native_handle(void* handle) {
#ifdef _WIN32
  auto resource = find_event(handle);
  if (!resource) return nullptr;
  std::lock_guard<std::mutex> lock(resource->state);
  if (resource->closing) return nullptr;
  return resource->handle;
#else
  (void)handle;
  return nullptr;
#endif
}

void nrq_event_destroy(void* handle) {
#ifdef _WIN32
  if (handle == nullptr) return;
  auto resource = find_event(handle);
  if (!resource)
    nrq_runtime_fatal("event.destroy received an invalid or destroyed handle");
  {
    std::unique_lock<std::mutex> lock(resource->state);
    if (resource->closing)
      nrq_runtime_fatal("event.destroy received a destroyed event");
    if (resource->waiters != 0)
      nrq_runtime_fatal("event.destroy cannot destroy an event with blocked waiters");
    resource->closing = true;
    HANDLE native = resource->handle;
    resource->handle = nullptr;
    lock.unlock();
    unregister_event(handle, resource);
    if (native != nullptr) CloseHandle(native);
  }
#else
  (void)handle;
#endif
}

int64_t nrq_event_live_count(void) {
#ifdef _WIN32
  return live_events.load(std::memory_order_relaxed);
#else
  return 0;
#endif
}

}  // extern "C"
