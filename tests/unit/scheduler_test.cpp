#include "test_harness.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <limits>
#include <thread>
#include <vector>

#include "nirqoba/runtime/scheduler.h"

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
extern "C" int64_t nrq_debug_scheduler_timer_count(void);
extern "C" int32_t nrq_debug_scheduler_cancelling_pending_tokens(void);
extern "C" int32_t nrq_debug_scheduler_timer_stopping(void);
extern "C" void nrq_debug_set_scheduler_timer_arm_hook(void (*hook)(void));
extern "C" void nrq_debug_set_scheduler_priority_hook(void (*hook)(void));
extern "C" void nrq_debug_set_task_group_wait_hook(void (*hook)(void));
extern "C" void nrq_debug_set_scheduler_init_hook(void (*hook)(void));
#endif

namespace {

bool wait_for_active_at_most(int64_t baseline);

struct AddFrame {
  int64_t a;
  int64_t b;
};

int64_t add_step(void* raw) {
  auto* frame = static_cast<AddFrame*>(raw);
  nrq_task_set_current_result(frame->a + frame->b);
  return NRQ_TASK_STEP_COMPLETED;
}

struct ChainFrame {
  int64_t state;
  int64_t input;
  int64_t accum;
  void* child;
};

int64_t chain_step(void* raw) {
  auto* frame = static_cast<ChainFrame*>(raw);
  if (frame->state == 0) {
    AddFrame af{frame->input, 10};
    frame->child = nrq_task_spawn(&af, sizeof(af), &add_step, NRQ_TASK_POOL_CPU);
    if (nrq_task_suspend_on(frame->child) != 0) {
      frame->state = 1;
      return nrq_task_poll_step_status();
    }
    frame->state = 1;
  }
  if (frame->state == 1) {
    if (nrq_task_check_cancel() != 0) {
      nrq_task_cancel(frame->child);
      nrq_task_release(frame->child);
      frame->child = nullptr;
      return nrq_task_poll_step_status();
    }
    frame->accum = nrq_task_extract_result(frame->child);
    nrq_task_release(frame->child);
    frame->child = nrq_task_io_work(15, frame->accum * 2);
    if (nrq_task_suspend_on(frame->child) != 0) {
      frame->state = 2;
      return nrq_task_poll_step_status();
    }
    frame->state = 2;
  }
  if (frame->state == 2) {
    if (nrq_task_check_cancel() != 0) {
      nrq_task_cancel(frame->child);
      nrq_task_release(frame->child);
      frame->child = nullptr;
      return nrq_task_poll_step_status();
    }
    int64_t io_val = nrq_task_extract_result(frame->child);
    nrq_task_release(frame->child);
    frame->child = nullptr;
    nrq_task_set_current_result(io_val + 1);
    return NRQ_TASK_STEP_COMPLETED;
  }
  return NRQ_TASK_STEP_COMPLETED;
}

struct SleepAndCountFrame {
  int64_t state;
  int64_t delay_ms;
  void* timer;
  std::atomic<int64_t>* completed;
  std::atomic<int64_t>* cancelled;
};

int64_t sleep_and_count_step(void* raw) {
  auto* frame = static_cast<SleepAndCountFrame*>(raw);
  if (frame->state == 0) {
    frame->timer = nrq_task_sleep(frame->delay_ms);
    if (nrq_task_suspend_on(frame->timer) != 0) {
      frame->state = 1;
      return nrq_task_poll_step_status();
    }
    frame->state = 1;
  }
  if (frame->state == 1) {
    if (nrq_task_check_cancel() != 0) {
      nrq_task_cancel(frame->timer);
      nrq_task_release(frame->timer);
      frame->timer = nullptr;
      if (frame->cancelled != nullptr) {
        frame->cancelled->fetch_add(1, std::memory_order_relaxed);
      }
      return nrq_task_poll_step_status();
    }
    nrq_task_release(frame->timer);
    frame->timer = nullptr;
    if (frame->completed != nullptr) {
      frame->completed->fetch_add(1, std::memory_order_relaxed);
    }
    nrq_task_set_current_result(1);
    return NRQ_TASK_STEP_COMPLETED;
  }
  return NRQ_TASK_STEP_COMPLETED;
}

struct FailAfterDelayFrame {
  int64_t state;
  int64_t delay_ms;
  int64_t error_code;
  void* timer;
};

int64_t fail_after_delay_step(void* raw) {
  auto* frame = static_cast<FailAfterDelayFrame*>(raw);
  if (frame->state == 0) {
    frame->timer = nrq_task_sleep(frame->delay_ms);
    if (nrq_task_suspend_on(frame->timer) != 0) {
      frame->state = 1;
      return nrq_task_poll_step_status();
    }
    frame->state = 1;
  }
  if (frame->state == 1) {
    nrq_task_cancel(frame->timer);
    nrq_task_release(frame->timer);
    frame->timer = nullptr;
    nrq_task_fail_current(frame->error_code);
    return nrq_task_poll_step_status();
  }
  return NRQ_TASK_STEP_COMPLETED;
}

struct YieldStepsFrame {
  int64_t step;
  int64_t target;
  int64_t sum;
};

int64_t yield_steps_step(void* raw) {
  auto* frame = static_cast<YieldStepsFrame*>(raw);
  while (frame->step < frame->target) {
    frame->sum += frame->step + 1;
    frame->step += 1;
    if (nrq_task_suspend_on(nullptr) != 0) {
      return nrq_task_poll_step_status();
    }
  }
  nrq_task_set_current_result(frame->sum);
  return NRQ_TASK_STEP_COMPLETED;
}

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
struct SchedulerInitHookState {
  std::atomic<bool> entered{false};
  std::atomic<bool> release{false};
};

std::atomic<SchedulerInitHookState*> g_scheduler_init_hook_state{nullptr};

void blocking_scheduler_init_hook() {
  auto* state = g_scheduler_init_hook_state.load(std::memory_order_acquire);
  if (state == nullptr) return;
  state->entered.store(true, std::memory_order_release);
  while (!state->release.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
}
#endif

}  // namespace

TEST(SchedulerTest, SynchronousIsolationBeforeUse) {
  nrq_scheduler_shutdown();
  ASSERT_EQ(nrq_scheduler_is_initialized(), int64_t{0});
  ASSERT_EQ(nrq_scheduler_active_task_count(), int64_t{0});
  // Calling shutdown when uninitialized is a safe zero-cost no-op.
  nrq_scheduler_shutdown();
  ASSERT_EQ(nrq_scheduler_is_initialized(), int64_t{0});
}

TEST(SchedulerTest, ConfigurePoolsAndLazyInit) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 3);
  ASSERT_EQ(nrq_scheduler_is_initialized(), int64_t{0});

  AddFrame f{19, 23};
  void* h = nrq_task_spawn(&f, sizeof(f), &add_step, NRQ_TASK_POOL_CPU);
  ASSERT_NE(h, nullptr);
  ASSERT_EQ(nrq_scheduler_is_initialized(), int64_t{1});
  ASSERT_EQ(nrq_scheduler_cpu_worker_count(), int64_t{2});
  ASSERT_EQ(nrq_scheduler_io_worker_count(), int64_t{3});

  int64_t result = nrq_task_await_sync(h);
  ASSERT_EQ(result, int64_t{42});
  ASSERT_EQ(nrq_task_status(h), int64_t{NRQ_TASK_STATUS_COMPLETED});
  nrq_task_release(h);

  ASSERT_EQ(nrq_scheduler_active_task_count(), int64_t{0});
  nrq_scheduler_shutdown();
  ASSERT_EQ(nrq_scheduler_is_initialized(), int64_t{0});
}

TEST(SchedulerTest, MultiStepSuspendAndResumeWithoutBlocking) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 2);

  ChainFrame f{0, 5, 0, nullptr};
  void* h = nrq_task_spawn(&f, sizeof(f), &chain_step, NRQ_TASK_POOL_CPU);
  ASSERT_NE(h, nullptr);
  // (5 + 10) * 2 + 1 = 31
  ASSERT_EQ(nrq_task_await_sync(h), int64_t{31});
  ASSERT_EQ(nrq_task_status(h), int64_t{NRQ_TASK_STATUS_COMPLETED});
  nrq_task_release(h);
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, AsyncIoDoesNotBlockCpuWorkers) {
  nrq_scheduler_shutdown();
  // Intentionally constrain to 2 CPU workers and 2 I/O workers, then run 30
  // concurrent 40ms timers. If timers blocked workers, 30 * 40ms / 2 = 600ms+.
  // With the non-blocking timer reactor, all 30 complete concurrently in ~40-150ms.
  nrq_scheduler_configure(2, 2);

  std::atomic<int64_t> completed{0};
  auto start = std::chrono::steady_clock::now();
  void* scope = nrq_scope_enter();
  std::vector<void*> handles;
  handles.reserve(30);
  for (int i = 0; i < 30; ++i) {
    SleepAndCountFrame f{0, 40, nullptr, &completed, nullptr};
    handles.push_back(
        nrq_task_spawn(&f, sizeof(f), &sleep_and_count_step, NRQ_TASK_POOL_CPU));
  }
  nrq_scope_exit(scope);
  auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - start)
                        .count();

  for (void* h : handles) {
    ASSERT_EQ(nrq_task_status(h), int64_t{NRQ_TASK_STATUS_COMPLETED});
    nrq_task_release(h);
  }
  ASSERT_EQ(completed.load(), int64_t{30});
  ASSERT_TRUE(elapsed_ms < 500);
  ASSERT_EQ(nrq_scheduler_active_task_count(), int64_t{0});
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, ScopeWaitsForUnawaitedChildren) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 2);

  std::atomic<int64_t> completed{0};
  void* scope = nrq_scope_enter();
  for (int i = 0; i < 12; ++i) {
    SleepAndCountFrame f{0, 20, nullptr, &completed, nullptr};
    void* h =
        nrq_task_spawn(&f, sizeof(f), &sleep_and_count_step, NRQ_TASK_POOL_IO);
    // Intentionally release handle immediately without awaiting; scope must
    // still hold ownership until child completion.
    nrq_task_release(h);
  }
  nrq_scope_exit(scope);

  ASSERT_EQ(completed.load(), int64_t{12});
  ASSERT_EQ(nrq_scope_last_error(), int64_t{0});
  ASSERT_EQ(nrq_scheduler_active_task_count(), int64_t{0});
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, ChildFailureCancelsSiblingsAndPropagatesError) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 2);

  std::atomic<int64_t> completed{0};
  std::atomic<int64_t> cancelled{0};
  auto start = std::chrono::steady_clock::now();

  void* scope = nrq_scope_enter();
  SleepAndCountFrame slow_sibling{0, 5000, nullptr, &completed, &cancelled};
  void* h_slow1 = nrq_task_spawn(&slow_sibling, sizeof(slow_sibling),
                                 &sleep_and_count_step, NRQ_TASK_POOL_CPU);
  void* h_slow2 = nrq_task_spawn(&slow_sibling, sizeof(slow_sibling),
                                 &sleep_and_count_step, NRQ_TASK_POOL_IO);

  FailAfterDelayFrame failing{0, 20, 77, nullptr};
  void* h_fail = nrq_task_spawn(&failing, sizeof(failing),
                                &fail_after_delay_step, NRQ_TASK_POOL_CPU);

  nrq_scope_exit(scope);
  auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now() - start)
                        .count();

  ASSERT_EQ(nrq_scope_last_error(), int64_t{77});
  ASSERT_EQ(nrq_task_status(h_fail), int64_t{NRQ_TASK_STATUS_FAILED});
  ASSERT_EQ(nrq_task_error_code(h_fail), int64_t{77});
  ASSERT_EQ(nrq_task_status(h_slow1), int64_t{NRQ_TASK_STATUS_CANCELLED});
  ASSERT_EQ(nrq_task_status(h_slow2), int64_t{NRQ_TASK_STATUS_CANCELLED});
  ASSERT_EQ(completed.load(), int64_t{0});
  ASSERT_EQ(cancelled.load(), int64_t{2});
  // Must cancel promptly instead of waiting 5 seconds for slow siblings.
  ASSERT_TRUE(elapsed_ms < 2000);

  nrq_task_release(h_slow1);
  nrq_task_release(h_slow2);
  nrq_task_release(h_fail);
  ASSERT_EQ(nrq_scheduler_active_task_count(), int64_t{0});
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, ExplicitTaskCancelWakesSuspendedTask) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 2);

  std::atomic<int64_t> completed{0};
  std::atomic<int64_t> cancelled{0};
  SleepAndCountFrame slow{0, 5000, nullptr, &completed, &cancelled};
  void* h = nrq_task_spawn(&slow, sizeof(slow), &sleep_and_count_step,
                           NRQ_TASK_POOL_CPU);
  nrq_task_cancel(h);
  (void)nrq_task_await_sync(h);
  ASSERT_EQ(nrq_task_status(h), int64_t{NRQ_TASK_STATUS_CANCELLED});
  ASSERT_EQ(completed.load(), int64_t{0});
  nrq_task_release(h);
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, StressThousandsOfLightweightTasks) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(4, 2);

  constexpr int64_t kCount = 4000;
  std::vector<void*> handles;
  handles.reserve(kCount);

  void* scope = nrq_scope_enter();
  for (int64_t i = 0; i < kCount; ++i) {
    YieldStepsFrame f{0, 4, 0};
    handles.push_back(
        nrq_task_spawn(&f, sizeof(f), &yield_steps_step,
                       (i % 2 == 0) ? NRQ_TASK_POOL_CPU : NRQ_TASK_POOL_IO));
  }
  nrq_scope_exit(scope);

  int64_t total = 0;
  for (void* h : handles) {
    total += nrq_task_await_sync(h);
    nrq_task_release(h);
  }
  // Each task sums 1+2+3+4 = 10.
  ASSERT_EQ(total, kCount * 10);
  ASSERT_EQ(nrq_scheduler_active_task_count(), int64_t{0});
  ASSERT_TRUE(nrq_scheduler_completed_count() >= kCount);
  nrq_scheduler_shutdown();
}

struct MultiWaitFrame {
  void* first;
  void* second;
  int64_t state;
  int32_t all_mode;
};

int64_t multi_wait_step(void* raw) {
  auto* frame = static_cast<MultiWaitFrame*>(raw);
  if (frame->state == 0) {
    void* handles[2] = {frame->first, frame->second};
    const int32_t suspended = frame->all_mode != 0
                                  ? nrq_task_suspend_all(handles, 2)
                                  : nrq_task_suspend_any(handles, 2);
    if (suspended != 0) {
      frame->state = 1;
      return nrq_task_poll_step_status();
    }
    frame->state = 1;
  }
  nrq_task_set_current_result(1);
  return NRQ_TASK_STEP_COMPLETED;
}

TEST(SchedulerTest, WaitAnyResumesWhenOneHandleResolves) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 1);

  void* first = nrq_task_pending();
  void* second = nrq_task_pending();
  MultiWaitFrame frame{first, second, 0, 0};
  void* waiter = nrq_task_spawn(&frame, sizeof(frame), &multi_wait_step,
                                NRQ_TASK_POOL_CPU);
  // Give the waiter time to park on both handles before one resolves.
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  ASSERT_EQ(nrq_task_status(waiter), int64_t{NRQ_TASK_STATUS_ACTIVE});

  nrq_task_resolve(second, 7);
  ASSERT_EQ(nrq_task_await_sync(waiter), int64_t{1});
  ASSERT_EQ(nrq_task_status(waiter), int64_t{NRQ_TASK_STATUS_COMPLETED});

  nrq_task_release(waiter);
  // The wait detached from this handle when the other one won; releasing it
  // must not resume the waiter a second time.
  nrq_task_release(first);
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, WaitAllResumesOnlyAfterEveryHandleResolves) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 1);

  void* first = nrq_task_pending();
  void* second = nrq_task_pending();
  MultiWaitFrame frame{first, second, 0, 1};
  void* waiter = nrq_task_spawn(&frame, sizeof(frame), &multi_wait_step,
                                NRQ_TASK_POOL_CPU);
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  ASSERT_EQ(nrq_task_status(waiter), int64_t{NRQ_TASK_STATUS_ACTIVE});

  nrq_task_resolve(first, 3);
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  // One of two is not enough: the waiter must still be parked.
  ASSERT_EQ(nrq_task_status(waiter), int64_t{NRQ_TASK_STATUS_ACTIVE});

  nrq_task_resolve(second, 4);
  ASSERT_EQ(nrq_task_await_sync(waiter), int64_t{1});
  ASSERT_EQ(nrq_task_status(waiter), int64_t{NRQ_TASK_STATUS_COMPLETED});

  nrq_task_release(waiter);
  nrq_scheduler_shutdown();
}

namespace {

struct RegisteredWaitFrame {
  void* handles[2];
  int32_t any_mode;
  std::atomic<bool>* entered;
  std::atomic<int64_t>* observed_index;
  int64_t state;
};

int64_t registered_wait_step(void* raw) {
  auto* frame = static_cast<RegisteredWaitFrame*>(raw);
  if (frame->state == 0) {
    const int32_t suspended = frame->any_mode != 0
                                  ? nrq_task_suspend_any(frame->handles, 2)
                                  : nrq_task_suspend_all(frame->handles, 2);
    frame->entered->store(true, std::memory_order_release);
    if (suspended != 0) {
      frame->state = 1;
      return nrq_task_poll_step_status();
    }
    frame->state = 1;
  }
  frame->observed_index->store(nrq_task_wait_index(), std::memory_order_release);
  nrq_task_set_current_result(1);
  return NRQ_TASK_STEP_COMPLETED;
}

void wait_for_entered(const std::atomic<bool>& entered) {
  while (!entered.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
}

}  // namespace

TEST(SchedulerTest, WaitAllDropsHandleReleasedBeforeItResolves) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 1);

  void* first = nrq_task_pending();
  void* second = nrq_task_pending();
  std::atomic<bool> entered{false};
  std::atomic<int64_t> observed{-99};
  RegisteredWaitFrame frame{{first, second}, 0, &entered, &observed, 0};
  void* waiter = nrq_task_spawn(&frame, sizeof(frame), &registered_wait_step,
                                NRQ_TASK_POOL_CPU);
  wait_for_entered(entered);

  // Release the first handle before it resolves: it is dropped from the
  // wait-all, and its later resolution must not satisfy the waiter.
  nrq_task_release(first);
  nrq_task_try_resolve(first, 3);
  ASSERT_EQ(nrq_task_status(waiter), int64_t{NRQ_TASK_STATUS_ACTIVE});

  nrq_task_try_resolve(second, 4);
  ASSERT_EQ(nrq_task_await_sync(waiter), int64_t{1});
  ASSERT_EQ(nrq_task_status(waiter), int64_t{NRQ_TASK_STATUS_COMPLETED});
  ASSERT_EQ(observed.load(std::memory_order_acquire), int64_t{-1});

  nrq_task_release(waiter);
  nrq_task_release(second);
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, WaitAnyDropsHandleReleasedBeforeItResolves) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 1);

  void* first = nrq_task_pending();
  void* second = nrq_task_pending();
  std::atomic<bool> entered{false};
  std::atomic<int64_t> observed{-99};
  RegisteredWaitFrame frame{{first, second}, 1, &entered, &observed, 0};
  void* waiter = nrq_task_spawn(&frame, sizeof(frame), &registered_wait_step,
                                NRQ_TASK_POOL_CPU);
  wait_for_entered(entered);

  // The first handle was released before it resolved, so its later resolution
  // must be ignored. The second handle is the only eligible winner.
  nrq_task_release(first);
  nrq_task_try_resolve(first, 7);
  nrq_task_try_resolve(second, 9);
  ASSERT_EQ(nrq_task_await_sync(waiter), int64_t{1});
  ASSERT_EQ(nrq_task_status(waiter), int64_t{NRQ_TASK_STATUS_COMPLETED});
  ASSERT_EQ(observed.load(std::memory_order_acquire), int64_t{1});

  nrq_task_release(waiter);
  nrq_task_release(second);
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, WaitAnyReleasingEveryHandleWakesTheWaiter) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 1);

  void* first = nrq_task_pending();
  void* second = nrq_task_pending();
  std::atomic<bool> entered{false};
  std::atomic<int64_t> observed{-99};
  RegisteredWaitFrame frame{{first, second}, 1, &entered, &observed, 0};
  void* waiter = nrq_task_spawn(&frame, sizeof(frame), &registered_wait_step,
                                NRQ_TASK_POOL_CPU);
  wait_for_entered(entered);

  nrq_task_release(first);
  nrq_task_release(second);
  bool finished = false;
  for (int attempt = 0; attempt < 2000; ++attempt) {
    if (nrq_task_status(waiter) != NRQ_TASK_STATUS_ACTIVE) {
      finished = true;
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  ASSERT_TRUE(finished);
  ASSERT_EQ(nrq_task_status(waiter), int64_t{NRQ_TASK_STATUS_COMPLETED});
  ASSERT_EQ(observed.load(std::memory_order_acquire), int64_t{-1});

  // The resolver references can still be consumed after the handles were
  // released; they must find no waiters left to wake.
  nrq_task_try_resolve(first, 1);
  nrq_task_try_resolve(second, 2);
  nrq_task_release(waiter);
  nrq_scheduler_shutdown();
}

int64_t multi_wait_fixed_step(void* raw) {
  auto* frame = static_cast<MultiWaitFrame*>(raw);
  if (frame->state == 0) {
    const int32_t suspended =
        frame->all_mode != 0
            ? nrq_task_suspend_many_all(frame->first, frame->second, nullptr,
                                        nullptr, 2)
            : nrq_task_suspend_many_any(frame->first, frame->second, nullptr,
                                        nullptr, 2);
    if (suspended != 0) {
      frame->state = 1;
      return nrq_task_poll_step_status();
    }
    frame->state = 1;
  }
  nrq_task_set_current_result(1);
  return NRQ_TASK_STEP_COMPLETED;
}

static std::atomic<int> g_frame_drops{0};

void count_frame_drop(void* raw) {
  (void)raw;
  // The walk can run on a worker thread, not just the one that released the last
  // reference, so the count is published atomically.
  g_frame_drops.fetch_add(1, std::memory_order_release);
}

int64_t count_drop_step(void* raw) {
  auto* frame = static_cast<int64_t*>(raw);
  nrq_task_set_current_result(*frame);
  return NRQ_TASK_STEP_COMPLETED;
}

TEST(SchedulerTest, FrameDropWalkRunsBeforeCompletionIsObserved) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);

  g_frame_drops.store(0, std::memory_order_relaxed);
  int64_t state = 7;
  void* handle = nrq_task_spawn_owning(&state, sizeof(state), &count_drop_step,
                                       &count_frame_drop, NRQ_TASK_POOL_CPU);
  ASSERT_EQ(nrq_task_await_sync(handle), int64_t{7});
  // The owning-state teardown runs before the terminal state is published, so
  // a waiter never observes completion while owned frame state is still live.
  ASSERT_EQ(g_frame_drops.load(std::memory_order_acquire), 1);

  nrq_task_release(handle);
  ASSERT_EQ(g_frame_drops.load(std::memory_order_acquire), 1);
  nrq_scheduler_shutdown();
}

namespace {

struct ScopedOwnedSleepFrame {
  int64_t state;
  int64_t delay_ms;
  void* timer;
  std::atomic<int64_t>* drops;
};

void scoped_owned_drop(void* raw) {
  auto* frame = static_cast<ScopedOwnedSleepFrame*>(raw);
  if (frame->drops != nullptr) {
    frame->drops->fetch_add(1, std::memory_order_acq_rel);
  }
}

int64_t scoped_owned_sleep_step(void* raw) {
  auto* frame = static_cast<ScopedOwnedSleepFrame*>(raw);
  if (frame->state == 0) {
    frame->timer = nrq_task_sleep(frame->delay_ms);
    if (nrq_task_suspend_on(frame->timer) != 0) {
      frame->state = 1;
      return nrq_task_poll_step_status();
    }
    frame->state = 1;
  }
  if (frame->state == 1) {
    if (nrq_task_check_cancel() != 0) {
      nrq_task_cancel(frame->timer);
      nrq_task_release(frame->timer);
      frame->timer = nullptr;
      return nrq_task_poll_step_status();
    }
    nrq_task_cancel(frame->timer);
    nrq_task_release(frame->timer);
    frame->timer = nullptr;
    nrq_task_set_current_result(1);
    return NRQ_TASK_STEP_COMPLETED;
  }
  return NRQ_TASK_STEP_COMPLETED;
}

}  // namespace

TEST(SchedulerTest, ScopeExitWaitsForOwnedFrameTeardownAfterCancel) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 1);

  constexpr int kRounds = 60;
  std::atomic<int64_t> drops{0};
  for (int round = 0; round < kRounds; ++round) {
    void* scope = nrq_scope_enter();
    ScopedOwnedSleepFrame frame{0, 5000, nullptr, &drops};
    void* handle = nrq_task_spawn_owning(
        &frame, sizeof(frame), &scoped_owned_sleep_step, &scoped_owned_drop,
        NRQ_TASK_POOL_CPU);
    ASSERT_NE(handle, nullptr);
    nrq_task_cancel(handle);
    nrq_task_release(handle);
    nrq_scope_cancel_current();
    nrq_scope_exit(scope);
    // Every cancelled child's frame drop must have run before the scope wait
    // returned, not merely before the worker drops its queue reference.
    ASSERT_EQ(drops.load(std::memory_order_acquire), int64_t{round + 1});
  }
  nrq_scheduler_shutdown();
}

namespace {

struct RegistrationRaceFrame {
  void* handles[4];
  int64_t count;
  std::atomic<bool>* go;
  int64_t state;
  std::atomic<int64_t>* reported_index;
};

int64_t registration_race_step(void* raw) {
  auto* frame = static_cast<RegistrationRaceFrame*>(raw);
  if (frame->state == 0) {
    while (!frame->go->load(std::memory_order_acquire)) {
      std::this_thread::yield();
    }
    const int32_t suspended = nrq_task_suspend_many_any(
        frame->handles[0], frame->handles[1], frame->handles[2],
        frame->handles[3], frame->count);
    if (suspended != 0) {
      frame->state = 1;
      return nrq_task_poll_step_status();
    }
    frame->state = 2;
  }
  if (frame->state == 1) {
    frame->state = 2;
  }
  frame->reported_index->store(nrq_task_wait_index(), std::memory_order_release);
  nrq_task_set_current_result(1);
  return NRQ_TASK_STEP_COMPLETED;
}

}  // namespace

TEST(SchedulerTest, WaitAnyHandleFinishingDuringRegistrationReportsWinner) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 1);

  constexpr int kRounds = 120;
  for (int round = 0; round < kRounds; ++round) {
    void* handles[4] = {nrq_task_pending(), nrq_task_pending(),
                        nrq_task_pending(), nrq_task_pending()};
    std::atomic<bool> go{false};
    std::atomic<int64_t> reported{-1};
    RegistrationRaceFrame frame{{handles[0], handles[1], handles[2], handles[3]},
                                4, &go, 0, &reported};
    void* waiter = nrq_task_spawn(&frame, sizeof(frame),
                                  &registration_race_step, NRQ_TASK_POOL_CPU);
    go.store(true, std::memory_order_release);
    // Race a completion against the waiter's registration loop. If it wins
    // mid-loop the waiter must still detach every registration cleanly and
    // report the completed handle's argument index.
    nrq_task_try_resolve(handles[0], 1);
    ASSERT_EQ(nrq_task_await_sync(waiter), int64_t{1});
    ASSERT_EQ(nrq_task_status(waiter), int64_t{NRQ_TASK_STATUS_COMPLETED});
    const int64_t index = reported.load(std::memory_order_acquire);
    ASSERT_TRUE(index >= 0 && index < 4);
    nrq_task_release(waiter);

    // Resolve the remaining handles so no registration or resolver reference is
    // left behind when this iteration tears down.
    for (int i = 1; i < 4; ++i) nrq_task_try_resolve(handles[i], 1);
    for (void* handle : handles) nrq_task_release(handle);
  }
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, NestedTaskGroupsShareMembersAndCancelIndependently) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 2);
  const int64_t baseline = nrq_scheduler_active_task_count();

  void* outer = nrq_task_group_create();
  void* inner = nrq_task_group_create();
  ASSERT_NE(outer, nullptr);
  ASSERT_NE(inner, nullptr);

  std::vector<void*> handles;
  for (int i = 0; i < 8; ++i) {
    // The first four are long sleepers cancelled through the inner group; the
    // rest finish quickly and keep the outer group pending on its own.
    SleepAndCountFrame frame{0, i < 4 ? 5000 : 20, nullptr, nullptr, nullptr};
    void* handle = nrq_task_spawn(&frame, sizeof(frame), &sleep_and_count_step,
                                  NRQ_TASK_POOL_IO);
    ASSERT_NE(handle, nullptr);
    ASSERT_EQ(nrq_task_group_add(outer, handle), int32_t{1});
    if (i < 4) ASSERT_EQ(nrq_task_group_add(inner, handle), int32_t{1});
    handles.push_back(handle);
  }
  ASSERT_EQ(nrq_task_group_count(outer), int64_t{8});
  ASSERT_EQ(nrq_task_group_count(inner), int64_t{4});

  const auto start = std::chrono::steady_clock::now();
  nrq_task_group_cancel(inner);
  ASSERT_EQ(nrq_task_group_wait(inner), int32_t{0});
  ASSERT_EQ(nrq_task_group_count(inner), int64_t{0});
  // Cancelling the inner group must not prematurely complete the outer one:
  // its remaining fast members still have to finish.
  ASSERT_EQ(nrq_task_group_wait(outer), int32_t{0});
  const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - start)
                           .count();
  ASSERT_TRUE(elapsed < 2000);
  ASSERT_EQ(nrq_task_group_count(outer), int64_t{0});

  for (int i = 0; i < 8; ++i) {
    ASSERT_EQ(nrq_task_status(handles[i]),
              i < 4 ? int64_t{NRQ_TASK_STATUS_CANCELLED}
                    : int64_t{NRQ_TASK_STATUS_COMPLETED});
    nrq_task_release(handles[i]);
  }
  ASSERT_TRUE(wait_for_active_at_most(baseline));
  nrq_task_group_destroy(inner);
  nrq_task_group_destroy(outer);
  nrq_scheduler_shutdown();
}

namespace {

struct GroupWaitHookState {
  std::atomic<bool> entered{false};
  std::atomic<bool> release{false};
};

std::atomic<GroupWaitHookState*> g_group_wait_hook_state{nullptr};

void blocking_group_wait_hook() {
  auto* state = g_group_wait_hook_state.load(std::memory_order_acquire);
  if (state == nullptr) return;
  state->entered.store(true, std::memory_order_release);
  while (!state->release.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
}

}  // namespace

TEST(SchedulerTest, GroupDestroyWaitsForConcurrentWaiterToLeave) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);

  void* group = nrq_task_group_create();
  ASSERT_NE(group, nullptr);
  GroupWaitHookState state;
  g_group_wait_hook_state.store(&state, std::memory_order_release);
  nrq_debug_set_task_group_wait_hook(&blocking_group_wait_hook);

  std::thread waiter([group] { nrq_task_group_wait(group); });
  while (!state.entered.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }

  std::atomic<bool> destroy_done{false};
  std::thread destroyer([&] {
    nrq_task_group_destroy(group);
    destroy_done.store(true, std::memory_order_release);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(25));
  // The waiter is still inside group.wait, so destroy must not release the
  // group out from under it.
  ASSERT_FALSE(destroy_done.load(std::memory_order_acquire));

  state.release.store(true, std::memory_order_release);
  waiter.join();
  destroyer.join();
  ASSERT_TRUE(destroy_done.load(std::memory_order_acquire));
  g_group_wait_hook_state.store(nullptr, std::memory_order_release);
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, RepeatedSchedulerShutdownAndRestart) {
  const int64_t baseline = nrq_scheduler_active_task_count();
  for (int round = 0; round < 10; ++round) {
    nrq_scheduler_shutdown();
    nrq_scheduler_configure(round % 2 == 0 ? 2 : 4, round % 3 == 0 ? 1 : 2);

    std::vector<void*> handles;
    void* scope = nrq_scope_enter();
    for (int i = 0; i < 24; ++i) {
      YieldStepsFrame frame{0, 3, 0};
      handles.push_back(nrq_task_spawn(
          &frame, sizeof(frame), &yield_steps_step,
          (i % 2 == 0) ? NRQ_TASK_POOL_CPU : NRQ_TASK_POOL_IO));
    }
    nrq_scope_exit(scope);
    for (void* handle : handles) {
      // Each task sums 1+2+3 = 6.
      ASSERT_EQ(nrq_task_await_sync(handle), int64_t{6});
      nrq_task_release(handle);
    }
    nrq_scheduler_shutdown();
    ASSERT_EQ(nrq_scheduler_is_initialized(), int64_t{0});
    ASSERT_TRUE(wait_for_active_at_most(baseline));
  }
}

TEST(SchedulerTest, RepeatedShutdownWithOutstandingTimersAndPendingTokensLeavesNoResidue) {
  constexpr int kRounds = 12;
  nrq_scheduler_shutdown();
  for (int round = 0; round < kRounds; ++round) {
    nrq_scheduler_configure(round % 2 == 0 ? 2 : 3, round % 3 == 0 ? 1 : 0);

    std::vector<void*> timers;
    for (int i = 0; i < 32; ++i) {
      void* timer = nrq_task_sleep(3600000 + i);
      ASSERT_NE(timer, nullptr);
      timers.push_back(timer);
    }
    std::vector<void*> tokens;
    for (int i = 0; i < 16; ++i) {
      void* token = nrq_task_pending();
      ASSERT_NE(token, nullptr);
      tokens.push_back(token);
    }
    std::vector<YieldStepsFrame> frames(8);
    std::vector<void*> tasks;
    for (int i = 0; i < 8; ++i) {
      frames[i] = YieldStepsFrame{0, 4, 0};
      void* task = nrq_task_spawn(&frames[i], sizeof(YieldStepsFrame),
                                  &yield_steps_step,
                                  (i % 2 == 0) ? NRQ_TASK_POOL_CPU
                                               : NRQ_TASK_POOL_IO);
      ASSERT_NE(task, nullptr);
      tasks.push_back(task);
    }

    // Retire half of the timers and pending tokens before shutdown, then let
    // shutdown cancel everything that is still outstanding.
    for (std::size_t i = 0; i < timers.size(); i += 2) {
      nrq_task_cancel(timers[i]);
      ASSERT_EQ(nrq_task_status(timers[i]), int64_t{NRQ_TASK_STATUS_CANCELLED});
      nrq_task_release(timers[i]);
      timers[i] = nullptr;
    }
    for (std::size_t i = 0; i < tokens.size(); i += 2) {
      nrq_task_cancel(tokens[i]);
      ASSERT_EQ(nrq_task_status(tokens[i]), int64_t{NRQ_TASK_STATUS_CANCELLED});
      nrq_task_resolve_cancelled(tokens[i]);
      nrq_task_release(tokens[i]);
      tokens[i] = nullptr;
    }

    nrq_scheduler_shutdown();
    for (void* handle : tasks) {
      nrq_task_await_sync(handle);
      const int64_t status = nrq_task_status(handle);
      ASSERT_TRUE(status == NRQ_TASK_STATUS_COMPLETED ||
                  status == NRQ_TASK_STATUS_CANCELLED);
      nrq_task_release(handle);
    }
    for (void* timer : timers) {
      if (timer == nullptr) continue;
      ASSERT_EQ(nrq_task_status(timer), int64_t{NRQ_TASK_STATUS_CANCELLED});
      ASSERT_EQ(nrq_task_await_sync(timer), int64_t{0});
      nrq_task_release(timer);
    }
    for (void* token : tokens) {
      if (token == nullptr) continue;
      ASSERT_EQ(nrq_task_status(token), int64_t{NRQ_TASK_STATUS_CANCELLED});
      nrq_task_resolve_cancelled(token);
      nrq_task_release(token);
    }
    ASSERT_EQ(nrq_scheduler_active_task_count(), int64_t{0});
#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
    ASSERT_EQ(nrq_debug_scheduler_timer_count(), int64_t{0});
#endif
  }
  nrq_scheduler_shutdown();
}

namespace {

struct BlockerFrame {
  std::atomic<bool>* started;
  std::atomic<bool>* release;
};

int64_t blocker_step(void* raw) {
  auto* frame = static_cast<BlockerFrame*>(raw);
  frame->started->store(true, std::memory_order_release);
  while (!frame->release->load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  nrq_task_set_current_result(0);
  return NRQ_TASK_STEP_COMPLETED;
}

struct OrderLog {
  std::atomic<int64_t> next{0};
  std::atomic<int64_t> ids[16];
};

struct PriorityOrderFrame {
  OrderLog* log;
  int64_t id;
};

int64_t priority_order_step(void* raw) {
  auto* frame = static_cast<PriorityOrderFrame*>(raw);
  const int64_t slot = frame->log->next.fetch_add(1, std::memory_order_acq_rel);
  frame->log->ids[slot].store(frame->id, std::memory_order_release);
  nrq_task_set_current_result(frame->id);
  return NRQ_TASK_STEP_COMPLETED;
}

}  // namespace

TEST(SchedulerTest, PriorityLanesPreventLowPriorityStarvationOfHigherLanes) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);

  std::atomic<bool> started{false};
  std::atomic<bool> release{false};
  BlockerFrame blocker{&started, &release};
  void* blocker_handle = nrq_task_spawn(&blocker, sizeof(blocker),
                                        &blocker_step, NRQ_TASK_POOL_CPU);
  ASSERT_NE(blocker_handle, nullptr);
  // Yield-only waits can expire before a preempted worker starts under load.
  // Use a wall-clock deadline, and if it expires still release and drain the
  // blocker so this test cannot leave a spinning task for the next one.
  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::seconds(10);
  while (!started.load(std::memory_order_acquire) &&
         std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(std::chrono::microseconds(100));
  }
  const bool blocker_started = started.load(std::memory_order_acquire);
  if (!blocker_started) {
    release.store(true, std::memory_order_release);
    (void)nrq_task_await_sync(blocker_handle);
    nrq_task_release(blocker_handle);
    nrq_scheduler_shutdown();
  }
  ASSERT_TRUE(blocker_started);

  OrderLog log;
  for (int i = 0; i < 16; ++i) log.ids[i].store(-1, std::memory_order_relaxed);
  std::vector<void*> handles;
  auto spawn_at = [&](int64_t id, int32_t priority) {
    PriorityOrderFrame frame{&log, id};
    void* handle = nrq_task_spawn_priority(&frame, sizeof(frame),
                                           &priority_order_step,
                                           NRQ_TASK_POOL_CPU, priority);
    handles.push_back(handle);
  };
  // Queue low lanes first, then normal and high while the sole worker is
  // occupied, so lane selection (not push order) determines execution order.
  spawn_at(1, NRQ_TASK_PRIORITY_LOW);
  spawn_at(2, NRQ_TASK_PRIORITY_LOW);
  spawn_at(3, NRQ_TASK_PRIORITY_NORMAL);
  spawn_at(4, NRQ_TASK_PRIORITY_NORMAL);
  spawn_at(5, NRQ_TASK_PRIORITY_HIGH);

  release.store(true, std::memory_order_release);
  ASSERT_EQ(nrq_task_await_sync(blocker_handle), int64_t{0});
  nrq_task_release(blocker_handle);
  // Every task in every lane must run; waiting on each handle also waits for
  // the lower lanes to drain after the higher lanes are empty.
  for (std::size_t i = 0; i < handles.size(); ++i) {
    ASSERT_EQ(nrq_task_await_sync(handles[i]), static_cast<int64_t>(i + 1));
    nrq_task_release(handles[i]);
  }
  ASSERT_EQ(log.next.load(std::memory_order_acquire), int64_t{5});
  // The highest lane is served first even though it was pushed last.
  ASSERT_EQ(log.ids[0].load(std::memory_order_acquire), int64_t{5});
  nrq_scheduler_shutdown();
}

namespace {

struct TimeoutRaceFrame {
  int64_t timeout_ms;
  int64_t sleep_ms;
  int64_t state;
  void* timeout;
  void* timer;
};

int64_t timeout_race_step(void* raw) {
  auto* frame = static_cast<TimeoutRaceFrame*>(raw);
  if (frame->state == 0) {
    frame->timeout = nrq_timeout_enter(frame->timeout_ms);
    frame->timer = nrq_task_sleep(frame->sleep_ms);
    if (nrq_task_suspend_on(frame->timer) != 0) {
      frame->state = 1;
      return nrq_task_poll_step_status();
    }
    frame->state = 1;
  }
  if (frame->state == 1) {
    frame->state = 2;
    if (frame->timer != nullptr) {
      nrq_task_cancel(frame->timer);
      nrq_task_release(frame->timer);
      frame->timer = nullptr;
    }
    nrq_timeout_exit(frame->timeout);
    frame->timeout = nullptr;
    const int64_t status = nrq_task_poll_step_status();
    if (status != NRQ_TASK_STEP_COMPLETED) return status;
    nrq_task_set_current_result(1);
    return NRQ_TASK_STEP_COMPLETED;
  }
  nrq_task_set_current_result(1);
  return NRQ_TASK_STEP_COMPLETED;
}

}  // namespace

TEST(SchedulerTest, TimeoutExpiryRacingRegionExitIsSafe) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 2);
  const int64_t baseline = nrq_scheduler_active_task_count();

  for (int round = 0; round < 80; ++round) {
    // Vary the deadline between zero and one millisecond so expiry races both
    // the region's own exit and the timer reactor's cancellation walk.
    TimeoutRaceFrame frame{round % 2 == 0 ? 0 : 1, 25, 0, nullptr, nullptr};
    void* handle = nrq_task_spawn(&frame, sizeof(frame), &timeout_race_step,
                                  NRQ_TASK_POOL_CPU);
    ASSERT_NE(handle, nullptr);
    (void)nrq_task_await_sync(handle);
    const int64_t status = nrq_task_status(handle);
    ASSERT_TRUE(status == NRQ_TASK_STATUS_COMPLETED ||
                status == NRQ_TASK_STATUS_FAILED ||
                status == NRQ_TASK_STATUS_CANCELLED);
    nrq_task_release(handle);
  }
  ASSERT_TRUE(wait_for_active_at_most(baseline));
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, FixedArityAnyWaitResumesOnTheFirstHandle) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 1);

  void* first = nrq_task_pending();
  void* second = nrq_task_pending();
  MultiWaitFrame frame{first, second, 0, 0};
  void* waiter = nrq_task_spawn(&frame, sizeof(frame), &multi_wait_fixed_step,
                                NRQ_TASK_POOL_CPU);
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  ASSERT_EQ(nrq_task_status(waiter), int64_t{NRQ_TASK_STATUS_ACTIVE});

  nrq_task_resolve(first, 11);
  ASSERT_EQ(nrq_task_await_sync(waiter), int64_t{1});
  ASSERT_EQ(nrq_task_status(waiter), int64_t{NRQ_TASK_STATUS_COMPLETED});

  nrq_task_release(waiter);
  nrq_task_release(second);
  nrq_scheduler_shutdown();
}
struct WaitManyFrame {
  void* handles[4];
  int64_t count;
  int32_t any_mode;
  int64_t state;
  int64_t* reported_index;
};

int64_t wait_many_step(void* raw) {
  auto* frame = static_cast<WaitManyFrame*>(raw);
  if (frame->state == 0) {
    const int32_t suspended =
        frame->any_mode != 0
            ? nrq_task_suspend_many_any(frame->handles[0], frame->handles[1],
                                        frame->handles[2], frame->handles[3],
                                        frame->count)
            : nrq_task_suspend_many_all(frame->handles[0], frame->handles[1],
                                        frame->handles[2], frame->handles[3],
                                        frame->count);
    if (suspended != 0) {
      frame->state = 1;
      return nrq_task_poll_step_status();
    }
    frame->state = 1;
  }
  if (frame->state == 1) {
    frame->state = 2;
    if (frame->reported_index != nullptr) {
      *frame->reported_index = nrq_task_wait_index();
    }
  }
  nrq_task_set_current_result(1);
  return NRQ_TASK_STEP_COMPLETED;
}

TEST(SchedulerTest, WaitAllCompletesWhenAHandleFinishedDuringRegistration) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 1);

  // One handle is already terminal before the wait registers, the other is not:
  // the registration count must not be clobbered by the finished one.
  void* already_done = nrq_task_pending();
  nrq_task_resolve(already_done, 1);
  void* live = nrq_task_pending();

  WaitManyFrame frame{{already_done, live, nullptr, nullptr}, 2, 0, 0, nullptr};
  void* waiter = nrq_task_spawn(&frame, sizeof(frame), &wait_many_step,
                                NRQ_TASK_POOL_CPU);
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  ASSERT_EQ(nrq_task_status(waiter), int64_t{NRQ_TASK_STATUS_ACTIVE});

  nrq_task_resolve(live, 2);
  ASSERT_EQ(nrq_task_await_sync(waiter), int64_t{1});
  ASSERT_EQ(nrq_task_status(waiter), int64_t{NRQ_TASK_STATUS_COMPLETED});

  nrq_task_release(waiter);
  nrq_task_release(already_done);
  nrq_task_release(live);
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, WaitAllWithEveryHandleAlreadyDoneDoesNotSuspend) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 1);

  void* handles[4] = {nrq_task_pending(), nrq_task_pending(), nrq_task_pending(),
                      nrq_task_pending()};
  for (void* handle : handles) nrq_task_resolve(handle, 1);

  WaitManyFrame frame{{handles[0], handles[1], handles[2], handles[3]}, 4, 0, 0,
                      nullptr};
  void* waiter = nrq_task_spawn(&frame, sizeof(frame), &wait_many_step,
                                NRQ_TASK_POOL_CPU);
  // Nothing to park for: the wait answers "already satisfied" on the first step.
  ASSERT_EQ(nrq_task_await_sync(waiter), int64_t{1});
  ASSERT_EQ(nrq_task_status(waiter), int64_t{NRQ_TASK_STATUS_COMPLETED});

  nrq_task_release(waiter);
  for (void* handle : handles) nrq_task_release(handle);
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, WaitAnyReportsTheArgumentIndexPastANullHandle) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 1);

  void* ready = nrq_task_pending();
  nrq_task_resolve(ready, 1);
  void* live = nrq_task_pending();
  int64_t reported = -100;

  // The finished handle sits at argument 1 behind a null: the index must be the
  // argument position, not the position in the null-free list.
  WaitManyFrame frame{{nullptr, ready, live, nullptr}, 3, 1, 0, &reported};
  void* waiter = nrq_task_spawn(&frame, sizeof(frame), &wait_many_step,
                                NRQ_TASK_POOL_CPU);
  ASSERT_EQ(nrq_task_await_sync(waiter), int64_t{1});
  ASSERT_EQ(reported, int64_t{1});

  nrq_task_release(waiter);
  nrq_task_release(ready);
  nrq_task_release(live);
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, WaitAnyReportsTheIndexThatResumedItBehindANull) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 1);

  void* first = nrq_task_pending();
  void* second = nrq_task_pending();
  int64_t reported = -100;
  WaitManyFrame frame{{nullptr, first, second, nullptr}, 3, 1, 0, &reported};
  void* waiter = nrq_task_spawn(&frame, sizeof(frame), &wait_many_step,
                                NRQ_TASK_POOL_CPU);
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  ASSERT_EQ(nrq_task_status(waiter), int64_t{NRQ_TASK_STATUS_ACTIVE});

  nrq_task_resolve(second, 5);
  ASSERT_EQ(nrq_task_await_sync(waiter), int64_t{1});
  ASSERT_EQ(reported, int64_t{2});

  nrq_task_release(waiter);
  nrq_task_release(first);
  nrq_task_release(second);
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, FixedArityWaitClampsAnOversizedCount) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 1);

  void* handles[4] = {nrq_task_pending(), nrq_task_pending(), nrq_task_pending(),
                      nrq_task_pending()};
  // The fixed-arity form only has four slots; a larger count must not walk past
  // the array it was given.
  WaitManyFrame frame{{handles[0], handles[1], handles[2], handles[3]}, 8, 0, 0,
                      nullptr};
  void* waiter = nrq_task_spawn(&frame, sizeof(frame), &wait_many_step,
                                NRQ_TASK_POOL_CPU);
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  ASSERT_EQ(nrq_task_status(waiter), int64_t{NRQ_TASK_STATUS_ACTIVE});

  for (void* handle : handles) nrq_task_resolve(handle, 1);
  ASSERT_EQ(nrq_task_await_sync(waiter), int64_t{1});
  ASSERT_EQ(nrq_task_status(waiter), int64_t{NRQ_TASK_STATUS_COMPLETED});

  nrq_task_release(waiter);
  for (void* handle : handles) nrq_task_release(handle);
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, ScopeDropsAChildAsSoonAsItCompletes) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 1);

  void* scope = nrq_scope_enter();
  int64_t peak = 0;
  for (int64_t i = 0; i < 1000; ++i) {
    void* child = nrq_task_sleep(0);
    ASSERT_EQ(nrq_task_await_sync(child), int64_t{0});
    nrq_task_release(child);
    const int64_t tracked = nrq_scope_child_count();
    if (tracked > peak) peak = tracked;
  }
  // A finished child is unlinked by the step that finished it. Without pruning
  // this would be the whole loop (1000) at the scope's exit.
  ASSERT_TRUE(peak <= 8);
  ASSERT_TRUE(nrq_scope_child_count() <= 8);
  nrq_scope_exit(scope);

  nrq_scheduler_shutdown();
}

struct NestedScopeChurnFrame {
  int64_t rounds;
};

int64_t nested_scope_churn_step(void* raw) {
  auto* frame = static_cast<NestedScopeChurnFrame*>(raw);
  for (int64_t i = 0; i < frame->rounds; ++i) {
    void* inner = nrq_scope_enter();
    nrq_scope_exit(inner);
  }
  nrq_task_set_current_result(1);
  return NRQ_TASK_STEP_COMPLETED;
}

TEST(SchedulerTest, ScopeTreeCancellationRacesNestedScopeExits) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 1);

  void* scope = nrq_scope_enter();
  std::vector<void*> handles;
  for (int i = 0; i < 6; ++i) {
    NestedScopeChurnFrame frame{200};
    handles.push_back(nrq_task_spawn(&frame, sizeof(frame),
                                     &nested_scope_churn_step,
                                     NRQ_TASK_POOL_CPU));
  }
  // Cancelling walks the child-scope list while those scopes enter and exit on
  // the workers; each walk now holds a reference to every scope it descends
  // into, so a scope cannot be freed underneath it.
  for (int round = 0; round < 300; ++round) {
    nrq_scope_cancel_current();
    std::this_thread::yield();
  }
  nrq_scope_exit(scope);
  for (void* handle : handles) nrq_task_release(handle);

  nrq_scheduler_shutdown();
}

namespace {

struct DrainArmedTimerFrame {
  std::atomic<bool>* started;
  std::atomic<bool>* go;
  std::atomic<bool>* dropped;
  std::atomic<int64_t>* timer_status;
  void* timer;
};

int64_t drain_armed_timer_step(void* raw) {
  auto* frame = static_cast<DrainArmedTimerFrame*>(raw);
  frame->started->store(true, std::memory_order_release);
  while (!frame->go->load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  // Shutdown has already begun: the spawn itself is rejected with a terminal
  // cancelled handle, so awaiting it does not suspend the draining worker.
  frame->timer = nrq_task_sleep(60000);
  frame->timer_status->store(nrq_task_status(frame->timer),
                             std::memory_order_release);
  if (nrq_task_suspend_on(frame->timer) != 0) {
    return NRQ_TASK_STEP_SUSPENDED;
  }
  return NRQ_TASK_STEP_COMPLETED;
}

void drain_armed_timer_drop(void* raw) {
  auto* frame = static_cast<DrainArmedTimerFrame*>(raw);
  if (frame->timer != nullptr) {
    nrq_task_cancel(frame->timer);
    nrq_task_release(frame->timer);
    frame->timer = nullptr;
  }
  frame->dropped->store(true, std::memory_order_release);
}

}  // namespace

TEST(SchedulerTest, ShutdownCancelsTimerArmedDuringWorkerDrain) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 1);

  std::atomic<bool> started{false};
  std::atomic<bool> go{false};
  std::atomic<bool> dropped{false};
  std::atomic<int64_t> timer_status{-1};
  DrainArmedTimerFrame frame{&started, &go, &dropped, &timer_status, nullptr};
  void* handle = nrq_task_spawn_owning(&frame, sizeof(frame),
                                       &drain_armed_timer_step,
                                       &drain_armed_timer_drop,
                                       NRQ_TASK_POOL_CPU);
  ASSERT_NE(handle, nullptr);
  while (!started.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  // The shutdown thread blocks joining the busy worker, which keeps the timer
  // reactor alive until the worker's step has attempted to arm its timer.
  std::thread shutdown_thread([] { nrq_scheduler_shutdown(); });
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  go.store(true, std::memory_order_release);
  shutdown_thread.join();

  ASSERT_EQ(nrq_task_status(handle), int64_t{NRQ_TASK_STATUS_COMPLETED});
  ASSERT_EQ(timer_status.load(std::memory_order_acquire),
            int64_t{NRQ_TASK_STATUS_CANCELLED});
  ASSERT_TRUE(dropped.load(std::memory_order_acquire));
  nrq_task_release(handle);

  // Restart after the rejected timer was dropped and retired.
  nrq_scheduler_configure(1, 0);
  AddFrame add{20, 22};
  void* check = nrq_task_spawn(&add, sizeof(add), &add_step, NRQ_TASK_POOL_CPU);
  ASSERT_EQ(nrq_task_await_sync(check), int64_t{42});
  nrq_task_release(check);
  nrq_scheduler_shutdown();
}

namespace {

struct AwaitPendingTokenFrame {
  void* token;
  std::atomic<bool>* entered;
  std::atomic<int64_t>* result;
};

int64_t await_pending_token_step(void* raw) {
  auto* frame = static_cast<AwaitPendingTokenFrame*>(raw);
  frame->entered->store(true, std::memory_order_release);
  const int64_t value = nrq_task_await_sync(frame->token);
  frame->result->store(value, std::memory_order_release);
  nrq_task_set_current_result(value);
  return NRQ_TASK_STEP_COMPLETED;
}

struct GroupWaitPendingFrame {
  void* group;
  std::atomic<bool>* entered;
};

int64_t group_wait_pending_step(void* raw) {
  auto* frame = static_cast<GroupWaitPendingFrame*>(raw);
  frame->entered->store(true, std::memory_order_release);
  nrq_task_group_wait(frame->group);
  nrq_task_set_current_result(7);
  return NRQ_TASK_STEP_COMPLETED;
}

struct DrainPendingTokenFrame {
  std::atomic<bool>* started;
  std::atomic<bool>* go;
  std::atomic<int64_t>* observed_status;
  std::atomic<int64_t>* awaited;
};

int64_t drain_pending_token_step(void* raw) {
  auto* frame = static_cast<DrainPendingTokenFrame*>(raw);
  frame->started->store(true, std::memory_order_release);
  while (!frame->go->load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  void* token = nrq_task_pending();
  frame->observed_status->store(nrq_task_status(token),
                                std::memory_order_release);
  const int64_t value = nrq_task_await_sync(token);
  frame->awaited->store(value, std::memory_order_release);
  nrq_task_resolve_cancelled(token);
  nrq_task_release(token);
  nrq_task_set_current_result(value);
  return NRQ_TASK_STEP_COMPLETED;
}

}  // namespace

namespace {

struct BlockingTimerDrainFrame {
  std::atomic<bool>* started;
  std::atomic<bool>* go;
  std::atomic<int64_t>* timer_status;
  std::atomic<int64_t>* awaited;
  void* timer;
};

int64_t blocking_timer_drain_step(void* raw) {
  auto* frame = static_cast<BlockingTimerDrainFrame*>(raw);
  // Arm the far deadline before shutdown starts, so this exercises the path
  // where the reactor must cancel an already-armed timer while workers drain.
  frame->timer = nrq_task_sleep(3600000);
  frame->started->store(true, std::memory_order_release);
  while (!frame->go->load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  const int64_t value = nrq_task_await_sync(frame->timer);
  frame->awaited->store(value, std::memory_order_release);
  frame->timer_status->store(nrq_task_status(frame->timer),
                             std::memory_order_release);
  nrq_task_release(frame->timer);
  frame->timer = nullptr;
  nrq_task_set_current_result(value);
  return NRQ_TASK_STEP_COMPLETED;
}

}  // namespace

TEST(SchedulerTest, ShutdownCancelsTimerBlockedOnByDrainingWorker) {
#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  const int64_t baseline_timers = nrq_debug_scheduler_timer_count();

  std::atomic<bool> started{false};
  std::atomic<bool> go{false};
  std::atomic<int64_t> timer_status{-1};
  std::atomic<int64_t> awaited{-1};
  BlockingTimerDrainFrame frame{&started, &go, &timer_status, &awaited, nullptr};
  void* worker = nrq_task_spawn(&frame, sizeof(frame),
                                &blocking_timer_drain_step,
                                NRQ_TASK_POOL_CPU);
  ASSERT_NE(worker, nullptr);
  while (!started.load(std::memory_order_acquire)) std::this_thread::yield();

  std::thread shutdown_thread([] { nrq_scheduler_shutdown(); });
  while (nrq_debug_scheduler_timer_stopping() == 0) {
    std::this_thread::yield();
  }
  // The worker synchronously awaits its already-armed far-future timer once
  // shutdown has started cancelling timers; the reactor stays alive and cancels
  // the timer promptly instead of blocking the worker join for an hour.
  go.store(true, std::memory_order_release);
  shutdown_thread.join();

  ASSERT_EQ(timer_status.load(std::memory_order_acquire),
            int64_t{NRQ_TASK_STATUS_CANCELLED});
  ASSERT_EQ(awaited.load(std::memory_order_acquire), int64_t{0});
  ASSERT_EQ(nrq_task_status(worker), int64_t{NRQ_TASK_STATUS_COMPLETED});
  ASSERT_EQ(nrq_debug_scheduler_timer_count(), baseline_timers);
  nrq_task_release(worker);

  // The scheduler restarts cleanly with a fresh reactor after shutdown.
  nrq_scheduler_configure(1, 0);
  AddFrame add{11, 31};
  void* check = nrq_task_spawn(&add, sizeof(add), &add_step, NRQ_TASK_POOL_CPU);
  ASSERT_EQ(nrq_task_await_sync(check), int64_t{42});
  nrq_task_release(check);
  nrq_scheduler_shutdown();
#endif
}

namespace {

struct BusyBlockFrame {
  std::atomic<bool>* started;
  std::atomic<bool>* release;
  std::atomic<int64_t>* result;
};

int64_t busy_block_step(void* raw) {
  auto* frame = static_cast<BusyBlockFrame*>(raw);
  frame->started->store(true, std::memory_order_release);
  while (!frame->release->load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  frame->result->store(9, std::memory_order_release);
  nrq_task_set_current_result(9);
  return NRQ_TASK_STEP_COMPLETED;
}

struct RejectDropFrame {
  std::atomic<bool>* dropped;
};

void reject_drop_frame(void* raw) {
  auto* frame = static_cast<RejectDropFrame*>(raw);
  frame->dropped->store(true, std::memory_order_release);
}

int64_t reject_step(void*) { return NRQ_TASK_STEP_COMPLETED; }

}  // namespace

TEST(SchedulerTest, SpawnDuringShutdownReturnsTerminalCancelledHandles) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);

  std::atomic<bool> started{false};
  std::atomic<bool> release{false};
  std::atomic<int64_t> result{-1};
  BusyBlockFrame busy{&started, &release, &result};
  void* worker = nrq_task_spawn(&busy, sizeof(busy), &busy_block_step,
                                NRQ_TASK_POOL_CPU);
  ASSERT_NE(worker, nullptr);
  while (!started.load(std::memory_order_acquire)) std::this_thread::yield();
  const int64_t active_before = nrq_scheduler_active_task_count();
  ASSERT_EQ(active_before, int64_t{1});

  std::thread shutdown_thread([] { nrq_scheduler_shutdown(); });
  bool shutdown_started = false;
#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
  while (nrq_debug_scheduler_timer_stopping() == 0) std::this_thread::yield();
  shutdown_started = true;
#else
  for (int i = 0; i < 200; ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  shutdown_started = true;
#endif
  ASSERT_TRUE(shutdown_started);

  // Owning spawn: the frame is dropped through the normal teardown even though
  // the step never runs, and the handle is immediately terminal.
  std::atomic<bool> dropped{false};
  RejectDropFrame reject{&dropped};
  void* rejected = nrq_task_spawn_owning(&reject, sizeof(reject), &reject_step,
                                         &reject_drop_frame,
                                         NRQ_TASK_POOL_CPU);
  ASSERT_NE(rejected, nullptr);
  ASSERT_EQ(nrq_task_status(rejected), int64_t{NRQ_TASK_STATUS_CANCELLED});
  ASSERT_EQ(nrq_task_await_sync(rejected), int64_t{0});
  ASSERT_TRUE(dropped.load(std::memory_order_acquire));
  ASSERT_EQ(nrq_scheduler_active_task_count(), active_before);
  nrq_task_release(rejected);

  // Timers, pending tokens and timed regions all reject without arming a wheel
  // entry or leaving an active task behind.
  void* timer = nrq_task_sleep(60000);
  ASSERT_EQ(nrq_task_status(timer), int64_t{NRQ_TASK_STATUS_CANCELLED});
  ASSERT_EQ(nrq_task_await_sync(timer), int64_t{0});
  ASSERT_EQ(nrq_scheduler_active_task_count(), active_before);
  nrq_task_release(timer);

  void* token = nrq_task_pending();
  ASSERT_EQ(nrq_task_status(token), int64_t{NRQ_TASK_STATUS_CANCELLED});
  nrq_task_resolve_cancelled(token);
  nrq_task_release(token);
  ASSERT_EQ(nrq_scheduler_active_task_count(), active_before);

  void* region = nrq_timeout_enter(60000);
  ASSERT_NE(region, nullptr);
  ASSERT_EQ(nrq_timeout_exit(region), int32_t{0});
  ASSERT_EQ(nrq_scheduler_active_task_count(), active_before);

  release.store(true, std::memory_order_release);
  shutdown_thread.join();
  ASSERT_EQ(nrq_task_status(worker), int64_t{NRQ_TASK_STATUS_COMPLETED});
  ASSERT_EQ(result.load(std::memory_order_acquire), int64_t{9});
  ASSERT_EQ(nrq_scheduler_active_task_count(), int64_t{0});
  nrq_task_release(worker);
#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
  ASSERT_EQ(nrq_debug_scheduler_timer_count(), int64_t{0});
#endif

  // A spawn after shutdown restarts the scheduler normally.
  nrq_scheduler_configure(1, 0);
  AddFrame add{20, 22};
  void* check = nrq_task_spawn(&add, sizeof(add), &add_step, NRQ_TASK_POOL_CPU);
  ASSERT_EQ(nrq_task_await_sync(check), int64_t{42});
  ASSERT_EQ(nrq_task_status(check), int64_t{NRQ_TASK_STATUS_COMPLETED});
  nrq_task_release(check);
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, ShutdownSerializesWithFirstInitialization) {
#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 1);
  SchedulerInitHookState state;
  g_scheduler_init_hook_state.store(&state, std::memory_order_release);
  nrq_debug_set_scheduler_init_hook(&blocking_scheduler_init_hook);

  std::atomic<void*> spawned{nullptr};
  std::thread initializer([&]() {
    AddFrame frame{20, 22};
    void* handle = nrq_task_spawn(&frame, sizeof(frame), &add_step,
                                  NRQ_TASK_POOL_CPU);
    spawned.store(handle, std::memory_order_release);
  });
  while (!state.entered.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }

  std::atomic<bool> shutdown_done{false};
  std::thread shutdown_thread([&]() {
    nrq_scheduler_shutdown();
    shutdown_done.store(true, std::memory_order_release);
  });
  // Shutdown must wait for the in-flight initialization to finish, then retire
  // the scheduler it started, instead of observing `initialized == false` and
  // returning while the pools are still being created.
  for (int i = 0; i < 100; ++i) {
    if (shutdown_done.load(std::memory_order_acquire)) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  const bool returned_before_init = shutdown_done.load(std::memory_order_acquire);
  state.release.store(true, std::memory_order_release);
  initializer.join();
  shutdown_thread.join();

  ASSERT_FALSE(returned_before_init);
  ASSERT_EQ(nrq_scheduler_is_initialized(), int64_t{0});
  void* handle = spawned.load(std::memory_order_acquire);
  ASSERT_NE(handle, nullptr);
  nrq_task_await_sync(handle);
  const int64_t status = nrq_task_status(handle);
  ASSERT_TRUE(status == NRQ_TASK_STATUS_COMPLETED ||
              status == NRQ_TASK_STATUS_CANCELLED);
  nrq_task_release(handle);
  g_scheduler_init_hook_state.store(nullptr, std::memory_order_release);
  ASSERT_EQ(nrq_scheduler_active_task_count(), int64_t{0});
  nrq_scheduler_shutdown();
#endif
}

TEST(SchedulerTest, ConcurrentSpawnAndShutdownKeepAccountingBalanced) {
  constexpr int kRounds = 10;
  constexpr int kProducers = 3;
  constexpr int kTasksPerProducer = 100;
  for (int round = 0; round < kRounds; ++round) {
    nrq_scheduler_shutdown();
    nrq_scheduler_configure(2, 1);

    std::atomic<int> ready{0};
    std::atomic<bool> go{false};
    std::vector<std::vector<void*>> per_producer(kProducers);
    std::vector<std::thread> producers;
    producers.reserve(kProducers);
    for (int t = 0; t < kProducers; ++t) {
      producers.emplace_back([&, t] {
        ready.fetch_add(1, std::memory_order_release);
        while (!go.load(std::memory_order_acquire)) {
          std::this_thread::yield();
        }
        per_producer[t].reserve(kTasksPerProducer);
        for (int i = 0; i < kTasksPerProducer; ++i) {
          AddFrame frame{static_cast<int64_t>(t * 1000 + i), 1};
          void* handle = nrq_task_spawn(&frame, sizeof(frame), &add_step,
                                        NRQ_TASK_POOL_CPU);
          if (handle != nullptr) per_producer[t].push_back(handle);
        }
      });
    }
    while (ready.load(std::memory_order_acquire) < kProducers) {
      std::this_thread::yield();
    }
    std::thread shutdown_thread([] { nrq_scheduler_shutdown(); });
    go.store(true, std::memory_order_release);

    for (std::thread& producer : producers) producer.join();
    shutdown_thread.join();

    // Handles are either terminal (rejected or cancelled during the drain),
    // completed before shutdown, or completed in a restarted scheduler if a
    // spawn raced past shutdown. Every one must settle without leaking refs.
    std::size_t total = 0;
    for (auto& handles : per_producer) {
      total += handles.size();
      for (void* handle : handles) {
        nrq_task_await_sync(handle);
        const int64_t status = nrq_task_status(handle);
        ASSERT_TRUE(status == NRQ_TASK_STATUS_COMPLETED ||
                    status == NRQ_TASK_STATUS_CANCELLED);
        nrq_task_release(handle);
      }
    }
    ASSERT_EQ(total, std::size_t{kProducers * kTasksPerProducer});

    // If a late spawn restarted the scheduler, a final shutdown retires it;
    // either way no task may remain active.
    nrq_scheduler_shutdown();
    ASSERT_EQ(nrq_scheduler_active_task_count(), int64_t{0});
  }
}

TEST(SchedulerTest, TryDeliverRacingCancellationLeavesSlotConsistent) {
  constexpr int kRounds = 600;
  for (int round = 0; round < kRounds; ++round) {
    const int64_t sentinel = -123456;
    int64_t slot = sentinel;
    void* token = nrq_task_pending();
    ASSERT_NE(token, nullptr);
    std::atomic<bool> go{false};
    std::atomic<int32_t> delivered{-1};
    std::thread deliverer([&] {
      while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
      delivered.store(nrq_task_try_deliver(token, 55, &slot, sizeof(slot)),
                      std::memory_order_release);
    });
    std::thread canceller([&] {
      while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
      nrq_task_cancel(token);
    });
    go.store(true, std::memory_order_release);
    deliverer.join();
    canceller.join();
    if (delivered.load(std::memory_order_acquire) == 1) {
      ASSERT_EQ(nrq_task_status(token), int64_t{NRQ_TASK_STATUS_COMPLETED});
      ASSERT_EQ(slot, int64_t{55});
    } else {
      // Cancellation won: the receiver slot was never written and the token is
      // terminal cancelled, never a half-delivered state.
      ASSERT_EQ(nrq_task_status(token), int64_t{NRQ_TASK_STATUS_CANCELLED});
      ASSERT_EQ(slot, sentinel);
    }
    nrq_task_release(token);
  }
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, ShutdownCancelsPendingTokenAwaitedByWorker) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);

  void* token = nrq_task_pending();
  ASSERT_NE(token, nullptr);
  std::atomic<bool> entered{false};
  std::atomic<int64_t> result{-1};
  AwaitPendingTokenFrame frame{token, &entered, &result};
  void* worker = nrq_task_spawn(&frame, sizeof(frame), &await_pending_token_step,
                                NRQ_TASK_POOL_CPU);
  ASSERT_NE(worker, nullptr);
  while (!entered.load(std::memory_order_acquire)) std::this_thread::yield();

  std::thread shutdown_thread([] { nrq_scheduler_shutdown(); });
  shutdown_thread.join();

  ASSERT_EQ(nrq_task_status(token), int64_t{NRQ_TASK_STATUS_CANCELLED});
  ASSERT_EQ(nrq_task_status(worker), int64_t{NRQ_TASK_STATUS_COMPLETED});
  ASSERT_EQ(result.load(std::memory_order_acquire), int64_t{0});
  nrq_task_resolve_cancelled(token);
  nrq_task_release(token);
  nrq_task_release(worker);
}

TEST(SchedulerTest, ShutdownCancelsPendingGroupMemberAwaitedByWorker) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);

  void* group = nrq_task_group_create();
  void* token = nrq_task_pending();
  ASSERT_NE(group, nullptr);
  ASSERT_NE(token, nullptr);
  ASSERT_EQ(nrq_task_group_add(group, token), int32_t{1});
  std::atomic<bool> entered{false};
  GroupWaitPendingFrame frame{group, &entered};
  void* worker = nrq_task_spawn(&frame, sizeof(frame), &group_wait_pending_step,
                                NRQ_TASK_POOL_CPU);
  ASSERT_NE(worker, nullptr);
  while (!entered.load(std::memory_order_acquire)) std::this_thread::yield();

  std::thread shutdown_thread([] { nrq_scheduler_shutdown(); });
  shutdown_thread.join();

  ASSERT_EQ(nrq_task_status(token), int64_t{NRQ_TASK_STATUS_CANCELLED});
  ASSERT_EQ(nrq_task_status(worker), int64_t{NRQ_TASK_STATUS_COMPLETED});
  ASSERT_EQ(nrq_task_group_count(group), int64_t{0});
  nrq_task_resolve_cancelled(token);
  nrq_task_release(token);
  nrq_task_release(worker);
  nrq_task_group_destroy(group);
}

TEST(SchedulerTest, PendingTokenCreatedDuringShutdownDrainIsCancelled) {
#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);

  std::atomic<bool> started{false};
  std::atomic<bool> go{false};
  std::atomic<int64_t> observed_status{-1};
  std::atomic<int64_t> awaited{-1};
  DrainPendingTokenFrame frame{&started, &go, &observed_status, &awaited};
  void* worker = nrq_task_spawn(&frame, sizeof(frame), &drain_pending_token_step,
                                NRQ_TASK_POOL_CPU);
  ASSERT_NE(worker, nullptr);
  while (!started.load(std::memory_order_acquire)) std::this_thread::yield();

  std::thread shutdown_thread([] { nrq_scheduler_shutdown(); });
  while (nrq_debug_scheduler_cancelling_pending_tokens() == 0) {
    std::this_thread::yield();
  }
  // The worker is past the first cancellation snapshot; its fresh token has to
  // be cancelled on creation for the drain to finish.
  go.store(true, std::memory_order_release);
  shutdown_thread.join();

  ASSERT_EQ(observed_status.load(std::memory_order_acquire),
            int64_t{NRQ_TASK_STATUS_CANCELLED});
  ASSERT_EQ(awaited.load(std::memory_order_acquire), int64_t{0});
  ASSERT_EQ(nrq_task_status(worker), int64_t{NRQ_TASK_STATUS_COMPLETED});
  nrq_task_release(worker);

  nrq_scheduler_configure(1, 0);
  AddFrame add{20, 22};
  void* check = nrq_task_spawn(&add, sizeof(add), &add_step, NRQ_TASK_POOL_CPU);
  ASSERT_EQ(nrq_task_await_sync(check), int64_t{42});
  nrq_task_release(check);
  nrq_scheduler_shutdown();
#endif
}

TEST(SchedulerTest, CancelledFarFutureTimersLeaveTimerWheel) {
#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 1);
  const int64_t baseline = nrq_debug_scheduler_timer_count();

  // Cancelling a sleep timer far before its deadline must release the wheel's
  // entry immediately instead of retaining the Task for an hour.
  constexpr int kTimers = 512;
  for (int i = 0; i < kTimers; ++i) {
    void* timer = nrq_task_sleep(3600000);
    ASSERT_NE(timer, nullptr);
    nrq_task_cancel(timer);
    nrq_task_release(timer);
  }
  ASSERT_EQ(nrq_debug_scheduler_timer_count(), baseline);

  // Disarming a timed region cancels its internal timer through the same path,
  // releasing both the wheel entry and the wheel's TimeoutState reference.
  for (int i = 0; i < kTimers; ++i) {
    void* state = nrq_timeout_enter(3600000);
    ASSERT_NE(state, nullptr);
    ASSERT_EQ(nrq_timeout_exit(state), int32_t{0});
  }
  ASSERT_EQ(nrq_debug_scheduler_timer_count(), baseline);

  // The wheel still delivers a live timer normally and retires its entry.
  void* live = nrq_task_io_work(5, 77);
  ASSERT_NE(live, nullptr);
  ASSERT_EQ(nrq_task_await_sync(live), int64_t{77});
  ASSERT_EQ(nrq_task_status(live), int64_t{NRQ_TASK_STATUS_COMPLETED});
  ASSERT_EQ(nrq_debug_scheduler_timer_count(), baseline);
  nrq_task_release(live);

  // A cancelled far-future timer from a live scope is dropped from that scope
  // without waiting for the deadline either.
  void* scope = nrq_scope_enter();
  for (int i = 0; i < 64; ++i) {
    void* timer = nrq_task_sleep(3600000);
    nrq_task_cancel(timer);
    nrq_task_release(timer);
  }
  ASSERT_EQ(nrq_scope_child_count(), int64_t{0});
  nrq_scope_exit(scope);
  ASSERT_EQ(nrq_debug_scheduler_timer_count(), baseline);

  nrq_scheduler_shutdown();
#endif
}

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
namespace {
void shutdown_during_timer_arm() { nrq_scheduler_shutdown(); }
}  // namespace
#endif

TEST(SchedulerTest, TimerArmingRacingShutdownIsRejectedWithoutLeaking) {
#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 1);

  // A sleep that passed the accepting pre-check before shutdown started must
  // not insert a wheel entry into the retired scheduler.
  nrq_debug_set_scheduler_timer_arm_hook(&shutdown_during_timer_arm);
  void* timer = nrq_task_sleep(60000);
  ASSERT_NE(timer, nullptr);
  ASSERT_EQ(nrq_task_status(timer), int64_t{NRQ_TASK_STATUS_CANCELLED});
  ASSERT_EQ(nrq_task_await_sync(timer), int64_t{0});
  ASSERT_EQ(nrq_scheduler_active_task_count(), int64_t{0});
  ASSERT_EQ(nrq_debug_scheduler_timer_count(), int64_t{0});
  nrq_task_release(timer);

  // Same for a scope-attached timer: the scope child accounting rolls back.
  void* scope = nrq_scope_enter();
  nrq_debug_set_scheduler_timer_arm_hook(&shutdown_during_timer_arm);
  void* scoped_timer = nrq_task_sleep(60000);
  ASSERT_NE(scoped_timer, nullptr);
  ASSERT_EQ(nrq_task_status(scoped_timer), int64_t{NRQ_TASK_STATUS_CANCELLED});
  ASSERT_EQ(nrq_scope_child_count(), int64_t{0});
  ASSERT_EQ(nrq_scheduler_active_task_count(), int64_t{0});
  nrq_task_release(scoped_timer);
  nrq_scope_exit(scope);

  // And for a timed region: the internal deadline is cancelled immediately and
  // the region exits without leaking a wheel entry or TimeoutState reference.
  nrq_debug_set_scheduler_timer_arm_hook(&shutdown_during_timer_arm);
  void* region = nrq_timeout_enter(60000);
  ASSERT_NE(region, nullptr);
  ASSERT_EQ(nrq_scheduler_active_task_count(), int64_t{0});
  ASSERT_EQ(nrq_timeout_exit(region), int32_t{0});
  ASSERT_EQ(nrq_debug_scheduler_timer_count(), int64_t{0});

  // A fresh scheduler run arms and delivers timers normally afterwards.
  nrq_scheduler_configure(1, 1);
  void* live = nrq_task_io_work(1, 55);
  ASSERT_NE(live, nullptr);
  ASSERT_EQ(nrq_task_status(live), int64_t{NRQ_TASK_STATUS_ACTIVE});
  ASSERT_EQ(nrq_task_await_sync(live), int64_t{55});
  ASSERT_EQ(nrq_task_status(live), int64_t{NRQ_TASK_STATUS_COMPLETED});
  ASSERT_EQ(nrq_debug_scheduler_timer_count(), int64_t{0});
  nrq_task_release(live);
  nrq_scheduler_shutdown();
#endif
}

TEST(SchedulerTest, ExtremeTimeoutValuesDoNotOverflowTheDeadline) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 1);

  const int64_t max_ms = std::numeric_limits<int64_t>::max();
  void* far_future = nrq_task_sleep(max_ms);
  ASSERT_EQ(nrq_task_status(far_future), int64_t{NRQ_TASK_STATUS_ACTIVE});
  nrq_task_cancel(far_future);
  nrq_task_release(far_future);

  // A negative delay is clamped to zero, not wrapped into a distant deadline.
  void* immediate = nrq_task_sleep(std::numeric_limits<int64_t>::min());
  nrq_task_await_sync(immediate);
  ASSERT_EQ(nrq_task_status(immediate), int64_t{NRQ_TASK_STATUS_COMPLETED});
  nrq_task_release(immediate);

  void* timeout = nrq_timeout_enter(max_ms);
  ASSERT_EQ(nrq_timeout_exit(timeout), 0);

  nrq_scheduler_shutdown();
}

namespace {

struct WorkStealFrame {
  std::atomic<int64_t>* counter;
  int64_t yields;
  int64_t value;
};

int64_t work_steal_step(void* raw) {
  auto* frame = static_cast<WorkStealFrame*>(raw);
  if (frame->yields > 0) {
    frame->yields -= 1;
    frame->counter->fetch_add(1, std::memory_order_relaxed);
    if (nrq_task_suspend_on(nullptr) != 0) {
      return nrq_task_poll_step_status();
    }
  }
  nrq_task_set_current_result(frame->value);
  return NRQ_TASK_STEP_COMPLETED;
}

struct PriorityFrame {
  int64_t* previous_after_set;
  int64_t* previous_after_restore;
  std::atomic<bool>* observed_initial;
};

int64_t priority_step(void* raw) {
  auto* frame = static_cast<PriorityFrame*>(raw);
  // Wait until the test has read the task's initial priority; otherwise a
  // worker can run this step and raise the priority before the check.
  while (!frame->observed_initial->load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  *frame->previous_after_set =
      nrq_task_set_current_priority(NRQ_TASK_PRIORITY_HIGH);
  *frame->previous_after_restore =
      nrq_task_set_current_priority(NRQ_TASK_PRIORITY_NORMAL);
  nrq_task_set_current_result(*frame->previous_after_set);
  return NRQ_TASK_STEP_COMPLETED;
}

struct GroupHelpFrame {
  void* group;
  int64_t count;
  void* children[16];
};

int64_t group_help_step(void* raw) {
  auto* frame = static_cast<GroupHelpFrame*>(raw);
  for (int64_t i = 0; i < frame->count; ++i) {
    AddFrame child{i, 1};
    void* handle =
        nrq_task_spawn(&child, sizeof(child), &add_step, NRQ_TASK_POOL_CPU);
    frame->children[i] = handle;
    nrq_task_group_add(frame->group, handle);
  }
  nrq_task_group_wait(frame->group);
  int64_t total = 0;
  for (int64_t i = 0; i < frame->count; ++i) {
    total += nrq_task_extract_result(frame->children[i]);
    nrq_task_release(frame->children[i]);
    frame->children[i] = nullptr;
  }
  nrq_task_set_current_result(total);
  return NRQ_TASK_STEP_COMPLETED;
}

// Earlier tests may leave suspended pending tokens accounted as active, so new
// tests compare against the count observed when they start. Completion also
// publishes before worker references drop, so the count settles asynchronously.
bool wait_for_active_at_most(int64_t baseline) {
  for (int attempt = 0; attempt < 2000; ++attempt) {
    if (nrq_scheduler_active_task_count() <= baseline) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  return false;
}

}  // namespace

TEST(SchedulerTest, WorkStealingCompletesManyYieldingTasksAcrossWorkers) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(4, 0);
  const int64_t baseline = nrq_scheduler_active_task_count();

  constexpr int64_t kTasks = 600;
  std::atomic<int64_t> yields{0};
  std::vector<void*> handles;
  handles.reserve(kTasks);
  for (int64_t i = 0; i < kTasks; ++i) {
    WorkStealFrame frame{&yields, 3, i};
    handles.push_back(nrq_task_spawn(&frame, sizeof(frame), &work_steal_step,
                                     NRQ_TASK_POOL_CPU));
  }
  int64_t total = 0;
  for (void* handle : handles) {
    total += nrq_task_await_sync(handle);
    ASSERT_EQ(nrq_task_status(handle), int64_t{NRQ_TASK_STATUS_COMPLETED});
    nrq_task_release(handle);
  }
  ASSERT_EQ(total, kTasks * (kTasks - 1) / 2);
  ASSERT_EQ(yields.load(std::memory_order_relaxed), kTasks * 3);
  ASSERT_TRUE(wait_for_active_at_most(baseline));
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, PriorityQueriesAndMovesForQueuedTasks) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);

  void* pending = nrq_task_pending();
  ASSERT_NE(pending, nullptr);
  ASSERT_EQ(nrq_task_priority(pending), int32_t{NRQ_TASK_PRIORITY_NORMAL});
  ASSERT_EQ(nrq_task_set_priority(pending, NRQ_TASK_PRIORITY_HIGH),
            int32_t{NRQ_TASK_PRIORITY_NORMAL});
  ASSERT_EQ(nrq_task_priority(pending), int32_t{NRQ_TASK_PRIORITY_HIGH});
  ASSERT_EQ(nrq_task_set_priority(pending, NRQ_TASK_PRIORITY_LOW),
            int32_t{NRQ_TASK_PRIORITY_HIGH});
  ASSERT_EQ(nrq_task_priority(pending), int32_t{NRQ_TASK_PRIORITY_LOW});
  nrq_task_resolve(pending, 1);
  nrq_task_release(pending);

  // Outside a coroutine the helper reports NORMAL and changes nothing.
  ASSERT_EQ(nrq_task_set_current_priority(NRQ_TASK_PRIORITY_HIGH),
            int32_t{NRQ_TASK_PRIORITY_NORMAL});
  nrq_scheduler_shutdown();
}

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
namespace {
std::atomic<bool> g_priority_entered{false};
std::atomic<bool> g_priority_release{false};

void hold_priority_move() {
  g_priority_entered.store(true, std::memory_order_release);
  while (!g_priority_release.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
}
}  // namespace
#endif

TEST(SchedulerTest, PriorityChangeSerializesWithPoolTeardown) {
#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  const int64_t baseline = nrq_scheduler_active_task_count();

  std::atomic<bool> started{false};
  std::atomic<bool> release_busy{false};
  std::atomic<int64_t> result{-1};
  BusyBlockFrame busy{&started, &release_busy, &result};
  void* worker = nrq_task_spawn(&busy, sizeof(busy), &busy_block_step,
                                NRQ_TASK_POOL_CPU);
  ASSERT_NE(worker, nullptr);
  while (!started.load(std::memory_order_acquire)) std::this_thread::yield();

  // With the only worker busy, this task stays queued while its priority is
  // changed, so the change captures a non-null deque pointer.
  AddFrame child{4, 5};
  void* queued = nrq_task_spawn(&child, sizeof(child), &add_step,
                                NRQ_TASK_POOL_CPU);
  ASSERT_NE(queued, nullptr);
  ASSERT_EQ(nrq_task_priority(queued), int32_t{NRQ_TASK_PRIORITY_NORMAL});

  g_priority_entered.store(false, std::memory_order_relaxed);
  g_priority_release.store(false, std::memory_order_relaxed);
  nrq_debug_set_scheduler_priority_hook(&hold_priority_move);
  int32_t previous = -1;
  std::thread setter([&] {
    previous = nrq_task_set_priority(queued, NRQ_TASK_PRIORITY_HIGH);
  });
  while (!g_priority_entered.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }

  std::atomic<bool> shutdown_done{false};
  std::thread shutdown_thread([&] {
    nrq_scheduler_shutdown();
    shutdown_done.store(true, std::memory_order_release);
  });
  // Let the busy worker retire, so teardown would otherwise reach the point
  // where pool deques are cleared while the priority change still holds the
  // captured pointer.
  release_busy.store(true, std::memory_order_release);
  for (int i = 0; i < 200 && !shutdown_done.load(std::memory_order_acquire);
       ++i) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  ASSERT_TRUE(!shutdown_done.load(std::memory_order_acquire));

  g_priority_release.store(true, std::memory_order_release);
  setter.join();
  shutdown_thread.join();
  ASSERT_TRUE(shutdown_done.load(std::memory_order_acquire));
  ASSERT_EQ(previous, int32_t{NRQ_TASK_PRIORITY_NORMAL});
  ASSERT_EQ(nrq_task_priority(queued), int32_t{NRQ_TASK_PRIORITY_HIGH});
  ASSERT_EQ(nrq_task_status(worker), int64_t{NRQ_TASK_STATUS_COMPLETED});
  const int64_t queued_status = nrq_task_status(queued);
  ASSERT_TRUE(queued_status == NRQ_TASK_STATUS_COMPLETED ||
              queued_status == NRQ_TASK_STATUS_CANCELLED);
  ASSERT_TRUE(wait_for_active_at_most(baseline));
  nrq_task_release(worker);
  nrq_task_release(queued);
#endif
}

TEST(SchedulerTest, SpawnPrioritySetsInitialTaskPriority) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 0);

  int64_t previous_after_set = -1;
  int64_t previous_after_restore = -1;
  std::atomic<bool> observed_initial{false};
  PriorityFrame frame{&previous_after_set, &previous_after_restore,
                      &observed_initial};
  void* handle =
      nrq_task_spawn_priority(&frame, sizeof(frame), &priority_step,
                              NRQ_TASK_POOL_CPU, NRQ_TASK_PRIORITY_LOW);
  ASSERT_NE(handle, nullptr);
  const int32_t initial_priority = nrq_task_priority(handle);
  observed_initial.store(true, std::memory_order_release);
  ASSERT_EQ(initial_priority, int32_t{NRQ_TASK_PRIORITY_LOW});
  // Step raises to HIGH (answering LOW) and restores NORMAL (answering HIGH).
  ASSERT_EQ(nrq_task_await_sync(handle), int64_t{NRQ_TASK_PRIORITY_LOW});
  ASSERT_EQ(nrq_task_status(handle), int64_t{NRQ_TASK_STATUS_COMPLETED});
  ASSERT_EQ(previous_after_set, int64_t{NRQ_TASK_PRIORITY_LOW});
  ASSERT_EQ(previous_after_restore, int64_t{NRQ_TASK_PRIORITY_HIGH});
  ASSERT_EQ(nrq_task_priority(handle), int32_t{NRQ_TASK_PRIORITY_NORMAL});
  nrq_task_release(handle);
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, TaskGroupWaitsForDynamicMembers) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 2);
  const int64_t baseline = nrq_scheduler_active_task_count();

  void* group = nrq_task_group_create();
  ASSERT_NE(group, nullptr);
  ASSERT_EQ(nrq_task_group_count(group), int64_t{0});

  std::atomic<int64_t> completed{0};
  std::vector<void*> handles;
  for (int i = 0; i < 8; ++i) {
    SleepAndCountFrame frame{0, 25, nullptr, &completed, nullptr};
    void* handle = nrq_task_spawn(&frame, sizeof(frame), &sleep_and_count_step,
                                  NRQ_TASK_POOL_IO);
    ASSERT_NE(handle, nullptr);
    ASSERT_EQ(nrq_task_group_add(group, handle), int32_t{1});
    handles.push_back(handle);
  }
  ASSERT_EQ(nrq_task_group_count(group), int64_t{8});
  // Adding the same handle again does not double-count it.
  ASSERT_EQ(nrq_task_group_add(group, handles[0]), int32_t{1});
  ASSERT_EQ(nrq_task_group_count(group), int64_t{8});

  ASSERT_EQ(nrq_task_group_wait(group), int32_t{0});
  ASSERT_EQ(nrq_task_group_count(group), int64_t{0});
  ASSERT_EQ(completed.load(std::memory_order_relaxed), int64_t{8});
  for (void* handle : handles) {
    ASSERT_EQ(nrq_task_status(handle), int64_t{NRQ_TASK_STATUS_COMPLETED});
    nrq_task_release(handle);
  }
  ASSERT_EQ(nrq_task_group_wait(group), int32_t{0});
  nrq_task_group_destroy(group);
  ASSERT_TRUE(wait_for_active_at_most(baseline));
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, AddingFinishedTaskDoesNotBecomePending) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);

  AddFrame frame{4, 5};
  void* handle =
      nrq_task_spawn(&frame, sizeof(frame), &add_step, NRQ_TASK_POOL_CPU);
  ASSERT_EQ(nrq_task_await_sync(handle), int64_t{9});

  void* group = nrq_task_group_create();
  ASSERT_NE(group, nullptr);
  ASSERT_EQ(nrq_task_group_add(group, handle), int32_t{0});
  ASSERT_EQ(nrq_task_group_count(group), int64_t{0});
  ASSERT_EQ(nrq_task_group_wait(group), int32_t{0});
  nrq_task_release(handle);
  nrq_task_group_destroy(group);
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, TaskGroupCancelCancelsAndWakesPendingMembers) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 2);
  const int64_t baseline = nrq_scheduler_active_task_count();

  void* group = nrq_task_group_create();
  ASSERT_NE(group, nullptr);
  std::vector<void*> handles;
  for (int i = 0; i < 4; ++i) {
    SleepAndCountFrame frame{0, 5000, nullptr, nullptr, nullptr};
    void* handle = nrq_task_spawn(&frame, sizeof(frame), &sleep_and_count_step,
                                  NRQ_TASK_POOL_CPU);
    ASSERT_EQ(nrq_task_group_add(group, handle), int32_t{1});
    handles.push_back(handle);
  }
  const auto start = std::chrono::steady_clock::now();
  nrq_task_group_cancel(group);
  ASSERT_EQ(nrq_task_group_wait(group), int32_t{0});
  const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - start)
                           .count();
  ASSERT_TRUE(elapsed < 2000);
  ASSERT_EQ(nrq_task_group_count(group), int64_t{0});
  for (void* handle : handles) {
    ASSERT_EQ(nrq_task_status(handle), int64_t{NRQ_TASK_STATUS_CANCELLED});
    nrq_task_release(handle);
  }
  ASSERT_TRUE(wait_for_active_at_most(baseline));
  nrq_task_group_destroy(group);
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, TaskGroupDestroyCancelsAndWaitsForMembers) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 1);
  const int64_t baseline = nrq_scheduler_active_task_count();

  void* group = nrq_task_group_create();
  ASSERT_NE(group, nullptr);
  std::vector<void*> handles;
  for (int i = 0; i < 3; ++i) {
    SleepAndCountFrame frame{0, 5000, nullptr, nullptr, nullptr};
    void* handle = nrq_task_spawn(&frame, sizeof(frame), &sleep_and_count_step,
                                  NRQ_TASK_POOL_CPU);
    ASSERT_EQ(nrq_task_group_add(group, handle), int32_t{1});
    handles.push_back(handle);
  }
  const auto start = std::chrono::steady_clock::now();
  nrq_task_group_destroy(group);
  const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - start)
                           .count();
  ASSERT_TRUE(elapsed < 2000);
  for (void* handle : handles) {
    ASSERT_EQ(nrq_task_status(handle), int64_t{NRQ_TASK_STATUS_CANCELLED});
    nrq_task_release(handle);
  }
  ASSERT_TRUE(wait_for_active_at_most(baseline));
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, WorkerBlockedInGroupWaitHelpsRunQueuedChildren) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  const int64_t baseline = nrq_scheduler_active_task_count();

  void* group = nrq_task_group_create();
  ASSERT_NE(group, nullptr);
  GroupHelpFrame frame{group, 8, {}};
  const auto start = std::chrono::steady_clock::now();
  void* outer = nrq_task_spawn(&frame, sizeof(frame), &group_help_step,
                               NRQ_TASK_POOL_CPU);
  ASSERT_NE(outer, nullptr);
  ASSERT_EQ(nrq_task_await_sync(outer), int64_t{36});
  const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                           std::chrono::steady_clock::now() - start)
                           .count();
  ASSERT_TRUE(elapsed < 2000);
  ASSERT_EQ(nrq_task_status(outer), int64_t{NRQ_TASK_STATUS_COMPLETED});
  ASSERT_EQ(nrq_task_group_count(group), int64_t{0});

  nrq_task_release(outer);
  nrq_task_group_destroy(group);
  ASSERT_TRUE(wait_for_active_at_most(baseline));
  nrq_scheduler_shutdown();
}

TEST(SchedulerTest, ShutdownDrainsOrCancelsOutstandingWorkAndResets) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(2, 0);
  const int64_t baseline = nrq_scheduler_active_task_count();

  std::vector<void*> handles;
  for (int i = 0; i < 6; ++i) {
    YieldStepsFrame frame{0, 100, 0};
    void* handle = nrq_task_spawn(&frame, sizeof(frame), &yield_steps_step,
                                  NRQ_TASK_POOL_CPU);
    handles.push_back(handle);
  }
  nrq_scheduler_shutdown();
  ASSERT_EQ(nrq_scheduler_is_initialized(), int64_t{0});
  // Shutdown runs queued CPU work to completion before the worker pool exits.
  for (void* handle : handles) {
    ASSERT_EQ(nrq_task_status(handle), int64_t{NRQ_TASK_STATUS_COMPLETED});
    ASSERT_EQ(nrq_task_extract_result(handle), int64_t{5050});
    nrq_task_release(handle);
  }
  ASSERT_TRUE(wait_for_active_at_most(baseline));

  // The scheduler can be initialized again after a full shutdown.
  nrq_scheduler_configure(1, 0);
  AddFrame frame{10, 32};
  void* handle =
      nrq_task_spawn(&frame, sizeof(frame), &add_step, NRQ_TASK_POOL_CPU);
  ASSERT_EQ(nrq_task_await_sync(handle), int64_t{42});
  nrq_task_release(handle);
  nrq_scheduler_shutdown();
}