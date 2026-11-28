#include "test_harness.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <vector>

#include "nirqoba/runtime/scheduler.h"

namespace {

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

