// runtime/src/sync.cpp
// Portable native synchronization primitives: mutex, read-write lock,
// condition variable, counting semaphore, barrier, and once.
//
// All primitives wait on condition variables with no spinning. Every resource
// is reached through an opaque generation token and validated on each call.
// The same code serves Windows and Linux; no OS handle table is involved, so
// deterministic destroy and runtime shutdown are ordinary C++ state machines.

#include "nirqoba/runtime/sync.h"
#include "nirqoba/runtime/fatal.h"

#include "runtime_shutdown.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

std::mutex registry_mutex;
uint32_t next_generation = 1;

// Token layout (64-bit handle):
//   bits  0..28: slot index within the resource type's registry
//   bits 29..31: resource type tag (see kTag* below)
//   bits 32..63: process-unique nonzero generation
// A zero generation or a mismatched type tag is rejected before any registry
// lookup, so handles from one primitive cannot accidentally name another.
constexpr uint32_t kMaxSyncSlots = 1u << 29;
constexpr uint32_t kSlotMask = kMaxSyncSlots - 1u;
constexpr uint32_t kTagMutex = 1;
constexpr uint32_t kTagRWLock = 2;
constexpr uint32_t kTagCondvar = 3;
constexpr uint32_t kTagSemaphore = 4;
constexpr uint32_t kTagBarrier = 5;
constexpr uint32_t kTagOnce = 6;

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
// Test seam: runs after a lookup has taken its reference and released the
// registry lock, so a test can retire the resource before the caller takes its
// state lock and observes `closing`.
std::atomic<void (*)()> debug_lookup_hook{nullptr};
std::atomic<void (*)()> debug_after_unlock_hook{nullptr};
std::atomic<void (*)()> debug_notify_hook{nullptr};

void run_lookup_hook() {
  auto hook = debug_lookup_hook.exchange(nullptr, std::memory_order_acq_rel);
  if (hook != nullptr) hook();
}

// Test seam: runs after an unlock has released the resource state lock but
// before it notifies woken waiters, so a test can retire the resource in the
// window where an acquirer is still parked or waking.
void run_after_unlock_hook() {
  auto hook = debug_after_unlock_hook.exchange(nullptr, std::memory_order_acq_rel);
  if (hook != nullptr) hook();
}

void run_notify_hook() {
  auto hook = debug_notify_hook.exchange(nullptr, std::memory_order_acq_rel);
  if (hook != nullptr) hook();
}
#else
// Inline so release builds, which compile at /Ob1, do not pay a call on every
// lookup and unlock for a seam only the debug runtime uses.
inline void run_lookup_hook() {}
inline void run_after_unlock_hook() {}
inline void run_notify_hook() {}
#endif

bool decode_token(void* handle, uint32_t expected_tag, uint32_t& index,
                  uint32_t& generation) {
  const uintptr_t raw = reinterpret_cast<uintptr_t>(handle);
  generation = static_cast<uint32_t>(raw >> 32);
  if (generation == 0) return false;
  const uint32_t low = static_cast<uint32_t>(raw & 0xffffffffu);
  const uint32_t tag = (low >> 29) & 0x7u;
  if (tag != expected_tag) return false;
  index = low & kSlotMask;
  return true;
}

// One token registry per resource type. Generations come from one process-wide
// counter under registry_mutex and are never reused: if the counter would wrap
// past UINT32_MAX, creation fails with nullptr instead of reissuing an old
// generation.
template <typename Resource, uint32_t Tag>
struct Registry {
  std::vector<std::shared_ptr<Resource>> slots;
  std::vector<uint32_t> generations;

  void* insert(std::shared_ptr<Resource> resource) {
    std::lock_guard<std::mutex> lock(registry_mutex);
    if (next_generation == 0) return nullptr;
    size_t index = 0;
    while (index < slots.size() && slots[index]) ++index;
    if (index >= kMaxSyncSlots) return nullptr;
    if (index == slots.size()) {
      generations.push_back(0);
      try {
        slots.emplace_back();
      } catch (...) {
        generations.pop_back();
        throw;
      }
    }
    generations[index] = next_generation++;
    slots[index] = std::move(resource);
    const uint64_t low = (static_cast<uint64_t>(Tag) << 29) |
                         static_cast<uint64_t>(index);
    const uint64_t raw = (static_cast<uint64_t>(generations[index]) << 32) | low;
    return reinterpret_cast<void*>(static_cast<uintptr_t>(raw));
  }

  std::shared_ptr<Resource> find(void* handle) {
    uint32_t index = 0;
    uint32_t generation = 0;
    if (!decode_token(handle, Tag, index, generation)) return nullptr;
    std::shared_ptr<Resource> resource;
    {
      std::lock_guard<std::mutex> lock(registry_mutex);
      if (index >= slots.size() || generations[index] != generation) return nullptr;
      resource = slots[index];
    }
    run_lookup_hook();
    return resource;
  }

  // Removes the token from the registry and returns what it named. The caller
  // performs every resource-state check after this under the resource's own
  // lock, so a concurrent waiter that already looked it up still holds a
  // shared_ptr and observes the closing flag.
  std::shared_ptr<Resource> take(void* handle) {
    uint32_t index = 0;
    uint32_t generation = 0;
    if (!decode_token(handle, Tag, index, generation)) return nullptr;
    std::lock_guard<std::mutex> lock(registry_mutex);
    if (index >= slots.size() || generations[index] != generation) return nullptr;
    return std::exchange(slots[index], nullptr);
  }

  void drain(std::vector<std::shared_ptr<Resource>>& out) {
    std::lock_guard<std::mutex> lock(registry_mutex);
    for (auto& slot : slots) {
      if (slot) out.push_back(std::move(slot));
    }
    slots.clear();
    generations.clear();
  }

  bool try_drain(std::vector<std::shared_ptr<Resource>>& out) {
    // The `wait=false` (termination) path skips a registry whose lock another
    // thread holds: the OS reclaims it at process exit.
    std::unique_lock<std::mutex> lock(registry_mutex, std::try_to_lock);
    if (!lock.owns_lock()) return false;
    for (auto& slot : slots) {
      if (slot) out.push_back(std::move(slot));
    }
    slots.clear();
    generations.clear();
    return true;
  }
};

Clock::time_point deadline_from(int64_t milliseconds) {
  if (milliseconds < 0) milliseconds = 0;
  const Clock::time_point now = Clock::now();
  const int64_t limit = std::chrono::duration_cast<std::chrono::milliseconds>(
                            Clock::time_point::max() - now)
                            .count();
  if (milliseconds > limit) milliseconds = limit;
  return now + std::chrono::milliseconds(milliseconds);
}

// ---- Mutex ---------------------------------------------------------------

struct MutexResource {
  std::mutex state;
  std::condition_variable changed;
  std::thread::id owner;
  bool locked = false;
  // Acquirers parked in lock/lock_for, including woken acquirers that have not
  // resumed yet. Destroy rejects a mutex that still has acquirers.
  int64_t waiters = 0;
  bool closing = false;
};

Registry<MutexResource, kTagMutex> mutexes;

std::shared_ptr<MutexResource> find_mutex(void* handle) {
  auto resource = mutexes.find(handle);
  if (!resource) nrq_runtime_fatal("mutex operation received an invalid or destroyed mutex");
  return resource;
}

void mutex_lock_impl(MutexResource& resource) {
  std::unique_lock<std::mutex> lock(resource.state);
  if (resource.closing) nrq_runtime_fatal("mutex.lock received a destroyed mutex");
  if (resource.locked && resource.owner == std::this_thread::get_id())
    nrq_runtime_fatal("mutex.lock is not recursive");
  ++resource.waiters;
  resource.changed.wait(lock, [&] { return !resource.locked || resource.closing; });
  --resource.waiters;
  if (resource.closing) nrq_runtime_fatal("mutex.lock received a destroyed mutex");
  resource.locked = true;
  resource.owner = std::this_thread::get_id();
}

bool mutex_try_lock_impl(MutexResource& resource) {
  std::lock_guard<std::mutex> lock(resource.state);
  if (resource.closing) nrq_runtime_fatal("mutex.try_lock received a destroyed mutex");
  if (resource.locked) {
    if (resource.owner == std::this_thread::get_id())
      nrq_runtime_fatal("mutex.try_lock is not recursive");
    return false;
  }
  resource.locked = true;
  resource.owner = std::this_thread::get_id();
  return true;
}

bool mutex_lock_for_impl(MutexResource& resource, int64_t milliseconds) {
  std::unique_lock<std::mutex> lock(resource.state);
  if (resource.closing) nrq_runtime_fatal("mutex.lock_for received a destroyed mutex");
  if (resource.locked && resource.owner == std::this_thread::get_id())
    nrq_runtime_fatal("mutex.lock is not recursive");
  // A negative timeout waits without a deadline, matching nrq_mutex_lock.
  auto ready = [&] { return !resource.locked || resource.closing; };
  if (milliseconds < 0) {
    ++resource.waiters;
    resource.changed.wait(lock, ready);
    --resource.waiters;
  } else {
    if (milliseconds == 0) {
      if (resource.locked) return false;
      resource.locked = true;
      resource.owner = std::this_thread::get_id();
      return true;
    }
    ++resource.waiters;
    const bool acquired =
        resource.changed.wait_until(lock, deadline_from(milliseconds), ready);
    --resource.waiters;
    if (resource.closing) nrq_runtime_fatal("mutex.lock_for received a destroyed mutex");
    if (!acquired || resource.locked) return false;
  }
  if (resource.closing) nrq_runtime_fatal("mutex.lock_for received a destroyed mutex");
  resource.locked = true;
  resource.owner = std::this_thread::get_id();
  return true;
}

void mutex_unlock_impl(MutexResource& resource) {
  {
    std::lock_guard<std::mutex> lock(resource.state);
    if (resource.closing) nrq_runtime_fatal("mutex.unlock received a destroyed mutex");
    if (!resource.locked || resource.owner != std::this_thread::get_id())
      nrq_runtime_fatal("mutex.unlock must be called by the owning thread");
    resource.locked = false;
    resource.owner = {};
  }
  run_after_unlock_hook();
  resource.changed.notify_one();
}

// ---- Read-write lock -----------------------------------------------------

struct RWLockResource {
  std::mutex state;
  std::condition_variable changed;
  // Per-thread read hold counts. Tracking the thread that took each read lock
  // lets read_unlock reject an unlock from a thread that never held it.
  std::vector<std::pair<std::thread::id, int64_t>> reader_counts;
  std::thread::id writer;
  int64_t readers = 0;
  // Readers parked behind a writer, including woken readers that have not
  // resumed yet; destroy rejects a lock with waiting readers as well as writers.
  int64_t waiting_readers = 0;
  int64_t waiting_writers = 0;
  bool writing = false;
  bool closing = false;

  int64_t* reader_entry(std::thread::id id, bool create) {
    for (auto& entry : reader_counts)
      if (entry.first == id) return &entry.second;
    if (!create) return nullptr;
    reader_counts.emplace_back(id, 0);
    return &reader_counts.back().second;
  }

  void remove_empty_readers() {
    reader_counts.erase(
        std::remove_if(reader_counts.begin(), reader_counts.end(),
                       [](const std::pair<std::thread::id, int64_t>& entry) {
                         return entry.second == 0;
                       }),
        reader_counts.end());
  }
};

Registry<RWLockResource, kTagRWLock> rwlocks;

std::shared_ptr<RWLockResource> find_rwlock(void* handle) {
  auto resource = rwlocks.find(handle);
  if (!resource) nrq_runtime_fatal("rwlock operation received an invalid or destroyed lock");
  return resource;
}

void rwlock_read_lock_impl(RWLockResource& resource) {
  std::unique_lock<std::mutex> lock(resource.state);
  if (resource.closing) nrq_runtime_fatal("rwlock.read_lock received a destroyed lock");
  ++resource.waiting_readers;
  resource.changed.wait(lock, [&] {
    return resource.closing || (!resource.writing && resource.waiting_writers == 0);
  });
  --resource.waiting_readers;
  if (resource.closing) nrq_runtime_fatal("rwlock.read_lock received a destroyed lock");
  ++resource.readers;
  ++*resource.reader_entry(std::this_thread::get_id(), true);
}

bool rwlock_try_read_lock_impl(RWLockResource& resource) {
  std::lock_guard<std::mutex> lock(resource.state);
  if (resource.closing) nrq_runtime_fatal("rwlock.try_read_lock received a destroyed lock");
  if (resource.writing || resource.waiting_writers != 0) return false;
  ++resource.readers;
  ++*resource.reader_entry(std::this_thread::get_id(), true);
  return true;
}

bool rwlock_read_lock_for_impl(RWLockResource& resource, int64_t milliseconds) {
  std::unique_lock<std::mutex> lock(resource.state);
  if (resource.closing) nrq_runtime_fatal("rwlock.read_lock_for received a destroyed lock");
  auto available = [&] { return !resource.writing && resource.waiting_writers == 0; };
  if (!available()) {
    if (milliseconds == 0) return false;
    ++resource.waiting_readers;
    if (milliseconds < 0) {
      resource.changed.wait(lock, [&] { return resource.closing || available(); });
      --resource.waiting_readers;
    } else {
      const bool woke = resource.changed.wait_until(
          lock, deadline_from(milliseconds),
          [&] { return resource.closing || available(); });
      --resource.waiting_readers;
      if (resource.closing) nrq_runtime_fatal("rwlock.read_lock_for received a destroyed lock");
      if (!woke || !available()) return false;
    }
    if (resource.closing) nrq_runtime_fatal("rwlock.read_lock_for received a destroyed lock");
  }
  ++resource.readers;
  ++*resource.reader_entry(std::this_thread::get_id(), true);
  return true;
}

void rwlock_read_unlock_impl(RWLockResource& resource) {
  std::lock_guard<std::mutex> lock(resource.state);
  if (resource.closing) nrq_runtime_fatal("rwlock.read_unlock received a destroyed lock");
  int64_t* count = resource.reader_entry(std::this_thread::get_id(), false);
  if (count == nullptr || *count == 0)
    nrq_runtime_fatal("rwlock.read_unlock must be called by a thread holding a read lock");
  --*count;
  --resource.readers;
  if (*count == 0) resource.remove_empty_readers();
  if (resource.readers == 0 && !resource.writing) resource.changed.notify_all();
}

void rwlock_write_lock_impl(RWLockResource& resource) {
  std::unique_lock<std::mutex> lock(resource.state);
  if (resource.closing) nrq_runtime_fatal("rwlock.write_lock received a destroyed lock");
  if (resource.writing && resource.writer == std::this_thread::get_id())
    nrq_runtime_fatal("rwlock.write_lock is not recursive");
  int64_t* own_reads = resource.reader_entry(std::this_thread::get_id(), false);
  if (own_reads != nullptr && *own_reads != 0)
    nrq_runtime_fatal("rwlock.write_lock cannot upgrade a held read lock");
  ++resource.waiting_writers;
  resource.changed.wait(lock, [&] {
    return resource.closing || (!resource.writing && resource.readers == 0);
  });
  --resource.waiting_writers;
  if (resource.closing) nrq_runtime_fatal("rwlock.write_lock received a destroyed lock");
  resource.writing = true;
  resource.writer = std::this_thread::get_id();
}

bool rwlock_try_write_lock_impl(RWLockResource& resource) {
  std::lock_guard<std::mutex> lock(resource.state);
  if (resource.closing) nrq_runtime_fatal("rwlock.try_write_lock received a destroyed lock");
  if (resource.writing && resource.writer == std::this_thread::get_id())
    nrq_runtime_fatal("rwlock.try_write_lock is not recursive");
  int64_t* own_reads = resource.reader_entry(std::this_thread::get_id(), false);
  if (own_reads != nullptr && *own_reads != 0)
    nrq_runtime_fatal("rwlock.try_write_lock cannot upgrade a held read lock");
  // Writer-preferring: a try-writer must not barge ahead of writers that are
  // already queued, or a stream of try-locks could starve them.
  if (resource.writing || resource.readers != 0 || resource.waiting_writers != 0)
    return false;
  resource.writing = true;
  resource.writer = std::this_thread::get_id();
  return true;
}

bool rwlock_write_lock_for_impl(RWLockResource& resource, int64_t milliseconds) {
  std::unique_lock<std::mutex> lock(resource.state);
  if (resource.closing) nrq_runtime_fatal("rwlock.write_lock_for received a destroyed lock");
  if (resource.writing && resource.writer == std::this_thread::get_id())
    nrq_runtime_fatal("rwlock.write_lock_for is not recursive");
  int64_t* own_reads = resource.reader_entry(std::this_thread::get_id(), false);
  if (own_reads != nullptr && *own_reads != 0)
    nrq_runtime_fatal("rwlock.write_lock_for cannot upgrade a held read lock");
  auto available = [&] { return !resource.writing && resource.readers == 0; };
  if (!available()) {
    if (milliseconds == 0) return false;
    ++resource.waiting_writers;
    auto ready = [&] { return resource.closing || available(); };
    bool woke = true;
    if (milliseconds < 0) {
      resource.changed.wait(lock, ready);
    } else {
      woke = resource.changed.wait_until(lock, deadline_from(milliseconds), ready);
    }
    --resource.waiting_writers;
    // A timed-out writer may have been the only reason new readers were held
    // back; let them in before returning.
    resource.changed.notify_all();
    if (resource.closing) nrq_runtime_fatal("rwlock.write_lock_for received a destroyed lock");
    if (!woke || !available()) return false;
  }
  resource.writing = true;
  resource.writer = std::this_thread::get_id();
  return true;
}

void rwlock_write_unlock_impl(RWLockResource& resource) {
  {
    std::lock_guard<std::mutex> lock(resource.state);
    if (resource.closing) nrq_runtime_fatal("rwlock.write_unlock received a destroyed lock");
    if (!resource.writing || resource.writer != std::this_thread::get_id())
      nrq_runtime_fatal("rwlock.write_unlock must be called by the owning thread");
    resource.writing = false;
    resource.writer = {};
  }
  run_after_unlock_hook();
  resource.changed.notify_all();
}

// ---- Condition variable --------------------------------------------------

struct CondvarWaiter {
  // Each waiter sleeps on its own condition variable, so notify_one only wakes
  // the single selected waiter instead of the whole waiter set.
  std::condition_variable cv;
  bool notified = false;
  // Publication time under the condvar state lock, used to classify a timed
  // wait by when the notification was published rather than when this thread
  // happened to resume after the deadline.
  Clock::time_point notified_at{};
};

// A thread is blocked in at most one condvar wait at a time, so its waiter
// node can be reused across waits. Keeping the condition variable out of the
// per-wait stack construction avoids re-initialising an OS wait primitive on
// every call.
CondvarWaiter& thread_condvar_waiter() {
  thread_local CondvarWaiter waiter;
  return waiter;
}

struct CondvarResource {
  std::mutex state;
  std::vector<CondvarWaiter*> waiters;
  bool closing = false;
};

Registry<CondvarResource, kTagCondvar> condvars;

std::shared_ptr<CondvarResource> find_condvar(void* handle) {
  auto resource = condvars.find(handle);
  if (!resource) nrq_runtime_fatal("condvar operation received an invalid or destroyed condvar");
  return resource;
}

void notify_condvar_waiters_locked(CondvarResource& condvar,
                                   bool mark_notified) {
  const Clock::time_point published =
      mark_notified ? Clock::now() : Clock::time_point{};
  for (CondvarWaiter* waiter : condvar.waiters) {
    if (mark_notified) {
      waiter->notified = true;
      waiter->notified_at = published;
    }
  }
  if (mark_notified) run_notify_hook();
  for (CondvarWaiter* waiter : condvar.waiters) {
    waiter->cv.notify_one();
  }
}

int32_t condvar_wait_impl(CondvarResource& condvar, MutexResource& mutex,
                          bool timed, int64_t milliseconds) {
  {
    std::lock_guard<std::mutex> lock(mutex.state);
    if (!mutex.locked || mutex.owner != std::this_thread::get_id())
      nrq_runtime_fatal("condvar.wait requires the calling thread to hold the mutex");
  }
  CondvarWaiter& waiter = thread_condvar_waiter();
  waiter.notified = false;
  waiter.notified_at = Clock::time_point{};
  std::unique_lock<std::mutex> lock(condvar.state);
  if (condvar.closing) nrq_runtime_fatal("condvar.wait received a destroyed condvar");
  condvar.waiters.push_back(&waiter);
  // Release the caller's mutex while holding the condvar state lock. A notifier
  // has to take the same lock, so it cannot publish a notification and notify
  // this waiter's condition variable before the waiter enters the wait.
  mutex_unlock_impl(mutex);

  auto ready = [&] { return waiter.notified || condvar.closing; };
  int32_t result = 0;
  Clock::time_point deadline{};
  bool use_deadline = timed && milliseconds >= 0;
  if (use_deadline) deadline = deadline_from(milliseconds);

  if (use_deadline) {
    if (milliseconds == 0) {
      result = waiter.notified ? 1 : 0;
    } else {
      const bool woken = waiter.cv.wait_until(lock, deadline, ready);
      // Classify by when the notification was published under condvar.state,
      // not by when this waiter resumed. A notification published before the
      // deadline succeeds even if the waiter thread is scheduled late; one
      // published at or after the deadline stays a timeout and is forwarded.
      result =
          (woken && waiter.notified && waiter.notified_at < deadline) ? 1 : 0;
    }
  } else {
    // Untimed and negative-timeout waits both wait without a deadline.
    waiter.cv.wait(lock, ready);
    result = waiter.notified ? 1 : 0;
  }

  auto entry = std::find(condvar.waiters.begin(), condvar.waiters.end(), &waiter);
  if (entry != condvar.waiters.end()) condvar.waiters.erase(entry);
  if (condvar.closing) nrq_runtime_fatal("condvar.wait resumed on a destroyed condvar");
  // A notify_one can select this waiter just as its deadline expires. The
  // timeout still wins for this caller, so hand the notification to another
  // waiter instead of dropping it.
  if (use_deadline && result == 0 && waiter.notified) {
    for (CondvarWaiter* other : condvar.waiters) {
      if (!other->notified) {
        other->notified = true;
        other->cv.notify_one();
        break;
      }
    }
  }
  lock.unlock();
  mutex_lock_impl(mutex);
  return result;
}

// ---- Counting semaphore --------------------------------------------------

struct SemaphoreResource {
  std::mutex state;
  std::condition_variable changed;
  int64_t count = 0;
  // Parked acquirers still inside `semaphore_acquire_for_impl`; destroy rejects
  // a semaphore whose token is still in use, matching the other primitives.
  int64_t waiters = 0;
  bool closing = false;
};

Registry<SemaphoreResource, kTagSemaphore> semaphores;

std::shared_ptr<SemaphoreResource> find_semaphore(void* handle) {
  auto resource = semaphores.find(handle);
  if (!resource) nrq_runtime_fatal("semaphore operation received an invalid or destroyed semaphore");
  return resource;
}

bool semaphore_acquire_for_impl(SemaphoreResource& resource, bool timed,
                                int64_t milliseconds) {
  std::unique_lock<std::mutex> lock(resource.state);
  if (resource.closing) nrq_runtime_fatal("semaphore.acquire received a destroyed semaphore");
  auto ready = [&] { return resource.count > 0 || resource.closing; };
  if (!ready()) {
    if (timed && milliseconds == 0) return false;
    ++resource.waiters;
    if (timed && milliseconds > 0) {
      resource.changed.wait_until(lock, deadline_from(milliseconds), ready);
    } else {
      // Untimed and negative-timeout waits both wait without a deadline.
      resource.changed.wait(lock, ready);
    }
    --resource.waiters;
  }
  if (resource.closing) nrq_runtime_fatal("semaphore.acquire received a destroyed semaphore");
  if (resource.count == 0) return false;
  --resource.count;
  return true;
}

// ---- Barrier -------------------------------------------------------------

struct BarrierResource {
  std::mutex state;
  std::condition_variable changed;
  int64_t parties = 0;
  int64_t arrived = 0;
  // Parties still inside `wait`: includes released waiters until they resume
  // and return, so destroy cannot remove the token while they are waking.
  int64_t waiters = 0;
  uint64_t generation = 0;
  bool closing = false;
};

Registry<BarrierResource, kTagBarrier> barriers;

std::shared_ptr<BarrierResource> find_barrier(void* handle) {
  auto resource = barriers.find(handle);
  if (!resource) nrq_runtime_fatal("barrier operation received an invalid or destroyed barrier");
  return resource;
}

// ---- Once ----------------------------------------------------------------

struct OnceResource {
  std::mutex state;
  std::condition_variable changed;
  bool initializing = false;
  bool done = false;
  // Blocked callers still inside `enter`, including released waiters that have
  // not yet resumed and returned.
  int64_t waiters = 0;
  bool closing = false;
};

Registry<OnceResource, kTagOnce> once_flags;

std::shared_ptr<OnceResource> find_once(void* handle) {
  auto resource = once_flags.find(handle);
  if (!resource) nrq_runtime_fatal("once operation received an invalid or destroyed once");
  return resource;
}

}  // namespace

namespace nirq::runtime {

void release_mutex_resources(bool wait) noexcept {
  // Retire every synchronization registry. Resources that have waiters are
  // marked closing under their own state lock and notified, so a thread parked
  // in a wait wakes and reports the destroyed resource instead of hanging.
  // Each registry is spelled out so the closing flag is set under the right
  // resource lock and the right condition variable is notified.
  {
    std::vector<std::shared_ptr<MutexResource>> doomed;
    if (wait || mutexes.try_drain(doomed)) {
      if (wait) { doomed.clear(); mutexes.drain(doomed); }
      for (auto& resource : doomed) {
        { std::lock_guard<std::mutex> lock(resource->state); resource->closing = true; }
        resource->changed.notify_all();
      }
    }
  }
  {
    std::vector<std::shared_ptr<RWLockResource>> doomed;
    if (wait || rwlocks.try_drain(doomed)) {
      if (wait) { doomed.clear(); rwlocks.drain(doomed); }
      for (auto& resource : doomed) {
        { std::lock_guard<std::mutex> lock(resource->state); resource->closing = true; }
        resource->changed.notify_all();
      }
    }
  }
  {
    std::vector<std::shared_ptr<CondvarResource>> doomed;
    if (wait || condvars.try_drain(doomed)) {
      if (wait) { doomed.clear(); condvars.drain(doomed); }
      for (auto& resource : doomed) {
        {
          std::lock_guard<std::mutex> lock(resource->state);
          resource->closing = true;
          notify_condvar_waiters_locked(*resource, false);
        }
      }
    }
  }
  {
    std::vector<std::shared_ptr<SemaphoreResource>> doomed;
    if (wait || semaphores.try_drain(doomed)) {
      if (wait) { doomed.clear(); semaphores.drain(doomed); }
      for (auto& resource : doomed) {
        { std::lock_guard<std::mutex> lock(resource->state); resource->closing = true; }
        resource->changed.notify_all();
      }
    }
  }
  {
    std::vector<std::shared_ptr<BarrierResource>> doomed;
    if (wait || barriers.try_drain(doomed)) {
      if (wait) { doomed.clear(); barriers.drain(doomed); }
      for (auto& resource : doomed) {
        { std::lock_guard<std::mutex> lock(resource->state); resource->closing = true; }
        resource->changed.notify_all();
      }
    }
  }
  {
    std::vector<std::shared_ptr<OnceResource>> doomed;
    if (wait || once_flags.try_drain(doomed)) {
      if (wait) { doomed.clear(); once_flags.drain(doomed); }
      for (auto& resource : doomed) {
        { std::lock_guard<std::mutex> lock(resource->state); resource->closing = true; }
        resource->changed.notify_all();
      }
    }
  }
}

}  // namespace nirq::runtime

extern "C" {

// ---- Mutex ---------------------------------------------------------------

void* nrq_mutex_create(void) {
  try {
    return mutexes.insert(std::make_shared<MutexResource>());
  } catch (...) {
    return nullptr;
  }
}

void nrq_mutex_lock(void* handle) {
  auto resource = find_mutex(handle);
  mutex_lock_impl(*resource);
}

int32_t nrq_mutex_try_lock(void* handle) {
  auto resource = find_mutex(handle);
  return mutex_try_lock_impl(*resource) ? 1 : 0;
}

int32_t nrq_mutex_lock_for(void* handle, int64_t milliseconds) {
  auto resource = find_mutex(handle);
  return mutex_lock_for_impl(*resource, milliseconds) ? 1 : 0;
}

void nrq_mutex_unlock(void* handle) {
  auto resource = find_mutex(handle);
  mutex_unlock_impl(*resource);
}

int32_t nrq_mutex_is_locked(void* handle) {
  auto resource = find_mutex(handle);
  std::lock_guard<std::mutex> lock(resource->state);
  if (resource->closing) nrq_runtime_fatal("mutex.is_locked received a destroyed mutex");
  return resource->locked ? 1 : 0;
}

void nrq_mutex_destroy(void* handle) {
  // Compiler-generated cleanup runs after moves and explicit destruction with
  // the owning slot cleared. Treat that null sentinel as an already-released
  // owner while continuing to diagnose stale non-null tokens.
  if (!handle) return;
  auto resource = mutexes.take(handle);
  if (!resource) nrq_runtime_fatal("mutex.destroy received an invalid or destroyed mutex");
  {
    std::lock_guard<std::mutex> lock(resource->state);
    if (resource->locked || resource->waiters != 0)
      nrq_runtime_fatal("mutex.destroy cannot destroy a locked mutex or one with waiting acquirers");
    resource->closing = true;
  }
  resource->changed.notify_all();
}

// ---- Read-write lock -----------------------------------------------------

void* nrq_rwlock_create(void) {
  try {
    return rwlocks.insert(std::make_shared<RWLockResource>());
  } catch (...) {
    return nullptr;
  }
}

void nrq_rwlock_read_lock(void* handle) {
  auto resource = find_rwlock(handle);
  rwlock_read_lock_impl(*resource);
}

int32_t nrq_rwlock_try_read_lock(void* handle) {
  auto resource = find_rwlock(handle);
  return rwlock_try_read_lock_impl(*resource) ? 1 : 0;
}

int32_t nrq_rwlock_read_lock_for(void* handle, int64_t milliseconds) {
  auto resource = find_rwlock(handle);
  return rwlock_read_lock_for_impl(*resource, milliseconds) ? 1 : 0;
}

void nrq_rwlock_read_unlock(void* handle) {
  auto resource = find_rwlock(handle);
  rwlock_read_unlock_impl(*resource);
}

void nrq_rwlock_write_lock(void* handle) {
  auto resource = find_rwlock(handle);
  rwlock_write_lock_impl(*resource);
}

int32_t nrq_rwlock_try_write_lock(void* handle) {
  auto resource = find_rwlock(handle);
  return rwlock_try_write_lock_impl(*resource) ? 1 : 0;
}

int32_t nrq_rwlock_write_lock_for(void* handle, int64_t milliseconds) {
  auto resource = find_rwlock(handle);
  return rwlock_write_lock_for_impl(*resource, milliseconds) ? 1 : 0;
}

void nrq_rwlock_write_unlock(void* handle) {
  auto resource = find_rwlock(handle);
  rwlock_write_unlock_impl(*resource);
}

void nrq_rwlock_destroy(void* handle) {
  if (!handle) return;
  auto resource = rwlocks.take(handle);
  if (!resource) nrq_runtime_fatal("rwlock.destroy received an invalid or destroyed lock");
  {
    std::lock_guard<std::mutex> lock(resource->state);
    if (resource->writing || resource->readers != 0 ||
        resource->waiting_readers != 0 || resource->waiting_writers != 0)
      nrq_runtime_fatal("rwlock.destroy cannot destroy a held or contended lock");
    resource->closing = true;
  }
  resource->changed.notify_all();
}

// ---- Condition variable --------------------------------------------------

void* nrq_condvar_create(void) {
  try {
    return condvars.insert(std::make_shared<CondvarResource>());
  } catch (...) {
    return nullptr;
  }
}

int32_t nrq_condvar_wait(void* condvar_handle, void* mutex_handle) {
  auto condvar = find_condvar(condvar_handle);
  auto mutex = find_mutex(mutex_handle);
  return condvar_wait_impl(*condvar, *mutex, false, 0);
}

int32_t nrq_condvar_wait_for(void* condvar_handle, void* mutex_handle,
                             int64_t milliseconds) {
  auto condvar = find_condvar(condvar_handle);
  auto mutex = find_mutex(mutex_handle);
  return condvar_wait_impl(*condvar, *mutex, true, milliseconds);
}

void nrq_condvar_notify_one(void* handle) {
  auto resource = find_condvar(handle);
  std::lock_guard<std::mutex> lock(resource->state);
  if (resource->closing) nrq_runtime_fatal("condvar.notify received a destroyed condvar");
  for (CondvarWaiter* waiter : resource->waiters) {
    if (!waiter->notified) {
      waiter->notified = true;
      waiter->notified_at = Clock::now();
      run_notify_hook();
      waiter->cv.notify_one();
      break;
    }
  }
}

void nrq_condvar_notify_all(void* handle) {
  auto resource = find_condvar(handle);
  std::lock_guard<std::mutex> lock(resource->state);
  if (resource->closing) nrq_runtime_fatal("condvar.notify received a destroyed condvar");
  notify_condvar_waiters_locked(*resource, true);
}

void nrq_condvar_destroy(void* handle) {
  if (!handle) return;
  auto resource = condvars.take(handle);
  if (!resource) nrq_runtime_fatal("condvar.destroy received an invalid or destroyed condvar");
  std::lock_guard<std::mutex> lock(resource->state);
  if (!resource->waiters.empty())
    nrq_runtime_fatal("condvar.destroy cannot destroy a condvar with waiters");
  resource->closing = true;
}

// ---- Counting semaphore --------------------------------------------------

void* nrq_sem_create(int64_t permits) {
  if (permits < 0) nrq_runtime_fatal("semaphore.create requires a non-negative permit count");
  try {
    auto resource = std::make_shared<SemaphoreResource>();
    resource->count = permits;
    return semaphores.insert(std::move(resource));
  } catch (...) {
    return nullptr;
  }
}

void nrq_sem_acquire(void* handle) {
  auto resource = find_semaphore(handle);
  semaphore_acquire_for_impl(*resource, false, 0);
}

int32_t nrq_sem_try_acquire(void* handle) {
  auto resource = find_semaphore(handle);
  return semaphore_acquire_for_impl(*resource, true, 0) ? 1 : 0;
}

int32_t nrq_sem_acquire_for(void* handle, int64_t milliseconds) {
  auto resource = find_semaphore(handle);
  return semaphore_acquire_for_impl(*resource, true, milliseconds) ? 1 : 0;
}

void nrq_sem_release(void* handle) {
  auto resource = find_semaphore(handle);
  {
    std::lock_guard<std::mutex> lock(resource->state);
    if (resource->closing) nrq_runtime_fatal("semaphore.release received a destroyed semaphore");
    if (resource->count == INT64_MAX)
      nrq_runtime_fatal("semaphore.release would overflow the permit count");
    ++resource->count;
  }
  resource->changed.notify_one();
}

int64_t nrq_sem_count(void* handle) {
  auto resource = find_semaphore(handle);
  std::lock_guard<std::mutex> lock(resource->state);
  if (resource->closing) nrq_runtime_fatal("semaphore.count received a destroyed semaphore");
  return resource->count;
}

void nrq_sem_destroy(void* handle) {
  if (!handle) return;
  auto resource = semaphores.take(handle);
  if (!resource) nrq_runtime_fatal("semaphore.destroy received an invalid or destroyed semaphore");
  {
    std::lock_guard<std::mutex> lock(resource->state);
    if (resource->closing) nrq_runtime_fatal("semaphore.destroy received an invalid or destroyed semaphore");
    if (resource->waiters != 0)
      nrq_runtime_fatal("semaphore.destroy cannot destroy a semaphore with waiting acquirers");
    resource->closing = true;
  }
  resource->changed.notify_all();
}

// ---- Barrier -------------------------------------------------------------

void* nrq_barrier_create(int64_t parties) {
  if (parties < 1) nrq_runtime_fatal("barrier.create requires at least one party");
  try {
    auto resource = std::make_shared<BarrierResource>();
    resource->parties = parties;
    return barriers.insert(std::move(resource));
  } catch (...) {
    return nullptr;
  }
}

int32_t nrq_barrier_wait(void* handle) {
  auto resource = find_barrier(handle);
  std::unique_lock<std::mutex> lock(resource->state);
  if (resource->closing) nrq_runtime_fatal("barrier.wait received a destroyed barrier");
  const uint64_t generation = resource->generation;
  ++resource->arrived;
  ++resource->waiters;
  if (resource->arrived == resource->parties) {
    resource->arrived = 0;
    ++resource->generation;
    --resource->waiters;
    resource->changed.notify_all();
    return 1;
  }
  resource->changed.wait(lock, [&] {
    return resource->closing || resource->generation != generation;
  });
  --resource->waiters;
  if (resource->closing) nrq_runtime_fatal("barrier.wait received a destroyed barrier");
  return 0;
}

int64_t nrq_barrier_parties(void* handle) {
  auto resource = find_barrier(handle);
  std::lock_guard<std::mutex> lock(resource->state);
  if (resource->closing) nrq_runtime_fatal("barrier.parties received a destroyed barrier");
  return resource->parties;
}

void nrq_barrier_destroy(void* handle) {
  if (!handle) return;
  auto resource = barriers.take(handle);
  if (!resource) nrq_runtime_fatal("barrier.destroy received an invalid or destroyed barrier");
  {
    std::lock_guard<std::mutex> lock(resource->state);
    if (resource->arrived != 0 || resource->waiters != 0)
      nrq_runtime_fatal("barrier.destroy cannot destroy a barrier with waiting parties");
    resource->closing = true;
  }
  resource->changed.notify_all();
}

// ---- Once ----------------------------------------------------------------

void* nrq_once_create(void) {
  try {
    return once_flags.insert(std::make_shared<OnceResource>());
  } catch (...) {
    return nullptr;
  }
}

int32_t nrq_once_enter(void* handle) {
  auto resource = find_once(handle);
  std::unique_lock<std::mutex> lock(resource->state);
  if (resource->closing) nrq_runtime_fatal("once.enter received a destroyed once");
  if (resource->done) return 0;
  if (!resource->initializing) {
    resource->initializing = true;
    return 1;
  }
  ++resource->waiters;
  resource->changed.wait(lock, [&] {
    return resource->closing || resource->done || !resource->initializing;
  });
  --resource->waiters;
  if (resource->closing) nrq_runtime_fatal("once.enter received a destroyed once");
  return 0;
}

void nrq_once_finish(void* handle) {
  auto resource = find_once(handle);
  {
    std::lock_guard<std::mutex> lock(resource->state);
    if (resource->closing) nrq_runtime_fatal("once.finish received a destroyed once");
    if (!resource->initializing)
      nrq_runtime_fatal("once.finish called without a matching successful once.enter");
    resource->initializing = false;
    resource->done = true;
  }
  resource->changed.notify_all();
}

int32_t nrq_once_is_done(void* handle) {
  auto resource = find_once(handle);
  std::lock_guard<std::mutex> lock(resource->state);
  if (resource->closing) nrq_runtime_fatal("once.is_done received a destroyed once");
  return resource->done ? 1 : 0;
}

void nrq_once_destroy(void* handle) {
  if (!handle) return;
  auto resource = once_flags.take(handle);
  if (!resource) nrq_runtime_fatal("once.destroy received an invalid or destroyed once");
  {
    std::lock_guard<std::mutex> lock(resource->state);
    if (resource->initializing || resource->waiters != 0)
      nrq_runtime_fatal("once.destroy cannot destroy a once while it is initializing or has waiters");
    resource->closing = true;
  }
  resource->changed.notify_all();
}

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
int64_t nrq_debug_semaphore_waiter_count(void* handle) {
  auto resource = find_semaphore(handle);
  std::lock_guard<std::mutex> lock(resource->state);
  return resource->waiters;
}

void nrq_debug_set_sync_lookup_hook(void (*hook)(void)) {
  debug_lookup_hook.store(hook, std::memory_order_release);
}

int64_t nrq_debug_mutex_waiter_count(void* handle) {
  auto resource = find_mutex(handle);
  std::lock_guard<std::mutex> lock(resource->state);
  return resource->waiters;
}

int64_t nrq_debug_rwlock_waiter_count(void* handle) {
  auto resource = find_rwlock(handle);
  std::lock_guard<std::mutex> lock(resource->state);
  return resource->waiting_readers + resource->waiting_writers;
}

int64_t nrq_debug_condvar_waiter_count(void* handle) {
  auto resource = find_condvar(handle);
  std::lock_guard<std::mutex> lock(resource->state);
  return static_cast<int64_t>(resource->waiters.size());
}

void nrq_debug_set_sync_after_unlock_hook(void (*hook)(void)) {
  debug_after_unlock_hook.store(hook, std::memory_order_release);
}

void nrq_debug_set_sync_notify_hook(void (*hook)(void)) {
  debug_notify_hook.store(hook, std::memory_order_release);
}

uint32_t nrq_debug_sync_get_generation(void) {
  std::lock_guard<std::mutex> lock(registry_mutex);
  return next_generation;
}

void nrq_debug_sync_set_generation(uint32_t generation) {
  std::lock_guard<std::mutex> lock(registry_mutex);
  next_generation = generation;
}
#endif

}  // extern "C"
