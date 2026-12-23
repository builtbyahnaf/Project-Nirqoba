#include "test_harness.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <thread>
#include <vector>

#include "nirqoba/runtime/io.h"
#include "nirqoba/runtime/sync.h"

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
extern "C" int64_t nrq_debug_semaphore_waiter_count(void* handle);
extern "C" int64_t nrq_debug_mutex_waiter_count(void* handle);
extern "C" int64_t nrq_debug_rwlock_waiter_count(void* handle);
extern "C" int64_t nrq_debug_condvar_waiter_count(void* handle);
extern "C" void nrq_debug_set_sync_lookup_hook(void (*hook)(void));
extern "C" void nrq_debug_set_sync_after_unlock_hook(void (*hook)(void));
extern "C" void nrq_debug_set_sync_notify_hook(void (*hook)(void));
extern "C" uint32_t nrq_debug_sync_get_generation(void);
extern "C" void nrq_debug_sync_set_generation(uint32_t generation);
#endif

namespace {

struct SyncLookupHookState {
  std::atomic<bool> entered{false};
  std::atomic<bool> release{false};
};

std::atomic<SyncLookupHookState*> g_sync_lookup_hook_state{nullptr};

void blocking_sync_lookup_hook() {
  auto* state = g_sync_lookup_hook_state.load(std::memory_order_acquire);
  if (state == nullptr) return;
  state->entered.store(true, std::memory_order_release);
  while (!state->release.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
}

struct SyncUnlockHookState {
  std::atomic<bool> entered{false};
  std::atomic<bool> release{false};
};

std::atomic<SyncUnlockHookState*> g_sync_unlock_hook_state{nullptr};

void blocking_sync_unlock_hook() {
  auto* state = g_sync_unlock_hook_state.load(std::memory_order_acquire);
  if (state == nullptr) return;
  state->entered.store(true, std::memory_order_release);
  while (!state->release.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
}

struct SyncNotifyHookState {
  std::atomic<bool> entered{false};
  std::atomic<bool> release{false};
};

std::atomic<SyncNotifyHookState*> g_sync_notify_hook_state{nullptr};

void blocking_sync_notify_hook() {
  auto* state = g_sync_notify_hook_state.load(std::memory_order_acquire);
  if (state == nullptr) return;
  state->entered.store(true, std::memory_order_release);
  while (!state->release.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
}

}  // namespace

TEST(SyncTest, MutexDestroyRejectsWakingAcquirer) {
  EXPECT_FATAL({
    void* mutex = nrq_mutex_create();
    ASSERT_NE(mutex, nullptr);
    nrq_mutex_lock(mutex);
    SyncUnlockHookState state;
    g_sync_unlock_hook_state.store(&state, std::memory_order_release);
    nrq_debug_set_sync_after_unlock_hook(&blocking_sync_unlock_hook);
    std::thread acquirer([mutex] {
      nrq_mutex_lock(mutex);
      nrq_mutex_unlock(mutex);
    });
    while (nrq_debug_mutex_waiter_count(mutex) == 0) {
      std::this_thread::yield();
    }
    std::thread destroyer([mutex, &state] {
      while (!state.entered.load(std::memory_order_acquire)) {
        std::this_thread::yield();
      }
      // The owner has unlocked but the acquirer is still parked waiting for
      // the notification. Retiring the mutex here must be a fatal error.
      nrq_mutex_destroy(mutex);
      // Old behaviour: destroy returned silently. Fail the death test with a
      // non-70 exit code instead of letting the woken acquirer report later.
      std::_Exit(42);
    });
    nrq_mutex_unlock(mutex);
    destroyer.join();
  });
}

TEST(SyncTest, RwlockDestroyRejectsWakingReader) {
  EXPECT_FATAL({
    void* rwlock = nrq_rwlock_create();
    ASSERT_NE(rwlock, nullptr);
    nrq_rwlock_write_lock(rwlock);
    SyncUnlockHookState state;
    g_sync_unlock_hook_state.store(&state, std::memory_order_release);
    nrq_debug_set_sync_after_unlock_hook(&blocking_sync_unlock_hook);
    std::thread reader([rwlock] {
      nrq_rwlock_read_lock(rwlock);
      nrq_rwlock_read_unlock(rwlock);
    });
    while (nrq_debug_rwlock_waiter_count(rwlock) == 0) {
      std::this_thread::yield();
    }
    std::thread destroyer([rwlock, &state] {
      while (!state.entered.load(std::memory_order_acquire)) {
        std::this_thread::yield();
      }
      // The writer has released ownership but the reader is still parked.
      // Retiring the lock here must be a fatal error.
      nrq_rwlock_destroy(rwlock);
      std::_Exit(42);
    });
    nrq_rwlock_write_unlock(rwlock);
    destroyer.join();
  });
}

TEST(SyncTest, MutexSerializesConcurrentNativeCallers) {
  void* mutex = nrq_mutex_create();
  ASSERT_NE(mutex, nullptr);
  uint64_t counter = 0;
  std::vector<std::thread> workers;
  for (int worker = 0; worker < 4; ++worker) {
    workers.emplace_back([mutex, &counter] {
      for (int iteration = 0; iteration < 1000; ++iteration) {
        nrq_mutex_lock(mutex);
        ++counter;
        nrq_mutex_unlock(mutex);
      }
    });
  }
  for (std::thread& worker : workers) worker.join();
  ASSERT_EQ(counter, uint64_t{4000});
  nrq_mutex_destroy(mutex);
}

TEST(SyncTest, DestroyNullOwnerIsNoop) {
  nrq_mutex_destroy(nullptr);
}

TEST(SyncTest, DestroyedSlotIsReusedWithANewGeneration) {
  void* first = nrq_mutex_create();
  ASSERT_NE(first, nullptr);
  nrq_mutex_destroy(first);

  void* second = nrq_mutex_create();
  ASSERT_NE(second, nullptr);
  ASSERT_NE(first, second);
  nrq_mutex_lock(second);
  nrq_mutex_unlock(second);
  nrq_mutex_destroy(second);
}

TEST(SyncTest, WrongResourceTypeTokenIsRejected) {
  EXPECT_FATAL({
    void* rwlock = nrq_rwlock_create();
    ASSERT_NE(rwlock, nullptr);
    // A read/write lock token carries a different type tag and must not be
    // accepted by the mutex API even though it names a live registry slot.
    nrq_mutex_lock(rwlock);
  });
}

TEST(SyncTest, StaleTokenAfterSlotReuseIsRejected) {
  EXPECT_FATAL({
    void* first = nrq_mutex_create();
    ASSERT_NE(first, nullptr);
    nrq_mutex_destroy(first);
    void* second = nrq_mutex_create();
    ASSERT_NE(second, nullptr);
    // The slot is reused with a fresh generation; the old token is stale.
    nrq_mutex_lock(first);
  });
}

TEST(SyncTest, ForgedOutOfRangeSlotTokenIsRejected) {
  EXPECT_FATAL({
    void* mutex = nrq_mutex_create();
    ASSERT_NE(mutex, nullptr);
    const uintptr_t raw = reinterpret_cast<uintptr_t>(mutex);
    const uintptr_t forged = (raw & ~uintptr_t{0x1fffffffu}) | uintptr_t{0x1fffffffu};
    nrq_mutex_lock(reinterpret_cast<void*>(forged));
  });
}

TEST(SyncTest, ForgedMismatchedGenerationTokenIsRejected) {
  EXPECT_FATAL({
    void* mutex = nrq_mutex_create();
    ASSERT_NE(mutex, nullptr);
    const uintptr_t raw = reinterpret_cast<uintptr_t>(mutex);
    uint32_t generation = static_cast<uint32_t>(raw >> 32) ^ 1u;
    if (generation == 0) generation = 2;
    const uintptr_t forged =
        (raw & 0xffffffffu) | (static_cast<uintptr_t>(generation) << 32);
    nrq_mutex_lock(reinterpret_cast<void*>(forged));
  });
}

TEST(SyncTest, GenerationExhaustionRefusesCreationInsteadOfWrapping) {
  struct RestoreGeneration {
    uint32_t saved;
    explicit RestoreGeneration(uint32_t value) : saved(value) {}
    ~RestoreGeneration() { nrq_debug_sync_set_generation(saved); }
  } restore(nrq_debug_sync_get_generation());
  nrq_debug_sync_set_generation(UINT32_MAX);
  void* last = nrq_mutex_create();
  ASSERT_NE(last, nullptr);
  // The counter wrapped internally, but creation must refuse rather than
  // handing out a reused generation.
  ASSERT_EQ(nrq_mutex_create(), static_cast<void*>(nullptr));
  ASSERT_EQ(nrq_rwlock_create(), static_cast<void*>(nullptr));
  nrq_mutex_destroy(last);
  nrq_debug_sync_set_generation(restore.saved);
  void* fresh = nrq_mutex_create();
  ASSERT_NE(fresh, nullptr);
  ASSERT_NE(fresh, last);
  nrq_mutex_destroy(fresh);
}

TEST(SyncTest, RwLockAllowsSharedReadersAndExclusiveWriter) {
  void* lock = nrq_rwlock_create();
  ASSERT_NE(lock, nullptr);
  ASSERT_EQ(nrq_rwlock_try_write_lock(lock), int32_t{1});
  // A reader on another thread cannot enter while the writer holds the lock.
  ASSERT_EQ(nrq_rwlock_try_read_lock(lock), int32_t{0});
  nrq_rwlock_write_unlock(lock);

  ASSERT_EQ(nrq_rwlock_try_read_lock(lock), int32_t{1});
  ASSERT_EQ(nrq_rwlock_try_read_lock(lock), int32_t{1});
  // Another thread must not be able to take the write lock while readers hold it.
  std::atomic<int32_t> rival_write{-1};
  std::thread rival([&] {
    rival_write.store(nrq_rwlock_try_write_lock(lock), std::memory_order_release);
  });
  rival.join();
  ASSERT_EQ(rival_write.load(std::memory_order_acquire), int32_t{0});
  nrq_rwlock_read_unlock(lock);
  nrq_rwlock_read_unlock(lock);

  ASSERT_EQ(nrq_rwlock_try_write_lock(lock), int32_t{1});
  nrq_rwlock_write_unlock(lock);
  nrq_rwlock_destroy(lock);
}

TEST(SyncTest, RwLockLockForTimesOutWhileWriterHeld) {
  void* lock = nrq_rwlock_create();
  ASSERT_NE(lock, nullptr);
  nrq_rwlock_write_lock(lock);
  std::atomic<int32_t> read_result{-1};
  std::atomic<int32_t> write_result{-1};
  std::thread rival([&] {
    read_result.store(nrq_rwlock_read_lock_for(lock, 5), std::memory_order_release);
    write_result.store(nrq_rwlock_write_lock_for(lock, 5), std::memory_order_release);
  });
  rival.join();
  ASSERT_EQ(read_result.load(std::memory_order_acquire), int32_t{0});
  ASSERT_EQ(write_result.load(std::memory_order_acquire), int32_t{0});
  nrq_rwlock_write_unlock(lock);
  ASSERT_EQ(nrq_rwlock_read_lock_for(lock, 50), int32_t{1});
  nrq_rwlock_read_unlock(lock);
  ASSERT_EQ(nrq_rwlock_write_lock_for(lock, 50), int32_t{1});
  nrq_rwlock_write_unlock(lock);
  nrq_rwlock_destroy(lock);
}

TEST(SyncTest, CondvarWaitTimesOutAndWakesOnNotify) {
  void* mutex = nrq_mutex_create();
  void* condvar = nrq_condvar_create();
  ASSERT_NE(mutex, nullptr);
  ASSERT_NE(condvar, nullptr);

  nrq_mutex_lock(mutex);
  ASSERT_EQ(nrq_condvar_wait_for(condvar, mutex, 5), int32_t{0});
  nrq_mutex_unlock(mutex);

  std::atomic<bool> ready{false};
  std::atomic<bool> observed{false};
  std::thread waiter([&] {
    nrq_mutex_lock(mutex);
    while (!ready.load(std::memory_order_acquire)) {
      nrq_condvar_wait(condvar, mutex);
    }
    observed.store(true, std::memory_order_release);
    nrq_mutex_unlock(mutex);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(10));
  nrq_mutex_lock(mutex);
  ready.store(true, std::memory_order_release);
  nrq_condvar_notify_all(condvar);
  nrq_mutex_unlock(mutex);
  waiter.join();
  ASSERT_TRUE(observed.load(std::memory_order_acquire));

  nrq_condvar_destroy(condvar);
  nrq_mutex_destroy(mutex);
}

TEST(SyncTest, CondvarWaitForDoesNotReportSpuriousWakeAsNotification) {
  void* mutex = nrq_mutex_create();
  void* condvar = nrq_condvar_create();
  ASSERT_NE(mutex, nullptr);
  ASSERT_NE(condvar, nullptr);

  for (int attempt = 0; attempt < 100; ++attempt) {
    nrq_mutex_lock(mutex);
    EXPECT_EQ(nrq_condvar_wait_for(condvar, mutex, 1), int32_t{0});
    nrq_mutex_unlock(mutex);
  }

  nrq_condvar_destroy(condvar);
  nrq_mutex_destroy(mutex);
}

TEST(SyncTest, CondvarWaitForWakesOnNotify) {
  void* mutex = nrq_mutex_create();
  void* condvar = nrq_condvar_create();
  std::atomic<bool> notified{false};
  std::thread waiter([&] {
    nrq_mutex_lock(mutex);
    const int32_t result = nrq_condvar_wait_for(condvar, mutex, 2000);
    if (result == 1) notified.store(true, std::memory_order_release);
    nrq_mutex_unlock(mutex);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  nrq_mutex_lock(mutex);
  nrq_condvar_notify_all(condvar);
  nrq_mutex_unlock(mutex);
  waiter.join();
  ASSERT_TRUE(notified.load(std::memory_order_acquire));
  nrq_condvar_destroy(condvar);
  nrq_mutex_destroy(mutex);
}

TEST(SyncTest, CondvarTimedWaitDeadlineWinsOverLateNotify) {
  void* mutex = nrq_mutex_create();
  void* condvar = nrq_condvar_create();
  ASSERT_NE(mutex, nullptr);
  ASSERT_NE(condvar, nullptr);

  nrq_mutex_lock(mutex);
  std::atomic<bool> entered{false};
  std::atomic<int32_t> result{-1};
  std::thread waiter([&] {
    nrq_mutex_lock(mutex);
    entered.store(true, std::memory_order_release);
    result.store(nrq_condvar_wait_for(condvar, mutex, 25),
                 std::memory_order_release);
    nrq_mutex_unlock(mutex);
  });
  nrq_mutex_unlock(mutex);
  while (!entered.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  // Reacquire the mutex while the waiter is parked, hold it past the deadline,
  // then notify: the timed-out waiter must still report timeout.
  nrq_mutex_lock(mutex);
  std::this_thread::sleep_for(std::chrono::milliseconds(60));
  nrq_condvar_notify_one(condvar);
  nrq_mutex_unlock(mutex);
  waiter.join();
  ASSERT_EQ(result.load(std::memory_order_acquire), int32_t{0});

  nrq_condvar_destroy(condvar);
  nrq_mutex_destroy(mutex);
}

TEST(SyncTest, CondvarTimedWaitClassifiesByNotificationPublicationTime) {
#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
  void* mutex = nrq_mutex_create();
  void* condvar = nrq_condvar_create();
  ASSERT_NE(mutex, nullptr);
  ASSERT_NE(condvar, nullptr);

  std::atomic<int32_t> result{-1};
  std::thread waiter([&] {
    nrq_mutex_lock(mutex);
    result.store(nrq_condvar_wait_for(condvar, mutex, 25),
                 std::memory_order_release);
    nrq_mutex_unlock(mutex);
  });
  while (nrq_debug_condvar_waiter_count(condvar) < 1) {
    std::this_thread::yield();
  }

  // Publish the notification before the deadline, then delay the waiter's
  // resumption past the deadline while the notifier still holds the condvar
  // state lock. The wait must report success based on publication time.
  SyncNotifyHookState state;
  g_sync_notify_hook_state.store(&state, std::memory_order_release);
  nrq_debug_set_sync_notify_hook(&blocking_sync_notify_hook);
  std::thread notifier([&] { nrq_condvar_notify_one(condvar); });
  while (!state.entered.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(60));
  state.release.store(true, std::memory_order_release);
  notifier.join();
  waiter.join();
  g_sync_notify_hook_state.store(nullptr, std::memory_order_release);
  ASSERT_EQ(result.load(std::memory_order_acquire), int32_t{1});

  nrq_condvar_destroy(condvar);
  nrq_mutex_destroy(mutex);
#endif
}

TEST(SyncTest, CondvarNotifyOneWakesSingleWaiter) {
  void* mutex = nrq_mutex_create();
  void* condvar = nrq_condvar_create();
  ASSERT_NE(mutex, nullptr);
  ASSERT_NE(condvar, nullptr);
  std::atomic<int> ready{0};
  std::atomic<int> woken{0};
  std::vector<std::thread> waiters;
  for (int i = 0; i < 4; ++i) {
    waiters.emplace_back([&] {
      nrq_mutex_lock(mutex);
      ready.fetch_add(1, std::memory_order_release);
      // Notify without holding the associated mutex, exercising the state-lock
      // handoff between registering and parking.
      if (nrq_condvar_wait_for(condvar, mutex, 5000) == 1) {
        woken.fetch_add(1, std::memory_order_release);
      }
      nrq_mutex_unlock(mutex);
    });
  }
  while (ready.load(std::memory_order_acquire) < 4) {
    std::this_thread::yield();
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(30));
  nrq_condvar_notify_one(condvar);
  std::this_thread::sleep_for(std::chrono::milliseconds(40));
  ASSERT_EQ(woken.load(std::memory_order_acquire), 1);
  nrq_condvar_notify_all(condvar);
  for (std::thread& waiter : waiters) waiter.join();
  ASSERT_EQ(woken.load(std::memory_order_acquire), 4);
  nrq_condvar_destroy(condvar);
  nrq_mutex_destroy(mutex);
}

TEST(SyncTest, CondvarTimeoutForwardsNotificationToNextWaiter) {
  void* mutex = nrq_mutex_create();
  void* condvar = nrq_condvar_create();
  ASSERT_NE(mutex, nullptr);
  ASSERT_NE(condvar, nullptr);

  nrq_mutex_lock(mutex);
  std::atomic<bool> first_entered{false};
  std::atomic<int32_t> first_result{-1};
  std::thread first([&] {
    nrq_mutex_lock(mutex);
    first_entered.store(true, std::memory_order_release);
    first_result.store(nrq_condvar_wait_for(condvar, mutex, 120),
                       std::memory_order_release);
    nrq_mutex_unlock(mutex);
  });
  nrq_mutex_unlock(mutex);
  while (!first_entered.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  nrq_mutex_lock(mutex);  // Wait until the first waiter is registered.

  std::atomic<bool> second_entered{false};
  std::atomic<int32_t> second_result{-1};
  std::thread second([&] {
    nrq_mutex_lock(mutex);
    second_entered.store(true, std::memory_order_release);
    second_result.store(nrq_condvar_wait(condvar, mutex),
                        std::memory_order_release);
    nrq_mutex_unlock(mutex);
  });
  nrq_mutex_unlock(mutex);
  while (!second_entered.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  nrq_mutex_lock(mutex);  // Wait until the second waiter is registered.
  std::this_thread::sleep_for(std::chrono::milliseconds(180));
  // notify_one targets the first waiter, which has already timed out but could
  // not reacquire this mutex yet. It must return timeout and forward the wake.
  nrq_condvar_notify_one(condvar);
  nrq_mutex_unlock(mutex);
  first.join();
  second.join();
  ASSERT_EQ(first_result.load(std::memory_order_acquire), int32_t{0});
  ASSERT_EQ(second_result.load(std::memory_order_acquire), int32_t{1});
  nrq_condvar_destroy(condvar);
  nrq_mutex_destroy(mutex);
}

TEST(SyncTest, CondvarNotifyOneManyWaitersWakesExactlyOneEach) {
  void* mutex = nrq_mutex_create();
  void* condvar = nrq_condvar_create();
  ASSERT_NE(mutex, nullptr);
  ASSERT_NE(condvar, nullptr);
  constexpr int kWaiters = 8;
  std::atomic<int> woken{0};
  std::vector<std::thread> waiters;
  for (int i = 0; i < kWaiters; ++i) {
    waiters.emplace_back([&] {
      nrq_mutex_lock(mutex);
      if (nrq_condvar_wait_for(condvar, mutex, 5000) == 1) {
        woken.fetch_add(1, std::memory_order_release);
      }
      nrq_mutex_unlock(mutex);
    });
  }
  while (nrq_debug_condvar_waiter_count(condvar) < kWaiters) {
    std::this_thread::yield();
  }
  for (int expected = 1; expected <= kWaiters; ++expected) {
    nrq_condvar_notify_one(condvar);
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::milliseconds(1000);
    while (woken.load(std::memory_order_acquire) < expected &&
           std::chrono::steady_clock::now() < deadline) {
      std::this_thread::yield();
    }
    ASSERT_EQ(woken.load(std::memory_order_acquire), expected);
    // No extra waiter may be released by one notify_one.
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    ASSERT_EQ(woken.load(std::memory_order_acquire), expected);
  }
  for (std::thread& waiter : waiters) waiter.join();
  ASSERT_EQ(woken.load(std::memory_order_acquire), kWaiters);
  nrq_condvar_destroy(condvar);
  nrq_mutex_destroy(mutex);
}

TEST(SyncTest, CondvarNotifyAllWakesEveryWaiter) {
  void* mutex = nrq_mutex_create();
  void* condvar = nrq_condvar_create();
  ASSERT_NE(mutex, nullptr);
  ASSERT_NE(condvar, nullptr);
  constexpr int kWaiters = 8;
  std::atomic<int> woken{0};
  std::vector<std::thread> waiters;
  for (int i = 0; i < kWaiters; ++i) {
    waiters.emplace_back([&] {
      nrq_mutex_lock(mutex);
      if (nrq_condvar_wait_for(condvar, mutex, 5000) == 1) {
        woken.fetch_add(1, std::memory_order_release);
      }
      nrq_mutex_unlock(mutex);
    });
  }
  while (nrq_debug_condvar_waiter_count(condvar) < kWaiters) {
    std::this_thread::yield();
  }
  nrq_condvar_notify_all(condvar);
  for (std::thread& waiter : waiters) waiter.join();
  ASSERT_EQ(woken.load(std::memory_order_acquire), kWaiters);
  nrq_condvar_destroy(condvar);
  nrq_mutex_destroy(mutex);
}

TEST(SyncTest, CondvarNotifyRacingParkingDoesNotLoseWakeup) {
  constexpr int kIterations = 100;
  for (int iteration = 0; iteration < kIterations; ++iteration) {
    void* mutex = nrq_mutex_create();
    void* condvar = nrq_condvar_create();
    ASSERT_NE(mutex, nullptr);
    ASSERT_NE(condvar, nullptr);
    bool ready = false;  // Protected by mutex.
    std::atomic<bool> holding{false};
    std::atomic<bool> woke{false};
    std::atomic<bool> timed_out{false};
    std::thread waiter([&] {
      nrq_mutex_lock(mutex);
      holding.store(true, std::memory_order_release);
      while (!ready) {
        if (nrq_condvar_wait_for(condvar, mutex, 1000) == 0) {
          timed_out.store(true, std::memory_order_release);
        }
      }
      woke.store(true, std::memory_order_release);
      nrq_mutex_unlock(mutex);
    });
    while (!holding.load(std::memory_order_acquire)) {
      std::this_thread::yield();
    }
    // The waiter releases the mutex only after registering with the condvar,
    // so the notifier races directly with the transition into parking.
    nrq_mutex_lock(mutex);
    ready = true;
    nrq_mutex_unlock(mutex);
    nrq_condvar_notify_one(condvar);
    waiter.join();
    ASSERT_TRUE(woke.load(std::memory_order_acquire));
    ASSERT_FALSE(timed_out.load(std::memory_order_acquire));
    nrq_condvar_destroy(condvar);
    nrq_mutex_destroy(mutex);
  }
}

TEST(SyncTest, CondvarZeroTimeoutDoesNotConsumePendingNotify) {
  void* mutex = nrq_mutex_create();
  void* condvar = nrq_condvar_create();
  ASSERT_NE(mutex, nullptr);
  ASSERT_NE(condvar, nullptr);
  std::atomic<int32_t> waiter_result{-1};
  std::thread waiter([&] {
    nrq_mutex_lock(mutex);
    waiter_result.store(nrq_condvar_wait_for(condvar, mutex, 5000),
                        std::memory_order_release);
    nrq_mutex_unlock(mutex);
  });
  while (nrq_debug_condvar_waiter_count(condvar) < 1) {
    std::this_thread::yield();
  }
  nrq_mutex_lock(mutex);
  ASSERT_EQ(nrq_condvar_wait_for(condvar, mutex, 0), int32_t{0});
  // A negative timeout waits without a deadline, but do not park it here: a
  // single notify_one must still reach the blocked waiter.
  nrq_mutex_unlock(mutex);
  nrq_condvar_notify_one(condvar);
  waiter.join();
  ASSERT_EQ(waiter_result.load(std::memory_order_acquire), int32_t{1});
  nrq_condvar_destroy(condvar);
  nrq_mutex_destroy(mutex);
}

TEST(SyncTest, CondvarNegativeTimeoutWaitsUntilNotified) {
  void* mutex = nrq_mutex_create();
  void* condvar = nrq_condvar_create();
  ASSERT_NE(mutex, nullptr);
  ASSERT_NE(condvar, nullptr);
  std::atomic<int32_t> result{-1};
  std::thread waiter([&] {
    nrq_mutex_lock(mutex);
    result.store(nrq_condvar_wait_for(condvar, mutex, -1),
                 std::memory_order_release);
    nrq_mutex_unlock(mutex);
  });
  while (nrq_debug_condvar_waiter_count(condvar) < 1) {
    std::this_thread::yield();
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  nrq_condvar_notify_one(condvar);
  waiter.join();
  ASSERT_EQ(result.load(std::memory_order_acquire), int32_t{1});
  nrq_condvar_destroy(condvar);
  nrq_mutex_destroy(mutex);
}

TEST(SyncTest, CondvarDestroyRejectsBlockedWaiter) {
  EXPECT_FATAL({
    void* mutex = nrq_mutex_create();
    void* condvar = nrq_condvar_create();
    ASSERT_NE(mutex, nullptr);
    ASSERT_NE(condvar, nullptr);
    std::thread waiter([condvar, mutex] {
      nrq_mutex_lock(mutex);
      nrq_condvar_wait(condvar, mutex);
    });
    while (nrq_debug_condvar_waiter_count(condvar) == 0) {
      std::this_thread::yield();
    }
    nrq_condvar_destroy(condvar);
    waiter.detach();
  });
}

TEST(SyncTest, CondvarLifecycleChurnAfterNotify) {
  constexpr int kIterations = 100;
  for (int iteration = 0; iteration < kIterations; ++iteration) {
    void* mutex = nrq_mutex_create();
    void* condvar = nrq_condvar_create();
    ASSERT_NE(mutex, nullptr);
    ASSERT_NE(condvar, nullptr);
    std::atomic<int32_t> result{-1};
    std::thread waiter([&] {
      nrq_mutex_lock(mutex);
      result.store(nrq_condvar_wait(condvar, mutex),
                   std::memory_order_release);
      nrq_mutex_unlock(mutex);
    });
    while (nrq_debug_condvar_waiter_count(condvar) < 1) {
      std::this_thread::yield();
    }
    nrq_condvar_notify_one(condvar);
    waiter.join();
    ASSERT_EQ(result.load(std::memory_order_acquire), int32_t{1});
    ASSERT_EQ(nrq_debug_condvar_waiter_count(condvar), int64_t{0});
    nrq_condvar_destroy(condvar);
    nrq_mutex_destroy(mutex);
  }
}

TEST(SyncTest, CondvarHighContentionNotifyWithoutMutex) {
  void* mutex = nrq_mutex_create();
  void* condvar = nrq_condvar_create();
  ASSERT_NE(mutex, nullptr);
  ASSERT_NE(condvar, nullptr);
  constexpr int kWaiters = 6;
  constexpr int kNotifies = 3000;
  bool done = false;  // Protected by mutex.
  std::atomic<int> exited{0};
  std::vector<std::thread> waiters;
  for (int i = 0; i < kWaiters; ++i) {
    waiters.emplace_back([&] {
      nrq_mutex_lock(mutex);
      while (!done) {
        nrq_condvar_wait(condvar, mutex);
      }
      exited.fetch_add(1, std::memory_order_release);
      nrq_mutex_unlock(mutex);
    });
  }
  while (nrq_debug_condvar_waiter_count(condvar) < kWaiters) {
    std::this_thread::yield();
  }
  // Hammer notify_one from a thread that never holds the associated mutex.
  std::thread notifier([&] {
    for (int i = 0; i < kNotifies; ++i) {
      nrq_condvar_notify_one(condvar);
      if ((i & 31) == 0) std::this_thread::yield();
    }
  });
  notifier.join();
  nrq_mutex_lock(mutex);
  done = true;
  nrq_mutex_unlock(mutex);
  // Release everyone still parked; waiters between iterations observe `done`
  // when they reacquire the mutex.
  nrq_condvar_notify_all(condvar);
  for (std::thread& waiter : waiters) waiter.join();
  ASSERT_EQ(exited.load(std::memory_order_acquire), kWaiters);
  nrq_condvar_destroy(condvar);
  nrq_mutex_destroy(mutex);
}

TEST(SyncTest, SemaphoreAcquireTryTimeoutAndRelease) {
  void* semaphore = nrq_sem_create(1);
  ASSERT_NE(semaphore, nullptr);
  ASSERT_EQ(nrq_sem_count(semaphore), int64_t{1});
  nrq_sem_acquire(semaphore);
  ASSERT_EQ(nrq_sem_count(semaphore), int64_t{0});
  ASSERT_EQ(nrq_sem_try_acquire(semaphore), int32_t{0});
  ASSERT_EQ(nrq_sem_acquire_for(semaphore, 5), int32_t{0});
  nrq_sem_release(semaphore);
  ASSERT_EQ(nrq_sem_count(semaphore), int64_t{1});
  ASSERT_EQ(nrq_sem_try_acquire(semaphore), int32_t{1});

  std::thread releaser([&] {
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
    nrq_sem_release(semaphore);
  });
  ASSERT_EQ(nrq_sem_acquire_for(semaphore, 2000), int32_t{1});
  releaser.join();
  ASSERT_EQ(nrq_sem_count(semaphore), int64_t{0});
  nrq_sem_destroy(semaphore);
}

TEST(SyncTest, BarrierReleasesAllPartiesAndReportsTrippingThread) {
  constexpr int kParties = 4;
  void* barrier = nrq_barrier_create(kParties);
  ASSERT_NE(barrier, nullptr);
  ASSERT_EQ(nrq_barrier_parties(barrier), int64_t{kParties});

  std::atomic<int> tripped{0};
  std::atomic<int> passed{0};
  std::vector<std::thread> workers;
  for (int i = 0; i < kParties; ++i) {
    workers.emplace_back([&] {
      // Two generations: the barrier must release all parties again after the
      // first trip.
      for (int round = 0; round < 2; ++round) {
        if (nrq_barrier_wait(barrier) == 1) tripped.fetch_add(1);
        passed.fetch_add(1);
      }
    });
  }
  for (std::thread& worker : workers) worker.join();
  ASSERT_EQ(passed.load(), kParties * 2);
  ASSERT_EQ(tripped.load(), 2);
  nrq_barrier_destroy(barrier);
}

TEST(SyncTest, OnceEnterElectsExactlyOneCallerUntilFinish) {
  void* once = nrq_once_create();
  ASSERT_NE(once, nullptr);
  ASSERT_EQ(nrq_once_is_done(once), int32_t{0});

  std::atomic<int> leaders{0};
  std::atomic<int> finished_before_return{0};
  std::vector<std::thread> workers;
  for (int i = 0; i < 4; ++i) {
    workers.emplace_back([&] {
      if (nrq_once_enter(once) == 1) {
        leaders.fetch_add(1);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        nrq_once_finish(once);
      }
      if (nrq_once_is_done(once) == 1) finished_before_return.fetch_add(1);
    });
  }
  for (std::thread& worker : workers) worker.join();
  ASSERT_EQ(leaders.load(), 1);
  ASSERT_EQ(finished_before_return.load(), 4);
  ASSERT_EQ(nrq_once_is_done(once), int32_t{1});
  nrq_once_destroy(once);
}
TEST(SyncTest, MutexLockForNegativeWaitsWithoutDeadline) {
  void* mutex = nrq_mutex_create();
  ASSERT_NE(mutex, nullptr);
  nrq_mutex_lock(mutex);
  std::atomic<int32_t> result{-1};
  std::atomic<bool> attempted{false};
  std::thread waiter([&] {
    attempted.store(true, std::memory_order_release);
    const int32_t acquired = nrq_mutex_lock_for(mutex, -1);
    result.store(acquired, std::memory_order_release);
    if (acquired == 1) nrq_mutex_unlock(mutex);
  });
  while (!attempted.load(std::memory_order_acquire)) {
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  ASSERT_EQ(result.load(std::memory_order_acquire), int32_t{-1});
  nrq_mutex_unlock(mutex);
  waiter.join();
  ASSERT_EQ(result.load(std::memory_order_acquire), int32_t{1});
  nrq_mutex_destroy(mutex);
}

TEST(SyncTest, SemaphoreAcquireForNegativeWaitsWithoutDeadline) {
  void* semaphore = nrq_sem_create(0);
  ASSERT_NE(semaphore, nullptr);
  std::atomic<int32_t> result{-1};
  std::atomic<bool> attempted{false};
  std::thread waiter([&] {
    attempted.store(true, std::memory_order_release);
    result.store(nrq_sem_acquire_for(semaphore, -1), std::memory_order_release);
  });
  while (!attempted.load(std::memory_order_acquire)) {
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  ASSERT_EQ(result.load(std::memory_order_acquire), int32_t{-1});
  nrq_sem_release(semaphore);
  waiter.join();
  ASSERT_EQ(result.load(std::memory_order_acquire), int32_t{1});
  ASSERT_EQ(nrq_sem_count(semaphore), int64_t{0});
  nrq_sem_destroy(semaphore);
}

TEST(SyncTest, RwLockTryWriteDoesNotBargeAheadOfWaitingWriter) {
  void* lock = nrq_rwlock_create();
  ASSERT_NE(lock, nullptr);
  int barges = 0;
  for (int round = 0; round < 200; ++round) {
    nrq_rwlock_read_lock(lock);
    std::atomic<bool> attempted{false};
    std::atomic<bool> release_writer{false};
    std::thread writer([&] {
      attempted.store(true, std::memory_order_release);
      nrq_rwlock_write_lock(lock);
      // Hold the lock until the try-lock has been attempted, so a successful
      // try-lock can only mean it barged ahead of this waiting writer.
      while (!release_writer.load(std::memory_order_acquire)) {
        std::this_thread::yield();
      }
      nrq_rwlock_write_unlock(lock);
    });
    while (!attempted.load(std::memory_order_acquire)) {
    }
    // Give the writer time to register itself as waiting on the lock.
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
    nrq_rwlock_read_unlock(lock);
    if (nrq_rwlock_try_write_lock(lock) == 1) {
      ++barges;
      nrq_rwlock_write_unlock(lock);
    }
    release_writer.store(true, std::memory_order_release);
    writer.join();
  }
  ASSERT_EQ(barges, 0);
  nrq_rwlock_destroy(lock);
}

TEST(SyncTest, RwLockReadLockForNegativeWaitsWithoutDeadline) {
  void* lock = nrq_rwlock_create();
  ASSERT_NE(lock, nullptr);
  nrq_rwlock_write_lock(lock);
  std::atomic<int32_t> result{-1};
  std::atomic<bool> attempted{false};
  std::thread waiter([&] {
    attempted.store(true, std::memory_order_release);
    const int32_t acquired = nrq_rwlock_read_lock_for(lock, -1);
    result.store(acquired, std::memory_order_release);
    if (acquired == 1) nrq_rwlock_read_unlock(lock);
  });
  while (!attempted.load(std::memory_order_acquire)) {
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  ASSERT_EQ(result.load(std::memory_order_acquire), int32_t{-1});
  nrq_rwlock_write_unlock(lock);
  waiter.join();
  ASSERT_EQ(result.load(std::memory_order_acquire), int32_t{1});
  nrq_rwlock_destroy(lock);
}

TEST(SyncTest, RwLockWriteLockForNegativeWaitsWithoutDeadline) {
  void* lock = nrq_rwlock_create();
  ASSERT_NE(lock, nullptr);
  nrq_rwlock_read_lock(lock);
  std::atomic<int32_t> result{-1};
  std::atomic<bool> attempted{false};
  std::thread waiter([&] {
    attempted.store(true, std::memory_order_release);
    const int32_t acquired = nrq_rwlock_write_lock_for(lock, -1);
    result.store(acquired, std::memory_order_release);
    if (acquired == 1) nrq_rwlock_write_unlock(lock);
  });
  while (!attempted.load(std::memory_order_acquire)) {
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  ASSERT_EQ(result.load(std::memory_order_acquire), int32_t{-1});
  nrq_rwlock_read_unlock(lock);
  waiter.join();
  ASSERT_EQ(result.load(std::memory_order_acquire), int32_t{1});
  nrq_rwlock_destroy(lock);
}

TEST(SyncTest, BarrierTracksReleasedWaitersAcrossGenerations) {
  constexpr int kParties = 3;
  void* barrier = nrq_barrier_create(kParties);
  ASSERT_NE(barrier, nullptr);
  for (int round = 0; round < 8; ++round) {
    std::atomic<int> tripped{0};
    std::vector<std::thread> parties;
    for (int i = 0; i < kParties; ++i) {
      parties.emplace_back([&] {
        if (nrq_barrier_wait(barrier) == 1) {
          tripped.fetch_add(1, std::memory_order_release);
        }
      });
    }
    for (std::thread& party : parties) party.join();
    ASSERT_EQ(tripped.load(std::memory_order_acquire), 1);
  }
  // Destroy succeeds only after every released waiter has returned.
  nrq_barrier_destroy(barrier);
}

TEST(SyncTest, SemaphoreDestroyRejectsBlockedAcquirer) {
  EXPECT_FATAL({
    void* semaphore = nrq_sem_create(0);
    ASSERT_NE(semaphore, nullptr);
    std::thread waiter([semaphore] { nrq_sem_acquire(semaphore); });
    while (nrq_debug_semaphore_waiter_count(semaphore) == 0) {
      std::this_thread::yield();
    }
    nrq_sem_destroy(semaphore);
    waiter.detach();
  });
}

TEST(SyncTest, SemaphoreTimedOutWaiterDoesNotBlockDestroy) {
  void* semaphore = nrq_sem_create(0);
  ASSERT_NE(semaphore, nullptr);
  ASSERT_EQ(nrq_sem_acquire_for(semaphore, 5), int32_t{0});
  ASSERT_EQ(nrq_debug_semaphore_waiter_count(semaphore), int64_t{0});
  nrq_sem_destroy(semaphore);
}

TEST(SyncTest, CondvarNotifyRejectsConcurrentDestroy) {
  EXPECT_FATAL({
    void* condvar = nrq_condvar_create();
    ASSERT_NE(condvar, nullptr);
    SyncLookupHookState state;
    g_sync_lookup_hook_state.store(&state, std::memory_order_release);
    nrq_debug_set_sync_lookup_hook(&blocking_sync_lookup_hook);
    std::thread notifier([condvar] { nrq_condvar_notify_all(condvar); });
    while (!state.entered.load(std::memory_order_acquire)) {
      std::this_thread::yield();
    }
    nrq_condvar_destroy(condvar);
    state.release.store(true, std::memory_order_release);
    notifier.join();
  });
}

TEST(SyncTest, BarrierPartiesRejectsConcurrentDestroy) {
  EXPECT_FATAL({
    void* barrier = nrq_barrier_create(2);
    ASSERT_NE(barrier, nullptr);
    SyncLookupHookState state;
    g_sync_lookup_hook_state.store(&state, std::memory_order_release);
    nrq_debug_set_sync_lookup_hook(&blocking_sync_lookup_hook);
    std::thread reader([barrier] { (void)nrq_barrier_parties(barrier); });
    while (!state.entered.load(std::memory_order_acquire)) {
      std::this_thread::yield();
    }
    nrq_barrier_destroy(barrier);
    state.release.store(true, std::memory_order_release);
    reader.join();
  });
}

TEST(SyncTest, OnceIsDoneRejectsConcurrentDestroy) {
  EXPECT_FATAL({
    void* once = nrq_once_create();
    ASSERT_NE(once, nullptr);
    SyncLookupHookState state;
    g_sync_lookup_hook_state.store(&state, std::memory_order_release);
    nrq_debug_set_sync_lookup_hook(&blocking_sync_lookup_hook);
    std::thread reader([once] { (void)nrq_once_is_done(once); });
    while (!state.entered.load(std::memory_order_acquire)) {
      std::this_thread::yield();
    }
    nrq_once_destroy(once);
    state.release.store(true, std::memory_order_release);
    reader.join();
  });
}

TEST(SyncTest, MutexUnlockRejectsConcurrentShutdown) {
  EXPECT_FATAL({
    void* mutex = nrq_mutex_create();
    ASSERT_NE(mutex, nullptr);
    std::atomic<bool> locked{false};
    std::atomic<bool> unlock_now{false};
    std::thread owner([&] {
      nrq_mutex_lock(mutex);
      locked.store(true, std::memory_order_release);
      while (!unlock_now.load(std::memory_order_acquire)) {
        std::this_thread::yield();
      }
      nrq_mutex_unlock(mutex);
    });
    while (!locked.load(std::memory_order_acquire)) {
      std::this_thread::yield();
    }
    SyncLookupHookState state;
    g_sync_lookup_hook_state.store(&state, std::memory_order_release);
    nrq_debug_set_sync_lookup_hook(&blocking_sync_lookup_hook);
    unlock_now.store(true, std::memory_order_release);
    while (!state.entered.load(std::memory_order_acquire)) {
      std::this_thread::yield();
    }
    nrq_runtime_shutdown();
    state.release.store(true, std::memory_order_release);
    owner.join();
  });
}

TEST(SyncTest, OnceDestroySucceedsAfterWaitersReturn) {
  void* once = nrq_once_create();
  ASSERT_NE(once, nullptr);
  ASSERT_EQ(nrq_once_enter(once), int32_t{1});
  std::atomic<int> waiters_started{0};
  std::atomic<int> waiters_returned{0};
  std::vector<std::thread> waiters;
  for (int i = 0; i < 4; ++i) {
    waiters.emplace_back([&] {
      waiters_started.fetch_add(1, std::memory_order_release);
      EXPECT_EQ(nrq_once_enter(once), int32_t{0});
      waiters_returned.fetch_add(1, std::memory_order_release);
    });
  }
  while (waiters_started.load(std::memory_order_acquire) < 4) {
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  ASSERT_EQ(waiters_returned.load(std::memory_order_acquire), 0);
  ASSERT_EQ(nrq_once_is_done(once), int32_t{0});
  nrq_once_finish(once);
  for (std::thread& waiter : waiters) waiter.join();
  ASSERT_EQ(waiters_returned.load(std::memory_order_acquire), 4);
  ASSERT_EQ(nrq_once_is_done(once), int32_t{1});
  nrq_once_destroy(once);
}
