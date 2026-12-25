#include "test_harness.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>

#include "nirqoba/runtime/future.h"
#include "nirqoba/runtime/io.h"

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
extern "C" void nrq_debug_set_future_lookup_hook(void (*hook)(void));
#endif

namespace {

struct FutureLookupHookState {
  std::atomic<bool> entered{false};
  std::atomic<bool> release{false};
};

std::atomic<FutureLookupHookState*> g_future_lookup_hook_state{nullptr};

void blocking_future_lookup_hook() {
  auto* state = g_future_lookup_hook_state.load(std::memory_order_acquire);
  if (state == nullptr) return;
  state->entered.store(true, std::memory_order_release);
  while (!state->release.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
}

std::atomic<int64_t> g_continuation_value{-999};
std::atomic<int> g_continuation_runs{0};

void record_continuation(int64_t value) {
  g_continuation_runs.fetch_add(1, std::memory_order_relaxed);
  g_continuation_value.store(value, std::memory_order_relaxed);
}

void other_continuation(int64_t value) {
  g_continuation_value.store(value + 1000, std::memory_order_relaxed);
}

struct BlockingContinuationContext {
  std::atomic<bool> started{false};
  std::atomic<bool> release{false};
  std::atomic<bool> finished{false};
};

// The public continuation has signature void(int64_t), so route through a
// shared context pointer to keep one blocking callback reusable.
std::atomic<BlockingContinuationContext*> g_blocking_context{nullptr};

void blocking_continuation(int64_t) {
  auto* state = g_blocking_context.load(std::memory_order_acquire);
  state->started.store(true, std::memory_order_release);
  while (!state->release.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  state->finished.store(true, std::memory_order_release);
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

TEST(FutureTest, DestroyWaitsForSettlementContinuation) {
  const int64_t baseline = nrq_future_live_count();
  void* future = nrq_future_create();
  ASSERT_NE(future, nullptr);
  BlockingContinuationContext state;
  g_blocking_context.store(&state, std::memory_order_release);
  ASSERT_EQ(nrq_future_then(future, &blocking_continuation), int32_t{1});
  std::thread completer([&] { nrq_future_complete(future, 9); });
  while (!state.started.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  std::atomic<bool> destroyed{false};
  std::thread destroyer([&] {
    nrq_future_destroy(future);
    destroyed.store(true, std::memory_order_release);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(25));
  ASSERT_TRUE(!destroyed.load(std::memory_order_acquire));
  state.release.store(true, std::memory_order_release);
  completer.join();
  destroyer.join();
  ASSERT_TRUE(state.finished.load(std::memory_order_acquire));
  ASSERT_TRUE(destroyed.load(std::memory_order_acquire));
  ASSERT_EQ(nrq_future_live_count(), baseline);
  g_blocking_context.store(nullptr, std::memory_order_release);
}

TEST(FutureTest, IsReadyRejectsConcurrentDestroy) {
  EXPECT_FATAL({
    void* future = nrq_future_create();
    ASSERT_NE(future, nullptr);
    ASSERT_EQ(nrq_future_complete(future, 1), int32_t{1});
    FutureLookupHookState state;
    g_future_lookup_hook_state.store(&state, std::memory_order_release);
    nrq_debug_set_future_lookup_hook(&blocking_future_lookup_hook);
    std::thread reader([future] { (void)nrq_future_is_ready(future); });
    while (!state.entered.load(std::memory_order_acquire)) {
      std::this_thread::yield();
    }
    nrq_future_destroy(future);
    state.release.store(true, std::memory_order_release);
    reader.join();
  });
}

TEST(FutureTest, StatusRejectsConcurrentDestroy) {
  EXPECT_FATAL({
    void* future = nrq_future_create();
    ASSERT_NE(future, nullptr);
    ASSERT_EQ(nrq_future_complete(future, 1), int32_t{1});
    FutureLookupHookState state;
    g_future_lookup_hook_state.store(&state, std::memory_order_release);
    nrq_debug_set_future_lookup_hook(&blocking_future_lookup_hook);
    std::thread reader([future] { (void)nrq_future_status(future); });
    while (!state.entered.load(std::memory_order_acquire)) {
      std::this_thread::yield();
    }
    nrq_future_destroy(future);
    state.release.store(true, std::memory_order_release);
    reader.join();
  });
}

TEST(FutureTest, ErrorRejectsConcurrentDestroy) {
  EXPECT_FATAL({
    void* future = nrq_future_create();
    ASSERT_NE(future, nullptr);
    ASSERT_EQ(nrq_future_fail(future, 3), int32_t{1});
    FutureLookupHookState state;
    g_future_lookup_hook_state.store(&state, std::memory_order_release);
    nrq_debug_set_future_lookup_hook(&blocking_future_lookup_hook);
    std::thread reader([future] { (void)nrq_future_error(future); });
    while (!state.entered.load(std::memory_order_acquire)) {
      std::this_thread::yield();
    }
    nrq_future_destroy(future);
    state.release.store(true, std::memory_order_release);
    reader.join();
  });
}

TEST(FutureTest, RuntimeShutdownWaitsForRunningContinuation) {
  const int64_t baseline = nrq_future_live_count();
  void* future = nrq_future_create();
  ASSERT_NE(future, nullptr);
  BlockingContinuationContext state;
  g_blocking_context.store(&state, std::memory_order_release);
  ASSERT_EQ(nrq_future_then(future, &blocking_continuation), int32_t{1});
  std::thread completer([&] { nrq_future_complete(future, 9); });
  while (!state.started.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  std::atomic<bool> shutdown_done{false};
  std::thread shutdown_thread([&] {
    nrq_runtime_shutdown();
    shutdown_done.store(true, std::memory_order_release);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(25));
  ASSERT_TRUE(!shutdown_done.load(std::memory_order_acquire));
  state.release.store(true, std::memory_order_release);
  completer.join();
  shutdown_thread.join();
  ASSERT_TRUE(state.finished.load(std::memory_order_acquire));
  ASSERT_TRUE(shutdown_done.load(std::memory_order_acquire));
  ASSERT_EQ(nrq_future_live_count(), baseline);
  g_blocking_context.store(nullptr, std::memory_order_release);
}

TEST(FutureTest, RepeatedConcurrentSettleRacesHaveExactlyOneWinner) {
  const int64_t baseline = nrq_future_live_count();
  for (int round = 0; round < 200; ++round) {
    void* future = nrq_future_create();
    ASSERT_NE(future, nullptr);
    std::atomic<int> winners{0};
    std::atomic<bool> go{false};
    std::thread completer([&] {
      while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
      if (nrq_future_complete(future, round) == 1) {
        winners.fetch_add(1, std::memory_order_relaxed);
      }
    });
    std::thread failer([&] {
      while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
      if (nrq_future_fail(future, 9) == 1) {
        winners.fetch_add(1, std::memory_order_relaxed);
      }
    });
    std::thread canceller([&] {
      while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
      if (nrq_future_cancel(future) == 1) {
        winners.fetch_add(1, std::memory_order_relaxed);
      }
    });
    go.store(true, std::memory_order_release);
    completer.join();
    failer.join();
    canceller.join();
    ASSERT_EQ(winners.load(std::memory_order_relaxed), 1);
    const int64_t status = nrq_future_status(future);
    ASSERT_TRUE(status == NRQ_FUTURE_COMPLETED || status == NRQ_FUTURE_FAILED ||
                status == NRQ_FUTURE_CANCELLED);
    ASSERT_EQ(nrq_future_is_ready(future), int32_t{1});
    ASSERT_EQ(nrq_future_wait(future, 0), status);
    nrq_future_destroy(future);
  }
  ASSERT_EQ(nrq_future_live_count(), baseline);
}

TEST(FutureTest, DestroyWaitsForImmediateContinuationOnSettledFuture) {
  const int64_t baseline = nrq_future_live_count();
  void* future = nrq_future_create();
  ASSERT_NE(future, nullptr);
  ASSERT_EQ(nrq_future_complete(future, 11), int32_t{1});
  BlockingContinuationContext state;
  g_blocking_context.store(&state, std::memory_order_release);
  std::atomic<bool> registered{false};
  std::thread registrar([&] {
    nrq_future_then(future, &blocking_continuation);
    registered.store(true, std::memory_order_release);
  });
  while (!state.started.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  std::atomic<bool> destroyed{false};
  std::thread destroyer([&] {
    nrq_future_destroy(future);
    destroyed.store(true, std::memory_order_release);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(25));
  ASSERT_TRUE(!destroyed.load(std::memory_order_acquire));
  ASSERT_TRUE(!registered.load(std::memory_order_acquire));
  state.release.store(true, std::memory_order_release);
  registrar.join();
  destroyer.join();
  ASSERT_TRUE(state.finished.load(std::memory_order_acquire));
  ASSERT_TRUE(destroyed.load(std::memory_order_acquire));
  ASSERT_EQ(nrq_future_live_count(), baseline);
  g_blocking_context.store(nullptr, std::memory_order_release);
}

namespace {
struct FutureContextCounts {
  std::atomic<int> calls{0};
  std::atomic<int> releases{0};
  std::atomic<int64_t> observed{-999};
  int64_t value = 0;
  void* future = nullptr;
};

void future_context_continuation(int64_t value, void* context) {
  auto* state = static_cast<FutureContextCounts*>(context);
  state->calls.fetch_add(1, std::memory_order_relaxed);
  state->observed.store(value, std::memory_order_relaxed);
}

void future_context_release(void* context) {
  static_cast<FutureContextCounts*>(context)->releases.fetch_add(
      1, std::memory_order_relaxed);
}

void future_release_completes(void* context) {
  auto* state = static_cast<FutureContextCounts*>(context);
  state->releases.fetch_add(1, std::memory_order_relaxed);
  if (state->future != nullptr) nrq_future_complete(state->future, 77);
}

struct BlockingFutureContext {
  std::atomic<bool> started{false};
  std::atomic<bool> release{false};
  std::atomic<bool> finished{false};
  void* future = nullptr;
  std::atomic<int32_t> clear_result{-99};
};

void blocking_future_context_continuation(int64_t, void* context) {
  auto* state = static_cast<BlockingFutureContext*>(context);
  state->started.store(true, std::memory_order_release);
  while (!state->release.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  state->finished.store(true, std::memory_order_release);
}

void self_clearing_future_continuation(int64_t, void* context) {
  auto* state = static_cast<BlockingFutureContext*>(context);
  state->clear_result.store(nrq_future_clear_then(state->future),
                            std::memory_order_release);
  state->finished.store(true, std::memory_order_release);
}
}  // namespace

TEST(FutureTest, BorrowedContextContinuationRunsWithValueAndClearDeregisters) {
  void* future = nrq_future_create();
  ASSERT_NE(future, nullptr);
  FutureContextCounts counts;
  counts.value = 42;
  ASSERT_EQ(nrq_future_then_ctx(future, &future_context_continuation, &counts),
            int32_t{1});
  ASSERT_EQ(nrq_future_clear_then(future), int32_t{1});
  ASSERT_EQ(nrq_future_clear_then(future), int32_t{0});
  ASSERT_EQ(nrq_future_complete(future, 5), int32_t{1});
  ASSERT_EQ(counts.calls.load(), 0);

  ASSERT_EQ(nrq_future_then_ctx(future, &future_context_continuation, &counts),
            int32_t{1});
  // The future is already settled, so the new continuation runs immediately
  // with the stored value and the borrowed context.
  ASSERT_EQ(counts.calls.load(), 1);
  ASSERT_EQ(counts.observed.load(), int64_t{5});
  ASSERT_EQ(nrq_future_clear_then(future), int32_t{0});
  nrq_future_destroy(future);
}

TEST(FutureTest, OwnedContextReleasedExactlyOnceAfterContinuation) {
  void* future = nrq_future_create();
  ASSERT_NE(future, nullptr);
  FutureContextCounts counts;
  ASSERT_EQ(nrq_future_then_owned(future, &future_context_continuation, &counts,
                                  &future_context_release),
            int32_t{1});
  ASSERT_EQ(counts.releases.load(), 0);
  ASSERT_EQ(nrq_future_complete(future, 123), int32_t{1});
  ASSERT_EQ(counts.calls.load(), 1);
  ASSERT_EQ(counts.observed.load(), int64_t{123});
  ASSERT_EQ(counts.releases.load(), 1);
  nrq_future_destroy(future);
  ASSERT_EQ(counts.releases.load(), 1);
}

TEST(FutureTest, OwnedContextOnSettledFutureRunsThenReleasesImmediately) {
  void* future = nrq_future_create();
  ASSERT_NE(future, nullptr);
  ASSERT_EQ(nrq_future_complete(future, 8), int32_t{1});
  FutureContextCounts counts;
  ASSERT_EQ(nrq_future_then_owned(future, &future_context_continuation, &counts,
                                  &future_context_release),
            int32_t{1});
  ASSERT_EQ(counts.calls.load(), 1);
  ASSERT_EQ(counts.observed.load(), int64_t{8});
  ASSERT_EQ(counts.releases.load(), 1);
  nrq_future_destroy(future);
  ASSERT_EQ(counts.releases.load(), 1);
}

TEST(FutureTest, OwnedContextReleasedOnRuntimeShutdownForPendingRegistration) {
  const int64_t baseline = nrq_future_live_count();
  void* future = nrq_future_create();
  ASSERT_NE(future, nullptr);
  FutureContextCounts counts;
  ASSERT_EQ(nrq_future_then_owned(future, &future_context_continuation, &counts,
                                  &future_context_release),
            int32_t{1});
  ASSERT_EQ(counts.releases.load(), 0);
  nrq_runtime_shutdown();
  ASSERT_EQ(counts.calls.load(), 0);
  ASSERT_EQ(counts.releases.load(), 1);
  ASSERT_EQ(nrq_future_live_count(), baseline);
}

TEST(FutureTest, ClearThenReleasesOwnedContext) {
  void* future = nrq_future_create();
  ASSERT_NE(future, nullptr);
  FutureContextCounts counts;
  ASSERT_EQ(nrq_future_then_owned(future, &future_context_continuation, &counts,
                                  &future_context_release),
            int32_t{1});
  ASSERT_EQ(nrq_future_clear_then(future), int32_t{1});
  ASSERT_EQ(counts.releases.load(), 1);
  ASSERT_EQ(counts.calls.load(), 0);
  ASSERT_EQ(nrq_future_complete(future, 4), int32_t{1});
  ASSERT_EQ(counts.calls.load(), 0);
  nrq_future_destroy(future);
  ASSERT_EQ(counts.releases.load(), 1);
}

TEST(FutureTest, ReplacedOwnedContextReleasedBeforeReplacementInstalls) {
  void* future = nrq_future_create();
  ASSERT_NE(future, nullptr);
  FutureContextCounts old_context;
  FutureContextCounts new_context;
  ASSERT_EQ(nrq_future_then_owned(future, &future_context_continuation,
                                  &old_context, &future_context_release),
            int32_t{1});
  ASSERT_EQ(nrq_future_then_owned(future, &future_context_continuation,
                                  &new_context, &future_context_release),
            int32_t{1});
  // The replaced owned context is released before the new registration call
  // returns, and the replaced continuation never runs.
  ASSERT_EQ(old_context.releases.load(), 1);
  ASSERT_EQ(old_context.calls.load(), 0);
  ASSERT_EQ(new_context.releases.load(), 0);
  ASSERT_EQ(nrq_future_complete(future, 321), int32_t{1});
  ASSERT_EQ(old_context.calls.load(), 0);
  ASSERT_EQ(new_context.calls.load(), 1);
  ASSERT_EQ(new_context.observed.load(), int64_t{321});
  ASSERT_EQ(new_context.releases.load(), 1);
  nrq_future_destroy(future);
  ASSERT_EQ(new_context.releases.load(), 1);
}

TEST(FutureTest, ReleaseDuringReplacementSettlesFutureAndRunsReplacement) {
  void* future = nrq_future_create();
  ASSERT_NE(future, nullptr);
  FutureContextCounts old_context;
  old_context.future = future;
  FutureContextCounts new_context;
  ASSERT_EQ(nrq_future_then_owned(future, &future_context_continuation,
                                  &old_context, &future_release_completes),
            int32_t{1});
  // Replacing releases old_context; that release completes the future, so the
  // replacement install observes a settled future and runs immediately.
  ASSERT_EQ(nrq_future_then_ctx(future, &future_context_continuation,
                                &new_context),
            int32_t{1});
  ASSERT_EQ(old_context.releases.load(), 1);
  ASSERT_EQ(old_context.calls.load(), 0);
  ASSERT_EQ(new_context.calls.load(), 1);
  ASSERT_EQ(new_context.observed.load(), int64_t{77});
  ASSERT_EQ(nrq_future_status(future), int64_t{NRQ_FUTURE_COMPLETED});
  nrq_future_destroy(future);
}

TEST(FutureTest, ClearThenWaitsForContinuationRunningOnAnotherThread) {
  void* future = nrq_future_create();
  ASSERT_NE(future, nullptr);
  BlockingFutureContext state;
  ASSERT_EQ(nrq_future_then_ctx(future, &blocking_future_context_continuation,
                                &state),
            int32_t{1});
  std::thread completer([&] { nrq_future_complete(future, 9); });
  while (!state.started.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  std::atomic<bool> cleared{false};
  std::atomic<int32_t> clear_result{-99};
  std::thread clearer([&] {
    clear_result.store(nrq_future_clear_then(future), std::memory_order_release);
    cleared.store(true, std::memory_order_release);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(25));
  ASSERT_TRUE(!cleared.load(std::memory_order_acquire));
  state.release.store(true, std::memory_order_release);
  completer.join();
  clearer.join();
  ASSERT_TRUE(cleared.load(std::memory_order_acquire));
  ASSERT_TRUE(state.finished.load(std::memory_order_acquire));
  // The running continuation had already been claimed, so nothing pending was
  // removed; the wait was for the borrowed context to become safe to free.
  ASSERT_EQ(clear_result.load(), int32_t{0});
  nrq_future_destroy(future);
}

TEST(FutureTest, ClearThenFromOwnContinuationReturnsZeroWithoutDeadlock) {
  void* future = nrq_future_create();
  ASSERT_NE(future, nullptr);
  BlockingFutureContext state;
  state.future = future;
  ASSERT_EQ(nrq_future_then_ctx(future, &self_clearing_future_continuation,
                                &state),
            int32_t{1});
  ASSERT_EQ(nrq_future_complete(future, 3), int32_t{1});
  ASSERT_TRUE(state.finished.load(std::memory_order_acquire));
  ASSERT_EQ(state.clear_result.load(), int32_t{0});
  nrq_future_destroy(future);
}
