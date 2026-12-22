#include "test_harness.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>

#include "nirqoba/runtime/cancel.h"

namespace {

std::atomic<int> g_callback_runs{0};
std::atomic<int> g_callback_other{0};

void count_callback(void* context) {
  (void)context;
  g_callback_runs.fetch_add(1, std::memory_order_relaxed);
}

void other_callback(void* context) {
  (void)context;
  g_callback_other.fetch_add(1, std::memory_order_relaxed);
}

}  // namespace

TEST(CancelTest, NewTokenIsNotCancelledAndWaitTimesOut) {
  const int64_t baseline = nrq_cancel_token_live_count();
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  ASSERT_EQ(nrq_cancel_token_live_count(), baseline + 1);
  ASSERT_EQ(nrq_cancel_token_is_cancelled(token), int32_t{0});
  ASSERT_EQ(nrq_cancel_token_wait(token, 5), int32_t{0});
  ASSERT_EQ(nrq_cancel_token_wait(token, 0), int32_t{0});
  nrq_cancel_token_destroy(token);
  ASSERT_EQ(nrq_cancel_token_live_count(), baseline);
}

TEST(CancelTest, CancelIsIdempotentAndSticky) {
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  ASSERT_EQ(nrq_cancel_token_cancel(token), int32_t{1});
  ASSERT_EQ(nrq_cancel_token_cancel(token), int32_t{0});
  ASSERT_EQ(nrq_cancel_token_is_cancelled(token), int32_t{1});
  ASSERT_EQ(nrq_cancel_token_wait(token, 0), int32_t{1});
  ASSERT_EQ(nrq_cancel_token_wait(token, -1), int32_t{1});
  nrq_cancel_token_destroy(token);

  // A destroyed token must not leak its slot into the next creation.
  void* second = nrq_cancel_token_create();
  ASSERT_NE(second, nullptr);
  ASSERT_NE(second, token);
  nrq_cancel_token_destroy(second);
}

TEST(CancelTest, OnCancelCallbackRunsOnceOnCancellingThread) {
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  g_callback_runs.store(0);
  nrq_cancel_token_on_cancel(token, &count_callback, nullptr);
  ASSERT_EQ(g_callback_runs.load(), 0);
  ASSERT_EQ(nrq_cancel_token_cancel(token), int32_t{1});
  ASSERT_EQ(g_callback_runs.load(), 1);
  ASSERT_EQ(nrq_cancel_token_cancel(token), int32_t{0});
  ASSERT_EQ(g_callback_runs.load(), 1);

  // Already cancelled: a newly registered callback runs immediately, once.
  nrq_cancel_token_on_cancel(token, &count_callback, nullptr);
  ASSERT_EQ(g_callback_runs.load(), 2);
  nrq_cancel_token_destroy(token);
}

TEST(CancelTest, PendingCallbackIsReplacedByLatestRegistration) {
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  g_callback_runs.store(0);
  g_callback_other.store(0);
  nrq_cancel_token_on_cancel(token, &count_callback, nullptr);
  nrq_cancel_token_on_cancel(token, &other_callback, nullptr);
  ASSERT_EQ(nrq_cancel_token_cancel(token), int32_t{1});
  ASSERT_EQ(g_callback_runs.load(), 0);
  ASSERT_EQ(g_callback_other.load(), 1);
  nrq_cancel_token_destroy(token);
}

TEST(CancelTest, DestroyDropsUnrunCallback) {
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  g_callback_runs.store(0);
  nrq_cancel_token_on_cancel(token, &count_callback, nullptr);
  nrq_cancel_token_destroy(token);
  ASSERT_EQ(g_callback_runs.load(), 0);
  nrq_cancel_token_destroy(nullptr);
}

TEST(CancelTest, BlockedWaiterWakesOnCancel) {
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  std::atomic<int32_t> result{-1};
  std::thread waiter([&] {
    result.store(nrq_cancel_token_wait(token, -1), std::memory_order_relaxed);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(10));
  ASSERT_EQ(nrq_cancel_token_is_cancelled(token), int32_t{0});
  ASSERT_EQ(nrq_cancel_token_cancel(token), int32_t{1});
  waiter.join();
  ASSERT_EQ(result.load(std::memory_order_relaxed), int32_t{1});
  nrq_cancel_token_destroy(token);
}

TEST(CancelTest, TimedWaitExpiresAndCancelAfterWaitIsIdempotentCheck) {
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  const auto start = std::chrono::steady_clock::now();
  ASSERT_EQ(nrq_cancel_token_wait(token, 15), int32_t{0});
  const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - start)
                           .count();
  ASSERT_TRUE(elapsed >= 10);
  ASSERT_EQ(nrq_cancel_token_cancel(token), int32_t{1});
  ASSERT_EQ(nrq_cancel_token_wait(token, 15), int32_t{1});
  nrq_cancel_token_destroy(token);
}

namespace {
std::atomic<int> g_reentrant_destroys{0};

void destroy_own_token(void* context) {
  g_reentrant_destroys.fetch_add(1, std::memory_order_relaxed);
  nrq_cancel_token_destroy(context);
}
}  // namespace

TEST(CancelTest, CallbackMayDestroyTheTokenBeingCancelled) {
  const int64_t baseline = nrq_cancel_token_live_count();
  g_reentrant_destroys.store(0);
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  nrq_cancel_token_on_cancel(token, &destroy_own_token, token);
  ASSERT_EQ(nrq_cancel_token_cancel(token), int32_t{1});
  ASSERT_EQ(g_reentrant_destroys.load(), 1);
  ASSERT_EQ(nrq_cancel_token_live_count(), baseline);
}
