#include "test_harness.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>
#include <vector>

#include "nirqoba/runtime/resilience.h"
#include "nirqoba/runtime/scheduler.h"

namespace {

NrqSupervisionPolicy base_policy(uint32_t max_children = 4) {
  NrqSupervisionPolicy policy{};
  policy.struct_size = sizeof(policy);
  policy.max_children = max_children;
  policy.max_restarts_per_child = 2;
  policy.max_total_restarts = 8;
  policy.backoff_base_ms = 0;
  policy.backoff_max_ms = 0;
  return policy;
}

NrqSupervisorStatus supervisor_status(void* supervisor) {
  NrqSupervisorStatus status{};
  status.struct_size = sizeof(status);
  EXPECT_EQ(nrq_supervisor_status(supervisor, &status), int32_t{0});
  return status;
}

bool wait_flag(const std::atomic<bool>& flag, int timeout_ms = 2000) {
  const auto limit =
      std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
  while (!flag.load(std::memory_order_acquire)) {
    if (std::chrono::steady_clock::now() >= limit) return false;
    std::this_thread::yield();
  }
  return true;
}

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

struct GatedFailFrame {
  std::atomic<bool>* release = nullptr;
  int64_t error_code = 0;
};

int64_t gated_fail_step(void* raw) {
  auto* frame = static_cast<GatedFailFrame*>(raw);
  while (frame->release != nullptr &&
         !frame->release->load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  nrq_task_fail_current(frame->error_code);
  return nrq_task_poll_step_status();
}

struct SleepFrame {
  int64_t state = 0;
  int64_t delay_ms = 1000;
  void* timer = nullptr;
  std::atomic<bool>* started = nullptr;
};

int64_t sleep_step(void* raw) {
  auto* frame = static_cast<SleepFrame*>(raw);
  if (frame->started != nullptr) {
    frame->started->store(true, std::memory_order_release);
  }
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
    nrq_task_release(frame->timer);
    frame->timer = nullptr;
    nrq_task_set_current_result(1);
    return NRQ_TASK_STEP_COMPLETED;
  }
  return NRQ_TASK_STEP_COMPLETED;
}

struct BlockingFrame {
  std::atomic<bool>* entered = nullptr;
  std::atomic<bool>* release = nullptr;
  int64_t result = 9;
};

int64_t blocking_step(void* raw) {
  auto* frame = static_cast<BlockingFrame*>(raw);
  if (frame->entered != nullptr) {
    frame->entered->store(true, std::memory_order_release);
  }
  while (frame->release != nullptr &&
         !frame->release->load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  nrq_task_set_current_result(frame->result);
  return NRQ_TASK_STEP_COMPLETED;
}

void* spawn_add(AddFrame* frame) {
  return nrq_task_spawn(frame, sizeof(*frame), &add_step, NRQ_TASK_POOL_CPU);
}

void* spawn_fail(FailFrame* frame) {
  return nrq_task_spawn(frame, sizeof(*frame), &fail_step, NRQ_TASK_POOL_CPU);
}

void* spawn_sleep(SleepFrame* frame) {
  return nrq_task_spawn(frame, sizeof(*frame), &sleep_step, NRQ_TASK_POOL_CPU);
}

struct RestartContext {
  int calls = 0;
  int mode = 0;  // 0 = fail, 1 = complete, 2 = sleep
  FailFrame fail{17};
  AddFrame add{20, 22};
  SleepFrame sleep{};
  std::vector<void*> created;
  std::vector<uint64_t> created_ids;
};

void* restart_factory(void* raw) {
  auto* context = static_cast<RestartContext*>(raw);
  ++context->calls;
  void* task = nullptr;
  if (context->mode == 0) {
    task = spawn_fail(&context->fail);
  } else if (context->mode == 1) {
    task = spawn_add(&context->add);
  } else {
    task = spawn_sleep(&context->sleep);
  }
  if (task != nullptr) {
    context->created.push_back(task);
    context->created_ids.push_back(nrq_resilience_task_id(task));
  }
  return task;
}

void cleanup_supervisor(void* supervisor, int64_t timeout_ms = 2000) {
  if (supervisor == nullptr) return;
  (void)nrq_supervisor_shutdown(supervisor, timeout_ms);
  (void)nrq_supervisor_destroy(supervisor);
}

struct BlockingRestartContext {
  std::atomic<int> calls{0};
  std::atomic<bool> entered{false};
  std::atomic<bool> release{false};
  AddFrame add{3, 4};
};

void* blocking_restart_factory(void* raw) {
  auto* context = static_cast<BlockingRestartContext*>(raw);
  context->calls.fetch_add(1, std::memory_order_acq_rel);
  context->entered.store(true, std::memory_order_release);
  while (!context->release.load(std::memory_order_acquire)) {
    std::this_thread::yield();
  }
  return spawn_add(&context->add);
}

}  // namespace

TEST(ResilienceSupervisorTest, PolicyValidationRejectsInvalidAndNonIdempotent) {
  ASSERT_EQ(nrq_supervisor_policy_validate(nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  NrqSupervisionPolicy policy = base_policy();
  ASSERT_EQ(nrq_supervisor_policy_validate(&policy), int32_t{0});
  policy.struct_size = sizeof(policy) - 1;
  ASSERT_EQ(nrq_supervisor_policy_validate(&policy),
            -NRQ_RESILIENCE_ERR_INVALID);
  policy = base_policy();
  policy.reserved = 1;
  ASSERT_EQ(nrq_supervisor_policy_validate(&policy),
            -NRQ_RESILIENCE_ERR_INVALID);
  policy = base_policy();
  policy.flags = 1u << 30;
  ASSERT_EQ(nrq_supervisor_policy_validate(&policy),
            -NRQ_RESILIENCE_ERR_INVALID);
  policy = base_policy();
  policy.max_children = 0;
  ASSERT_EQ(nrq_supervisor_policy_validate(&policy),
            -NRQ_RESILIENCE_ERR_INVALID);
  policy = base_policy(257);
  ASSERT_EQ(nrq_supervisor_policy_validate(&policy),
            -NRQ_RESILIENCE_ERR_INVALID);
  policy = base_policy(256);
  ASSERT_EQ(nrq_supervisor_policy_validate(&policy), int32_t{0});
  policy = base_policy();
  policy.max_restarts_per_child = 65;
  ASSERT_EQ(nrq_supervisor_policy_validate(&policy),
            -NRQ_RESILIENCE_ERR_INVALID);
  policy = base_policy();
  policy.max_total_restarts = 4097;
  ASSERT_EQ(nrq_supervisor_policy_validate(&policy),
            -NRQ_RESILIENCE_ERR_INVALID);
  policy = base_policy();
  policy.backoff_max_ms = 600001;
  ASSERT_EQ(nrq_supervisor_policy_validate(&policy),
            -NRQ_RESILIENCE_ERR_INVALID);
  policy = base_policy();
  policy.backoff_max_ms = 10;
  policy.backoff_base_ms = 11;
  ASSERT_EQ(nrq_supervisor_policy_validate(&policy),
            -NRQ_RESILIENCE_ERR_INVALID);
  // Restart flags require the explicit idempotency declaration.
  policy = base_policy();
  policy.flags = NRQ_RESILIENCE_SUPERVISE_RESTART_ON_FAILURE;
  ASSERT_EQ(nrq_supervisor_policy_validate(&policy),
            -NRQ_RESILIENCE_ERR_NON_IDEMPOTENT);
  policy.flags |= NRQ_RESILIENCE_SUPERVISE_RESTART_IDEMPOTENT;
  ASSERT_EQ(nrq_supervisor_policy_validate(&policy), int32_t{0});
}

TEST(ResilienceSupervisorTest, CreateAndAddValidation) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  void* sup = nullptr;
  ASSERT_EQ(nrq_supervisor_create(nullptr, nullptr, nullptr, &sup),
            -NRQ_RESILIENCE_ERR_INVALID);
  NrqSupervisionPolicy policy = base_policy();
  ASSERT_EQ(nrq_supervisor_create(&policy, nullptr, nullptr, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  policy.flags = NRQ_RESILIENCE_SUPERVISE_RESTART_ON_FAILURE |
                 NRQ_RESILIENCE_SUPERVISE_RESTART_IDEMPOTENT;
  ASSERT_EQ(nrq_supervisor_create(&policy, nullptr, nullptr, &sup),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(sup, nullptr);
  // Non-restart supervisor does not need a factory.
  policy = base_policy(1);
  ASSERT_EQ(nrq_supervisor_create(&policy, nullptr, nullptr, &sup), int32_t{0});
  ASSERT_NE(sup, nullptr);
  ASSERT_EQ(nrq_supervisor_add_task(nullptr, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  AddFrame frame{1, 2};
  void* done = spawn_add(&frame);
  ASSERT_NE(done, nullptr);
  ASSERT_EQ(nrq_task_await_sync(done), int64_t{3});
  ASSERT_EQ(nrq_supervisor_add_task(sup, done),
            -NRQ_RESILIENCE_ERR_STATE);
  nrq_task_release(done);
  SleepFrame sleep;
  sleep.delay_ms = 1000;
  void* live = spawn_sleep(&sleep);
  ASSERT_NE(live, nullptr);
  ASSERT_EQ(nrq_supervisor_add_task(sup, live), int32_t{0});
  ASSERT_EQ(nrq_supervisor_add_task(sup, live),
            -NRQ_RESILIENCE_ERR_STATE);
  AddFrame second_frame{3, 4};
  void* second = spawn_add(&second_frame);
  ASSERT_NE(second, nullptr);
  ASSERT_EQ(nrq_supervisor_add_task(sup, second),
            -NRQ_RESILIENCE_ERR_LIMIT);
  nrq_task_release(second);
  cleanup_supervisor(sup);
  nrq_task_release(live);
  nrq_scheduler_shutdown();
}

TEST(ResilienceSupervisorTest, WaitsForCompletedChildrenAndUpdatesStatus) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  NrqSupervisionPolicy policy = base_policy();
  void* sup = nullptr;
  ASSERT_EQ(nrq_supervisor_create(&policy, nullptr, nullptr, &sup), int32_t{0});
  ASSERT_NE(sup, nullptr);
  ASSERT_EQ(nrq_supervisor_wait(sup, -1), -NRQ_RESILIENCE_ERR_INVALID);
  // Empty supervisor completes immediately.
  ASSERT_EQ(nrq_supervisor_wait(sup, 100), int32_t{0});
  NrqSupervisorStatus status = supervisor_status(sup);
  ASSERT_EQ(status.outcome, NRQ_RESILIENCE_SUPERVISOR_OUTCOME_COMPLETED);
  ASSERT_EQ(status.active_children, uint32_t{0});
  SleepFrame sleep;
  sleep.delay_ms = 15;
  void* child = spawn_sleep(&sleep);
  ASSERT_NE(child, nullptr);
  ASSERT_EQ(nrq_supervisor_add_task(sup, child), int32_t{0});
  status = supervisor_status(sup);
  ASSERT_EQ(status.active_children, uint32_t{1});
  ASSERT_EQ(nrq_supervisor_wait(sup, 0), -NRQ_RESILIENCE_ERR_DEADLINE);
  ASSERT_EQ(nrq_supervisor_wait(sup, 2000), int32_t{0});
  status = supervisor_status(sup);
  ASSERT_EQ(status.outcome, NRQ_RESILIENCE_SUPERVISOR_OUTCOME_COMPLETED);
  ASSERT_EQ(status.active_children, uint32_t{0});
  ASSERT_EQ(status.total_restarts, uint32_t{0});
  ASSERT_EQ(status.failed_children, uint32_t{0});
  nrq_task_release(child);
  cleanup_supervisor(sup);
  nrq_scheduler_shutdown();
}

TEST(ResilienceSupervisorTest, FailureContainmentCancelsSiblings) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 1);
  NrqSupervisionPolicy policy = base_policy();
  policy.flags = NRQ_RESILIENCE_SUPERVISE_CANCEL_SIBLINGS_ON_FAILURE;
  void* sup = nullptr;
  ASSERT_EQ(nrq_supervisor_create(&policy, nullptr, nullptr, &sup), int32_t{0});
  std::atomic<bool> sibling_started{false};
  SleepFrame sibling_sleep;
  sibling_sleep.delay_ms = 5000;
  sibling_sleep.started = &sibling_started;
  void* sibling = spawn_sleep(&sibling_sleep);
  ASSERT_NE(sibling, nullptr);
  ASSERT_EQ(nrq_supervisor_add_task(sup, sibling), int32_t{0});
  ASSERT_TRUE(wait_flag(sibling_started));
  std::atomic<bool> fail_release{false};
  GatedFailFrame fail{&fail_release, 33};
  void* failing = nrq_task_spawn(&fail, sizeof(fail), &gated_fail_step,
                                 NRQ_TASK_POOL_CPU);
  ASSERT_NE(failing, nullptr);
  ASSERT_EQ(nrq_supervisor_add_task(sup, failing), int32_t{0});
  fail_release.store(true, std::memory_order_release);
  ASSERT_EQ(nrq_supervisor_wait(sup, 2000), int32_t{0});
  NrqTaskResilienceStatus sib_status{};
  sib_status.struct_size = sizeof(sib_status);
  ASSERT_EQ(nrq_resilience_task_status(sibling, &sib_status), int32_t{0});
  ASSERT_EQ(sib_status.state, NRQ_RESILIENCE_TASK_CANCELLED);
  ASSERT_EQ(sib_status.cancel_reason, NRQ_CANCEL_REASON_FAILURE);
  ASSERT_TRUE(sibling_started.load(std::memory_order_acquire));
  NrqSupervisorStatus status = supervisor_status(sup);
  ASSERT_EQ(status.failed_children, uint32_t{1});
  ASSERT_EQ(status.cancelled_children, uint32_t{1});
  ASSERT_EQ(status.total_restarts, uint32_t{0});
  ASSERT_EQ(status.restarts_refused, uint32_t{0});
  ASSERT_EQ(status.last_error, int32_t{0});
  nrq_task_release(failing);
  nrq_task_release(sibling);
  cleanup_supervisor(sup);
  nrq_scheduler_shutdown();
}

TEST(ResilienceSupervisorTest, RestartBoundsPerChildAndGivesUp) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  NrqSupervisionPolicy policy = base_policy();
  policy.flags = NRQ_RESILIENCE_SUPERVISE_RESTART_ON_FAILURE |
                 NRQ_RESILIENCE_SUPERVISE_RESTART_IDEMPOTENT;
  policy.max_restarts_per_child = 2;
  policy.max_total_restarts = 10;
  RestartContext context;
  void* sup = nullptr;
  ASSERT_EQ(nrq_supervisor_create(&policy, &restart_factory, &context, &sup),
            int32_t{0});
  FailFrame initial{9};
  void* child = spawn_fail(&initial);
  ASSERT_NE(child, nullptr);
  ASSERT_EQ(nrq_supervisor_add_task(sup, child), int32_t{0});
  ASSERT_EQ(nrq_supervisor_wait(sup, 3000), int32_t{0});
  ASSERT_EQ(context.calls, 2);
  ASSERT_EQ(context.created_ids.size(), std::size_t{2});
  NrqSupervisorStatus status = supervisor_status(sup);
  ASSERT_EQ(status.outcome, NRQ_RESILIENCE_SUPERVISOR_OUTCOME_GAVE_UP);
  ASSERT_EQ(status.total_restarts, uint32_t{2});
  ASSERT_EQ(status.restarts_refused, uint32_t{1});
  ASSERT_EQ(status.failed_children, uint32_t{3});
  ASSERT_EQ(status.active_children, uint32_t{0});
  ASSERT_EQ(status.last_error, -NRQ_RESILIENCE_ERR_LIMIT);
  ASSERT_EQ(status.last_failure_category, NRQ_RESILIENCE_CATEGORY_TASK);
  // Restart produced fresh task identities, never reusing the original task.
  const uint64_t child_id = nrq_resilience_task_id(child);
  for (uint64_t created_id : context.created_ids) {
    ASSERT_NE(created_id, uint64_t{0});
    ASSERT_NE(created_id, child_id);
  }
  ASSERT_NE(context.created_ids[0], context.created_ids[1]);
  nrq_task_release(child);
  cleanup_supervisor(sup);
  nrq_scheduler_shutdown();
}

TEST(ResilienceSupervisorTest, RestartBoundsTotalBudget) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  NrqSupervisionPolicy policy = base_policy();
  policy.flags = NRQ_RESILIENCE_SUPERVISE_RESTART_ON_FAILURE |
                 NRQ_RESILIENCE_SUPERVISE_RESTART_IDEMPOTENT;
  policy.max_restarts_per_child = 10;
  policy.max_total_restarts = 1;
  RestartContext context;
  void* sup = nullptr;
  ASSERT_EQ(nrq_supervisor_create(&policy, &restart_factory, &context, &sup),
            int32_t{0});
  FailFrame initial{5};
  void* child = spawn_fail(&initial);
  ASSERT_NE(child, nullptr);
  ASSERT_EQ(nrq_supervisor_add_task(sup, child), int32_t{0});
  ASSERT_EQ(nrq_supervisor_wait(sup, 3000), int32_t{0});
  ASSERT_EQ(context.calls, 1);
  NrqSupervisorStatus status = supervisor_status(sup);
  ASSERT_EQ(status.total_restarts, uint32_t{1});
  ASSERT_EQ(status.restarts_refused, uint32_t{1});
  ASSERT_EQ(status.failed_children, uint32_t{2});
  ASSERT_EQ(status.outcome, NRQ_RESILIENCE_SUPERVISOR_OUTCOME_GAVE_UP);
  ASSERT_EQ(status.last_error, -NRQ_RESILIENCE_ERR_LIMIT);
  nrq_task_release(child);
  cleanup_supervisor(sup);
  nrq_scheduler_shutdown();
}

TEST(ResilienceSupervisorTest, RestartOnTimeoutClassifiesDeadline) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  NrqSupervisionPolicy policy = base_policy();
  policy.flags = NRQ_RESILIENCE_SUPERVISE_RESTART_ON_TIMEOUT |
                 NRQ_RESILIENCE_SUPERVISE_RESTART_IDEMPOTENT;
  policy.max_restarts_per_child = 1;
  RestartContext context;
  context.mode = 1;  // replacement completes
  void* sup = nullptr;
  ASSERT_EQ(nrq_supervisor_create(&policy, &restart_factory, &context, &sup),
            int32_t{0});
  SleepFrame slow;
  slow.delay_ms = 5000;
  void* child = spawn_sleep(&slow);
  ASSERT_NE(child, nullptr);
  ASSERT_EQ(nrq_supervisor_add_task(sup, child), int32_t{0});
  ASSERT_EQ(nrq_resilience_task_narrow_deadline_ms(child, 25), int32_t{1});
  ASSERT_EQ(nrq_supervisor_wait(sup, 3000), int32_t{0});
  ASSERT_EQ(context.calls, 1);
  NrqSupervisorStatus status = supervisor_status(sup);
  ASSERT_EQ(status.outcome, NRQ_RESILIENCE_SUPERVISOR_OUTCOME_COMPLETED);
  ASSERT_EQ(status.total_restarts, uint32_t{1});
  ASSERT_EQ(status.failed_children, uint32_t{1});
  ASSERT_EQ(status.last_failure_category, NRQ_RESILIENCE_CATEGORY_DEADLINE);
  ASSERT_EQ(status.last_error, int32_t{0});
  nrq_task_release(child);
  cleanup_supervisor(sup);
  nrq_scheduler_shutdown();
}

TEST(ResilienceSupervisorTest, RestartFactoryFailureRefusesRestart) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  NrqSupervisionPolicy policy = base_policy();
  policy.flags = NRQ_RESILIENCE_SUPERVISE_RESTART_ON_FAILURE |
                 NRQ_RESILIENCE_SUPERVISE_RESTART_IDEMPOTENT;
  auto null_factory = [](void*) -> void* { return nullptr; };
  void* sup = nullptr;
  ASSERT_EQ(nrq_supervisor_create(&policy, null_factory, nullptr, &sup),
            int32_t{0});
  FailFrame fail{1};
  void* child = spawn_fail(&fail);
  ASSERT_NE(child, nullptr);
  ASSERT_EQ(nrq_supervisor_add_task(sup, child), int32_t{0});
  ASSERT_EQ(nrq_supervisor_wait(sup, 3000),
            -NRQ_RESILIENCE_ERR_UNAVAILABLE);
  NrqSupervisorStatus status = supervisor_status(sup);
  ASSERT_EQ(status.outcome, NRQ_RESILIENCE_SUPERVISOR_OUTCOME_GAVE_UP);
  ASSERT_EQ(status.total_restarts, uint32_t{0});
  ASSERT_EQ(status.restarts_refused, uint32_t{1});
  ASSERT_EQ(status.last_error, -NRQ_RESILIENCE_ERR_UNAVAILABLE);
  nrq_task_release(child);
  cleanup_supervisor(sup);
  nrq_scheduler_shutdown();
}

TEST(ResilienceSupervisorTest, RestartOnCancelledAndSupervisorCancelStops) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  NrqSupervisionPolicy policy = base_policy();
  policy.flags = NRQ_RESILIENCE_SUPERVISE_RESTART_ON_CANCELLED |
                 NRQ_RESILIENCE_SUPERVISE_RESTART_IDEMPOTENT;
  policy.max_restarts_per_child = 3;
  RestartContext context;
  context.mode = 2;  // replacement sleeps until supervisor cancel
  context.sleep.delay_ms = 5000;
  void* sup = nullptr;
  ASSERT_EQ(nrq_supervisor_create(&policy, &restart_factory, &context, &sup),
            int32_t{0});
  SleepFrame initial_sleep;
  initial_sleep.delay_ms = 5000;
  void* child = spawn_sleep(&initial_sleep);
  ASSERT_NE(child, nullptr);
  ASSERT_EQ(nrq_supervisor_add_task(sup, child), int32_t{0});
  ASSERT_EQ(nrq_resilience_task_cancel(child, NRQ_CANCEL_REASON_EXPLICIT),
            int32_t{1});
  // Cancellation of a suspended runner is observed asynchronously; poll until
  // the cancelled child is processed and its replacement is launched.
  const auto poll_limit =
      std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (context.calls == 0 &&
         std::chrono::steady_clock::now() < poll_limit) {
    (void)nrq_supervisor_poll(sup);
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  ASSERT_EQ(context.calls, 1);
  NrqSupervisorStatus status = supervisor_status(sup);
  ASSERT_EQ(status.total_restarts, uint32_t{1});
  ASSERT_EQ(status.cancelled_children, uint32_t{1});
  ASSERT_EQ(nrq_supervisor_cancel(sup), int32_t{0});
  ASSERT_EQ(nrq_supervisor_cancel(sup), int32_t{0});
  ASSERT_EQ(nrq_supervisor_wait(sup, 100), -NRQ_RESILIENCE_ERR_CANCELLED);
  // Replacement is cancelled with supervisor reason and no further restart.
  // Observe the still-owned replacement handle before the supervisor releases
  // it after observing its terminal state.
  ASSERT_EQ(context.created.size(), std::size_t{1});
  NrqTaskResilienceStatus task_status{};
  task_status.struct_size = sizeof(task_status);
  const auto cancel_limit =
      std::chrono::steady_clock::now() + std::chrono::seconds(2);
  do {
    ASSERT_EQ(nrq_resilience_task_status(context.created[0], &task_status),
              int32_t{0});
    if (task_status.state != NRQ_RESILIENCE_TASK_ACTIVE) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  } while (std::chrono::steady_clock::now() < cancel_limit);
  ASSERT_NE(task_status.state, NRQ_RESILIENCE_TASK_ACTIVE);
  ASSERT_EQ(task_status.state, NRQ_RESILIENCE_TASK_CANCELLED);
  ASSERT_EQ(task_status.cancel_reason, NRQ_CANCEL_REASON_SUPERVISOR);
  status = supervisor_status(sup);
  ASSERT_EQ(status.outcome, NRQ_RESILIENCE_SUPERVISOR_OUTCOME_CANCELLED);
  ASSERT_EQ(status.total_restarts, uint32_t{1});
  // Adding tasks after cancellation is refused.
  AddFrame extra{1, 1};
  void* extra_task = spawn_add(&extra);
  ASSERT_NE(extra_task, nullptr);
  ASSERT_EQ(nrq_supervisor_add_task(sup, extra_task),
            -NRQ_RESILIENCE_ERR_STATE);
  nrq_task_release(extra_task);
  nrq_task_release(child);
  cleanup_supervisor(sup);
  nrq_scheduler_shutdown();
}

TEST(ResilienceSupervisorTest, ShutdownBoundsWaitAndCleansChildren) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  NrqSupervisionPolicy policy = base_policy();
  policy.flags = NRQ_RESILIENCE_SUPERVISE_RESTART_ON_FAILURE |
                 NRQ_RESILIENCE_SUPERVISE_RESTART_IDEMPOTENT |
                 NRQ_RESILIENCE_SUPERVISE_RESTART_ON_CANCELLED;
  policy.max_restarts_per_child = 5;
  RestartContext context;
  context.mode = 0;
  void* sup = nullptr;
  ASSERT_EQ(nrq_supervisor_create(&policy, &restart_factory, &context, &sup),
            int32_t{0});
  std::atomic<bool> blocking_entered{false};
  std::atomic<bool> blocking_release{false};
  BlockingFrame blocking;
  blocking.entered = &blocking_entered;
  blocking.release = &blocking_release;
  void* child = nrq_task_spawn(&blocking, sizeof(blocking), &blocking_step,
                               NRQ_TASK_POOL_CPU);
  ASSERT_NE(child, nullptr);
  ASSERT_EQ(nrq_supervisor_add_task(sup, child), int32_t{0});
  ASSERT_TRUE(wait_flag(blocking_entered));
  // Destroy requires shutdown first; shutdown with zero timeout reports the
  // still-active child instead of blocking forever, and never restarts it.
  ASSERT_EQ(nrq_supervisor_destroy(sup), -NRQ_RESILIENCE_ERR_STATE);
  ASSERT_EQ(nrq_supervisor_shutdown(sup, 0), -NRQ_RESILIENCE_ERR_DEADLINE);
  ASSERT_EQ(nrq_supervisor_status(sup, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  blocking_release.store(true, std::memory_order_release);
  ASSERT_EQ(nrq_supervisor_shutdown(sup, 3000), int32_t{0});
  ASSERT_EQ(context.calls, 0);
  NrqSupervisorStatus status = supervisor_status(sup);
  ASSERT_EQ(status.outcome, NRQ_RESILIENCE_SUPERVISOR_OUTCOME_SHUTDOWN);
  ASSERT_EQ(status.active_children, uint32_t{0});
  nrq_task_release(child);
  ASSERT_EQ(nrq_supervisor_destroy(sup), int32_t{0});
  // Destroyed handle is removed from the live registry.
  ASSERT_EQ(nrq_supervisor_status(sup, &status),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_supervisor_wait(sup, 0), -NRQ_RESILIENCE_ERR_INVALID);
  nrq_scheduler_shutdown();
}

TEST(ResilienceSupervisorTest, BackoffDefersRestartAndShutdownAbandonsIt) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  NrqSupervisionPolicy policy = base_policy();
  policy.flags = NRQ_RESILIENCE_SUPERVISE_RESTART_ON_FAILURE |
                 NRQ_RESILIENCE_SUPERVISE_RESTART_IDEMPOTENT;
  policy.max_restarts_per_child = 4;
  policy.backoff_base_ms = 40;
  policy.backoff_max_ms = 80;
  RestartContext context;
  context.mode = 0;
  void* sup = nullptr;
  ASSERT_EQ(nrq_supervisor_create(&policy, &restart_factory, &context, &sup),
            int32_t{0});
  FailFrame initial{1};
  void* child = spawn_fail(&initial);
  ASSERT_NE(child, nullptr);
  ASSERT_EQ(nrq_supervisor_add_task(sup, child), int32_t{0});
  // Wait for the child to fail before polling so the poll deterministically
  // observes a terminal child and schedules the delayed restart.
  NrqTaskResilienceStatus initial_status{};
  initial_status.struct_size = sizeof(initial_status);
  const auto terminal_limit =
      std::chrono::steady_clock::now() + std::chrono::seconds(2);
  do {
    ASSERT_EQ(nrq_resilience_task_status(child, &initial_status),
              int32_t{0});
    if (initial_status.state != NRQ_RESILIENCE_TASK_ACTIVE) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  } while (std::chrono::steady_clock::now() < terminal_limit);
  ASSERT_EQ(initial_status.state, NRQ_RESILIENCE_TASK_FAILED);
  // First poll records the failure and schedules a delayed restart.
  ASSERT_EQ(nrq_supervisor_poll(sup), int32_t{0});
  ASSERT_EQ(context.calls, 0);
  NrqSupervisorStatus status = supervisor_status(sup);
  ASSERT_EQ(status.failed_children, uint32_t{1});
  ASSERT_EQ(status.total_restarts, uint32_t{0});
  // Shutdown discards the pending restart rather than invoking the factory.
  ASSERT_EQ(nrq_supervisor_shutdown(sup, 100), int32_t{0});
  ASSERT_EQ(context.calls, 0);
  status = supervisor_status(sup);
  ASSERT_EQ(status.outcome, NRQ_RESILIENCE_SUPERVISOR_OUTCOME_SHUTDOWN);
  ASSERT_EQ(status.total_restarts, uint32_t{0});
  nrq_task_release(child);
  cleanup_supervisor(sup);
  nrq_scheduler_shutdown();
}

TEST(ResilienceSupervisorTest, ExpiredBackoffEventuallyRestartsAndCompletes) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  NrqSupervisionPolicy policy = base_policy();
  policy.flags = NRQ_RESILIENCE_SUPERVISE_RESTART_ON_FAILURE |
                 NRQ_RESILIENCE_SUPERVISE_RESTART_IDEMPOTENT;
  policy.max_restarts_per_child = 2;
  policy.backoff_base_ms = 5;
  policy.backoff_max_ms = 10;
  RestartContext context;
  context.mode = 1;  // replacement completes successfully
  void* sup = nullptr;
  ASSERT_EQ(nrq_supervisor_create(&policy, &restart_factory, &context, &sup),
            int32_t{0});
  FailFrame initial{1};
  void* child = spawn_fail(&initial);
  ASSERT_NE(child, nullptr);
  ASSERT_EQ(nrq_supervisor_add_task(sup, child), int32_t{0});
  ASSERT_EQ(nrq_supervisor_wait(sup, 3000), int32_t{0});
  ASSERT_EQ(context.calls, 1);
  NrqSupervisorStatus status = supervisor_status(sup);
  ASSERT_EQ(status.outcome, NRQ_RESILIENCE_SUPERVISOR_OUTCOME_COMPLETED);
  ASSERT_EQ(status.total_restarts, uint32_t{1});
  ASSERT_EQ(status.failed_children, uint32_t{1});
  ASSERT_EQ(status.restarts_refused, uint32_t{0});
  nrq_task_release(child);
  cleanup_supervisor(sup);
  nrq_scheduler_shutdown();
}

TEST(ResilienceSupervisorTest, S13ShutdownIsIdempotentAndRejectsLateChildren) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  NrqSupervisionPolicy policy = base_policy();
  void* sup = nullptr;
  ASSERT_EQ(nrq_supervisor_create(&policy, nullptr, nullptr, &sup),
            int32_t{0});
  AddFrame frame{11, 31};
  void* child = spawn_add(&frame);
  ASSERT_NE(child, nullptr);
  ASSERT_EQ(nrq_supervisor_add_task(sup, child), int32_t{0});
  ASSERT_EQ(nrq_supervisor_wait(sup, 3000), int32_t{0});
  ASSERT_EQ(nrq_supervisor_shutdown(sup, 1000), int32_t{0});
  ASSERT_EQ(nrq_supervisor_shutdown(sup, 1000), int32_t{0});
  AddFrame late_frame{1, 2};
  void* late = spawn_add(&late_frame);
  ASSERT_NE(late, nullptr);
  ASSERT_EQ(nrq_supervisor_add_task(sup, late),
            -NRQ_RESILIENCE_ERR_STATE);
  NrqSupervisorStatus status = supervisor_status(sup);
  ASSERT_EQ(status.active_children, uint32_t{0});
  ASSERT_EQ(status.outcome, NRQ_RESILIENCE_SUPERVISOR_OUTCOME_SHUTDOWN);
  nrq_task_release(late);
  nrq_task_release(child);
  ASSERT_EQ(nrq_supervisor_destroy(sup), int32_t{0});
  ASSERT_EQ(nrq_supervisor_status(sup, &status),
            -NRQ_RESILIENCE_ERR_INVALID);
  nrq_scheduler_shutdown();
}

TEST(ResilienceSupervisorTest, ConcurrentPollDoesNotStartDuplicateRestart) {
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  NrqSupervisionPolicy policy = base_policy();
  policy.flags = NRQ_RESILIENCE_SUPERVISE_RESTART_ON_FAILURE |
                 NRQ_RESILIENCE_SUPERVISE_RESTART_IDEMPOTENT;
  policy.max_restarts_per_child = 2;
  policy.max_total_restarts = 2;
  BlockingRestartContext context;
  void* sup = nullptr;
  ASSERT_EQ(nrq_supervisor_create(&policy, &blocking_restart_factory,
                                  &context, &sup),
            int32_t{0});
  FailFrame initial{9};
  void* child = spawn_fail(&initial);
  ASSERT_NE(child, nullptr);
  ASSERT_EQ(nrq_supervisor_add_task(sup, child), int32_t{0});
  int32_t wait_rc = 0;
  std::thread waiter([&] { wait_rc = nrq_supervisor_wait(sup, 3000); });
  ASSERT_TRUE(wait_flag(context.entered));
  // While the factory is blocked, another poll must report no active child
  // and must not invoke the factory a second time for the same child.
  ASSERT_EQ(nrq_supervisor_poll(sup), int32_t{0});
  ASSERT_EQ(context.calls.load(std::memory_order_acquire), 1);
  // Shutdown cannot finish while the factory still holds the restart.
  ASSERT_EQ(nrq_supervisor_shutdown(sup, 20),
            -NRQ_RESILIENCE_ERR_DEADLINE);
  ASSERT_EQ(nrq_supervisor_destroy(sup), -NRQ_RESILIENCE_ERR_STATE);
  context.release.store(true, std::memory_order_release);
  waiter.join();
  ASSERT_TRUE(wait_rc == -NRQ_RESILIENCE_ERR_CANCELLED || wait_rc == 0);
  ASSERT_EQ(context.calls.load(std::memory_order_acquire), 1);
  NrqSupervisorStatus status = supervisor_status(sup);
  ASSERT_EQ(status.total_restarts, uint32_t{0});
  ASSERT_EQ(nrq_supervisor_shutdown(sup, 2000), int32_t{0});
  ASSERT_EQ(nrq_supervisor_destroy(sup), int32_t{0});
  nrq_task_release(child);
  nrq_scheduler_shutdown();
}
