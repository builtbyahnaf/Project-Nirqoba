#include "test_harness.h"

#include <chrono>
#include <cstdint>
#include <limits>
#include <thread>

#include "nirqoba/runtime/cancel.h"
#include "nirqoba/runtime/io.h"
#include "nirqoba/runtime/time_ops.h"
#include "nirqoba/runtime/timer.h"

namespace {

using Clock = std::chrono::steady_clock;

constexpr int64_t kMs = 1000000LL;

int64_t elapsed_ms(Clock::time_point start) {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             Clock::now() - start)
      .count();
}

struct WaitResult {
  int32_t code = NRQ_TIMER_ERROR;
};

void wait_timer_cancel_thread(void* timer, void* token, WaitResult* out) {
  out->code = nrq_timer_wait_cancel(timer, token, -1);
}

}  // namespace

TEST(TimerTest, CreateValidatesIntervalAndSaturatesDeadline) {
  const int64_t baseline = nrq_timer_live_count();
  ASSERT_EQ(nrq_timer_create(0, 0), nullptr);
  ASSERT_EQ(nrq_timer_create(-5, 0), nullptr);
  ASSERT_EQ(nrq_timer_create_at(0, -1), nullptr);

  void* near_max = nrq_timer_create(std::numeric_limits<int64_t>::max(), 0);
  ASSERT_NE(near_max, nullptr);
  ASSERT_EQ(nrq_timer_live_count(), baseline + 1);
  // Adding the interval to the current monotonic time saturates rather than
  // overflowing into a negative (already-expired) deadline.
  ASSERT_EQ(nrq_timer_deadline(near_max), std::numeric_limits<int64_t>::max());
  ASSERT_EQ(nrq_timer_is_active(near_max), int32_t{1});
  nrq_timer_cancel(near_max);
  nrq_timer_destroy(near_max);
  ASSERT_EQ(nrq_timer_live_count(), baseline);

  // A deadline at or before now notifies immediately.
  void* past = nrq_timer_create_at(nrq_monotonic_ns() - 1, 0);
  ASSERT_NE(past, nullptr);
  ASSERT_EQ(nrq_timer_wait(past, 0), int32_t{NRQ_TIMER_SIGNALED});
  ASSERT_EQ(nrq_timer_wait(past, 0), int32_t{NRQ_TIMER_TIMEOUT});
  ASSERT_EQ(nrq_timer_is_active(past), int32_t{0});
  ASSERT_EQ(nrq_timer_deadline(past), int64_t{-1});
  nrq_timer_destroy(past);
}

TEST(TimerTest, OneShotFiresOnceAndBecomesInactive) {
  void* timer = nrq_timer_create(25 * kMs, 0);
  ASSERT_NE(timer, nullptr);
  ASSERT_EQ(nrq_timer_is_active(timer), int32_t{1});
  ASSERT_EQ(nrq_timer_wait(timer, 5000), int32_t{NRQ_TIMER_SIGNALED});
  ASSERT_EQ(nrq_timer_is_active(timer), int32_t{0});
  ASSERT_EQ(nrq_timer_deadline(timer), int64_t{-1});
  ASSERT_EQ(nrq_timer_wait(timer, 0), int32_t{NRQ_TIMER_TIMEOUT});
  nrq_timer_destroy(timer);
}

TEST(TimerTest, RepeatingTimerPreservesPhaseAcrossNotifications) {
  constexpr int64_t interval = 20 * kMs;
  void* timer = nrq_timer_create(interval, 1);
  ASSERT_NE(timer, nullptr);
  const int64_t first_deadline = nrq_timer_deadline(timer);
  ASSERT_TRUE(first_deadline > 0);
  for (int i = 0; i < 3; ++i) {
    ASSERT_EQ(nrq_timer_wait(timer, 5000), int32_t{NRQ_TIMER_SIGNALED});
    const int64_t deadline = nrq_timer_deadline(timer);
    // Drift-aware scheduling advances from the previous deadline in exact
    // interval steps, so the phase never slips.
    ASSERT_TRUE(deadline > first_deadline);
    ASSERT_EQ((deadline - first_deadline) % interval, int64_t{0});
  }
  ASSERT_EQ(nrq_timer_is_active(timer), int32_t{1});
  ASSERT_EQ(nrq_timer_cancel(timer), int32_t{1});
  ASSERT_EQ(nrq_timer_cancel(timer), int32_t{0});
  ASSERT_EQ(nrq_timer_is_active(timer), int32_t{0});
  ASSERT_EQ(nrq_timer_wait(timer, 0), int32_t{NRQ_TIMER_TIMEOUT});
  nrq_timer_destroy(timer);
}

TEST(TimerTest, ArmRearmsAfterCancel) {
  void* timer = nrq_timer_create(80 * kMs, 0);
  ASSERT_NE(timer, nullptr);
  ASSERT_EQ(nrq_timer_cancel(timer), int32_t{1});
  ASSERT_EQ(nrq_timer_is_active(timer), int32_t{0});
  ASSERT_EQ(nrq_timer_arm(timer, 0, 0), int32_t{0});
  ASSERT_EQ(nrq_timer_arm(timer, 15 * kMs, 0), int32_t{1});
  ASSERT_EQ(nrq_timer_is_active(timer), int32_t{1});
  // Rearming discards any earlier pending notification.
  ASSERT_EQ(nrq_timer_wait(timer, 5000), int32_t{NRQ_TIMER_SIGNALED});
  ASSERT_EQ(nrq_timer_arm(timer, 5000 * kMs, 0), int32_t{1});
  ASSERT_EQ(nrq_timer_wait(timer, 0), int32_t{NRQ_TIMER_TIMEOUT});
  nrq_timer_destroy(timer);
}

TEST(TimerTest, InvalidHandlesReportExplicitCodes) {
  void* timer = nrq_timer_create(50 * kMs, 0);
  ASSERT_NE(timer, nullptr);
  nrq_timer_destroy(timer);
  ASSERT_EQ(nrq_timer_wait(timer, 0), int32_t{NRQ_TIMER_INVALID});
  ASSERT_EQ(nrq_timer_wait_until(timer, nrq_monotonic_ns()),
            int32_t{NRQ_TIMER_INVALID});
  ASSERT_EQ(nrq_timer_is_active(timer), int32_t{-1});
  ASSERT_EQ(nrq_timer_deadline(timer), int64_t{-2});
  ASSERT_EQ(nrq_timer_cancel(timer), int32_t{-1});
  ASSERT_EQ(nrq_timer_arm(timer, 10 * kMs, 0), int32_t{0});
  ASSERT_EQ(nrq_timer_wait(nullptr, 0), int32_t{NRQ_TIMER_INVALID});
  ASSERT_EQ(nrq_timer_wait(nullptr, -2), int32_t{NRQ_TIMER_INVALID});
  ASSERT_EQ(nrq_timer_wait(nullptr, 0xFFFFFFFFLL),
            int32_t{NRQ_TIMER_INVALID});
  nrq_timer_destroy(nullptr);  // documented no-op
}

TEST(TimerTest, TimeoutAndMonotonicDeadline) {
  void* timer = nrq_timer_create(5000 * kMs, 0);
  ASSERT_NE(timer, nullptr);
  auto start = Clock::now();
  ASSERT_EQ(nrq_timer_wait(timer, 25), int32_t{NRQ_TIMER_TIMEOUT});
  ASSERT_TRUE(elapsed_ms(start) >= 10);

  start = Clock::now();
  ASSERT_EQ(nrq_timer_wait_until(timer, nrq_monotonic_ns() + 25 * kMs),
            int32_t{NRQ_TIMER_TIMEOUT});
  ASSERT_TRUE(elapsed_ms(start) >= 10);

  start = Clock::now();
  ASSERT_EQ(nrq_timer_wait_until(timer, nrq_monotonic_ns() - kMs),
            int32_t{NRQ_TIMER_TIMEOUT});
  ASSERT_TRUE(elapsed_ms(start) < 500);
  nrq_timer_destroy(timer);

  void* short_timer = nrq_timer_create(10 * kMs, 0);
  ASSERT_NE(short_timer, nullptr);
  ASSERT_EQ(nrq_timer_wait_until(short_timer, nrq_monotonic_ns() + 5000 * kMs),
            int32_t{NRQ_TIMER_SIGNALED});
  nrq_timer_destroy(short_timer);
}

TEST(TimerTest, CancelAwareWaitPrefersCancellationWithoutConsuming) {
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  void* timer = nrq_timer_create_at(nrq_monotonic_ns() - 1, 0);
  ASSERT_NE(timer, nullptr);
  ASSERT_EQ(nrq_timer_wait_cancel(timer, token, 100),
            int32_t{NRQ_TIMER_SIGNALED});
  nrq_timer_destroy(timer);

  void* pending = nrq_timer_create_at(nrq_monotonic_ns() - 1, 0);
  ASSERT_NE(pending, nullptr);
  ASSERT_EQ(nrq_cancel_token_cancel(token), int32_t{1});
  // Cancellation wins even though a notification is pending, and the pending
  // notification is left for the next non-cancel-aware wait.
  ASSERT_EQ(nrq_timer_wait_cancel(pending, token, 0),
            int32_t{NRQ_TIMER_CANCELLED});
  ASSERT_EQ(nrq_timer_wait_cancel_until(pending, token, nrq_monotonic_ns()),
            int32_t{NRQ_TIMER_CANCELLED});
  ASSERT_EQ(nrq_timer_wait(pending, 0), int32_t{NRQ_TIMER_SIGNALED});
  nrq_timer_destroy(pending);
  nrq_cancel_token_destroy(token);
}

TEST(TimerTest, BlockedCancelAwareWaitWakesPromptlyOnCancel) {
  void* timer = nrq_timer_create(10000 * kMs, 0);
  ASSERT_NE(timer, nullptr);
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  WaitResult result;
  std::thread waiter([&] { wait_timer_cancel_thread(timer, token, &result); });
  std::this_thread::sleep_for(std::chrono::milliseconds(25));
  auto start = Clock::now();
  ASSERT_EQ(nrq_cancel_token_cancel(token), int32_t{1});
  waiter.join();
  ASSERT_EQ(result.code, int32_t{NRQ_TIMER_CANCELLED});
  // Cancellation polling is bounded by the documented 10 ms slice; allow a
  // generous scheduler margin on a busy machine.
  ASSERT_TRUE(elapsed_ms(start) < 1000);
  nrq_cancel_token_destroy(token);
  nrq_timer_destroy(timer);
}

TEST(TimerTest, RepeatingTimerWakesMultipleWaiters) {
  void* timer = nrq_timer_create(15 * kMs, 1);
  ASSERT_NE(timer, nullptr);
  WaitResult results[2];
  std::thread waiters[2];
  for (int i = 0; i < 2; ++i) {
    waiters[i] = std::thread([&, i] {
      results[i].code = nrq_timer_wait(timer, 5000);
    });
  }
  for (auto& waiter : waiters) waiter.join();
  for (const auto& result : results)
    ASSERT_EQ(result.code, int32_t{NRQ_TIMER_SIGNALED});
  nrq_timer_destroy(timer);
}

TEST(TimerTest, DestroyWithBlockedWaiterIsFatal) {
  EXPECT_FATAL({
    void* timer = nrq_timer_create(5000 * kMs, 0);
    ASSERT_NE(timer, nullptr);
    std::thread waiter([timer] { (void)nrq_timer_wait(timer, 5000); });
    std::this_thread::sleep_for(std::chrono::milliseconds(25));
    nrq_timer_destroy(timer);
    std::this_thread::sleep_for(std::chrono::milliseconds(25));
  });
}

TEST(TimerTest, RuntimeShutdownDrainsWaitersAndServiceRestarts) {
  const int64_t timer_baseline = nrq_timer_live_count();
  const int64_t token_baseline = nrq_cancel_token_live_count();
  void* timer = nrq_timer_create(10000 * kMs, 0);
  ASSERT_NE(timer, nullptr);
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  WaitResult result;
  std::thread waiter([&] { wait_timer_cancel_thread(timer, token, &result); });
  std::this_thread::sleep_for(std::chrono::milliseconds(30));

  std::thread shutdown_thread([] { nrq_runtime_shutdown(); });
  shutdown_thread.join();
  waiter.join();
  ASSERT_EQ(result.code, int32_t{NRQ_TIMER_INVALID});
  ASSERT_EQ(nrq_timer_live_count(), timer_baseline);
  ASSERT_EQ(nrq_cancel_token_live_count(), token_baseline);

  // The lazily started service thread comes back on the next timer.
  void* fresh = nrq_timer_create(15 * kMs, 0);
  ASSERT_NE(fresh, nullptr);
  ASSERT_EQ(nrq_timer_wait(fresh, 5000), int32_t{NRQ_TIMER_SIGNALED});
  nrq_timer_destroy(fresh);
}
