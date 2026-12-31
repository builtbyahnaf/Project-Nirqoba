#include "test_harness.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>
#include <vector>

#include "nirqoba/runtime/resilience.h"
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

struct FailFrame {
  int64_t error_code;
};

int64_t fail_step(void* raw) {
  auto* frame = static_cast<FailFrame*>(raw);
  nrq_task_fail_current(frame->error_code);
  return nrq_task_poll_step_status();
}

struct SleepFrame {
  int64_t state;
  int64_t delay_ms;
  void* timer;
};

int64_t sleep_step(void* raw) {
  auto* frame = static_cast<SleepFrame*>(raw);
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
    nrq_task_set_current_result(7);
    return NRQ_TASK_STEP_COMPLETED;
  }
  return NRQ_TASK_STEP_COMPLETED;
}

NrqTaskResilienceStatus snapshot(void* task) {
  NrqTaskResilienceStatus status{};
  status.struct_size = sizeof(status);
  EXPECT_EQ(nrq_resilience_task_status(task, &status), int32_t{0});
  return status;
}

void cleanup_pending(void* token) {
  if (token == nullptr) return;
  nrq_task_cancel(token);
  nrq_task_resolve_cancelled(token);
  nrq_task_release(token);
}

}  // namespace

TEST(ResilienceTaskTest, RejectsInvalidInputs) {
  nrq_scheduler_shutdown();
  NrqTaskResilienceStatus status{};
  status.struct_size = sizeof(status);
  ASSERT_EQ(nrq_resilience_task_status(nullptr, &status),
            -NRQ_RESILIENCE_ERR_INVALID);
  void* token = nrq_task_pending();
  ASSERT_NE(token, nullptr);
  ASSERT_EQ(nrq_resilience_task_status(token, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  NrqTaskResilienceStatus wrong{};
  wrong.struct_size = sizeof(wrong) - 1;
  ASSERT_EQ(nrq_resilience_task_status(token, &wrong),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_resilience_task_id(nullptr), uint64_t{0});
  ASSERT_TRUE(nrq_resilience_task_id(token) != 0);
  ASSERT_EQ(nrq_resilience_task_cancel(nullptr, NRQ_CANCEL_REASON_EXPLICIT),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_resilience_task_cancel(token, NRQ_CANCEL_REASON_NONE),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_resilience_task_cancel(token, 99),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_resilience_task_narrow_deadline_ms(nullptr, 10),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_resilience_task_narrow_deadline_ms(token, -1),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_resilience_task_set_deadline(nullptr, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  NrqDeadline deadline{};
  ASSERT_EQ(nrq_resilience_task_set_deadline(token, &deadline),
            int32_t{0});  // no-deadline input is a no-op
  deadline.flags = 0xff;
  ASSERT_EQ(nrq_resilience_task_set_deadline(token, &deadline),
            -NRQ_RESILIENCE_ERR_INVALID);
  deadline.flags = NRQ_RESILIENCE_DEADLINE_FLAG_HAS;
  deadline.reserved = 1;
  ASSERT_EQ(nrq_resilience_task_set_deadline(token, &deadline),
            -NRQ_RESILIENCE_ERR_INVALID);
  deadline.reserved = 0;
  deadline.deadline_ns = -1;
  ASSERT_EQ(nrq_resilience_task_set_deadline(token, &deadline),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_resilience_task_deadline_ns(nullptr), int64_t{-1});
  int64_t bits = 0;
  ASSERT_EQ(nrq_resilience_task_result_bits(nullptr, &bits),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_resilience_task_result_bits(token, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  // Active tasks have no observable scalar result yet.
  ASSERT_EQ(nrq_resilience_task_result_bits(token, &bits),
            -NRQ_RESILIENCE_ERR_STATE);
  cleanup_pending(token);
  ASSERT_EQ(nrq_scheduler_active_task_count(), int64_t{0});
  nrq_scheduler_shutdown();
}

TEST(ResilienceTaskTest, CompletedTaskReportsResultAndFlags) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  AddFrame frame{40, 2};
  void* task = nrq_task_spawn(&frame, sizeof(frame), &add_step,
                              NRQ_TASK_POOL_CPU);
  ASSERT_NE(task, nullptr);
  ASSERT_EQ(nrq_task_await_sync(task), int64_t{42});
  NrqTaskResilienceStatus status = snapshot(task);
  ASSERT_EQ(status.task_id, nrq_resilience_task_id(task));
  ASSERT_EQ(status.state, NRQ_RESILIENCE_TASK_COMPLETED);
  ASSERT_EQ(status.category, NRQ_RESILIENCE_CATEGORY_NONE);
  ASSERT_EQ(status.cancel_reason, NRQ_CANCEL_REASON_NONE);
  ASSERT_EQ(status.error_code, int32_t{0});
  ASSERT_EQ(status.result_bits, int64_t{42});
  ASSERT_EQ(status.deadline_ns, int64_t{0});
  ASSERT_EQ(status.remaining_ms, int64_t{-1});
  ASSERT_EQ(status.cancel_requested, uint32_t{0});
  ASSERT_EQ(status.deadline_expired, uint32_t{0});
  ASSERT_TRUE(status.transitions >= 1);
  ASSERT_TRUE((status.flags & NRQ_RESILIENCE_TASK_FLAG_TERMINAL) != 0);
  ASSERT_TRUE((status.flags & NRQ_RESILIENCE_TASK_FLAG_COMPLETED) != 0);
  ASSERT_TRUE((status.flags & NRQ_RESILIENCE_TASK_FLAG_FAILED) == 0);
  int64_t bits = 0;
  ASSERT_EQ(nrq_resilience_task_result_bits(task, &bits), int32_t{0});
  ASSERT_EQ(bits, int64_t{42});
  // Cancelling a terminal task is an idempotent no-op.
  ASSERT_EQ(nrq_resilience_task_cancel(task, NRQ_CANCEL_REASON_EXPLICIT),
            int32_t{0});
  ASSERT_EQ(snapshot(task).cancel_reason, NRQ_CANCEL_REASON_NONE);
  nrq_task_release(task);
  ASSERT_EQ(nrq_scheduler_active_task_count(), int64_t{0});
  nrq_scheduler_shutdown();
}

TEST(ResilienceTaskTest, PendingTaskStickyCancelAndUniqueIds) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  void* first = nrq_task_pending();
  void* second = nrq_task_pending();
  ASSERT_NE(first, nullptr);
  ASSERT_NE(second, nullptr);
  ASSERT_NE(nrq_resilience_task_id(first), uint64_t{0});
  ASSERT_NE(nrq_resilience_task_id(first), nrq_resilience_task_id(second));
  NrqTaskResilienceStatus status = snapshot(first);
  ASSERT_EQ(status.state, NRQ_RESILIENCE_TASK_ACTIVE);
  ASSERT_EQ(status.category, NRQ_RESILIENCE_CATEGORY_NONE);
  ASSERT_EQ(status.flags & NRQ_RESILIENCE_TASK_FLAG_TERMINAL, uint32_t{0});
  ASSERT_EQ(nrq_resilience_task_cancel(first, NRQ_CANCEL_REASON_EXPLICIT),
            int32_t{1});
  status = snapshot(first);
  ASSERT_EQ(status.state, NRQ_RESILIENCE_TASK_CANCELLED);
  ASSERT_EQ(status.category, NRQ_RESILIENCE_CATEGORY_CANCELLED);
  ASSERT_EQ(status.cancel_reason, NRQ_CANCEL_REASON_EXPLICIT);
  ASSERT_EQ(status.cancel_requested, uint32_t{1});
  ASSERT_TRUE((status.flags & NRQ_RESILIENCE_TASK_FLAG_TERMINAL) != 0);
  ASSERT_TRUE((status.flags & NRQ_RESILIENCE_TASK_FLAG_CANCELLED) != 0);
  ASSERT_TRUE((status.flags & NRQ_RESILIENCE_TASK_FLAG_CANCEL_REQUESTED) != 0);
  // First reason is sticky and repeated requests report 0.
  ASSERT_EQ(nrq_resilience_task_cancel(first, NRQ_CANCEL_REASON_DEADLINE),
            int32_t{0});
  ASSERT_EQ(snapshot(first).cancel_reason, NRQ_CANCEL_REASON_EXPLICIT);
  int64_t bits = 99;
  ASSERT_EQ(nrq_resilience_task_result_bits(first, &bits),
            -NRQ_RESILIENCE_ERR_STATE);
  ASSERT_EQ(snapshot(first).result_bits, int64_t{0});
  nrq_task_resolve_cancelled(first);
  nrq_task_release(first);
  cleanup_pending(second);
  ASSERT_EQ(nrq_scheduler_active_task_count(), int64_t{0});
  nrq_scheduler_shutdown();
}

TEST(ResilienceTaskTest, FailedTaskReportsTaskCategory) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  FailFrame frame{42};
  void* task = nrq_task_spawn(&frame, sizeof(frame), &fail_step,
                              NRQ_TASK_POOL_CPU);
  ASSERT_NE(task, nullptr);
  ASSERT_EQ(nrq_task_await_sync(task), int64_t{0});
  NrqTaskResilienceStatus status = snapshot(task);
  ASSERT_EQ(status.state, NRQ_RESILIENCE_TASK_FAILED);
  ASSERT_EQ(status.category, NRQ_RESILIENCE_CATEGORY_TASK);
  ASSERT_EQ(status.cancel_reason, NRQ_CANCEL_REASON_FAILURE);
  ASSERT_EQ(status.error_code, int32_t{42});
  ASSERT_EQ(status.result_bits, int64_t{0});
  ASSERT_TRUE((status.flags & NRQ_RESILIENCE_TASK_FLAG_TERMINAL) != 0);
  ASSERT_TRUE((status.flags & NRQ_RESILIENCE_TASK_FLAG_FAILED) != 0);
  ASSERT_TRUE((status.flags & NRQ_RESILIENCE_TASK_FLAG_FAILURE_PROPAGATED) !=
              0);
  ASSERT_EQ(snapshot(task).state, NRQ_RESILIENCE_TASK_FAILED);
  int64_t bits = 0;
  ASSERT_EQ(nrq_resilience_task_result_bits(task, &bits),
            -NRQ_RESILIENCE_ERR_STATE);
  ASSERT_EQ(nrq_resilience_task_cancel(task, NRQ_CANCEL_REASON_EXPLICIT),
            int32_t{0});
  ASSERT_EQ(snapshot(task).cancel_reason, NRQ_CANCEL_REASON_FAILURE);
  nrq_task_release(task);
  nrq_scheduler_shutdown();
}

TEST(ResilienceTaskTest, FailedWithTimeoutErrorClassifiesAsDeadline) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  FailFrame frame{124};
  void* task = nrq_task_spawn(&frame, sizeof(frame), &fail_step,
                              NRQ_TASK_POOL_CPU);
  ASSERT_NE(task, nullptr);
  ASSERT_EQ(nrq_task_await_sync(task), int64_t{0});
  NrqTaskResilienceStatus status = snapshot(task);
  ASSERT_EQ(status.state, NRQ_RESILIENCE_TASK_FAILED);
  ASSERT_EQ(status.error_code, int32_t{124});
  ASSERT_EQ(status.category, NRQ_RESILIENCE_CATEGORY_DEADLINE);
  nrq_task_release(task);
  nrq_scheduler_shutdown();
}

TEST(ResilienceTaskTest, DeadlineArithmeticNeverExtendsTaskBound) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  void* token = nrq_task_pending();
  ASSERT_NE(token, nullptr);
  ASSERT_EQ(nrq_resilience_task_narrow_deadline_ms(token, 1000),
            int32_t{1});
  const int64_t first = nrq_resilience_task_deadline_ns(token);
  ASSERT_TRUE(first > 0);
  // A later, larger timeout cannot extend the existing bound.
  ASSERT_EQ(nrq_resilience_task_narrow_deadline_ms(token, 60000),
            int32_t{0});
  ASSERT_EQ(nrq_resilience_task_deadline_ns(token), first);
  // No-deadline input is a no-op, not a reset.
  NrqDeadline none{};
  ASSERT_EQ(nrq_resilience_task_set_deadline(token, &none), int32_t{0});
  ASSERT_EQ(nrq_resilience_task_deadline_ns(token), first);
  // A narrower absolute deadline replaces the bound.
  int64_t now = 0;
  ASSERT_EQ(nrq_resilience_monotonic_ns(&now), int32_t{0});
  NrqDeadline earlier{};
  ASSERT_EQ(nrq_deadline_from_ns(now + 100000000, &earlier), int32_t{0});
  ASSERT_EQ(nrq_resilience_task_set_deadline(token, &earlier), int32_t{1});
  ASSERT_TRUE(nrq_resilience_task_deadline_ns(token) < first);
  ASSERT_TRUE(nrq_resilience_task_deadline_ns(token) > 0);
  nrq_task_cancel(token);
  nrq_task_resolve_cancelled(token);
  nrq_task_release(token);
  nrq_scheduler_shutdown();
}

TEST(ResilienceTaskTest, ExpiredDeadlineReportsTimedOut) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  void* token = nrq_task_pending();
  ASSERT_NE(token, nullptr);
  ASSERT_EQ(nrq_resilience_task_narrow_deadline_ms(token, 0), int32_t{1});
  NrqTaskResilienceStatus status = snapshot(token);
  ASSERT_EQ(status.state, NRQ_RESILIENCE_TASK_TIMED_OUT);
  ASSERT_EQ(status.category, NRQ_RESILIENCE_CATEGORY_DEADLINE);
  ASSERT_EQ(status.cancel_reason, NRQ_CANCEL_REASON_DEADLINE);
  ASSERT_EQ(status.deadline_expired, uint32_t{1});
  ASSERT_EQ(status.cancel_requested, uint32_t{1});
  ASSERT_EQ(status.remaining_ms, int64_t{0});
  ASSERT_TRUE((status.flags & NRQ_RESILIENCE_TASK_FLAG_TERMINAL) != 0);
  ASSERT_TRUE((status.flags & NRQ_RESILIENCE_TASK_FLAG_TIMED_OUT) != 0);
  ASSERT_TRUE((status.flags & NRQ_RESILIENCE_TASK_FLAG_DEADLINE_EXPIRED) != 0);
  nrq_task_resolve_cancelled(token);
  nrq_task_release(token);
  nrq_scheduler_shutdown();
}

TEST(ResilienceTaskTest, FutureDeadlineWatcherCancelsTask) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  void* token = nrq_task_pending();
  ASSERT_NE(token, nullptr);
  ASSERT_EQ(nrq_resilience_task_narrow_deadline_ms(token, 25), int32_t{1});
  NrqTaskResilienceStatus status{};
  const auto limit =
      std::chrono::steady_clock::now() + std::chrono::seconds(2);
  do {
    status = snapshot(token);
    if (status.state != NRQ_RESILIENCE_TASK_ACTIVE) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  } while (std::chrono::steady_clock::now() < limit);
  ASSERT_EQ(status.state, NRQ_RESILIENCE_TASK_TIMED_OUT);
  ASSERT_EQ(status.category, NRQ_RESILIENCE_CATEGORY_DEADLINE);
  ASSERT_EQ(status.cancel_reason, NRQ_CANCEL_REASON_DEADLINE);
  ASSERT_EQ(status.deadline_expired, uint32_t{1});
  ASSERT_EQ(status.remaining_ms, int64_t{0});
  ASSERT_TRUE((status.flags & NRQ_RESILIENCE_TASK_FLAG_TIMED_OUT) != 0);
  nrq_task_resolve_cancelled(token);
  nrq_task_release(token);
  nrq_scheduler_shutdown();
}

TEST(ResilienceTaskTest, DeadlineOperationsRejectTerminalTask) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  AddFrame frame{1, 2};
  void* task = nrq_task_spawn(&frame, sizeof(frame), &add_step,
                              NRQ_TASK_POOL_CPU);
  ASSERT_NE(task, nullptr);
  ASSERT_EQ(nrq_task_await_sync(task), int64_t{3});
  ASSERT_EQ(nrq_resilience_task_narrow_deadline_ms(task, 50),
            -NRQ_RESILIENCE_ERR_STATE);
  NrqDeadline deadline{};
  ASSERT_EQ(nrq_deadline_after_ms(50, &deadline), int32_t{0});
  ASSERT_EQ(nrq_resilience_task_set_deadline(task, &deadline),
            -NRQ_RESILIENCE_ERR_STATE);
  ASSERT_EQ(nrq_resilience_task_deadline_ns(task), int64_t{0});
  nrq_task_release(task);
  nrq_scheduler_shutdown();
}

TEST(ResilienceTaskTest, StatusReadsAreSafeDuringCompletion) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  SleepFrame frame{0, 10, nullptr};
  void* task = nrq_task_spawn(&frame, sizeof(frame), &sleep_step,
                              NRQ_TASK_POOL_CPU);
  ASSERT_NE(task, nullptr);
  std::atomic<bool> done{false};
  std::atomic<bool> valid{true};
  std::thread reader([&] {
    while (!done.load(std::memory_order_acquire)) {
      NrqTaskResilienceStatus status{};
      status.struct_size = sizeof(status);
      if (nrq_resilience_task_status(task, &status) != 0 ||
          status.state < NRQ_RESILIENCE_TASK_ACTIVE ||
          status.state > NRQ_RESILIENCE_TASK_TIMED_OUT) {
        valid.store(false, std::memory_order_release);
      }
    }
  });
  const int64_t awaited = nrq_task_await_sync(task);
  done.store(true, std::memory_order_release);
  reader.join();
  ASSERT_EQ(awaited, int64_t{7});
  ASSERT_TRUE(valid.load(std::memory_order_acquire));
  NrqTaskResilienceStatus status = snapshot(task);
  ASSERT_EQ(status.state, NRQ_RESILIENCE_TASK_COMPLETED);
  ASSERT_EQ(status.result_bits, int64_t{7});
  int64_t bits = 0;
  ASSERT_EQ(nrq_resilience_task_result_bits(task, &bits), int32_t{0});
  ASSERT_EQ(bits, int64_t{7});
  nrq_task_release(task);
  nrq_scheduler_shutdown();
}
