// Coroutine-safe mutex and semaphore.
//
// A waiter is a pending completion token rather than a blocked thread, so the
// tests assert both the permit accounting and that the waiter stays suspended
// until the holder hands the lock over.
#include "test_harness.h"

#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

#include "nirqoba/runtime/async_sync.h"
#include "nirqoba/runtime/scheduler.h"

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
extern "C" {
void nrq_debug_set_async_sync_acquire_hook(
    void (*hook)(void* token, void* resource, int64_t kind));
int64_t nrq_debug_amutex_waiter_count(nrq_amutex* mutex);
int64_t nrq_debug_asem_waiter_count(nrq_asem* semaphore);
int64_t nrq_debug_amutex_raw_waiter_count(nrq_amutex* mutex);
int64_t nrq_debug_asem_raw_waiter_count(nrq_asem* semaphore);
int64_t nrq_debug_async_sync_token_count(void);
}

namespace {

void cancel_acquiring_token(void* token, void* resource, int64_t kind) {
  (void)resource;
  (void)kind;
  nrq_task_cancel(token);
}

}  // namespace
#endif

namespace {

bool token_done(void* token) {
  return nrq_task_status(token) == NRQ_TASK_STATUS_COMPLETED;
}

void shutdown() { nrq_scheduler_shutdown(); }

}  // namespace

TEST(AsyncSyncTest, TryLockReflectsOwnership) {
  nrq_amutex* mutex = nrq_amutex_create();
  EXPECT_EQ(nrq_amutex_is_locked(mutex), 0);
  EXPECT_EQ(nrq_amutex_try_lock(mutex), 1);
  EXPECT_EQ(nrq_amutex_try_lock(mutex), 0);
  EXPECT_EQ(nrq_amutex_is_locked(mutex), 1);

  nrq_amutex_unlock(mutex);
  EXPECT_EQ(nrq_amutex_is_locked(mutex), 0);
  EXPECT_EQ(nrq_amutex_try_lock(mutex), 1);

  nrq_amutex_unlock(mutex);
  nrq_amutex_release(mutex);
  shutdown();
}

TEST(AsyncSyncTest, WaitingLockerIsHandedTheLockDirectly) {
  nrq_amutex* mutex = nrq_amutex_create();
  void* first = nrq_amutex_lock(mutex);
  EXPECT_TRUE(token_done(first));

  void* second = nrq_amutex_lock(mutex);
  EXPECT_FALSE(token_done(second));
  EXPECT_EQ(nrq_amutex_is_locked(mutex), 1);

  // The lock changes hands on release instead of being dropped and re-taken.
  nrq_amutex_unlock(mutex);
  EXPECT_TRUE(token_done(second));
  EXPECT_EQ(nrq_amutex_is_locked(mutex), 1);

  nrq_amutex_unlock(mutex);
  EXPECT_EQ(nrq_amutex_is_locked(mutex), 0);

  nrq_task_release(first);
  nrq_task_release(second);
  nrq_amutex_release(mutex);
  shutdown();
}

TEST(AsyncSyncTest, ReleaseCancelsWaiters) {
  nrq_amutex* mutex = nrq_amutex_create();
  void* first = nrq_amutex_lock(mutex);
  void* second = nrq_amutex_lock(mutex);
  EXPECT_FALSE(token_done(second));

  nrq_amutex_release(mutex);
  EXPECT_EQ(nrq_task_status(second), NRQ_TASK_STATUS_CANCELLED);
  nrq_task_release(first);
  nrq_task_release(second);
  shutdown();
}

TEST(AsyncSyncTest, SemaphoreCountsPermits) {
  nrq_asem* semaphore = nrq_asem_create(2);
  EXPECT_EQ(nrq_asem_count(semaphore), 2);
  EXPECT_EQ(nrq_asem_try_acquire(semaphore), 1);
  EXPECT_EQ(nrq_asem_try_acquire(semaphore), 1);
  EXPECT_EQ(nrq_asem_try_acquire(semaphore), 0);

  nrq_asem_release(semaphore);
  EXPECT_EQ(nrq_asem_count(semaphore), 1);

  nrq_asem_destroy(semaphore);
  shutdown();
}

TEST(AsyncSyncTest, SemaphoreParksWhenExhausted) {
  nrq_asem* semaphore = nrq_asem_create(1);
  void* first = nrq_asem_acquire(semaphore);
  EXPECT_TRUE(token_done(first));

  void* second = nrq_asem_acquire(semaphore);
  EXPECT_FALSE(token_done(second));
  EXPECT_EQ(nrq_asem_count(semaphore), 0);

  nrq_asem_release(semaphore);
  EXPECT_TRUE(token_done(second));

  nrq_task_release(first);
  nrq_task_release(second);
  nrq_asem_destroy(semaphore);
  shutdown();
}

TEST(AsyncSyncTest, ConcurrentPermitAccountingStaysExact) {
  // Four threads contend for one mutex through the token protocol; every
  // acquisition either succeeds immediately or parks, and the count of holders
  // never exceeds one.
  nrq_amutex* mutex = nrq_amutex_create();
  std::atomic<int> holders{0};
  std::atomic<int> peak{0};
  std::vector<std::thread> threads;
  for (int index = 0; index < 4; ++index) {
    threads.emplace_back([&]() {
      for (int round = 0; round < 200; ++round) {
        while (nrq_amutex_try_lock(mutex) == 0) {
          std::this_thread::yield();
        }
        const int now = holders.fetch_add(1) + 1;
        int observed = peak.load();
        while (now > observed && !peak.compare_exchange_weak(observed, now)) {
        }
        holders.fetch_sub(1);
        nrq_amutex_unlock(mutex);
      }
    });
  }
  for (std::thread& thread : threads) thread.join();
  EXPECT_EQ(peak.load(), 1);
  EXPECT_EQ(nrq_amutex_is_locked(mutex), 0);

  nrq_amutex_release(mutex);
  shutdown();
}
TEST(AsyncSyncTest, CancelledMutexWaiterDoesNotStrandTheLock) {
  nrq_amutex* mutex = nrq_amutex_create();
  void* holder = nrq_amutex_lock(mutex);
  EXPECT_TRUE(token_done(holder));

  void* cancelled = nrq_amutex_lock(mutex);
  EXPECT_FALSE(token_done(cancelled));
  nrq_task_cancel(cancelled);
  EXPECT_EQ(nrq_task_status(cancelled), int64_t{NRQ_TASK_STATUS_CANCELLED});

  // The queue head is a dead token. Handing the lock to it would leave the
  // mutex held forever, so the unlock has to skip it and drop the lock.
  nrq_amutex_unlock(mutex);
  EXPECT_EQ(nrq_amutex_is_locked(mutex), 0);
  EXPECT_EQ(nrq_amutex_try_lock(mutex), 1);
  nrq_amutex_unlock(mutex);

  nrq_task_release(holder);
  nrq_task_release(cancelled);
  nrq_amutex_release(mutex);
  shutdown();
}

TEST(AsyncSyncTest, CancelledSemaphoreWaiterDoesNotEatThePermit) {
  nrq_asem* semaphore = nrq_asem_create(1);
  void* first = nrq_asem_acquire(semaphore);
  EXPECT_TRUE(token_done(first));

  void* cancelled = nrq_asem_acquire(semaphore);
  EXPECT_FALSE(token_done(cancelled));
  nrq_task_cancel(cancelled);

  // The release must not hand the permit to a waiter that can never take it.
  nrq_asem_release(semaphore);
  EXPECT_EQ(nrq_asem_count(semaphore), int64_t{1});
  EXPECT_EQ(nrq_asem_try_acquire(semaphore), 1);

  nrq_task_release(first);
  nrq_task_release(cancelled);
  nrq_asem_destroy(semaphore);
  shutdown();
}

TEST(AsyncSyncTest, RollbackReturnsHandedOffMutex) {
  nrq_amutex* mutex = nrq_amutex_create();
  void* holder = nrq_amutex_lock(mutex);
  void* handed = nrq_amutex_lock(mutex);
  EXPECT_FALSE(token_done(handed));

  nrq_amutex_unlock(mutex);
  EXPECT_TRUE(token_done(handed));
  EXPECT_EQ(nrq_amutex_is_locked(mutex), 1);

  // Simulates the coroutine cancel guard running after the lock changed hands
  // but before the resumed body could unlock it.
  nrq_task_rollback_handoff(handed, mutex, 0);
  EXPECT_EQ(nrq_amutex_is_locked(mutex), 0);
  EXPECT_EQ(nrq_amutex_try_lock(mutex), 1);
  nrq_amutex_unlock(mutex);

  nrq_task_release(holder);
  nrq_task_release(handed);
  nrq_amutex_release(mutex);
  shutdown();
}

TEST(AsyncSyncTest, RollbackReturnsHandedOffPermit) {
  nrq_asem* semaphore = nrq_asem_create(1);
  void* holder = nrq_asem_acquire(semaphore);
  void* handed = nrq_asem_acquire(semaphore);
  EXPECT_FALSE(token_done(handed));

  nrq_asem_release(semaphore);
  EXPECT_TRUE(token_done(handed));
  EXPECT_EQ(nrq_asem_count(semaphore), int64_t{0});

  nrq_task_rollback_handoff(handed, semaphore, 1);
  EXPECT_EQ(nrq_asem_count(semaphore), int64_t{1});

  nrq_task_release(holder);
  nrq_task_release(handed);
  nrq_asem_destroy(semaphore);
  shutdown();
}

TEST(AsyncSyncTest, RollbackCancelsPendingMutexWaiterBeforeHandoff) {
  nrq_amutex* mutex = nrq_amutex_create();
  void* holder = nrq_amutex_lock(mutex);
  void* pending = nrq_amutex_lock(mutex);
  void* live = nrq_amutex_lock(mutex);
  EXPECT_FALSE(token_done(pending));
  EXPECT_FALSE(token_done(live));

  // Rollback must cancel the pending waiter atomically with respect to the
  // hand-off. If it merely ignored the waiter, the unlock would hand it the
  // lock and strand it with a cancelled owner.
  nrq_task_rollback_handoff(pending, mutex, 0);
  EXPECT_EQ(nrq_task_status(pending), int64_t{NRQ_TASK_STATUS_CANCELLED});
  EXPECT_EQ(nrq_amutex_is_locked(mutex), 1);

  nrq_amutex_unlock(mutex);
  EXPECT_TRUE(token_done(live));
  EXPECT_EQ(nrq_amutex_is_locked(mutex), 1);
  EXPECT_EQ(nrq_task_status(pending), int64_t{NRQ_TASK_STATUS_CANCELLED});

  nrq_amutex_unlock(mutex);
  EXPECT_EQ(nrq_amutex_is_locked(mutex), 0);

  nrq_task_release(holder);
  nrq_task_release(pending);
  nrq_task_release(live);
  nrq_amutex_release(mutex);
  shutdown();
}

TEST(AsyncSyncTest, RollbackCancelsPendingSemaphoreWaiterBeforeHandoff) {
  nrq_asem* semaphore = nrq_asem_create(1);
  void* holder = nrq_asem_acquire(semaphore);
  void* pending = nrq_asem_acquire(semaphore);
  void* live = nrq_asem_acquire(semaphore);
  EXPECT_FALSE(token_done(pending));
  EXPECT_FALSE(token_done(live));

  nrq_task_rollback_handoff(pending, semaphore, 1);
  EXPECT_EQ(nrq_task_status(pending), int64_t{NRQ_TASK_STATUS_CANCELLED});
  EXPECT_EQ(nrq_asem_count(semaphore), int64_t{0});

  // The permit goes to the next live waiter, not to the cancelled head.
  nrq_asem_release(semaphore);
  EXPECT_TRUE(token_done(live));
  EXPECT_FALSE(token_done(pending));
  EXPECT_EQ(nrq_task_status(pending), int64_t{NRQ_TASK_STATUS_CANCELLED});
  EXPECT_EQ(nrq_asem_count(semaphore), int64_t{0});

  nrq_asem_release(semaphore);
  EXPECT_EQ(nrq_asem_count(semaphore), int64_t{1});

  nrq_task_release(holder);
  nrq_task_release(pending);
  nrq_task_release(live);
  nrq_asem_destroy(semaphore);
  shutdown();
}

TEST(AsyncSyncTest, CancelledImmediateMutexAcquireHandsLockBack) {
#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
  nrq_amutex* mutex = nrq_amutex_create();
  nrq_debug_set_async_sync_acquire_hook(&cancel_acquiring_token);
  void* token = nrq_amutex_lock(mutex);
  // The acquiring token was cancelled before it could be resolved; the lock it
  // took must not stay stranded with no owner.
  EXPECT_EQ(nrq_task_status(token), int64_t{NRQ_TASK_STATUS_CANCELLED});
  EXPECT_EQ(nrq_amutex_is_locked(mutex), 0);
  EXPECT_EQ(nrq_amutex_try_lock(mutex), 1);
  nrq_amutex_unlock(mutex);

  nrq_task_release(token);
  nrq_amutex_release(mutex);
  shutdown();
#endif
}

TEST(AsyncSyncTest, CancelledImmediateSemaphoreAcquireReturnsPermit) {
#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
  nrq_asem* semaphore = nrq_asem_create(1);
  nrq_debug_set_async_sync_acquire_hook(&cancel_acquiring_token);
  void* token = nrq_asem_acquire(semaphore);
  // The permit must go back to the count instead of vanishing with the token.
  EXPECT_EQ(nrq_task_status(token), int64_t{NRQ_TASK_STATUS_CANCELLED});
  EXPECT_EQ(nrq_asem_count(semaphore), int64_t{1});
  EXPECT_EQ(nrq_asem_try_acquire(semaphore), 1);
  nrq_asem_release(semaphore);
  EXPECT_EQ(nrq_asem_count(semaphore), int64_t{1});

  nrq_task_release(token);
  nrq_asem_destroy(semaphore);
  shutdown();
#endif
}

TEST(AsyncSyncTest, CancelledWaitersArePrunedFromAsyncSyncQueues) {
#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
  nrq_amutex* mutex = nrq_amutex_create();
  void* holder = nrq_amutex_lock(mutex);
  EXPECT_TRUE(token_done(holder));
  std::vector<void*> waiters;
  for (int i = 0; i < 64; ++i) waiters.push_back(nrq_amutex_lock(mutex));
  EXPECT_EQ(nrq_debug_amutex_waiter_count(mutex), int64_t{64});
  for (void* waiter : waiters) nrq_task_cancel(waiter);
  // A public operation prunes the dead entries behind the live holder.
  EXPECT_EQ(nrq_amutex_is_locked(mutex), 1);
  EXPECT_EQ(nrq_debug_amutex_waiter_count(mutex), int64_t{0});
  nrq_amutex_unlock(mutex);
  EXPECT_EQ(nrq_amutex_is_locked(mutex), 0);
  for (void* waiter : waiters) nrq_task_release(waiter);
  nrq_task_release(holder);
  nrq_amutex_release(mutex);

  nrq_asem* semaphore = nrq_asem_create(1);
  void* first = nrq_asem_acquire(semaphore);
  EXPECT_TRUE(token_done(first));
  std::vector<void*> parked;
  for (int i = 0; i < 64; ++i) parked.push_back(nrq_asem_acquire(semaphore));
  EXPECT_EQ(nrq_debug_asem_waiter_count(semaphore), int64_t{64});
  for (void* waiter : parked) nrq_task_cancel(waiter);
  EXPECT_EQ(nrq_asem_count(semaphore), int64_t{0});
  EXPECT_EQ(nrq_debug_asem_waiter_count(semaphore), int64_t{0});
  nrq_asem_release(semaphore);
  EXPECT_EQ(nrq_asem_count(semaphore), int64_t{1});
  for (void* waiter : parked) nrq_task_release(waiter);
  nrq_task_release(first);
  nrq_asem_destroy(semaphore);

  shutdown();
#endif
}

TEST(AsyncSyncTest, CancelledWaitersAreRemovedEagerly) {
#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
  nrq_amutex* mutex = nrq_amutex_create();
  void* holder = nrq_amutex_lock(mutex);
  EXPECT_TRUE(token_done(holder));
  std::vector<void*> waiters;
  for (int i = 0; i < 64; ++i) waiters.push_back(nrq_amutex_lock(mutex));
  EXPECT_EQ(nrq_debug_amutex_raw_waiter_count(mutex), int64_t{64});
  EXPECT_EQ(nrq_debug_async_sync_token_count(), int64_t{64});
  for (void* waiter : waiters) nrq_task_cancel(waiter);
  // Cancellation itself removes every waiter and releases the queue's
  // resolver reference, with no intervening public queue operation.
  EXPECT_EQ(nrq_debug_amutex_raw_waiter_count(mutex), int64_t{0});
  EXPECT_EQ(nrq_debug_async_sync_token_count(), int64_t{0});
  EXPECT_EQ(nrq_amutex_is_locked(mutex), 1);
  nrq_amutex_unlock(mutex);
  EXPECT_EQ(nrq_amutex_is_locked(mutex), 0);
  for (void* waiter : waiters) nrq_task_release(waiter);
  nrq_task_release(holder);
  nrq_amutex_release(mutex);

  nrq_asem* semaphore = nrq_asem_create(1);
  void* first = nrq_asem_acquire(semaphore);
  EXPECT_TRUE(token_done(first));
  std::vector<void*> parked;
  for (int i = 0; i < 64; ++i) parked.push_back(nrq_asem_acquire(semaphore));
  EXPECT_EQ(nrq_debug_asem_raw_waiter_count(semaphore), int64_t{64});
  EXPECT_EQ(nrq_debug_async_sync_token_count(), int64_t{64});
  for (void* waiter : parked) nrq_task_cancel(waiter);
  EXPECT_EQ(nrq_debug_asem_raw_waiter_count(semaphore), int64_t{0});
  EXPECT_EQ(nrq_debug_async_sync_token_count(), int64_t{0});
  EXPECT_EQ(nrq_asem_count(semaphore), int64_t{0});
  nrq_asem_release(semaphore);
  EXPECT_EQ(nrq_asem_count(semaphore), int64_t{1});
  for (void* waiter : parked) nrq_task_release(waiter);
  nrq_task_release(first);
  nrq_asem_destroy(semaphore);

  shutdown();
#endif
}
