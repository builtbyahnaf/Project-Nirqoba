#include "test_harness.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>

#include "nirqoba/runtime/cancel.h"
#include "nirqoba/runtime/io.h"

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
extern "C" int64_t nrq_debug_cancel_waiter_count(void* handle);
extern "C" void nrq_debug_set_cancel_lookup_hook(void (*hook)(void));
#endif

namespace {

struct CancelLookupHookState {
  std::atomic<bool> entered{false};
  std::atomic<bool> release{false};
};

std::atomic<CancelLookupHookState*> g_cancel_lookup_hook_state{nullptr};

void blocking_cancel_lookup_hook() {
  auto* state = g_cancel_lookup_hook_state.load(std::memory_order_acquire);
  if (state == nullptr) return;
  state->entered.store(true, std::memory_order_release);
  while (!state->release.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
}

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

void increment_count_callback(void* context) {
  static_cast<std::atomic<int>*>(context)->fetch_add(1, std::memory_order_relaxed);
}

}  // namespace

TEST(CancelTest, RepeatedConcurrentCancelWaitAndCallbackStress) {
  const int64_t baseline = nrq_cancel_token_live_count();
  for (int round = 0; round < 150; ++round) {
    void* token = nrq_cancel_token_create();
    ASSERT_NE(token, nullptr);
    std::atomic<int> callback_runs{0};
    nrq_cancel_token_on_cancel(token, &increment_count_callback, &callback_runs);
    std::atomic<int> cancel_wins{0};
    std::atomic<int> waiter_wins{0};
    std::atomic<bool> go{false};
    std::thread canceller([&] {
      while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
      if (nrq_cancel_token_cancel(token) == 1) {
        cancel_wins.fetch_add(1, std::memory_order_relaxed);
      }
    });
    std::thread waiter_a([&] {
      while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
      if (nrq_cancel_token_wait(token, 5000) == 1) {
        waiter_wins.fetch_add(1, std::memory_order_relaxed);
      }
    });
    std::thread waiter_b([&] {
      while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
      if (nrq_cancel_token_wait(token, 5000) == 1) {
        waiter_wins.fetch_add(1, std::memory_order_relaxed);
      }
    });
    go.store(true, std::memory_order_release);
    canceller.join();
    waiter_a.join();
    waiter_b.join();
    ASSERT_EQ(cancel_wins.load(std::memory_order_relaxed), 1);
    ASSERT_EQ(waiter_wins.load(std::memory_order_relaxed), 2);
    ASSERT_EQ(callback_runs.load(std::memory_order_relaxed), 1);
    nrq_cancel_token_destroy(token);
  }
  ASSERT_EQ(nrq_cancel_token_live_count(), baseline);
}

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

TEST(CancelTest, DestroyRejectsBlockedWaiter) {
  EXPECT_FATAL({
    void* token = nrq_cancel_token_create();
    ASSERT_NE(token, nullptr);
    std::thread waiter(
        [token] { (void)nrq_cancel_token_wait(token, -1); });
    while (nrq_debug_cancel_waiter_count(token) == 0) {
      std::this_thread::yield();
    }
    nrq_cancel_token_destroy(token);
    waiter.detach();
  });
}

TEST(CancelTest, IsCancelledRejectsConcurrentDestroy) {
  EXPECT_FATAL({
    void* token = nrq_cancel_token_create();
    ASSERT_NE(token, nullptr);
    CancelLookupHookState state;
    g_cancel_lookup_hook_state.store(&state, std::memory_order_release);
    nrq_debug_set_cancel_lookup_hook(&blocking_cancel_lookup_hook);
    std::thread reader(
        [token] { (void)nrq_cancel_token_is_cancelled(token); });
    while (!state.entered.load(std::memory_order_acquire)) {
      std::this_thread::yield();
    }
    nrq_cancel_token_destroy(token);
    state.release.store(true, std::memory_order_release);
    reader.join();
  });
}

TEST(CancelTest, TimedOutWaiterDoesNotBlockDestroy) {
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  ASSERT_EQ(nrq_cancel_token_wait(token, 5), int32_t{0});
  ASSERT_EQ(nrq_debug_cancel_waiter_count(token), int64_t{0});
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
struct BlockingCallbackContext {
  std::atomic<bool> started{false};
  std::atomic<bool> release{false};
  std::atomic<bool> finished{false};
};

void blocking_callback(void* context) {
  auto* state = static_cast<BlockingCallbackContext*>(context);
  state->started.store(true, std::memory_order_release);
  while (!state->release.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  state->finished.store(true, std::memory_order_release);
}
}  // namespace

TEST(CancelTest, DestroyWaitsForInFlightCallback) {
  const int64_t baseline = nrq_cancel_token_live_count();
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  BlockingCallbackContext state;
  nrq_cancel_token_on_cancel(token, &blocking_callback, &state);
  std::thread canceller([&] { nrq_cancel_token_cancel(token); });
  while (!state.started.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  std::atomic<bool> destroyed{false};
  std::thread destroyer([&] {
    nrq_cancel_token_destroy(token);
    destroyed.store(true, std::memory_order_release);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(25));
  ASSERT_TRUE(!destroyed.load(std::memory_order_acquire));
  state.release.store(true, std::memory_order_release);
  canceller.join();
  destroyer.join();
  ASSERT_TRUE(state.finished.load(std::memory_order_acquire));
  ASSERT_TRUE(destroyed.load(std::memory_order_acquire));
  ASSERT_EQ(nrq_cancel_token_live_count(), baseline);
}

TEST(CancelTest, DestroyAfterCancellationWaitsForImmediateCallback) {
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  ASSERT_EQ(nrq_cancel_token_cancel(token), int32_t{1});
  BlockingCallbackContext state;
  std::thread registrar([&] {
    nrq_cancel_token_on_cancel(token, &blocking_callback, &state);
  });
  while (!state.started.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  std::atomic<bool> destroyed{false};
  std::thread destroyer([&] {
    nrq_cancel_token_destroy(token);
    destroyed.store(true, std::memory_order_release);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(25));
  ASSERT_TRUE(!destroyed.load(std::memory_order_acquire));
  state.release.store(true, std::memory_order_release);
  registrar.join();
  destroyer.join();
  ASSERT_TRUE(state.finished.load(std::memory_order_acquire));
  ASSERT_TRUE(destroyed.load(std::memory_order_acquire));
}

TEST(CancelTest, RuntimeShutdownWaitsForRunningCallback) {
  const int64_t baseline = nrq_cancel_token_live_count();
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  BlockingCallbackContext state;
  nrq_cancel_token_on_cancel(token, &blocking_callback, &state);
  std::thread canceller([&] { nrq_cancel_token_cancel(token); });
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
  canceller.join();
  shutdown_thread.join();
  ASSERT_TRUE(state.finished.load(std::memory_order_acquire));
  ASSERT_TRUE(shutdown_done.load(std::memory_order_acquire));
  ASSERT_EQ(nrq_cancel_token_live_count(), baseline);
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

namespace {
struct ContextCounts {
  std::atomic<int> calls{0};
  std::atomic<int> releases{0};
  std::atomic<int> observed{0};
  int value = 0;
  void* token = nullptr;
};

void context_callback(void* context) {
  auto* state = static_cast<ContextCounts*>(context);
  state->calls.fetch_add(1, std::memory_order_relaxed);
  state->observed.store(state->value, std::memory_order_relaxed);
}

void context_release(void* context) {
  static_cast<ContextCounts*>(context)->releases.fetch_add(
      1, std::memory_order_relaxed);
}

void release_cancels_token(void* context) {
  auto* state = static_cast<ContextCounts*>(context);
  state->releases.fetch_add(1, std::memory_order_relaxed);
  if (state->token != nullptr) nrq_cancel_token_cancel(state->token);
}
}  // namespace

TEST(CancelTest, BorrowedContextCallbackRunsWithContextAndClearDeregisters) {
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  ContextCounts counts;
  counts.value = 7;
  nrq_cancel_token_on_cancel_ctx(token, &context_callback, &counts);
  ASSERT_EQ(nrq_cancel_token_clear_on_cancel(token), int32_t{1});
  ASSERT_EQ(nrq_cancel_token_clear_on_cancel(token), int32_t{0});
  ASSERT_EQ(nrq_cancel_token_cancel(token), int32_t{1});
  ASSERT_EQ(counts.calls.load(), 0);

  // Re-registering and cancelling runs the callback with its borrowed context.
  nrq_cancel_token_on_cancel_ctx(token, &context_callback, &counts);
  // Token is already cancelled, so the new registration runs immediately.
  ASSERT_EQ(counts.calls.load(), 1);
  ASSERT_EQ(counts.observed.load(), 7);
  ASSERT_EQ(nrq_cancel_token_clear_on_cancel(token), int32_t{0});
  nrq_cancel_token_destroy(token);
}

TEST(CancelTest, OwnedContextReleasedOnDestroyWithoutCancel) {
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  ContextCounts counts;
  nrq_cancel_token_on_cancel_owned(token, &context_callback, &counts,
                                   &context_release);
  ASSERT_EQ(counts.releases.load(), 0);
  nrq_cancel_token_destroy(token);
  ASSERT_EQ(counts.calls.load(), 0);
  ASSERT_EQ(counts.releases.load(), 1);
}

TEST(CancelTest, OwnedContextReleasedAfterCallbackExactlyOnce) {
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  ContextCounts counts;
  counts.value = 11;
  nrq_cancel_token_on_cancel_owned(token, &context_callback, &counts,
                                   &context_release);
  ASSERT_EQ(nrq_cancel_token_cancel(token), int32_t{1});
  ASSERT_EQ(counts.calls.load(), 1);
  ASSERT_EQ(counts.observed.load(), 11);
  ASSERT_EQ(counts.releases.load(), 1);
  nrq_cancel_token_destroy(token);
  ASSERT_EQ(counts.releases.load(), 1);
}

TEST(CancelTest, OwnedContextRegisteredOnCancelledTokenRunsThenReleases) {
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  ASSERT_EQ(nrq_cancel_token_cancel(token), int32_t{1});
  ContextCounts counts;
  counts.value = 3;
  nrq_cancel_token_on_cancel_owned(token, &context_callback, &counts,
                                   &context_release);
  ASSERT_EQ(counts.calls.load(), 1);
  ASSERT_EQ(counts.observed.load(), 3);
  ASSERT_EQ(counts.releases.load(), 1);
  nrq_cancel_token_destroy(token);
  ASSERT_EQ(counts.releases.load(), 1);
}

TEST(CancelTest, ReplacedOwnedContextIsReleasedBeforeReplacementInstalls) {
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  ContextCounts old_context;
  ContextCounts new_context;
  new_context.value = 21;
  nrq_cancel_token_on_cancel_owned(token, &context_callback, &old_context,
                                   &context_release);
  nrq_cancel_token_on_cancel_owned(token, &context_callback, &new_context,
                                   &context_release);
  // The old owned context is released before the replacement registration call
  // returns, and before the callback ever runs.
  ASSERT_EQ(old_context.releases.load(), 1);
  ASSERT_EQ(old_context.calls.load(), 0);
  ASSERT_EQ(new_context.releases.load(), 0);
  ASSERT_EQ(nrq_cancel_token_cancel(token), int32_t{1});
  ASSERT_EQ(old_context.calls.load(), 0);
  ASSERT_EQ(new_context.calls.load(), 1);
  ASSERT_EQ(new_context.observed.load(), 21);
  ASSERT_EQ(new_context.releases.load(), 1);
  nrq_cancel_token_destroy(token);
  ASSERT_EQ(new_context.releases.load(), 1);
}

TEST(CancelTest, ReleaseDuringReplacementMayCancelAndRunsReplacementImmediately) {
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  ContextCounts old_context;
  old_context.token = token;
  ContextCounts new_context;
  new_context.value = 5;
  nrq_cancel_token_on_cancel_owned(token, &context_callback, &old_context,
                                   &release_cancels_token);
  // Replacing releases old_context; its release cancels the token, so the
  // replacement registration observes a cancelled token and runs immediately.
  nrq_cancel_token_on_cancel_ctx(token, &context_callback, &new_context);
  ASSERT_EQ(old_context.releases.load(), 1);
  ASSERT_EQ(new_context.calls.load(), 1);
  ASSERT_EQ(new_context.observed.load(), 5);
  nrq_cancel_token_destroy(token);
}

TEST(CancelTest, ClearOnCancelReleasesOwnedContext) {
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  ContextCounts counts;
  nrq_cancel_token_on_cancel_owned(token, &context_callback, &counts,
                                   &context_release);
  ASSERT_EQ(nrq_cancel_token_clear_on_cancel(token), int32_t{1});
  ASSERT_EQ(counts.releases.load(), 1);
  ASSERT_EQ(counts.calls.load(), 0);
  ASSERT_EQ(nrq_cancel_token_cancel(token), int32_t{1});
  ASSERT_EQ(counts.calls.load(), 0);
  nrq_cancel_token_destroy(token);
  ASSERT_EQ(counts.releases.load(), 1);
}

TEST(CancelTest, ClearOnCancelWaitsForCallbackRunningOnAnotherThread) {
  void* token = nrq_cancel_token_create();
  ASSERT_NE(token, nullptr);
  BlockingCallbackContext state;
  nrq_cancel_token_on_cancel_ctx(token, &blocking_callback, &state);
  std::thread canceller([&] { nrq_cancel_token_cancel(token); });
  while (!state.started.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  std::atomic<bool> cleared{false};
  std::atomic<int32_t> clear_result{-99};
  std::thread clearer([&] {
    clear_result.store(nrq_cancel_token_clear_on_cancel(token),
                       std::memory_order_release);
    cleared.store(true, std::memory_order_release);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(25));
  ASSERT_TRUE(!cleared.load(std::memory_order_acquire));
  state.release.store(true, std::memory_order_release);
  canceller.join();
  clearer.join();
  ASSERT_TRUE(cleared.load(std::memory_order_acquire));
  ASSERT_TRUE(state.finished.load(std::memory_order_acquire));
  ASSERT_EQ(clear_result.load(), int32_t{0});
  nrq_cancel_token_destroy(token);
}
