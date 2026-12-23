// Opaque native synchronization resources.
//
// Every primitive is a heap-allocated resource named by an opaque generation
// token (never a raw pointer). Tokens are validated on every operation, so a
// stale token is diagnosed instead of dereferenced. All blocking primitives
// wait on condition variables; none of them spins or polls.
//
// Lifetimes: create returns a token; destroy retires it and wakes anyone
// waiting, which then reports a runtime fatal for using a destroyed resource.
// Destroying a resource that is still held by another thread (a locked mutex,
// a held read/write lock, a condvar with waiters, a barrier with waiters) is a
// fatal error rather than a silent use-after-free. Shutdown releases every
// registered resource deterministically.
//
// Token layout: bits 0..28 are the slot index, bits 29..31 are the resource
// type tag (1 mutex, 2 rwlock, 3 condvar, 4 semaphore, 5 barrier, 6 once), and
// bits 32..63 are a nonzero process-wide generation. Lookups validate the type
// tag, slot bounds and generation before touching a slot, so a token for one
// primitive type cannot be used with another and stale tokens are diagnosed.
// Generations are never reused: if the 32-bit generation counter would wrap
// past UINT32_MAX, create returns null instead of reissuing old generations.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// ---- Mutex: exclusive, non-recursive, owner-checked ----------------------
void* nrq_mutex_create(void);
void nrq_mutex_lock(void* mutex);
// 1 when the lock was free and is now held by the caller, 0 otherwise.
int32_t nrq_mutex_try_lock(void* mutex);
// 1 when acquired, 0 when the deadline expired. A negative timeout waits
// without a deadline (same as nrq_mutex_lock).
int32_t nrq_mutex_lock_for(void* mutex, int64_t milliseconds);
void nrq_mutex_unlock(void* mutex);
int32_t nrq_mutex_is_locked(void* mutex);
void nrq_mutex_destroy(void* mutex);

// ---- Read-write lock: shared readers, exclusive writer -------------------
// Writer-preferring: once a writer waits, new readers queue behind it so a
// stream of readers cannot starve it. Non-recursive, not upgradable.
void* nrq_rwlock_create(void);
void nrq_rwlock_read_lock(void* lock);
int32_t nrq_rwlock_try_read_lock(void* lock);
int32_t nrq_rwlock_read_lock_for(void* lock, int64_t milliseconds);
void nrq_rwlock_read_unlock(void* lock);
void nrq_rwlock_write_lock(void* lock);
int32_t nrq_rwlock_try_write_lock(void* lock);
int32_t nrq_rwlock_write_lock_for(void* lock, int64_t milliseconds);
void nrq_rwlock_write_unlock(void* lock);
void nrq_rwlock_destroy(void* lock);

// ---- Condition variable over a native mutex ------------------------------
// The mutex must be locked by the calling thread; wait atomically releases it
// and reacquires it before returning. Spurious wakeups are permitted by the
// condition-variable contract, so callers re-check their predicate in a loop.
// `wait_for` answers 1 when notified before the deadline and 0 when the
// deadline expired (negative timeouts wait without a deadline). `notify_one`
// wakes exactly one waiter; notifiers need not hold the associated mutex.
void* nrq_condvar_create(void);
int32_t nrq_condvar_wait(void* condvar, void* mutex);
int32_t nrq_condvar_wait_for(void* condvar, void* mutex, int64_t milliseconds);
void nrq_condvar_notify_one(void* condvar);
void nrq_condvar_notify_all(void* condvar);
void nrq_condvar_destroy(void* condvar);

// ---- Counting semaphore --------------------------------------------------
// `permits` must be non-negative. acquire waits while the count is zero.
// `acquire_for` answers 1 when a permit was acquired and 0 when the deadline
// expired; a negative timeout waits without a deadline (same as acquire).
void* nrq_sem_create(int64_t permits);
void nrq_sem_acquire(void* semaphore);
int32_t nrq_sem_try_acquire(void* semaphore);
int32_t nrq_sem_acquire_for(void* semaphore, int64_t milliseconds);
void nrq_sem_release(void* semaphore);
int64_t nrq_sem_count(void* semaphore);
void nrq_sem_destroy(void* semaphore);

// ---- Barrier -------------------------------------------------------------
// `parties` must be at least one. Every generation releases all waiting
// threads together once `parties` have arrived.
void* nrq_barrier_create(int64_t parties);
// Answers 1 for the thread whose arrival tripped the barrier, 0 for the rest.
int32_t nrq_barrier_wait(void* barrier);
int64_t nrq_barrier_parties(void* barrier);
void nrq_barrier_destroy(void* barrier);

// ---- One-time initialization ---------------------------------------------
// `enter` answers 1 for exactly one caller, which must then call `finish`
// after running the initialization; other callers block until `finish`.
void* nrq_once_create(void);
int32_t nrq_once_enter(void* once);
void nrq_once_finish(void* once);
int32_t nrq_once_is_done(void* once);
void nrq_once_destroy(void* once);

#ifdef __cplusplus
}
#endif
