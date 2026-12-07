import pathlib

H = pathlib.Path("runtime/include/nirqoba/runtime/scheduler.h")
s = H.read_text()
old = "int32_t nrq_task_suspend_on(void* target_handle);\n"
new = """int32_t nrq_task_suspend_on(void* target_handle);
// Multi-wait: park the current coroutine until one of the handles reaches a
// terminal state (`nrq_task_suspend_any`) or all of them do
// (`nrq_task_suspend_all`). Both answer 1 when the caller must suspend and 0
// when the wait is already satisfied, so a lowering can fall through without a
// spurious step. Handles may be spawned tasks, timers or pending tokens; a
// handle released before it resolves is dropped from the wait.
int32_t nrq_task_suspend_any(void** handles, int64_t count);
int32_t nrq_task_suspend_all(void** handles, int64_t count);
"""
if old not in s:
    raise SystemExit("header marker missing")
H.write_text(s.replace(old, new, 1), newline="\n")

T = pathlib.Path("tests/unit/scheduler_test.cpp")
t = T.read_text()
old_inc = "#include <cstdint>\n#include <vector>\n"
new_inc = "#include <cstdint>\n#include <thread>\n#include <vector>\n"
if old_inc not in t:
    raise SystemExit("include marker missing")
T.write_text(t.replace(old_inc, new_inc, 1), newline="\n")

tests = """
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
"""
T.write_text(T.read_text() + tests, newline="\n")
print("header and tests patched")
