#include "test_harness.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>

#include "nirqoba/runtime/future.h"

namespace {

std::atomic<int64_t> g_continuation_value{-999};
std::atomic<int> g_continuation_runs{0};

void record_continuation(int64_t value) {
  g_continuation_runs.fetch_add(1, std::memory_order_relaxed);
  g_continuation_value.store(value, std::memory_order_relaxed);
}

void other_continuation(int64_t value) {
  g_continuation_value.store(value + 1000, std::memory_order_relaxed);
}

}  // namespace

TEST(FutureTest, NewFutureIsPendingAndTimesOut) {
  const int64_t baseline = nrq_future_live_count();
  void* future = nrq_future_create();
  ASSERT_NE(future, nullptr);
  ASSERT_EQ(nrq_future_live_count(), baseline + 1);
  ASSERT_EQ(nrq_future_status(future), int64_t{NRQ_FUTURE_PENDING});
  ASSERT_EQ(nrq_future_is_ready(future), int32_t{0});
  ASSERT_EQ(nrq_future_wait(future, 5), int64_t{NRQ_FUTURE_PENDING});

  ASSERT_EQ(nrq_future_cancel(future), int32_t{1});
  ASSERT_EQ(nrq_future_status(future), int64_t{NRQ_FUTURE_CANCELLED});
  ASSERT_EQ(nrq_future_is_ready(future), int32_t{1});
  ASSERT_EQ(nrq_future_wait(future, 0), int64_t{NRQ_FUTURE_CANCELLED});
  ASSERT_EQ(nrq_future_get(future), int64_t{0});
  nrq_future_destroy(future);
  ASSERT_EQ(nrq_future_live_count(), baseline);
}

TEST(FutureTest, CompleteIsFirstSettleWins) {
  void* future = nrq_future_create();
  ASSERT_NE(future, nullptr);

  ASSERT_EQ(nrq_future_complete(future, 1234), int32_t{1});
  ASSERT_EQ(nrq_future_complete(future, 5678), int32_t{0});
  ASSERT_EQ(nrq_future_fail(future, 9), int32_t{0});
  ASSERT_EQ(nrq_future_cancel(future), int32_t{0});

  ASSERT_EQ(nrq_future_status(future), int64_t{NRQ_FUTURE_COMPLETED});
  ASSERT_EQ(nrq_future_error(future), int64_t{0});
  ASSERT_EQ(nrq_future_get(future), int64_t{1234});
  ASSERT_EQ(nrq_future_wait(future, 0), int64_t{NRQ_FUTURE_COMPLETED});
  nrq_future_destroy(future);
}

TEST(FutureTest, FailRecordsErrorCodeAndZeroResult) {
  void* future = nrq_future_create();
  ASSERT_NE(future, nullptr);
  ASSERT_EQ(nrq_future_fail(future, 77), int32_t{1});
  ASSERT_EQ(nrq_future_status(future), int64_t{NRQ_FUTURE_FAILED});
  ASSERT_EQ(nrq_future_is_ready(future), int32_t{1});
  ASSERT_EQ(nrq_future_error(future), int64_t{77});
  ASSERT_EQ(nrq_future_get(future), int64_t{0});
  ASSERT_EQ(nrq_future_complete(future, 5), int32_t{0});
  ASSERT_EQ(nrq_future_get(future), int64_t{0});
  nrq_future_destroy(future);
}

TEST(FutureTest, ContinuationRunsOnceOnSettlement) {
  void* future = nrq_future_create();
  ASSERT_NE(future, nullptr);
  g_continuation_runs.store(0);
  g_continuation_value.store(-999);

  ASSERT_EQ(nrq_future_then(future, &record_continuation), int32_t{1});
  ASSERT_EQ(g_continuation_runs.load(), 0);
  ASSERT_EQ(nrq_future_complete(future, 42), int32_t{1});
  ASSERT_EQ(g_continuation_runs.load(), 1);
  ASSERT_EQ(g_continuation_value.load(), int64_t{42});
  nrq_future_destroy(future);
}

TEST(FutureTest, ContinuationOnFailedOrCancelledFutureReceivesZero) {
  void* failed = nrq_future_create();
  g_continuation_runs.store(0);
  g_continuation_value.store(-999);
  ASSERT_EQ(nrq_future_then(failed, &record_continuation), int32_t{1});
  ASSERT_EQ(nrq_future_fail(failed, 8), int32_t{1});
  ASSERT_EQ(g_continuation_runs.load(), 1);
  ASSERT_EQ(g_continuation_value.load(), int64_t{0});
  nrq_future_destroy(failed);

  void* cancelled = nrq_future_create();
  g_continuation_runs.store(0);
  g_continuation_value.store(-999);
  ASSERT_EQ(nrq_future_then(cancelled, &record_continuation), int32_t{1});
  ASSERT_EQ(nrq_future_cancel(cancelled), int32_t{1});
  ASSERT_EQ(g_continuation_runs.load(), 1);
  ASSERT_EQ(g_continuation_value.load(), int64_t{0});
  nrq_future_destroy(cancelled);
}

TEST(FutureTest, RegisteringOnSettledFutureRunsImmediatelyAndReplacementKeepsLatest) {
  void* future = nrq_future_create();
  ASSERT_NE(future, nullptr);
  g_continuation_runs.store(0);
  g_continuation_value.store(-999);
  ASSERT_EQ(nrq_future_then(future, &record_continuation), int32_t{1});
  // Replaces the pending continuation: only the latest one may run.
  ASSERT_EQ(nrq_future_then(future, &other_continuation), int32_t{1});
  ASSERT_EQ(nrq_future_complete(future, 5), int32_t{1});
  ASSERT_EQ(g_continuation_runs.load(), 0);
  ASSERT_EQ(g_continuation_value.load(), int64_t{1005});

  g_continuation_value.store(-999);
  ASSERT_EQ(nrq_future_then(future, &record_continuation), int32_t{1});
  ASSERT_EQ(g_continuation_runs.load(), 1);
  ASSERT_EQ(g_continuation_value.load(), int64_t{5});
  nrq_future_destroy(future);
}

TEST(FutureTest, BlockedWaiterWakesWhenAnotherThreadCompletes) {
  void* future = nrq_future_create();
  ASSERT_NE(future, nullptr);
  std::atomic<bool> started{false};
  std::thread waiter([&] {
    started.store(true, std::memory_order_release);
    nrq_future_wait(future, -1);
  });
  while (!started.load(std::memory_order_acquire)) {
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(10));
  ASSERT_EQ(nrq_future_status(future), int64_t{NRQ_FUTURE_PENDING});
  ASSERT_EQ(nrq_future_complete(future, 314), int32_t{1});
  waiter.join();
  ASSERT_EQ(nrq_future_get(future), int64_t{314});
  nrq_future_destroy(future);
}

TEST(FutureTest, BlockedGetReturnsValue) {
  void* future = nrq_future_create();
  ASSERT_NE(future, nullptr);
  std::atomic<int64_t> got{-1};
  std::thread waiter([&] { got.store(nrq_future_get(future)); });
  std::this_thread::sleep_for(std::chrono::milliseconds(10));
  ASSERT_EQ(nrq_future_complete(future, 2718), int32_t{1});
  waiter.join();
  ASSERT_EQ(got.load(), int64_t{2718});
  nrq_future_destroy(future);
}
