#include "test_harness.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>

#include "nirqoba/runtime/cancel.h"
#include "nirqoba/runtime/event.h"
#include "nirqoba/runtime/io.h"
#include "nirqoba/runtime/time_ops.h"

namespace {

using Clock = std::chrono::steady_clock;

int64_t elapsed_ms(Clock::time_point start) {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             Clock::now() - start)
      .count();
}

struct WaitResult {
  int32_t code = NRQ_EVENT_ERROR;
};

void wait_event_thread(void* event, int64_t timeout_ms, WaitResult* out) {
  out->code = nrq_event_wait(event, timeout_ms);
}

void wait_all_thread(const void* const* handles, int64_t count, WaitResult* out) {
  out->code = nrq_event_wait_all(handles, count, 15000);
}

void wait_any_cancel_thread(const void* const* handles, int64_t count,
                            void* token, WaitResult* out) {
  out->code = nrq_event_wait_any_cancel(handles, count, token, 15000);
}

}  // namespace

TEST(EventTest, ManualResetSetResetAndLiveCount) {
  const int64_t baseline = nrq_event_live_count();
  void* event = nrq_event_create(NRQ_EVENT_MANUAL_RESET, 0);
  ASSERT_NE(event, nullptr);
  ASSERT_EQ(nrq_event_live_count(), baseline + 1);
  ASSERT_EQ(nrq_event_is_set(event), int32_t{0});
  ASSERT_EQ(nrq_event_wait(event, 0), int32_t{NRQ_EVENT_TIMEOUT});
  ASSERT_EQ(nrq_event_set(event), int32_t{1});
  ASSERT_EQ(nrq_event_is_set(event), int32_t{1});
  // A manual-reset event stays signaled across multiple waits.
  ASSERT_EQ(nrq_event_wait(event, 0), int32_t{NRQ_EVENT_SIGNALED});
  ASSERT_EQ(nrq_event_wait(event, 0), int32_t{NRQ_EVENT_SIGNALED});
  ASSERT_EQ(nrq_event_reset(event), int32_t{1});
  ASSERT_EQ(nrq_event_is_set(event), int32_t{0});
  ASSERT_EQ(nrq_event_wait(event, 0), int32_t{NRQ_EVENT_TIMEOUT});
  nrq_event_destroy(event);
  ASSERT_EQ(nrq_event_live_count(), baseline);
}

TEST(EventTest, AutoResetConsumesOneSignalAndCannotBeObserved) {
  void* event = nrq_event_create(NRQ_EVENT_AUTO_RESET, 0);
  ASSERT_NE(event, nullptr);
  ASSERT_EQ(nrq_event_is_set(event), int32_t{-1});
  ASSERT_EQ(nrq_event_wait(event, 0), int32_t{NRQ_EVENT_TIMEOUT});
  ASSERT_EQ(nrq_event_set(event), int32_t{1});
  ASSERT_EQ(nrq_event_wait(event, 0), int32_t{NRQ_EVENT_SIGNALED});
  ASSERT_EQ(nrq_event_wait(event, 0), int32_t{NRQ_EVENT_TIMEOUT});
  nrq_event_destroy(event);
}

TEST(EventTest, InitialStateSignalsImmediately) {
  void* event = nrq_event_create(NRQ_EVENT_MANUAL_RESET, 1);
  ASSERT_NE(event, nullptr);
  ASSERT_EQ(nrq_event_is_set(event), int32_t{1});
  ASSERT_EQ(nrq_event_wait(event, 0), int32_t{NRQ_EVENT_SIGNALED});
  nrq_event_destroy(event);
}

TEST(EventTest, InvalidHandlesReportExplicitCodes) {
  void* event = nrq_event_create(NRQ_EVENT_MANUAL_RESET, 0);
  ASSERT_NE(event, nullptr);
  nrq_event_destroy(event);
  // Destroying is not a handle-reuse scenario: the stale token is rejected.
  ASSERT_EQ(nrq_event_wait(event, 0), int32_t{NRQ_EVENT_INVALID});
  ASSERT_EQ(nrq_event_set(event), int32_t{0});
  ASSERT_EQ(nrq_event_reset(event), int32_t{0});
  ASSERT_EQ(nrq_event_is_set(event), int32_t{-1});
  ASSERT_EQ(nrq_event_native_handle(event), nullptr);
  ASSERT_EQ(nrq_event_wait(nullptr, 0), int32_t{NRQ_EVENT_INVALID});
  ASSERT_EQ(nrq_event_wait_until(nullptr, nrq_monotonic_ns()),
            int32_t{NRQ_EVENT_INVALID});
  nrq_event_destroy(nullptr);  // documented no-op
}

TEST(EventTest, WaitAnyReportsIndexAndWaitAllRequiresEveryEvent) {
  void* events[2] = {nrq_event_create(NRQ_EVENT_AUTO_RESET, 0),
                     nrq_event_create(NRQ_EVENT_AUTO_RESET, 0)};
  ASSERT_NE(events[0], nullptr);
  ASSERT_NE(events[1], nullptr);
  ASSERT_EQ(nrq_event_wait_any(events, 2, 0), int32_t{NRQ_EVENT_TIMEOUT});
  ASSERT_EQ(nrq_event_set(events[1]), int32_t{1});
  ASSERT_EQ(nrq_event_wait_any(events, 2, 0), int32_t{1});
  ASSERT_EQ(nrq_event_wait_any(events, 2, 0), int32_t{NRQ_EVENT_TIMEOUT});
  // Both signaled: the lower index wins and its auto-reset signal is consumed.
  ASSERT_EQ(nrq_event_set(events[0]), int32_t{1});
  ASSERT_EQ(nrq_event_set(events[1]), int32_t{1});
  ASSERT_EQ(nrq_event_wait_any(events, 2, 0), int32_t{0});
  ASSERT_EQ(nrq_event_wait_any(events, 2, 0), int32_t{1});
  ASSERT_EQ(nrq_event_wait_any(events, 2, 0), int32_t{NRQ_EVENT_TIMEOUT});

  ASSERT_EQ(nrq_event_set(events[0]), int32_t{1});
  ASSERT_EQ(nrq_event_wait_all(events, 2, 0), int32_t{NRQ_EVENT_TIMEOUT});
  ASSERT_EQ(nrq_event_set(events[1]), int32_t{1});
  ASSERT_EQ(nrq_event_wait_all(events, 2, 0), int32_t{NRQ_EVENT_SIGNALED});
  nrq_event_destroy(events[0]);
  nrq_event_destroy(events[1]);
}

TEST(EventTest, WaitValidationRejectsMalformedArguments) {
  void* event = nrq_event_create(NRQ_EVENT_MANUAL_RESET, 0);
  ASSERT_NE(event, nullptr);
  void* duplicate[2] = {event, event};
  void* mixed[2] = {event, nullptr};
  void* many[NRQ_EVENT_WAIT_MAX + 1] = {};
  for (auto& entry : many) entry = event;

  ASSERT_EQ(nrq_event_wait_any(nullptr, 1, 0), int32_t{NRQ_EVENT_INVALID});
  ASSERT_EQ(nrq_event_wait_any(duplicate, 0, 0), int32_t{NRQ_EVENT_INVALID});
  ASSERT_EQ(nrq_event_wait_any(duplicate, -1, 0), int32_t{NRQ_EVENT_INVALID});
  ASSERT_EQ(nrq_event_wait_any(duplicate, 2, 0), int32_t{NRQ_EVENT_INVALID});
  ASSERT_EQ(nrq_event_wait_any(mixed, 2, 0), int32_t{NRQ_EVENT_INVALID});
  ASSERT_EQ(nrq_event_wait_any(many, NRQ_EVENT_WAIT_MAX + 1, 0),
            int32_t{NRQ_EVENT_TOO_MANY});
  ASSERT_EQ(nrq_event_wait_all(duplicate, 2, 0), int32_t{NRQ_EVENT_INVALID});

  ASSERT_EQ(nrq_event_wait(event, -2), int32_t{NRQ_EVENT_INVALID});
  ASSERT_EQ(nrq_event_wait(event, 0xFFFFFFFFLL),
            int32_t{NRQ_EVENT_INVALID});

  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  // Cancel-aware wait-any reserves one of the 64 Win32 wait slots for
  // cancellation, so its limit is 63 events.
  ASSERT_EQ(nrq_event_wait_any_cancel(many, NRQ_EVENT_WAIT_MAX, token, 0),
            int32_t{NRQ_EVENT_TOO_MANY});
  ASSERT_EQ(nrq_event_wait_any_cancel(mixed, 2, token, 0),
            int32_t{NRQ_EVENT_INVALID});
  nrq_cancel_token_destroy(token);
  nrq_event_destroy(event);
}

TEST(EventTest, TimeoutAndMonotonicDeadline) {
  void* event = nrq_event_create(NRQ_EVENT_MANUAL_RESET, 0);
  ASSERT_NE(event, nullptr);
  auto start = Clock::now();
  ASSERT_EQ(nrq_event_wait(event, 25), int32_t{NRQ_EVENT_TIMEOUT});
  ASSERT_TRUE(elapsed_ms(start) >= 10);

  start = Clock::now();
  ASSERT_EQ(nrq_event_wait_until(event, nrq_monotonic_ns() + 25LL * 1000000LL),
            int32_t{NRQ_EVENT_TIMEOUT});
  ASSERT_TRUE(elapsed_ms(start) >= 10);

  start = Clock::now();
  ASSERT_EQ(nrq_event_wait_until(event, nrq_monotonic_ns() - 1000000LL),
            int32_t{NRQ_EVENT_TIMEOUT});
  ASSERT_TRUE(elapsed_ms(start) < 500);

  // A satisfied deadline check still reports the signal.
  ASSERT_EQ(nrq_event_set(event), int32_t{1});
  ASSERT_EQ(nrq_event_wait_until(event, nrq_monotonic_ns() - 1000000LL),
            int32_t{NRQ_EVENT_SIGNALED});
  nrq_event_destroy(event);
}

TEST(EventTest, CancelAwareWaitPrefersCancellationAndLeavesAutoResetPending) {
  void* event = nrq_event_create(NRQ_EVENT_AUTO_RESET, 0);
  ASSERT_NE(event, nullptr);
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);

  ASSERT_EQ(nrq_event_set(event), int32_t{1});
  ASSERT_EQ(nrq_event_wait_cancel(event, token, 100), int32_t{NRQ_EVENT_SIGNALED});
  ASSERT_EQ(nrq_event_wait(event, 0), int32_t{NRQ_EVENT_TIMEOUT});

  // With both the event and cancellation signaled, cancellation wins and the
  // auto-reset event signal is not consumed.
  ASSERT_EQ(nrq_event_set(event), int32_t{1});
  ASSERT_EQ(nrq_cancel_token_cancel(token), int32_t{1});
  ASSERT_EQ(nrq_event_wait_cancel(event, token, 100),
            int32_t{NRQ_EVENT_CANCELLED});
  ASSERT_EQ(nrq_event_wait_cancel_until(event, token, nrq_monotonic_ns()),
            int32_t{NRQ_EVENT_CANCELLED});
  ASSERT_EQ(nrq_event_wait(event, 0), int32_t{NRQ_EVENT_SIGNALED});

  nrq_cancel_token_destroy(token);
  nrq_event_destroy(event);
}

TEST(EventTest, BlockedCancelAwareWaitWakesOnCancel) {
  void* event = nrq_event_create(NRQ_EVENT_MANUAL_RESET, 0);
  ASSERT_NE(event, nullptr);
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  WaitResult result;
  std::thread waiter([&] {
    result.code = nrq_event_wait_cancel(event, token, -1);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  ASSERT_EQ(nrq_cancel_token_cancel(token), int32_t{1});
  waiter.join();
  ASSERT_EQ(result.code, int32_t{NRQ_EVENT_CANCELLED});
  nrq_cancel_token_destroy(token);
  nrq_event_destroy(event);
}

TEST(EventTest, CancelAwareWaitAnyReportsEventIndexThenCancellation) {
  void* events[2] = {nrq_event_create(NRQ_EVENT_MANUAL_RESET, 0),
                     nrq_event_create(NRQ_EVENT_MANUAL_RESET, 0)};
  ASSERT_NE(events[0], nullptr);
  ASSERT_NE(events[1], nullptr);
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);

  ASSERT_EQ(nrq_event_set(events[1]), int32_t{1});
  ASSERT_EQ(nrq_event_wait_any_cancel(events, 2, token, 100),
            int32_t{1});
  ASSERT_EQ(nrq_cancel_token_cancel(token), int32_t{1});
  // Event 1 is still signaled (manual reset), but cancellation has priority.
  ASSERT_EQ(nrq_event_wait_any_cancel(events, 2, token, 100),
            int32_t{NRQ_EVENT_CANCELLED});

  nrq_cancel_token_destroy(token);
  nrq_event_destroy(events[0]);
  nrq_event_destroy(events[1]);
}

TEST(EventTest, MultipleWaitersWakeOnSet) {
  void* event = nrq_event_create(NRQ_EVENT_MANUAL_RESET, 0);
  ASSERT_NE(event, nullptr);
  WaitResult results[3];
  std::thread waiters[3];
  for (int i = 0; i < 3; ++i) {
    waiters[i] = std::thread([&, i] { wait_event_thread(event, 5000, &results[i]); });
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(25));
  ASSERT_EQ(nrq_event_set(event), int32_t{1});
  for (auto& waiter : waiters) waiter.join();
  for (const auto& result : results)
    ASSERT_EQ(result.code, int32_t{NRQ_EVENT_SIGNALED});
  nrq_event_destroy(event);
}

TEST(EventTest, NativeHandleIsExposedOnWindows) {
  void* event = nrq_event_create(NRQ_EVENT_MANUAL_RESET, 0);
  ASSERT_NE(event, nullptr);
  ASSERT_NE(nrq_event_native_handle(event), nullptr);
  nrq_event_destroy(event);
  ASSERT_EQ(nrq_event_native_handle(event), nullptr);
}

TEST(EventTest, DestroyWithBlockedWaiterIsFatal) {
  EXPECT_FATAL({
    void* event = nrq_event_create(NRQ_EVENT_MANUAL_RESET, 0);
    ASSERT_NE(event, nullptr);
    std::thread waiter([event] { (void)nrq_event_wait(event, 5000); });
    std::this_thread::sleep_for(std::chrono::milliseconds(25));
    nrq_event_destroy(event);
    std::this_thread::sleep_for(std::chrono::milliseconds(25));
  });
}

TEST(EventTest, RuntimeShutdownWakesWaitAllAndCancelAwareWaitAny) {
  const int64_t event_baseline = nrq_event_live_count();
  const int64_t token_baseline = nrq_cancel_token_live_count();
  void* events[2] = {nrq_event_create(NRQ_EVENT_MANUAL_RESET, 0),
                     nrq_event_create(NRQ_EVENT_MANUAL_RESET, 0)};
  ASSERT_NE(events[0], nullptr);
  ASSERT_NE(events[1], nullptr);
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);

  WaitResult all_result;
  WaitResult any_result;
  std::thread all_waiter([&] { wait_all_thread(events, 2, &all_result); });
  std::thread any_waiter(
      [&] { wait_any_cancel_thread(events, 2, token, &any_result); });
  std::this_thread::sleep_for(std::chrono::milliseconds(30));

  std::thread shutdown_thread([] { nrq_runtime_shutdown(); });
  shutdown_thread.join();
  all_waiter.join();
  any_waiter.join();
  ASSERT_EQ(all_result.code, int32_t{NRQ_EVENT_INVALID});
  ASSERT_EQ(any_result.code, int32_t{NRQ_EVENT_INVALID});
  ASSERT_EQ(nrq_event_live_count(), event_baseline);
  ASSERT_EQ(nrq_cancel_token_live_count(), token_baseline);

  // Registries stay usable after shutdown.
  void* fresh = nrq_event_create(NRQ_EVENT_AUTO_RESET, 1);
  ASSERT_NE(fresh, nullptr);
  ASSERT_EQ(nrq_event_wait(fresh, 0), int32_t{NRQ_EVENT_SIGNALED});
  nrq_event_destroy(fresh);
}
