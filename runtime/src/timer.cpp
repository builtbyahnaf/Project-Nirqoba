// runtime/src/timer.cpp
// Portable monotonic one-shot and drift-aware repeating timers.

#include "nirqoba/runtime/timer.h"
#include "nirqoba/runtime/cancel.h"
#include "nirqoba/runtime/fatal.h"
#include "nirqoba/runtime/time_ops.h"

#include "runtime_shutdown.h"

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

constexpr int64_t kMaxFiniteWaitMs = 0xFFFFFFFELL;
constexpr int64_t kCancelPollNs = 10LL * 1000LL * 1000LL;
constexpr int64_t kServiceSliceNs = 3600LL * 1000LL * 1000LL * 1000LL;

struct TimerResource {
  std::mutex state;
  std::condition_variable cv;
  bool closing = false;
  bool repeating = false;
  bool armed = false;
  bool signaled = false;
  int64_t interval_ns = 0;
  int64_t next_deadline_ns = 0;
  int64_t waiters = 0;
};

std::mutex registry_mutex;
std::vector<std::shared_ptr<TimerResource>> slots;
std::vector<uint32_t> generations;
uint32_t next_generation = 1;
std::atomic<int64_t> live_timers{0};

std::mutex service_mutex;
std::condition_variable service_cv;
std::thread service_thread;
bool service_running = false;
bool service_stop = false;

int64_t saturating_add_ns(int64_t base, int64_t delta) {
  if (delta <= 0) return base;
  if (base > INT64_MAX - delta) return INT64_MAX;
  return base + delta;
}

// Phase-preserving next deadline after an expiration. Skips missed periods in
// one step and saturates instead of overflowing.
int64_t advance_periodic_deadline(int64_t previous, int64_t interval,
                                  int64_t now) {
  int64_t next = saturating_add_ns(previous, interval);
  if (next > now || next == INT64_MAX) return next;
  const uint64_t behind = static_cast<uint64_t>(now - next);
  const uint64_t step = static_cast<uint64_t>(interval);
  const uint64_t skipped = behind / step + 1;
  const uint64_t room =
      static_cast<uint64_t>(INT64_MAX - next) / step;
  if (skipped > room) return INT64_MAX;
  return next + static_cast<int64_t>(skipped * step);
}

bool decode_token(void* handle, uint32_t& index, uint32_t& generation) {
  const uintptr_t raw = reinterpret_cast<uintptr_t>(handle);
  const uint32_t encoded_index = static_cast<uint32_t>(raw & 0xffffffffu);
  generation = static_cast<uint32_t>(raw >> 32);
  if (encoded_index == 0 || generation == 0) return false;
  index = encoded_index - 1;
  return true;
}

std::shared_ptr<TimerResource> find_timer(void* handle) {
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

void insert_timer(std::shared_ptr<TimerResource> resource);  // forward
void start_service_locked();
void wake_service();

void expire_due_locked(const std::shared_ptr<TimerResource>& resource,
                       int64_t now) {
  if (resource->closing || !resource->armed) return;
  if (resource->next_deadline_ns > now) return;
  resource->signaled = true;
  if (resource->repeating) {
    resource->next_deadline_ns = advance_periodic_deadline(
        resource->next_deadline_ns, resource->interval_ns, now);
  } else {
    resource->armed = false;
    resource->next_deadline_ns = -1;
  }
}

void service_loop() {
  std::unique_lock<std::mutex> service_lock(service_mutex);
  while (!service_stop) {
    std::vector<std::shared_ptr<TimerResource>> snapshot;
    {
      std::lock_guard<std::mutex> lock(registry_mutex);
      snapshot.reserve(slots.size());
      for (const auto& slot : slots) {
        if (slot) snapshot.push_back(slot);
      }
    }
    int64_t earliest = INT64_MAX;
    for (const auto& resource : snapshot) {
      std::lock_guard<std::mutex> lock(resource->state);
      if (resource->closing || !resource->armed) continue;
      if (resource->next_deadline_ns < earliest)
        earliest = resource->next_deadline_ns;
    }
    if (earliest == INT64_MAX) {
      service_cv.wait(service_lock);
      continue;
    }
    const int64_t now = nrq_monotonic_ns();
    if (earliest <= now) {
      service_lock.unlock();
      for (const auto& resource : snapshot) {
        bool notify = false;
        {
          std::lock_guard<std::mutex> lock(resource->state);
          if (!resource->closing && resource->armed &&
              resource->next_deadline_ns <= now) {
            expire_due_locked(resource, now);
            notify = true;
          }
        }
        if (notify) resource->cv.notify_all();
      }
      service_lock.lock();
      continue;
    }
    int64_t delta = earliest - now;
    if (delta > kServiceSliceNs) delta = kServiceSliceNs;
    service_cv.wait_for(service_lock, std::chrono::nanoseconds(delta));
  }
  service_running = false;
}

// Function-local guard created the first time the lazily started service thread
// is spawned. Its destructor runs during static destruction before the
// namespace-scope service state is torn down, so a host that exits without
// calling `nrq_runtime_shutdown` (a C++ test binary, for example) still joins
// the service thread instead of destroying a joinable `std::thread`.
struct TimerServiceExitGuard {
  ~TimerServiceExitGuard() {
    std::thread to_join;
    {
      std::lock_guard<std::mutex> lock(service_mutex);
      service_stop = true;
      service_cv.notify_all();
      if (service_thread.joinable()) to_join = std::move(service_thread);
    }
    if (to_join.joinable()) to_join.join();
  }
};

void start_service_locked() {
  if (service_running) return;
  static TimerServiceExitGuard exit_guard;
  (void)exit_guard;
  service_stop = false;
  service_thread = std::thread(service_loop);
  service_running = true;
}

void wake_service() {
  std::lock_guard<std::mutex> lock(service_mutex);
  if (service_running) service_cv.notify_all();
}

void *insert_timer_common(std::shared_ptr<TimerResource> resource) {
  void* handle_value = nullptr;
  {
    std::lock_guard<std::mutex> lock(registry_mutex);
    size_t index = 0;
    while (index < slots.size() && slots[index]) ++index;
    if (index == slots.size()) {
      slots.emplace_back();
      generations.push_back(0);
    }
    if (next_generation == 0) next_generation = 1;
    generations[index] = next_generation++;
    slots[index] = resource;
    live_timers.fetch_add(1, std::memory_order_relaxed);
    const uint64_t raw = (static_cast<uint64_t>(generations[index]) << 32) |
                         (static_cast<uint64_t>(index) + 1);
    handle_value = reinterpret_cast<void*>(static_cast<uintptr_t>(raw));
  }
  {
    std::lock_guard<std::mutex> lock(service_mutex);
    if (!service_running) start_service_locked();
    service_cv.notify_all();
  }
  return handle_value;
}

int32_t wait_core(void* handle, void* cancel_token, int64_t timeout_ms,
                  int64_t deadline_ns, bool has_deadline) {
  if (!has_deadline && (timeout_ms < -1 || timeout_ms > kMaxFiniteWaitMs))
    return NRQ_TIMER_INVALID;
  auto resource = find_timer(handle);
  if (!resource) return NRQ_TIMER_INVALID;
  const bool cancel_aware = cancel_token != nullptr;
  std::unique_lock<std::mutex> lock(resource->state);
  if (resource->closing) return NRQ_TIMER_INVALID;
  // Count the whole wait, not only the condition-variable slice: shutdown must
  // not move on to retiring cancellation tokens while this waiter can still
  // call into the cancel runtime between slices. The guard also wakes the
  // shutdown drain when the last active waiter leaves.
  struct ActiveWaiter {
    TimerResource& resource;
    ~ActiveWaiter() {
      --resource.waiters;
      if (resource.closing) resource.cv.notify_all();
    }
  };
  ++resource->waiters;
  ActiveWaiter active_waiter{*resource};
  const auto cycle_deadline =
      std::chrono::steady_clock::now() +
      std::chrono::milliseconds(timeout_ms < 0 ? 0 : timeout_ms);
  for (;;) {
    if (resource->closing) return NRQ_TIMER_INVALID;
    if (cancel_aware && nrq_cancel_token_is_cancelled(cancel_token))
      return NRQ_TIMER_CANCELLED;
    if (resource->signaled) {
      resource->signaled = false;
      return NRQ_TIMER_SIGNALED;
    }

    // How long may this iteration sleep before re-checking cancellation or the
    // caller's deadline? A cancel-aware wait caps the slice so cooperative
    // cancellation is observed promptly; all waits cap at one hour so the
    // steady-clock wake arithmetic cannot overflow.
    int64_t slice_ns = kServiceSliceNs;
    if (has_deadline) {
      const int64_t now_ns = nrq_monotonic_ns();
      if (now_ns >= deadline_ns) return NRQ_TIMER_TIMEOUT;
      slice_ns = std::min(slice_ns, deadline_ns - now_ns);
    } else if (timeout_ms >= 0) {
      const auto now_tp = std::chrono::steady_clock::now();
      if (now_tp >= cycle_deadline) return NRQ_TIMER_TIMEOUT;
      const auto remaining =
          std::chrono::duration_cast<std::chrono::nanoseconds>(cycle_deadline -
                                                               now_tp)
              .count();
      if (remaining < slice_ns) slice_ns = remaining;
    }
    if (cancel_aware) slice_ns = std::min(slice_ns, kCancelPollNs);
    if (slice_ns <= 0) {
      // A zero slice means the deadline already passed; loop immediately to
      // report timeout rather than waiting on the condition variable.
      continue;
    }

    auto ready = [&] { return resource->closing || resource->signaled; };
    resource->cv.wait_for(lock, std::chrono::nanoseconds(slice_ns), ready);
  }
}

}  // namespace

namespace nirq::runtime {

void release_timer_resources(bool wait) noexcept {
  std::vector<std::shared_ptr<TimerResource>> doomed;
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
    {
      std::lock_guard<std::mutex> lock(resource->state);
      resource->closing = true;
      resource->armed = false;
      resource->signaled = false;
      resource->next_deadline_ns = -1;
    }
    resource->cv.notify_all();
    if (wait) {
      // Timer waiters poll a cancellation token with `is_cancelled`, which
      // becomes fatal once the token is retired. Shutdown therefore waits for
      // every timer waiter to leave before the cancel registry is touched.
      std::unique_lock<std::mutex> lock(resource->state);
      if (resource->waiters != 0) {
        resource->cv.wait(lock, [&] { return resource->waiters == 0; });
      }
    }
    live_timers.fetch_sub(1, std::memory_order_relaxed);
  }

  std::thread to_join;
  {
    std::lock_guard<std::mutex> lock(service_mutex);
    service_stop = true;
    service_cv.notify_all();
    if (service_thread.joinable()) to_join = std::move(service_thread);
  }
  if (to_join.joinable()) {
    if (wait) to_join.join();
    else to_join.detach();
  }
}

}  // namespace nirq::runtime

extern "C" {

void* nrq_timer_create(int64_t interval_ns, int32_t repeating) {
  if (interval_ns <= 0) return nullptr;
  try {
    auto resource = std::make_shared<TimerResource>();
    const int64_t now = nrq_monotonic_ns();
    resource->repeating = repeating != 0;
    resource->interval_ns = interval_ns;
    resource->armed = true;
    resource->next_deadline_ns = saturating_add_ns(now, interval_ns);
    return insert_timer_common(std::move(resource));
  } catch (...) {
    return nullptr;
  }
}

void* nrq_timer_create_at(int64_t deadline_ns, int64_t interval_ns) {
  if (interval_ns < 0) return nullptr;
  try {
    auto resource = std::make_shared<TimerResource>();
    const int64_t now = nrq_monotonic_ns();
    resource->repeating = interval_ns > 0;
    resource->interval_ns = interval_ns;
    resource->armed = true;
    resource->next_deadline_ns = deadline_ns;
    if (deadline_ns <= now) expire_due_locked(resource, now);
    return insert_timer_common(std::move(resource));
  } catch (...) {
    return nullptr;
  }
}

int32_t nrq_timer_arm(void* handle, int64_t interval_ns, int32_t repeating) {
  if (interval_ns <= 0) return 0;
  auto resource = find_timer(handle);
  if (!resource) return 0;
  const int64_t now = nrq_monotonic_ns();
  {
    std::lock_guard<std::mutex> lock(resource->state);
    if (resource->closing) return 0;
    resource->repeating = repeating != 0;
    resource->interval_ns = interval_ns;
    resource->armed = true;
    resource->signaled = false;
    resource->next_deadline_ns = saturating_add_ns(now, interval_ns);
  }
  wake_service();
  return 1;
}

int32_t nrq_timer_cancel(void* handle) {
  auto resource = find_timer(handle);
  if (!resource) return -1;
  std::lock_guard<std::mutex> lock(resource->state);
  if (resource->closing) return -1;
  const bool changed = resource->armed || resource->signaled;
  resource->armed = false;
  resource->signaled = false;
  resource->next_deadline_ns = -1;
  return changed ? 1 : 0;
}

int32_t nrq_timer_is_active(void* handle) {
  auto resource = find_timer(handle);
  if (!resource) return -1;
  std::lock_guard<std::mutex> lock(resource->state);
  if (resource->closing) return -1;
  return resource->armed ? 1 : 0;
}

int64_t nrq_timer_deadline(void* handle) {
  auto resource = find_timer(handle);
  if (!resource) return -2;
  std::lock_guard<std::mutex> lock(resource->state);
  if (resource->closing) return -2;
  return resource->armed ? resource->next_deadline_ns : -1;
}

int32_t nrq_timer_wait(void* handle, int64_t timeout_ms) {
  return wait_core(handle, nullptr, timeout_ms, 0, false);
}

int32_t nrq_timer_wait_cancel(void* handle, void* cancel_token,
                              int64_t timeout_ms) {
  return wait_core(handle, cancel_token, timeout_ms, 0, false);
}

int32_t nrq_timer_wait_until(void* handle, int64_t deadline_ns) {
  return wait_core(handle, nullptr, 0, deadline_ns, true);
}

int32_t nrq_timer_wait_cancel_until(void* handle, void* cancel_token,
                                    int64_t deadline_ns) {
  return wait_core(handle, cancel_token, 0, deadline_ns, true);
}

void nrq_timer_destroy(void* handle) {
  if (handle == nullptr) return;
  auto resource = find_timer(handle);
  if (!resource)
    nrq_runtime_fatal("timer.destroy received an invalid or destroyed handle");
  {
    std::lock_guard<std::mutex> lock(resource->state);
    if (resource->closing)
      nrq_runtime_fatal("timer.destroy received a destroyed timer");
    if (resource->waiters != 0)
      nrq_runtime_fatal("timer.destroy cannot destroy a timer with blocked waiters");
    resource->closing = true;
    resource->armed = false;
    resource->signaled = false;
    resource->next_deadline_ns = -1;
  }
  {
    std::lock_guard<std::mutex> lock(registry_mutex);
    uint32_t index = 0;
    uint32_t generation = 0;
    if (decode_token(handle, index, generation) && index < slots.size() &&
        generations[index] == generation && slots[index] == resource) {
      slots[index].reset();
      generations[index] = 0;
      live_timers.fetch_sub(1, std::memory_order_relaxed);
    }
  }
  wake_service();
}

int64_t nrq_timer_live_count(void) {
  return live_timers.load(std::memory_order_relaxed);
}

}  // extern "C"
