// Coroutine-safe synchronization primitives.
//
// Both primitives hand out pending completion tokens instead of blocking the
// calling thread: a task that cannot acquire suspends on a token the scheduler
// parks, and the unlocking task resolves it. No worker thread is ever held by a
// coroutine that is only waiting its turn.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct nrq_amutex nrq_amutex;
typedef struct nrq_asem nrq_asem;

// An asynchronous mutex: acquiring waits without occupying a thread. The lock is
// handed directly to the longest waiter on release, so a queue of waiters makes
// progress in arrival order.
nrq_amutex* nrq_amutex_create(void);
// Pending token; its result is 1 once the lock is held.
void* nrq_amutex_lock(nrq_amutex* mutex);
// 1 when the lock was free and is now held, 0 otherwise.
int32_t nrq_amutex_try_lock(nrq_amutex* mutex);
void nrq_amutex_unlock(nrq_amutex* mutex);
int32_t nrq_amutex_is_locked(nrq_amutex* mutex);
// Cancels every waiter and frees the mutex.
void nrq_amutex_release(nrq_amutex* mutex);

// A counting semaphore over the same waiting protocol.
nrq_asem* nrq_asem_create(int64_t permits);
void* nrq_asem_acquire(nrq_asem* semaphore);
int32_t nrq_asem_try_acquire(nrq_asem* semaphore);
void nrq_asem_release(nrq_asem* semaphore);
int64_t nrq_asem_count(nrq_asem* semaphore);
void nrq_asem_destroy(nrq_asem* semaphore);

// Cancellation rollback for an awaited acquisition. A still-pending token is
// cancelled so its queued hand-off is skipped; when the token had already
// completed (the lock or permit was handed over) but the coroutine was
// cancelled before it could run its unlock/release, this returns the resource:
// `kind` 0 is a mutex, 1 is a semaphore. Already-cancelled tokens are ignored.
void nrq_task_rollback_handoff(void* token, void* resource, int64_t kind);

#ifdef __cplusplus
}
#endif
