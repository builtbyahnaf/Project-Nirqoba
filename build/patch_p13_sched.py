import io, sys

def patch(path, pairs):
    with open(path, 'rb') as f:
        data = f.read().decode('utf-8')
    crlf = '\r\n' in data
    text = data.replace('\r\n', '\n')
    for old, new in pairs:
        n = text.count(old)
        if n != 1:
            print('ANCHOR COUNT %d in %s:\n%s' % (n, path, old[:300]))
            sys.exit(1)
        text = text.replace(old, new)
    if crlf:
        text = text.replace('\n', '\r\n')
    with open(path, 'wb') as f:
        f.write(text.encode('utf-8'))
    print('patched', path, 'crlf=%s' % crlf)

H = 'runtime/include/nirqoba/runtime/scheduler.h'
C = 'runtime/src/scheduler.cpp'

patch(H, [
("""// Coroutine suspension, continuation registration, and awaiting.
int64_t nrq_task_await_sync(void* handle);""",
"""// A pending completion token: a suspended task with no step of its own that a
// runtime subsystem (channel, stream, async mutex) resolves once the operation
// it stands for can finish. The waiting coroutine suspends on it exactly like on
// a spawned task, so cancellation and structured-concurrency scopes apply to a
// pending operation with no extra machinery.
//
// The token is created already suspended and holds one reference for the
// resolver: `nrq_task_resolve` completes it with a packed result and drops that
// reference, and calling it again on the same token is a use-after-release.
void* nrq_task_pending(void);
void nrq_task_resolve(void* handle, int64_t result_bits);
void nrq_task_resolve_cancelled(void* handle);

// Timeout regions (`with_timeout(duration) { ... }`). Entering one opens a child
// scope and arms a timer against the I/O reactor; expiry cancels the scope, so
// every suspension point inside aborts and the deadline error propagates out of
// the region's exit like any other scope failure.
#define NRQ_TIMEOUT_ERROR 124

void* nrq_timeout_enter(int64_t milliseconds);
// Disarms the timer, closes the region's scope, and reports 1 when the deadline
// had already expired.
int32_t nrq_timeout_exit(void* state);

// Coroutine suspension, continuation registration, and awaiting.
int64_t nrq_task_await_sync(void* handle);"""),
])

patch(C, [
("""struct TaskScope;

struct Task {""",
"""struct TaskScope;
struct TimeoutState;

struct Task {"""),

("""  TaskScope* parent_scope = nullptr;
  std::vector<Task*> waiters;
""",
"""  TaskScope* parent_scope = nullptr;
  std::vector<Task*> waiters;
  // Set only on a timer armed by `nrq_timeout_enter`: the region the entry
  // cancels when the deadline passes.
  TimeoutState* timeout_state = nullptr;
"""),

("""struct WorkerPool {""",
"""// A timed region. The timer task and the entering caller each hold a reference,
// and the scope is detached under the mutex before it is closed, so the reactor
// never touches a scope that the region already exited.
struct TimeoutState {
  std::atomic<int32_t> refs{1};
  std::mutex mutex;
  TaskScope* scope = nullptr;
  Task* timer = nullptr;
  bool expired = false;
};

void retain_timeout_state(TimeoutState* state) {
  if (state) state->refs.fetch_add(1, std::memory_order_relaxed);
}

void release_timeout_state(TimeoutState* state) {
  if (state && state->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
    delete state;
  }
}

struct WorkerPool {"""),

("""    for (Task* task : ready) {
      if (shutting_down || task_is_cancelled(task)) {
        finish_task(task, TaskState::Cancelled, 0, 0);
      } else {
        int64_t payload = 0;
        {
          std::lock_guard<std::mutex> lock(task->mutex);
          payload = task->result_bits;
        }
        finish_task(task, TaskState::Completed, payload, 0);
      }
      release_task(task);
    }""",
"""    for (Task* task : ready) {
      TimeoutState* timeout = nullptr;
      {
        std::lock_guard<std::mutex> lock(task->mutex);
        timeout = task->timeout_state;
      }
      if (shutting_down || task_is_cancelled(task)) {
        finish_task(task, TaskState::Cancelled, 0, 0);
      } else {
        int64_t payload = 0;
        {
          std::lock_guard<std::mutex> lock(task->mutex);
          payload = task->result_bits;
        }
        // A deadline carries no value: reaching it cancels the region it was
        // armed for, which aborts every suspension point inside and leaves the
        // timeout error on the scope for the region's exit to propagate.
        if (timeout != nullptr) {
          std::lock_guard<std::mutex> lock(timeout->mutex);
          if (timeout->scope != nullptr) {
            timeout->expired = true;
            cancel_scope_tree(timeout->scope, NRQ_TIMEOUT_ERROR);
          }
        }
        finish_task(task, TaskState::Completed, payload, 0);
      }
      if (timeout != nullptr) release_timeout_state(timeout);
      release_task(task);
    }"""),

("""}  // namespace

namespace nirq::runtime {""",
"""// Arms a deadline for a timed region. The wheel owns one reference to the
// region, and the caller owns the suspended task handle the region disarms.
void* spawn_timeout_timer(int64_t milliseconds, TimeoutState* state) {
  ensure_scheduler_initialized();
  if (milliseconds < 0) milliseconds = 0;

  Task* task = new Task();
  task->pool_kind = NRQ_TASK_POOL_IO;
  task->state = TaskState::Suspended;
  task->exec_state.store(ExecIdle, std::memory_order_release);
  task->timeout_state = state;
  retain_timeout_state(state);

  Scheduler& sched = scheduler();
  sched.active_tasks.fetch_add(1, std::memory_order_relaxed);
  attach_task_to_current_scope(task);

  retain_task(task);
  const Clock::time_point deadline =
      Clock::now() + std::chrono::milliseconds(milliseconds);
  {
    std::lock_guard<std::mutex> lock(sched.timer_mutex);
    sched.timers.push(TimerEntry{deadline, task});
  }
  sched.timer_cv.notify_one();
  return static_cast<void*>(task);
}

// A suspended token with no step: whoever holds the queue entry resolves it.
void* spawn_pending_task() {
  ensure_scheduler_initialized();

  Task* task = new Task();
  task->pool_kind = NRQ_TASK_POOL_CPU;
  task->state = TaskState::Suspended;
  task->exec_state.store(ExecIdle, std::memory_order_release);

  Scheduler& sched = scheduler();
  sched.active_tasks.fetch_add(1, std::memory_order_relaxed);
  attach_task_to_current_scope(task);

  // The resolver holds its own reference: the awaiting coroutine may release
  // its handle long before the operation is resolved, and the token still has
  // to be completable by the subsystem that queued it.
  retain_task(task);
  return static_cast<void*>(task);
}

}  // namespace

namespace nirq::runtime {"""),

("""void nrq_task_release(void* handle) {
  release_task(static_cast<Task*>(handle));
}""",
"""void nrq_task_release(void* handle) {
  release_task(static_cast<Task*>(handle));
}

void* nrq_task_pending(void) {
  return spawn_pending_task();
}

void nrq_task_resolve(void* handle, int64_t result_bits) {
  Task* task = static_cast<Task*>(handle);
  if (!task) return;
  finish_task(task, TaskState::Completed, result_bits, 0);
  release_task(task);
}

void nrq_task_resolve_cancelled(void* handle) {
  Task* task = static_cast<Task*>(handle);
  if (!task) return;
  finish_task(task, TaskState::Cancelled, 0, 0);
  release_task(task);
}

void* nrq_timeout_enter(int64_t milliseconds) {
  TimeoutState* state = new TimeoutState();
  state->scope = static_cast<TaskScope*>(nrq_scope_enter());
  state->timer = static_cast<Task*>(spawn_timeout_timer(milliseconds, state));
  return static_cast<void*>(state);
}

int32_t nrq_timeout_exit(void* raw_state) {
  TimeoutState* state = static_cast<TimeoutState*>(raw_state);
  if (!state) return 0;

  if (state->timer != nullptr) {
    // Disarming before the scope closes means a deadline that has not passed can
    // no longer reach it; a task already cancelled drops out of the wheel.
    nrq_task_cancel(static_cast<void*>(state->timer));
    nrq_task_release(static_cast<void*>(state->timer));
    state->timer = nullptr;
  }

  TaskScope* scope = nullptr;
  int32_t expired = 0;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    scope = state->scope;
    state->scope = nullptr;
    expired = state->expired ? 1 : 0;
  }

  nrq_scope_exit(static_cast<void*>(scope));
  release_timeout_state(state);
  return expired;
}"""),
])
