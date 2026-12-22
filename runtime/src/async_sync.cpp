// Coroutine-safe mutex and semaphore.
//
// Waiting is expressed as a pending completion token rather than a thread block,
// so a coroutine queued for a lock releases its worker immediately and is woken
// by the holder. The lock itself is passed straight from the releasing task to
// the longest waiter, which keeps acquisition in arrival order without a
// thundering herd of retries.
#include "nirqoba/runtime/async_sync.h"

#include <deque>
#include <mutex>

#include "nirqoba/runtime/scheduler.h"

struct nrq_amutex {
  std::mutex mutex;
  std::deque<void*> waiters;
  bool locked = false;
};

struct nrq_asem {
  std::mutex mutex;
  std::deque<void*> waiters;
  int64_t permits = 0;
};

extern "C" {

nrq_amutex* nrq_amutex_create(void) { return new nrq_amutex(); }

void* nrq_amutex_lock(nrq_amutex* mutex) {
  if (mutex == nullptr) return nullptr;
  void* token = nrq_task_pending();
  bool acquired = false;
  {
    std::lock_guard<std::mutex> lock(mutex->mutex);
    if (!mutex->locked) {
      mutex->locked = true;
      acquired = true;
    } else {
      mutex->waiters.push_back(token);
    }
  }
  if (acquired) nrq_task_resolve(token, 1);
  return token;
}

int32_t nrq_amutex_try_lock(nrq_amutex* mutex) {
  if (mutex == nullptr) return 0;
  std::lock_guard<std::mutex> lock(mutex->mutex);
  if (mutex->locked) return 0;
  mutex->locked = true;
  return 1;
}

void nrq_amutex_unlock(nrq_amutex* mutex) {
  if (mutex == nullptr) return;
  for (;;) {
    void* next = nullptr;
    {
      std::lock_guard<std::mutex> lock(mutex->mutex);
      if (!mutex->locked) return;
      if (mutex->waiters.empty()) {
        mutex->locked = false;
        return;
      }
      next = mutex->waiters.front();
      mutex->waiters.pop_front();
      // The lock stays held: it simply changes hands.
    }
    // A waiter that was cancelled before it could be handed the lock never runs,
    // so resolving it does nothing and the lock would be stranded. Skip to the
    // next waiter instead, and only drop the lock once the queue is empty.
    if (nrq_task_try_resolve(next, 1) != 0) return;
  }
}

int32_t nrq_amutex_is_locked(nrq_amutex* mutex) {
  if (mutex == nullptr) return 0;
  std::lock_guard<std::mutex> lock(mutex->mutex);
  return mutex->locked ? 1 : 0;
}

void nrq_amutex_release(nrq_amutex* mutex) {
  if (mutex == nullptr) return;
  std::deque<void*> waiters;
  {
    std::lock_guard<std::mutex> lock(mutex->mutex);
    waiters.swap(mutex->waiters);
    mutex->locked = false;
  }
  for (void* waiter : waiters) nrq_task_resolve_cancelled(waiter);
  delete mutex;
}

nrq_asem* nrq_asem_create(int64_t permits) {
  auto* semaphore = new nrq_asem();
  semaphore->permits = permits > 0 ? permits : 0;
  return semaphore;
}

void* nrq_asem_acquire(nrq_asem* semaphore) {
  if (semaphore == nullptr) return nullptr;
  void* token = nrq_task_pending();
  bool acquired = false;
  {
    std::lock_guard<std::mutex> lock(semaphore->mutex);
    if (semaphore->permits > 0) {
      --semaphore->permits;
      acquired = true;
    } else {
      semaphore->waiters.push_back(token);
    }
  }
  if (acquired) nrq_task_resolve(token, 1);
  return token;
}

int32_t nrq_asem_try_acquire(nrq_asem* semaphore) {
  if (semaphore == nullptr) return 0;
  std::lock_guard<std::mutex> lock(semaphore->mutex);
  if (semaphore->permits <= 0) return 0;
  --semaphore->permits;
  return 1;
}

void nrq_asem_release(nrq_asem* semaphore) {
  if (semaphore == nullptr) return;
  for (;;) {
    void* next = nullptr;
    {
      std::lock_guard<std::mutex> lock(semaphore->mutex);
      if (semaphore->waiters.empty()) {
        ++semaphore->permits;
        return;
      }
      next = semaphore->waiters.front();
      semaphore->waiters.pop_front();
      // The permit goes straight to the waiter instead of being counted first.
    }
    // A cancelled waiter cannot take the permit, and the count must not lose it:
    // keep looking for one that can, then fall back to a counted permit.
    if (nrq_task_try_resolve(next, 1) != 0) return;
  }
}

int64_t nrq_asem_count(nrq_asem* semaphore) {
  if (semaphore == nullptr) return 0;
  std::lock_guard<std::mutex> lock(semaphore->mutex);
  return semaphore->permits;
}

void nrq_asem_destroy(nrq_asem* semaphore) {
  if (semaphore == nullptr) return;
  std::deque<void*> waiters;
  {
    std::lock_guard<std::mutex> lock(semaphore->mutex);
    waiters.swap(semaphore->waiters);
    semaphore->permits = 0;
  }
  for (void* waiter : waiters) nrq_task_resolve_cancelled(waiter);
  delete semaphore;
}

void nrq_task_rollback_handoff(void* token, void* resource, int64_t kind) {
  if (token == nullptr || resource == nullptr) return;
  // Only a completed acquisition transferred ownership; a pending token is
  // still queued (and will be skipped when its waiter is cancelled) and an
  // already-cancelled token never acquired anything.
  if (nrq_task_status(token) != NRQ_TASK_STATUS_COMPLETED) return;
  if (kind == 0) {
    nrq_amutex_unlock(static_cast<nrq_amutex*>(resource));
  } else if (kind == 1) {
    nrq_asem_release(static_cast<nrq_asem*>(resource));
  }
}

}  // extern "C"
