// runtime/src/scheduler.cpp
// Coroutine runtime, configurable CPU/IO worker pools, non-blocking timer/IO
// reactor, structured concurrency scopes, and cooperative cancellation.
//
// Synchronous isolation: nothing in this translation unit allocates queues or
// spawns threads until a program explicitly invokes `task_scope`, `launch`,
// `launch_io`, `task.sleep`, or `task.io_work`. Synchronous programs observe
// the uninitialized scheduler at shutdown and return without tearing anything
// down, while still taking the lifecycle lock so a concurrent first spawn
// cannot initialize the pools after shutdown has already returned.

#include "nirqoba/runtime/scheduler.h"
#include "nirqoba/runtime/fatal.h"
#include "nirqoba/runtime/resilience.h"
#include "nirqoba/runtime/time_ops.h"
#include "resilience_internal.h"

#include "runtime_shutdown.h"
#include "scheduler_internal.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <set>
#include <thread>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
// Test seam: runs after a timer task has been accounted/attached and before it
// takes the timer lock to publish a wheel entry, so a test can retire the
// scheduler in that window.
void (*debug_timer_arm_hook)() = nullptr;

void run_timer_arm_hook() {
  if (debug_timer_arm_hook != nullptr) {
    auto hook = debug_timer_arm_hook;
    debug_timer_arm_hook = nullptr;
    hook();
  }
}

// Test seam: runs while a priority change holds the pool lock after capturing
// the queued deque and before moving the task between lanes.
void (*debug_priority_hook)() = nullptr;

void run_priority_hook() {
  if (debug_priority_hook != nullptr) {
    auto hook = debug_priority_hook;
    debug_priority_hook = nullptr;
    hook();
  }
}

// Test seam: runs in group.wait after the pending count reaches zero and
// before the waiter leaves, so a test can hold a waiter inside the group while
// destroy tries to retire it.
void (*debug_group_wait_hook)() = nullptr;

void run_group_wait_hook() {
  if (debug_group_wait_hook != nullptr) {
    auto hook = debug_group_wait_hook;
    debug_group_wait_hook = nullptr;
    hook();
  }
}

// Test seam: runs while the first initialization holds the lifecycle lock,
// before any pool starts, so a test can race shutdown against that window.
void (*debug_scheduler_init_hook)() = nullptr;

void run_scheduler_init_hook() {
  if (debug_scheduler_init_hook != nullptr) {
    auto hook = debug_scheduler_init_hook;
    debug_scheduler_init_hook = nullptr;
    hook();
  }
}
#else
void run_timer_arm_hook() {}
void run_priority_hook() {}
void run_group_wait_hook() {}
void run_scheduler_init_hook() {}
#endif

enum class TaskState : int32_t {
  Pending = 0,
  Running = 1,
  Suspended = 2,
  Completed = 3,
  Failed = 4,
  Cancelled = 5,
};

// Two-phase atomic execution state preventing concurrent step execution and
// lost wakeups between coroutine suspension and waiter notification.
enum ExecState : int32_t {
  ExecIdle = 0,
  ExecRunning = 1,
  ExecSuspended = 2,
  ExecScheduled = 3,
  ExecReschedulePending = 4,
};

struct TaskScope;
struct TimeoutState;
struct DeadlineWatch;
struct WaitGroup;
struct TaskGroup;
struct WorkDeque;
struct WorkerPool;

std::atomic<uint64_t> g_next_task_id{1};

struct Task {
  std::atomic<uint32_t> refs{1};
  std::mutex mutex;
  std::condition_variable done_cv;

  std::atomic<uint64_t> task_id{0};
  // Serializes deadline re-arming and detach without blocking ordinary task
  // state transitions. Lock order: deadline_mutex -> task mutex.
  std::mutex deadline_mutex;
  TaskState state = TaskState::Pending;
  std::atomic<int32_t> exec_state{ExecIdle};
  std::atomic<bool> cancel_requested{false};
  // First cancellation reason is sticky. Guarded by atomic CAS so concurrent
  // cancellation sources (scope, deadline, caller) cannot overwrite it.
  std::atomic<int32_t> cancel_reason{NRQ_CANCEL_REASON_NONE};
  bool has_started = false;
  // Guarded by `mutex`.
  int64_t deadline_ns = 0;
  bool deadline_expired = false;
  bool failure_propagated = false;
  uint64_t transitions = 0;
  // Set on a task with a deadline (target) and on its armed timer task. Guarded
  // by task mutex; each owner holds one DeadlineWatch reference.
  DeadlineWatch* deadline_watch = nullptr;

  Task() {
    task_id.store(g_next_task_id.fetch_add(1, std::memory_order_relaxed),
                  std::memory_order_relaxed);
  }

  int32_t pool_kind = NRQ_TASK_POOL_CPU;
  // Scheduling priority and queue membership, all guarded by `mutex`. The lock
  // order is always deque mutex before task mutex; no path takes them the
  // other way round.
  int32_t priority = NRQ_TASK_PRIORITY_NORMAL;
  WorkDeque* queued_in = nullptr;
  int32_t queued_priority = -1;
  // Groups watching this task: each entry holds one reference on the group.
  std::vector<TaskGroup*> group_watchers;
  void* frame = nullptr;
  nrq_task_step_fn step_fn = nullptr;
  // The owning state's teardown, when the frame has any: it runs once when the
  // task finishes (before completion is published to waiters/scopes) or when an
  // unfinished task is destroyed.
  nrq_task_frame_drop_fn frame_drop = nullptr;

  int64_t result_bits = 0;
  // Set when the result is an aggregate: the pointer in `result_bits` is a box
  // this task owns and frees with itself.
  void* result_box = nullptr;
  int64_t error_code = 0;

  TaskScope* parent_scope = nullptr;
  // Innermost structured scope the task is currently executing inside. A
  // coroutine can suspend inside `with_timeout`/`task_scope` and resume on a
  // different worker, so `execute_task_step` restores the thread-local scope
  // from here rather than from `parent_scope`. Guarded by `mutex`.
  TaskScope* active_scope = nullptr;
  // The index a multi-wait resumed this task for, so `task.select` can report
  // which handle won instead of guessing from completion order.
  std::atomic<int64_t> wait_index{-1};
  std::vector<Task*> waiters;
  // Multi-wait registrations: each entry is a group waiting for this handle to
  // reach a terminal state, alongside the single-handle `waiters` above.
  std::vector<WaitGroup*> group_waiters;
  // The group this task is parked in, if any. Finishing the task for another
  // reason (cancellation, timeout) detaches it so it is not resumed twice.
  WaitGroup* parked_group = nullptr;
  // Set only on a timer armed by `nrq_timeout_enter`: the region the entry
  // cancels when the deadline passes.
  TimeoutState* timeout_state = nullptr;
  // Wheel bookkeeping for a timer task, guarded by Scheduler::timer_mutex.
  // Cancellation uses it to remove the entry before its deadline; `timer_armed`
  // tells the canceller whether it owns the wheel reference and the optional
  // TimeoutState reference, or the reactor already popped the entry.
  Clock::time_point timer_deadline{};
  bool timer_armed = false;
  // Scheduler generation that created this task. A task queued into a restarted
  // scheduler with a different generation is cancelled instead of running.
  uint64_t scheduler_generation = 0;

  bool is_terminal() const {
    return state == TaskState::Completed ||
           state == TaskState::Failed ||
           state == TaskState::Cancelled;
  }
};

// A group of tasks sharing one join point. `refs` counts the creator's handle,
// every task watcher registration, and every temporary walker; `tasks` holds
// one reference to each still-pending member.
struct TaskGroup {
  std::atomic<int32_t> refs{1};
  std::mutex mutex;
  std::condition_variable cv;
  std::vector<Task*> tasks;
  int64_t pending = 0;
  // Threads currently inside `group.wait`. destroy waits for this to reach zero
  // before dropping the creator reference, so a waiter never returns into a
  // freed group.
  int64_t active_waits = 0;
  bool closing = false;
};

void notify_task_group(TaskGroup* group, Task* source, bool release_task_ref);

void retain_task_group(TaskGroup* group) {
  if (group) group->refs.fetch_add(1, std::memory_order_relaxed);
}

void release_task_group_ref(TaskGroup* group) {
  if (group && group->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
    delete group;
  }
}

// One wait over several handles. `refs` counts the registrations that still
// point at this group, so the group lives exactly as long as they do: neither a
// resumption nor a cancellation of the waiting task can leave it behind.
// `remaining` counts the handles a wait-all has not seen finish yet.
struct WaitGroup {
  // One reference for the caller still registering, one per live registration,
  // and one held by the parked wait itself. Starting at zero let a handle that
  // completed during registration free the group mid-loop.
  std::atomic<int32_t> refs{1};
  std::mutex mutex;
  Task* waiter = nullptr;
  int32_t any_mode = 0;
  // Starts at one as a bias for the registration loop: a handle that finishes
  // while the loop still runs would otherwise clear the count before the last
  // registration adds to it, and a wait-all would never fire. The bias is
  // dropped once registration is over.
  std::atomic<int64_t> remaining{1};
  bool fired = false;
  // Argument index of the handle that fired a wait-any. Recorded under
  // `mutex` even when no waiter has parked yet, so a handle completing while
  // the registration loop is still running can still report its winner.
  int64_t winner_index = -1;
  // Written only while the group is being built, before any registration can
  // publish it; a null argument keeps its position in `handle_indices` so the
  // index `task.select` reports is the argument index.
  std::vector<Task*> handles;
  std::vector<int64_t> handle_indices;
};

struct TaskScope {
  // The scope itself, its parent's child list and a cancellation walk each hold
  // a reference, so a tree walk cannot reach a scope its owner already exited.
  std::atomic<int32_t> refs{1};
  std::mutex mutex;
  std::condition_variable done_cv;

  TaskScope* parent = nullptr;
  Task* owning_task = nullptr;
  std::vector<Task*> children;
  std::vector<TaskScope*> child_scopes;
  size_t pending_children = 0;
  int64_t error_code = 0;
  bool cancelled = false;
  bool exiting = false;
};

void retain_scope(TaskScope* scope) {
  if (scope) scope->refs.fetch_add(1, std::memory_order_relaxed);
}

void release_scope(TaskScope* scope) {
  if (scope && scope->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
    delete scope;
  }
}

// A timed region. The timer task and the entering caller each hold a reference,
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

// One task deadline watch. The target task and the timer task each hold one
// reference. The target clears `target` before it can be freed; the reactor
// clears `timer` before it consumes the watch's timer handle reference.
struct DeadlineWatch {
  std::atomic<int32_t> refs{1};
  std::mutex mutex;
  Task* target = nullptr;
  Task* timer = nullptr;
  bool fired = false;
};

void retain_deadline_watch(DeadlineWatch* watch) {
  if (watch) watch->refs.fetch_add(1, std::memory_order_relaxed);
}

void release_deadline_watch(DeadlineWatch* watch) {
  if (watch && watch->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
    delete watch;
  }
}

DeadlineWatch* take_task_deadline_watch(Task* task) {
  if (!task) return nullptr;
  std::lock_guard<std::mutex> lock(task->mutex);
  DeadlineWatch* watch = task->deadline_watch;
  task->deadline_watch = nullptr;
  return watch;
}

// Detaches and releases one watch reference owned by the target task. The
// timer's own watch reference is dropped with its task handle, and any reactor
// reference was already consumed when the timer fired.
void detach_deadline_watch(DeadlineWatch* watch) {
  if (watch == nullptr) return;
  Task* timer = nullptr;
  {
    std::lock_guard<std::mutex> lock(watch->mutex);
    watch->target = nullptr;
    timer = watch->timer;
    watch->timer = nullptr;
  }
  if (timer != nullptr) {
    // Detach the timer's own watch reference before cancelling it; the reactor
    // may have already popped the timer and taken that reference.
    DeadlineWatch* timer_watch = take_task_deadline_watch(timer);
    if (timer_watch != nullptr) release_deadline_watch(timer_watch);
    nrq_task_cancel(static_cast<void*>(timer));
    nrq_task_release(static_cast<void*>(timer));
  }
  release_deadline_watch(watch);
}

void detach_task_deadline_watch(Task* target) {
  if (!target) return;
  std::lock_guard<std::mutex> deadline_lock(target->deadline_mutex);
  detach_deadline_watch(take_task_deadline_watch(target));
}

// Same detach without taking target->deadline_mutex; callers already hold it.
void detach_task_deadline_watch_under_deadline_lock(Task* target) {
  detach_deadline_watch(take_task_deadline_watch(target));
}

// One scheduling queue with a lane per priority. A worker pops its own deque
// from the back (LIFO: the most recently yielded work stays hot), thieves pop
// from the front (FIFO: the oldest task is taken first), and the injector queue
// feeds work pushed from outside the pool.
struct WorkDeque {
  std::mutex mutex;
  std::deque<Task*> queues[3];

  bool empty_locked() const {
    return queues[0].empty() && queues[1].empty() && queues[2].empty();
  }
};

struct WorkerPool {
  // `wait_mutex`, `work_seq`, and `cv` make idle workers sleep without polling:
  // a pusher inserts into a deque, then bumps `work_seq` and signals under the
  // mutex. A worker that finds nothing re-checks the queues under `wait_mutex`
  // before sleeping, so a push racing the sleep cannot be lost.
  std::mutex wait_mutex;
  std::condition_variable cv;
  uint64_t work_seq = 0;
  std::atomic<bool> stopping{false};
  // On a waiting shutdown, continue re-queueing tasks produced by a running
  // step until the pool drains instead of dropping them as pending.
  bool draining = false;
  std::vector<std::unique_ptr<WorkDeque>> deques;
  WorkDeque inject;
  std::vector<std::thread> workers;
};

struct Scheduler {
  std::mutex lifecycle_mutex;
  std::atomic<bool> initialized{false};
  // Set while a shutdown drain is in progress so spawns that race it reject
  // with a terminal cancelled handle instead of touching stopped pools.
  std::atomic<bool> stopping{false};
  // Incremented on startup and at the end of shutdown; tasks carry the
  // generation they were created in and cannot enqueue into a later one.
  std::atomic<uint64_t> generation{0};
  int64_t configured_cpu_workers = 0;
  int64_t configured_io_workers = 0;
  int64_t active_cpu_workers = 0;
  int64_t active_io_workers = 0;

  WorkerPool cpu_pool;
  WorkerPool io_pool;

  std::mutex timer_mutex;
  std::condition_variable timer_cv;
  // Ordered by (deadline, task) so a cancelled timer can be erased by key
  // instead of lingering until its deadline.
  std::set<std::pair<Clock::time_point, Task*>> timers;
  std::thread timer_thread;
  // `timer_stopping` asks the reactor to cancel every timer immediately while
  // staying alive for workers that are still draining; `timer_exit` lets it
  // leave once the active worker pools have been joined.
  bool timer_stopping = false;
  bool timer_exit = false;

  // Pending completion tokens currently waiting for a resolver. Shutdown
  // cancels them so a worker blocked awaiting one can finish during the drain,
  // and newly created tokens during the drain are cancelled on creation.
  std::mutex token_mutex;
  std::set<Task*> pending_tokens;
  bool cancelling_pending_tokens = false;

  std::atomic<int64_t> completed_tasks{0};
  std::atomic<int64_t> active_tasks{0};
};

Scheduler& scheduler() {
  static Scheduler instance;
  return instance;
}

thread_local Task* tls_current_task = nullptr;
thread_local TaskScope* tls_current_scope = nullptr;
thread_local int64_t tls_step_status = NRQ_TASK_STEP_COMPLETED;
thread_local int64_t tls_last_scope_error = 0;
thread_local bool tls_is_worker_thread = false;
thread_local WorkerPool* tls_worker_pool = nullptr;
thread_local WorkDeque* tls_worker_deque = nullptr;

void retain_wait_group(WaitGroup* group) {
  if (group) group->refs.fetch_add(1, std::memory_order_relaxed);
}

void release_wait_group(WaitGroup* group) {
  if (group && group->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
    delete group;
  }
}

void retain_task(Task* task) {
  if (!task) return;
  task->refs.fetch_add(1, std::memory_order_relaxed);
}

void enqueue_task(Task* task);
void schedule_resume(Task* task);
void drop_wait_group_handle(WaitGroup* group, Task* handle);
bool finish_task(Task* task, TaskState terminal_state, int64_t result_bits,
                 int64_t error_code);

void release_task(Task* task) {
  if (!task) return;
  if (task->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
    // A task released while still active must not leave a deadline timer
    // pointing at freed state.
    detach_task_deadline_watch(task);
    // A handle released without ever resolving cannot wake the waits registered
    // on it, so their registrations are dropped here rather than leaked.
    std::vector<Task*> waiters;
    std::vector<WaitGroup*> groups;
    std::vector<TaskGroup*> task_groups;
    void* frame = nullptr;
    nrq_task_frame_drop_fn frame_drop = nullptr;
    {
      std::lock_guard<std::mutex> lock(task->mutex);
      waiters.swap(task->waiters);
      groups.swap(task->group_waiters);
      task_groups.swap(task->group_watchers);
      frame = task->frame;
      frame_drop = task->frame_drop;
      task->frame = nullptr;
      task->frame_drop = nullptr;
    }
    if (frame) {
      // The machine's hoisted owning bindings are released before the bytes go:
      // the drop walk addresses them through the frame, so it has to run first.
      // A null-initialized owning field is null-safe in the runtime release,
      // so a cancellation before the body filled it frees nothing.
      if (frame_drop) frame_drop(frame);
      std::free(frame);
    }
    // A destroyed unresolved target can never satisfy a single-handle wait.
    // Wake those waiters as cancelled before dropping their registration refs,
    // otherwise both the waiter and its suspended coroutine are stranded.
    for (Task* waiter : waiters) {
      waiter->cancel_requested.store(true, std::memory_order_release);
      schedule_resume(waiter);
      release_task(waiter);
    }
    // Each registration consumes its group reference, removes the target from
    // the group's handle list, and may satisfy a wait-all whose last live
    // handle was just released.
    for (WaitGroup* group : groups) drop_wait_group_handle(group, task);
    // The task is being destroyed, so any group still watching it only has its
    // bookkeeping dropped; no task reference is released here.
    for (TaskGroup* group : task_groups) notify_task_group(group, task, false);
    if (task->result_box) std::free(task->result_box);
    delete task;
  }
}
void cancel_scope_tree(TaskScope* scope, int64_t error_code,
                       int32_t reason);

void set_task_cancel_reason(Task* task, int32_t reason) {
  if (!task || reason <= NRQ_CANCEL_REASON_NONE) return;
  int32_t expected = NRQ_CANCEL_REASON_NONE;
  task->cancel_reason.compare_exchange_strong(expected, reason,
                                               std::memory_order_acq_rel,
                                               std::memory_order_acquire);
  if (reason == NRQ_CANCEL_REASON_FAILURE) {
    std::lock_guard<std::mutex> lock(task->mutex);
    task->failure_propagated = true;
  }
}

bool scope_is_cancelled(TaskScope* scope) {
  while (scope != nullptr) {
    std::lock_guard<std::mutex> lock(scope->mutex);
    if (scope->cancelled) return true;
    scope = scope->parent;
  }
  return false;
}

bool task_is_cancelled(Task* task) {
  if (!task) return false;
  if (task->cancel_requested.load(std::memory_order_acquire)) return true;
  if (task->parent_scope && scope_is_cancelled(task->parent_scope)) {
    task->cancel_requested.store(true, std::memory_order_release);
    return true;
  }
  return false;
}

void cancel_scope_tree(TaskScope* scope, int64_t error_code,
                       int32_t reason) {
  if (!scope) return;
  std::vector<Task*> children_to_cancel;
  std::vector<TaskScope*> subscopes_to_cancel;
  {
    std::lock_guard<std::mutex> lock(scope->mutex);
    if (error_code != 0 && scope->error_code == 0) {
      scope->error_code = error_code;
    }
    scope->cancelled = true;
    children_to_cancel.reserve(scope->children.size());
    for (Task* child : scope->children) {
      retain_task(child);
      children_to_cancel.push_back(child);
    }
    // A child scope can exit and be freed as soon as it is unlocked, so the
    // walk keeps its own reference for as long as it recurses into it.
    subscopes_to_cancel.reserve(scope->child_scopes.size());
    for (TaskScope* sub : scope->child_scopes) {
      retain_scope(sub);
      subscopes_to_cancel.push_back(sub);
    }
  }
  for (TaskScope* sub : subscopes_to_cancel) {
    cancel_scope_tree(sub, error_code, reason);
    release_scope(sub);
  }
  for (Task* child : children_to_cancel) {
    set_task_cancel_reason(child,
                           reason != NRQ_CANCEL_REASON_NONE
                               ? reason
                               : NRQ_CANCEL_REASON_PARENT);
    nrq_task_cancel(child);
    release_task(child);
  }
}

// Inserts a task into a deque. Lock order: deque mutex, then task mutex.
void push_to_deque(WorkDeque& deque, Task* task) {
  std::lock_guard<std::mutex> lock(deque.mutex);
  int32_t priority = NRQ_TASK_PRIORITY_NORMAL;
  {
    std::lock_guard<std::mutex> task_lock(task->mutex);
    priority = task->priority;
    if (priority < NRQ_TASK_PRIORITY_LOW || priority > NRQ_TASK_PRIORITY_HIGH)
      priority = NRQ_TASK_PRIORITY_NORMAL;
    task->queued_in = &deque;
    task->queued_priority = priority;
  }
  deque.queues[priority].push_back(task);
}

// Pops the highest-priority task from one deque. `from_back` selects LIFO for
// the owning worker; thieves and the injector take the oldest task (FIFO).
Task* pop_from_deque(WorkDeque& deque, bool from_back) {
  std::lock_guard<std::mutex> lock(deque.mutex);
  for (int32_t priority = NRQ_TASK_PRIORITY_HIGH; priority >= NRQ_TASK_PRIORITY_LOW;
       --priority) {
    auto& lane = deque.queues[priority];
    if (lane.empty()) continue;
    Task* task = from_back ? lane.back() : lane.front();
    if (from_back) lane.pop_back();
    else lane.pop_front();
    std::lock_guard<std::mutex> task_lock(task->mutex);
    if (task->queued_in == &deque) {
      task->queued_in = nullptr;
      task->queued_priority = -1;
    }
    return task;
  }
  return nullptr;
}

Task* try_take_from_pool(WorkerPool& pool, WorkDeque* own) {
  if (own != nullptr) {
    if (Task* task = pop_from_deque(*own, true)) return task;
  }
  for (auto& deque : pool.deques) {
    if (deque.get() == own) continue;
    if (Task* task = pop_from_deque(*deque, false)) return task;
  }
  return pop_from_deque(pool.inject, false);
}

void enqueue_task(Task* task) {
  Scheduler& sched = scheduler();
  WorkerPool& pool =
      (task->pool_kind == NRQ_TASK_POOL_IO) ? sched.io_pool : sched.cpu_pool;
  WorkDeque* target =
      (tls_worker_pool == &pool && tls_worker_deque != nullptr) ? tls_worker_deque
                                                                : &pool.inject;
  bool reject = false;
  {
    // Holding `wait_mutex` while publishing closes the race with shutdown,
    // which sets `stopping` under the same mutex before draining the queues.
    // Lock order: wait_mutex, deque mutex, task mutex.
    std::lock_guard<std::mutex> wait_lock(pool.wait_mutex);
    const uint64_t generation = sched.generation.load(std::memory_order_acquire);
    if (task->scheduler_generation != generation ||
        (pool.stopping.load(std::memory_order_relaxed) && !pool.draining)) {
      reject = true;
    } else {
      push_to_deque(*target, task);
      ++pool.work_seq;
    }
  }
  if (reject) {
    // The queue reference is consumed here, and the task is published as
    // cancelled so a racing spawn returns a terminal handle instead of an
    // active task that can never run. Its caller handle keeps it alive.
    finish_task(task, TaskState::Cancelled, 0, 0);
    release_task(task);
    return;
  }
  pool.cv.notify_one();
}

// Transitions a suspended or running task so that it will execute its next step
// without racing with an in-progress step on another worker thread.
void schedule_resume(Task* task) {
  if (!task) return;
  int32_t expected = task->exec_state.load(std::memory_order_acquire);
  for (;;) {
    if (expected == ExecSuspended) {
      if (task->exec_state.compare_exchange_weak(
              expected, ExecScheduled, std::memory_order_acq_rel,
              std::memory_order_acquire)) {
        retain_task(task);
        enqueue_task(task);
        return;
      }
    } else if (expected == ExecRunning) {
      if (task->exec_state.compare_exchange_weak(
              expected, ExecReschedulePending, std::memory_order_acq_rel,
              std::memory_order_acquire)) {
        // The worker finishing the current step will re-enqueue `task`.
        return;
      }
    } else {
      // ExecScheduled, ExecReschedulePending, or ExecIdle (already done/not suspended).
      return;
    }
  }
}

// Removes one registration from a handle that has not completed yet, so a wait
// already satisfied elsewhere cannot resume its task a second time. The group
// mutex is held across the handle lock: a handle release that reached zero
// references waits for the group mutex before its final drop, so the Task
// cannot be deleted while this lock is taken. No path takes a handle mutex and
// then the group mutex.
bool detach_wait_group_locked(WaitGroup* group, Task* handle) {
  std::lock_guard<std::mutex> lock(handle->mutex);
  auto& list = handle->group_waiters;
  for (auto it = list.begin(); it != list.end(); ++it) {
    if (*it == group) {
      list.erase(it);
      for (std::size_t i = 0; i < group->handles.size(); ++i) {
        if (group->handles[i] == handle) {
          group->handles[i] = nullptr;
          break;
        }
      }
      group->remaining.fetch_sub(1, std::memory_order_acq_rel);
      return true;
    }
  }
  return false;
}

bool detach_wait_group(WaitGroup* group, Task* handle) {
  if (group == nullptr || handle == nullptr) return false;
  std::lock_guard<std::mutex> lock(group->mutex);
  return detach_wait_group_locked(group, handle);
}

// Drops this handle from the group entry's active list, decrements the live
// registration count, and fires the wait when no live handle remains. Called
// once per registration in `handle->group_waiters` when the handle is released
// before resolving (or destroyed unfinished).
void drop_wait_group_handle(WaitGroup* group, Task* handle) {
  Task* resume = nullptr;
  bool fired_now = false;
  int64_t winner = -1;
  {
    std::lock_guard<std::mutex> lock(group->mutex);
    bool removed = false;
    for (std::size_t i = 0; i < group->handles.size(); ++i) {
      if (group->handles[i] == handle) {
        group->handles[i] = nullptr;
        removed = true;
        break;
      }
    }
    int64_t previous = 0;
    if (removed) {
      previous = group->remaining.fetch_sub(1, std::memory_order_acq_rel);
    }
    if (removed && !group->fired && previous == 1) {
      // The drop-bias already happened: no live handle remains. For wait-any
      // no handle can ever win, so wake with index -1 instead of hanging.
      group->fired = true;
      fired_now = true;
      if (group->any_mode != 0) {
        group->winner_index = -1;
        winner = -1;
      }
      resume = group->waiter;
      group->waiter = nullptr;
      if (resume != nullptr && group->any_mode != 0) {
        resume->wait_index.store(winner, std::memory_order_relaxed);
      }
    }
  }
  if (fired_now && resume != nullptr) {
    schedule_resume(resume);
    release_task(resume);
  }
  release_wait_group(group);
}

// Called once per handle registration when that handle reaches a terminal state.
// A wait-any resumes on the first one and detaches from the rest; a wait-all
// resumes only when the last one arrives.
void notify_wait_group(WaitGroup* group, Task* source) {
  Task* resume = nullptr;
  bool detach = false;
  int64_t detached = 0;
  {
    std::lock_guard<std::mutex> lock(group->mutex);
    std::size_t matched = group->handles.size();
    for (std::size_t i = 0; i < group->handles.size(); ++i) {
      if (group->handles[i] == source) {
        group->handles[i] = nullptr;
        matched = i;
        break;
      }
    }
    bool consumed = matched != group->handles.size();
    int64_t previous = 0;
    if (consumed) {
      previous = group->remaining.fetch_sub(1, std::memory_order_acq_rel);
    }
    if (!group->fired) {
      if (group->any_mode != 0) {
        if (consumed) {
          group->fired = true;
          resume = group->waiter;
          group->waiter = nullptr;
          detach = true;
          // Report the argument position, not the position in the
          // null-handle-free list: `task.select` names its winner by the
          // handle the source program wrote there.
          group->winner_index = group->handle_indices[matched];
          if (resume != nullptr) {
            resume->wait_index.store(group->winner_index,
                                     std::memory_order_relaxed);
          }
        }
      } else if (consumed && previous == 1) {
        group->fired = true;
        resume = group->waiter;
        group->waiter = nullptr;
      }
    }
    if (detach) {
      for (Task* handle : group->handles) {
        if (handle == nullptr || handle == source) continue;
        if (detach_wait_group_locked(group, handle)) ++detached;
      }
    }
  }
  for (int64_t i = 0; i < detached; ++i) release_wait_group(group);
  if (resume) {
    schedule_resume(resume);
    release_task(resume);
  }
  release_wait_group(group);
}

// Called once when a watched task finishes (release_task_ref true: drop the
// reference the group held on it) or is destroyed without finishing (false).
// The watcher registration's group reference is dropped last, after the group's
// pending count has been published, so a concurrent `destroy` that wakes on
// `pending == 0` cannot free the group while it is still being updated.
void notify_task_group(TaskGroup* group, Task* source, bool release_task_ref) {
  if (!group) return;
  {
    std::lock_guard<std::mutex> lock(group->mutex);
    auto entry = std::find(group->tasks.begin(), group->tasks.end(), source);
    if (entry != group->tasks.end()) group->tasks.erase(entry);
    if (group->pending > 0) --group->pending;
    if (group->pending == 0) group->cv.notify_all();
  }
  if (release_task_ref) release_task(source);
  release_task_group_ref(group);
}

void unregister_pending_token(Task* task) {
  Scheduler& sched = scheduler();
  std::lock_guard<std::mutex> lock(sched.token_mutex);
  sched.pending_tokens.erase(task);
}

// Turns a task whose spawn raced shutdown into an already-terminal cancelled
// task. The caller still owns the returned handle, owning frames are dropped by
// the normal finish path, and active/completed accounting stays balanced.
Task* reject_task(Task* task) {
  Scheduler& sched = scheduler();
  sched.active_tasks.fetch_add(1, std::memory_order_relaxed);
  set_task_cancel_reason(task, NRQ_CANCEL_REASON_SHUTDOWN);
  finish_task(task, TaskState::Cancelled, 0, 0);
  return task;
}

// Cancels every pending token that has not reached a terminal state, and marks
// the registry so a token created by a draining worker is cancelled on
// creation instead of leaving a synchronous waiter parked past shutdown.
void cancel_pending_tokens_for_shutdown() {
  Scheduler& sched = scheduler();
  std::vector<Task*> tokens;
  {
    std::lock_guard<std::mutex> lock(sched.token_mutex);
    sched.cancelling_pending_tokens = true;
    tokens.reserve(sched.pending_tokens.size());
    for (Task* token : sched.pending_tokens) {
      retain_task(token);
      tokens.push_back(token);
    }
  }
  for (Task* token : tokens) {
    nrq_task_cancel(static_cast<void*>(token));
    release_task(token);
  }
}

// Everything a task's terminal publication needs, captured while its mutex is
// held. Publishing wakes waiters and drops references outside every task lock,
// so one or two tasks can be marked terminal together and published afterwards.
struct FinishedTask {
  Task* task = nullptr;
  TaskState state = TaskState::Pending;
  int64_t result_bits = 0;
  int64_t error_code = 0;
  std::vector<Task*> to_wake;
  std::vector<WaitGroup*> groups_to_notify;
  std::vector<TaskGroup*> task_groups_to_notify;
  TaskScope* scope = nullptr;
  WaitGroup* parked = nullptr;
  void* frame = nullptr;
  nrq_task_frame_drop_fn frame_drop = nullptr;
};

// Marks a non-terminal task terminal. Caller holds `task->mutex`; returns false
// when another thread already published a terminal state.
bool mark_finished_locked(Task* task, TaskState terminal_state,
                          int64_t result_bits, int64_t error_code,
                          FinishedTask& out) {
  if (task->is_terminal()) return false;
  ++task->transitions;
  // Hold a temporary reference for the duration of publication: group
  // notifications and the scope's child reference can both drop their own
  // reference while the bookkeeping below still needs the task alive.
  retain_task(task);
  // Account for the finishing task before publishing it as terminal. A
  // synchronous waiter observes `is_terminal()` (directly, or through the
  // condition variable) and may read the active count as soon as it wakes, so
  // the decrement has to happen-before that observation. The task mutex is what
  // orders the two: every waiter takes it before checking the state.
  Scheduler& sched = scheduler();
  sched.active_tasks.fetch_sub(1, std::memory_order_relaxed);
  sched.completed_tasks.fetch_add(1, std::memory_order_relaxed);
  out.task = task;
  out.state = terminal_state;
  out.result_bits = result_bits;
  out.error_code = error_code;
  task->state = terminal_state;
  task->result_bits = result_bits;
  task->error_code = error_code;
  task->exec_state.store(ExecIdle, std::memory_order_release);
  out.to_wake.swap(task->waiters);
  out.groups_to_notify.swap(task->group_waiters);
  out.task_groups_to_notify.swap(task->group_watchers);
  out.parked = task->parked_group;
  task->parked_group = nullptr;
  out.scope = task->parent_scope;
  // Take the frame here so its owning-state teardown completes before any
  // waiter, scope, or task group is told the task is done. The worker's queue
  // reference can outlive the terminal publication, so deferring the drop to
  // release_task would let a scope exit observe live owned state after the
  // task already finished.
  out.frame = task->frame;
  out.frame_drop = task->frame_drop;
  task->frame = nullptr;
  task->frame_drop = nullptr;
  return true;
}

void publish_finished(FinishedTask& finished) {
  Task* task = finished.task;
  // Disarm any pending deadline before waiters observe the terminal state, so
  // a timer can never later cancel a finished task.
  detach_task_deadline_watch(task);
  unregister_pending_token(task);
  if (finished.frame != nullptr) {
    if (finished.frame_drop) finished.frame_drop(finished.frame);
    std::free(finished.frame);
  }
  // Let queue-based subsystems prune a terminal pending token while the
  // publication's temporary task reference still keeps it alive. The observer
  // removes the waiter from its queue and consumes the resolver reference.
  nrq_async_sync_token_terminal(static_cast<void*>(task));
  task->done_cv.notify_all();

  // If this task failed, immediately initiate cancellation across its parent
  // scope and all siblings before marking the child completed.
  if (finished.state == TaskState::Failed && finished.scope != nullptr) {
    cancel_scope_tree(finished.scope,
                      finished.error_code != 0 ? finished.error_code : 1,
                      NRQ_CANCEL_REASON_FAILURE);
  }

  for (Task* waiter : finished.to_wake) {
    schedule_resume(waiter);
    release_task(waiter);
  }
  for (WaitGroup* group : finished.groups_to_notify) {
    notify_wait_group(group, task);
  }
  for (TaskGroup* group : finished.task_groups_to_notify) {
    notify_task_group(group, task, true);
  }

  // The scope tracks this child only until it finishes. Dropping the entry here,
  // together with the reference the scope held, is what keeps a long-running
  // `task_scope` from retaining every completed sleep, channel operation or
  // spawned task for the lifetime of the scope.
  bool release_scope_child = false;
  if (finished.scope != nullptr) {
    std::lock_guard<std::mutex> lock(finished.scope->mutex);
    auto child = std::find(finished.scope->children.begin(),
                           finished.scope->children.end(), task);
    if (child != finished.scope->children.end()) {
      finished.scope->children.erase(child);
      release_scope_child = true;
    }
    if (finished.scope->pending_children > 0) --finished.scope->pending_children;
    if (finished.scope->pending_children == 0) {
      finished.scope->done_cv.notify_all();
    }
  }

  // This task was parked in a multi-wait that did not fire (cancellation or a
  // timeout resumed it): drop the group's reference on it.
  if (finished.parked != nullptr) {
    bool was_waiter = false;
    {
      std::lock_guard<std::mutex> lock(finished.parked->mutex);
      if (finished.parked->waiter == task) {
        finished.parked->waiter = nullptr;
        was_waiter = true;
      }
    }
    if (was_waiter) release_task(task);
    release_wait_group(finished.parked);
  }
  // Last use of `task`: the scope's reference may be the one that frees it.
  if (release_scope_child) release_task(task);
  // Drop the temporary reference taken by mark_finished_locked.
  release_task(task);
}

// Publishes a terminal state. Answers false when another thread already did, so
// a resolver racing a cancellation can tell whether it is the one that won.
bool finish_task(Task* task, TaskState terminal_state, int64_t result_bits,
                 int64_t error_code) {
  FinishedTask finished;
  {
    std::lock_guard<std::mutex> lock(task->mutex);
    if (!mark_finished_locked(task, terminal_state, result_bits, error_code,
                              finished)) {
      return false;
    }
  }
  publish_finished(finished);
  return true;
}

void execute_task_step(Task* task) {
  if (!task || !task->step_fn) {
    release_task(task);
    return;
  }

  // If already terminal, drop the queue reference only after unlocking: this
  // reference can be the last one, and releasing it under `task->mutex` would
  // destroy the mutex before the lock guard unlocks it.
  bool terminal = false;
  {
    std::lock_guard<std::mutex> lock(task->mutex);
    if (task->is_terminal()) {
      task->exec_state.store(ExecIdle, std::memory_order_release);
      terminal = true;
    } else {
      task->state = TaskState::Running;
      ++task->transitions;
    }
  }
  if (terminal) {
    release_task(task);
    return;
  }

  task->exec_state.store(ExecRunning, std::memory_order_release);

  // If cancelled before the coroutine ever started, terminate immediately
  // without invoking step_fn. Once started, resume step_fn so the coroutine's
  // cancellation handler can release awaited handles and run cleanup.
  if (task_is_cancelled(task) && !task->has_started) {
    finish_task(task, TaskState::Cancelled, 0, 0);
    release_task(task);
    return;
  }
  task->has_started = true;

  Task* prev_task = tls_current_task;
  TaskScope* prev_scope = tls_current_scope;
  int64_t prev_status = tls_step_status;

  tls_current_task = task;
  {
    std::lock_guard<std::mutex> lock(task->mutex);
    tls_current_scope =
        task->active_scope ? task->active_scope : task->parent_scope;
  }
  tls_step_status = NRQ_TASK_STEP_COMPLETED;

  const int64_t step_rc = task->step_fn(task->frame);
  const int64_t status =
      (step_rc != NRQ_TASK_STEP_COMPLETED) ? step_rc : tls_step_status;

  tls_current_task = prev_task;
  tls_current_scope = prev_scope;
  tls_step_status = prev_status;

  if (status == NRQ_TASK_STEP_COMPLETED) {
    int64_t res = 0;
    {
      std::lock_guard<std::mutex> lock(task->mutex);
      res = task->result_bits;
    }
    finish_task(task, TaskState::Completed, res, 0);
    release_task(task);
    return;
  }

  if (status == NRQ_TASK_STEP_FAILED) {
    int64_t err = 1;
    {
      std::lock_guard<std::mutex> lock(task->mutex);
      err = task->error_code != 0 ? task->error_code : 1;
    }
    finish_task(task, TaskState::Failed, 0, err);
    release_task(task);
    return;
  }

  if (status == NRQ_TASK_STEP_CANCELLED) {
    finish_task(task, TaskState::Cancelled, 0, 0);
    release_task(task);
    return;
  }

  if (status == NRQ_TASK_STEP_YIELDED) {
    if (task_is_cancelled(task)) {
      finish_task(task, TaskState::Cancelled, 0, 0);
      release_task(task);
      return;
    }
    {
      std::lock_guard<std::mutex> lock(task->mutex);
      task->state = TaskState::Pending;
      ++task->transitions;
    }
    task->exec_state.store(ExecScheduled, std::memory_order_release);
    // Transfer our queue ref straight back into the ready queue.
    enqueue_task(task);
    return;
  }

  // NRQ_TASK_STEP_SUSPENDED: commit two-phase transition so no wakeup is lost.
  if (task_is_cancelled(task)) {
    finish_task(task, TaskState::Cancelled, 0, 0);
    release_task(task);
    return;
  }
  {
    std::lock_guard<std::mutex> lock(task->mutex);
    if (!task->is_terminal()) {
      if (task->state != TaskState::Suspended) ++task->transitions;
      task->state = TaskState::Suspended;
    }
  }
  int32_t expected = ExecRunning;
  if (task->exec_state.compare_exchange_strong(
          expected, ExecSuspended, std::memory_order_acq_rel,
          std::memory_order_acquire)) {
    // Check if cancellation arrived right before we committed ExecSuspended.
    if (task_is_cancelled(task)) {
      schedule_resume(task);
    }
    release_task(task);
    return;
  }

  // Wakeup already arrived while we were returning from step_fn.
  task->exec_state.store(ExecScheduled, std::memory_order_release);
  enqueue_task(task);
}

bool try_help_one_cpu_task() {
  Scheduler& sched = scheduler();
  WorkDeque* cpu_own =
      (tls_worker_pool == &sched.cpu_pool) ? tls_worker_deque : nullptr;
  Task* task = try_take_from_pool(sched.cpu_pool, cpu_own);
  if (!task) {
    WorkDeque* io_own =
        (tls_worker_pool == &sched.io_pool) ? tls_worker_deque : nullptr;
    task = try_take_from_pool(sched.io_pool, io_own);
  }
  if (!task) return false;
  execute_task_step(task);
  return true;
}

void worker_loop(WorkerPool* pool, WorkDeque* own) {
  tls_worker_pool = pool;
  tls_worker_deque = own;
  tls_is_worker_thread = true;
  for (;;) {
    Task* task = try_take_from_pool(*pool, own);
    if (task) {
      execute_task_step(task);
      continue;
    }
    std::unique_lock<std::mutex> lock(pool->wait_mutex);
    const uint64_t seen = pool->work_seq;
    // Re-check under the wait mutex before sleeping: a pusher inserts first and
    // bumps `work_seq` under this same mutex afterwards, so either we see its
    // work here or its bump makes the predicate true.
    task = try_take_from_pool(*pool, own);
    if (task) {
      lock.unlock();
      execute_task_step(task);
      continue;
    }
    if (pool->stopping.load(std::memory_order_relaxed)) break;
    pool->cv.wait(lock, [&] {
      return pool->stopping.load(std::memory_order_relaxed) ||
             pool->work_seq != seen;
    });
  }
  tls_worker_deque = nullptr;
  tls_worker_pool = nullptr;
  tls_is_worker_thread = false;
}

void timer_reactor_loop() {
  Scheduler& sched = scheduler();
  for (;;) {
    std::vector<Task*> ready;
    bool shutting_down = false;
    {
      std::unique_lock<std::mutex> lock(sched.timer_mutex);
      if (sched.timer_exit && sched.timers.empty()) break;
      if (sched.timers.empty()) {
        sched.timer_cv.wait(lock, [&] {
          return sched.timer_exit || !sched.timers.empty();
        });
        if (sched.timer_exit && sched.timers.empty()) break;
      }
      const Clock::time_point now = Clock::now();
      auto take_front = [&]() {
        auto it = sched.timers.begin();
        Task* timer_task = it->second;
        timer_task->timer_armed = false;
        ready.push_back(timer_task);
        sched.timers.erase(it);
      };
      while (!sched.timers.empty() && sched.timers.begin()->first <= now) {
        take_front();
      }
      if (ready.empty() && !sched.timers.empty()) {
        if (sched.timer_stopping) {
          // On shutdown, cancel remaining pending timers promptly.
          while (!sched.timers.empty()) take_front();
        } else {
          const Clock::time_point next = sched.timers.begin()->first;
          sched.timer_cv.wait_until(lock, next);
        }
      }
      // Snapshot the shutdown decision under the lock: another thread may
      // toggle timer_stopping while the reactor processes this batch.
      shutting_down = sched.timer_stopping;
    }
    for (Task* task : ready) {
      TimeoutState* timeout = nullptr;
      {
        std::lock_guard<std::mutex> lock(task->mutex);
        timeout = task->timeout_state;
      }
      DeadlineWatch* deadline_watch = take_task_deadline_watch(task);
      const bool timer_stopped =
          shutting_down || task_is_cancelled(task);
      bool release_watch_timer_ref = false;
      if (deadline_watch != nullptr) {
        Task* target = nullptr;
        {
          std::lock_guard<std::mutex> lock(deadline_watch->mutex);
          if (!timer_stopped && deadline_watch->target != nullptr) {
            target = deadline_watch->target;
            deadline_watch->target = nullptr;
            deadline_watch->fired = true;
            retain_task(target);
          } else {
            deadline_watch->target = nullptr;
          }
          if (deadline_watch->timer == task) {
            deadline_watch->timer = nullptr;
            release_watch_timer_ref = true;
          }
        }
        if (target != nullptr) {
          {
            std::lock_guard<std::mutex> lock(target->mutex);
            target->deadline_expired = true;
          }
          set_task_cancel_reason(target, NRQ_CANCEL_REASON_DEADLINE);
          const std::string task_label =
              nirq::resilience::task_label(target->task_id.load(
                  std::memory_order_relaxed));
          (void)nirq::resilience::emit_event(
              "runtime.resilience_task_timed_out", "detected", "deadline",
              "task.deadline", task_label.c_str(), 0);
          nrq_task_internal_cancel_reasoned(static_cast<void*>(target),
                                            NRQ_CANCEL_REASON_DEADLINE);
          release_task(target);
        }
        release_deadline_watch(deadline_watch);
      }
      if (timer_stopped) {
        if (shutting_down) set_task_cancel_reason(task, NRQ_CANCEL_REASON_SHUTDOWN);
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
        Task* region_owner = nullptr;
        TaskScope* region_scope = nullptr;
        if (timeout != nullptr) {
          {
            std::lock_guard<std::mutex> lock(timeout->mutex);
            if (timeout->scope != nullptr) {
              timeout->expired = true;
              // The region's caller may exit and drop this scope as soon as it
              // observes the expiry, so the reactor holds both the scope and
              // its owning task while it walks and wakes them.
              region_scope = timeout->scope;
              retain_scope(region_scope);
              region_owner = region_scope->owning_task;
              retain_task(region_owner);
            }
          }
          if (region_scope != nullptr) {
            cancel_scope_tree(region_scope, NRQ_TIMEOUT_ERROR,
                              NRQ_CANCEL_REASON_DEADLINE);
            release_scope(region_scope);
          }
          // Waking the coroutine parked in the region makes it observe the
          // cancellation at its current suspension point instead of waiting out
          // whatever it was blocked on.
          if (region_owner != nullptr) {
            set_task_cancel_reason(region_owner, NRQ_CANCEL_REASON_DEADLINE);
            nrq_task_cancel(static_cast<void*>(region_owner));
            release_task(region_owner);
          }
        }
        finish_task(task, TaskState::Completed, payload, 0);
      }
      if (timeout != nullptr) release_timeout_state(timeout);
      release_task(task);
      if (release_watch_timer_ref) {
        // The watch owned the timer's initial handle reference; the wheel
        // reference was just dropped above.
        nrq_task_release(static_cast<void*>(task));
      }
    }
  }
}

// Returns true when the scheduler is running and accepting work. A spawn that
// races shutdown observes `stopping` and is rejected instead of enqueueing into
// pools that are being joined.
bool ensure_scheduler_initialized() {
  Scheduler& sched = scheduler();
  if (sched.stopping.load(std::memory_order_acquire)) return false;
  if (sched.initialized.load(std::memory_order_acquire)) return true;

  std::lock_guard<std::mutex> lock(sched.lifecycle_mutex);
  if (sched.stopping.load(std::memory_order_relaxed)) return false;
  if (sched.initialized.load(std::memory_order_relaxed)) return true;
  run_scheduler_init_hook();

  int64_t cpu_count = sched.configured_cpu_workers;
  if (cpu_count <= 0) {
    const unsigned hw = std::thread::hardware_concurrency();
    cpu_count = hw >= 4 ? 4 : (hw >= 2 ? static_cast<int64_t>(hw) : 2);
  }
  int64_t io_count = sched.configured_io_workers;
  if (io_count <= 0) io_count = 2;

  sched.active_cpu_workers = cpu_count;
  sched.active_io_workers = io_count;

  // Advance the generation before touching any shared state or starting the
  // pools: a task or timer created in a previous run carries an older
  // generation and can never enter this run's queues or timer wheel.
  sched.generation.fetch_add(1, std::memory_order_acq_rel);
  {
    std::lock_guard<std::mutex> l(sched.timer_mutex);
    sched.timer_stopping = false;
    sched.timer_exit = false;
  }
  {
    std::lock_guard<std::mutex> l(sched.token_mutex);
    sched.cancelling_pending_tokens = false;
  }

  auto start_pool = [](WorkerPool& pool, int64_t count) {
    {
      std::lock_guard<std::mutex> lock(pool.wait_mutex);
      pool.stopping.store(false, std::memory_order_relaxed);
      pool.draining = false;
      pool.work_seq = 0;
      pool.deques.clear();
      pool.deques.reserve(static_cast<size_t>(count));
      for (int64_t i = 0; i < count; ++i) {
        pool.deques.push_back(std::make_unique<WorkDeque>());
      }
    }
    pool.workers.reserve(static_cast<size_t>(count));
    for (int64_t i = 0; i < count; ++i) {
      pool.workers.emplace_back(worker_loop, &pool,
                                pool.deques[static_cast<size_t>(i)].get());
    }
  };
  start_pool(sched.cpu_pool, cpu_count);
  start_pool(sched.io_pool, io_count);

  sched.timer_thread = std::thread(timer_reactor_loop);
  sched.initialized.store(true, std::memory_order_release);
  return true;
}

void attach_task_to_current_scope(Task* task) {
  TaskScope* scope = tls_current_scope;
  if (!scope) return;
  bool already_cancelled = false;
  {
    std::lock_guard<std::mutex> lock(scope->mutex);
    task->parent_scope = scope;
    retain_task(task);
    scope->children.push_back(task);
    ++scope->pending_children;
    already_cancelled = scope->cancelled;
  }
  if (already_cancelled) {
    task->cancel_requested.store(true, std::memory_order_release);
  }
}

// A deadline is `now + milliseconds`, and a caller may pass a value that would
// push the time point past its maximum: the addition then overflows and the
// timer fires immediately (or with a negative delay). Saturate instead.
Clock::time_point deadline_after(int64_t milliseconds) {
  if (milliseconds < 0) milliseconds = 0;
  const Clock::time_point now = Clock::now();
  const int64_t limit = std::chrono::duration_cast<std::chrono::milliseconds>(
                            Clock::time_point::max() - now)
                            .count();
  if (milliseconds > limit) milliseconds = limit;
  return now + std::chrono::milliseconds(milliseconds);
}

// Removes a timer that is still waiting in the wheel and transfers ownership of
// the wheel's task reference and its optional TimeoutState reference to the
// caller. Returns false when the reactor already popped the entry, in which case
// the reactor remains responsible for both references.
bool detach_armed_timer(Task* task, TimeoutState*& timeout_out) {
  timeout_out = nullptr;
  {
    Scheduler& sched = scheduler();
    std::lock_guard<std::mutex> lock(sched.timer_mutex);
    if (!task->timer_armed) return false;
    sched.timers.erase(std::make_pair(task->timer_deadline, task));
    task->timer_armed = false;
  }
  {
    std::lock_guard<std::mutex> lock(task->mutex);
    timeout_out = task->timeout_state;
    task->timeout_state = nullptr;
  }
  return true;
}

void* spawn_timer_task(int64_t milliseconds, int64_t payload) {
  const bool accepting = ensure_scheduler_initialized();
  if (milliseconds < 0) milliseconds = 0;

  Task* task = new Task();
  task->pool_kind = NRQ_TASK_POOL_IO;
  task->result_bits = payload;
  task->state = TaskState::Suspended;
  task->exec_state.store(ExecIdle, std::memory_order_release);

  Scheduler& sched = scheduler();
  if (!accepting) {
    return static_cast<void*>(reject_task(task));
  }
  task->scheduler_generation = sched.generation.load(std::memory_order_acquire);
  sched.active_tasks.fetch_add(1, std::memory_order_relaxed);
  attach_task_to_current_scope(task);

  // Retain one ref for the timer wheel entry (caller owns the initial ref).
  retain_task(task);
  const Clock::time_point deadline = deadline_after(milliseconds);
  run_timer_arm_hook();
  bool armed = false;
  {
    // Re-validate the run under the same lock that publishes the wheel entry.
    // Shutdown can start after `ensure_scheduler_initialized` returned, and a
    // restarted scheduler has a different generation; either way the task must
    // not be inserted into a wheel that is being retired or belongs to another
    // run.
    std::lock_guard<std::mutex> lock(sched.timer_mutex);
    if (task->scheduler_generation ==
            sched.generation.load(std::memory_order_acquire) &&
        !sched.stopping.load(std::memory_order_acquire) &&
        !sched.timer_exit && !sched.timer_stopping) {
      task->timer_deadline = deadline;
      task->timer_armed = true;
      sched.timers.emplace(deadline, task);
      armed = true;
    }
  }
  if (!armed) {
    // Finish cancels the task, removes it from its scope and balances
    // active_tasks; the wheel reference was never transferred.
    finish_task(task, TaskState::Cancelled, 0, 0);
    release_task(task);
    return static_cast<void*>(task);
  }
  sched.timer_cv.notify_one();
  return static_cast<void*>(task);
}

// Arms a deadline for a timed region. The wheel owns one reference to the
// region, and the caller owns the suspended task handle the region disarms.
void* spawn_timeout_timer(int64_t milliseconds, TimeoutState* state) {
  const bool accepting = ensure_scheduler_initialized();
  if (milliseconds < 0) milliseconds = 0;

  Task* task = new Task();
  task->pool_kind = NRQ_TASK_POOL_IO;
  task->state = TaskState::Suspended;
  task->exec_state.store(ExecIdle, std::memory_order_release);

  Scheduler& sched = scheduler();
  if (!accepting) {
    // The region still owns its TimeoutState until nrq_timeout_exit; no timer
    // ref is taken and no wheel entry is created for the rejected deadline.
    return static_cast<void*>(reject_task(task));
  }
  task->scheduler_generation = sched.generation.load(std::memory_order_acquire);
  sched.active_tasks.fetch_add(1, std::memory_order_relaxed);
  // The timer is an internal deadline owned by the region's TimeoutState, not a
  // child of the region: attaching it to the scope would make the region's own
  // exit wait for the deadline it is trying to disarm.

  retain_task(task);
  const Clock::time_point deadline = deadline_after(milliseconds);
  run_timer_arm_hook();
  bool armed = false;
  {
    std::lock_guard<std::mutex> lock(sched.timer_mutex);
    if (task->scheduler_generation ==
            sched.generation.load(std::memory_order_acquire) &&
        !sched.stopping.load(std::memory_order_acquire) &&
        !sched.timer_exit && !sched.timer_stopping) {
      task->timeout_state = state;
      retain_timeout_state(state);
      task->timer_deadline = deadline;
      task->timer_armed = true;
      sched.timers.emplace(deadline, task);
      armed = true;
    }
  }
  if (!armed) {
    // No wheel or TimeoutState reference was taken; cancel the timer so the
    // region's handle is immediately terminal and balance active_tasks.
    finish_task(task, TaskState::Cancelled, 0, 0);
    release_task(task);
    return static_cast<void*>(task);
  }
  sched.timer_cv.notify_one();
  return static_cast<void*>(task);
}

// Arms an internal timer for a task deadline. The caller holds the target's
// deadline_mutex and one watch reference. Returns null when the scheduler is
// stopping; otherwise returns the suspended timer task whose initial handle
// reference is owned by the watch. The timer is not attached to the caller's
// scope: it is runtime-owned and must never keep a scope exit waiting.
Task* spawn_deadline_timer(int64_t milliseconds, DeadlineWatch* watch) {
  if (!ensure_scheduler_initialized()) return nullptr;
  if (milliseconds < 0) milliseconds = 0;

  Task* task = new Task();
  task->pool_kind = NRQ_TASK_POOL_IO;
  task->state = TaskState::Suspended;
  task->exec_state.store(ExecIdle, std::memory_order_release);
  task->deadline_watch = watch;
  retain_deadline_watch(watch);
  {
    std::lock_guard<std::mutex> lock(watch->mutex);
    watch->timer = task;
  }

  Scheduler& sched = scheduler();
  task->scheduler_generation = sched.generation.load(std::memory_order_acquire);
  sched.active_tasks.fetch_add(1, std::memory_order_relaxed);

  retain_task(task);  // wheel reference; caller handle reference belongs to watch
  const Clock::time_point deadline = deadline_after(milliseconds);
  bool armed = false;
  {
    std::lock_guard<std::mutex> lock(sched.timer_mutex);
    if (task->scheduler_generation ==
            sched.generation.load(std::memory_order_acquire) &&
        !sched.stopping.load(std::memory_order_acquire) &&
        !sched.timer_exit && !sched.timer_stopping) {
      task->timer_deadline = deadline;
      task->timer_armed = true;
      sched.timers.emplace(deadline, task);
      armed = true;
    }
  }
  if (!armed) {
    task->deadline_watch = nullptr;
    {
      std::lock_guard<std::mutex> lock(watch->mutex);
      watch->timer = nullptr;
    }
    release_deadline_watch(watch);
    finish_task(task, TaskState::Cancelled, 0, 0);
    // Drop both the wheel reference and the handle reference the watch would
    // have owned. No caller observes this timer, so return null rather than a
    // pointer that the failure path has already released.
    release_task(task);
    release_task(task);
    return nullptr;
  }
  sched.timer_cv.notify_one();
  return task;
}

// A suspended token with no step: whoever holds the queue entry resolves it.
void* spawn_pending_task() {
  const bool accepting = ensure_scheduler_initialized();

  Task* task = new Task();
  task->pool_kind = NRQ_TASK_POOL_CPU;
  task->state = TaskState::Suspended;
  task->exec_state.store(ExecIdle, std::memory_order_release);

  Scheduler& sched = scheduler();
  if (!accepting) {
    // Preserve the resolver-reference contract of a normal pending token: the
    // subsystem that would have queued the operation still consumes one ref
    // through try_resolve/resolve_cancelled.
    reject_task(task);
    retain_task(task);
    return static_cast<void*>(task);
  }
  sched.active_tasks.fetch_add(1, std::memory_order_relaxed);
  attach_task_to_current_scope(task);

  // The resolver holds its own reference: the awaiting coroutine may release
  // its handle long before the operation is resolved, and the token still has
  // to be completable by the subsystem that queued it.
  retain_task(task);
  bool cancel_now = false;
  {
    std::lock_guard<std::mutex> lock(sched.token_mutex);
    sched.pending_tokens.insert(task);
    cancel_now = sched.cancelling_pending_tokens;
  }
  if (cancel_now) {
    // Shutdown is draining: a waiter that synchronously awaits this token must
    // not park past shutdown. The resolver reference stays with the subsystem,
    // which consumes it later through try_resolve/resolve_cancelled.
    set_task_cancel_reason(task, NRQ_CANCEL_REASON_SHUTDOWN);
    nrq_task_cancel(static_cast<void*>(task));
  }
  return static_cast<void*>(task);
}

// Collects every task still sitting in a pool's queues and clears its queue
// membership. Caller holds `pool.wait_mutex`; lock order is wait_mutex, deque
// mutex, task mutex, matching enqueue/pop/priority-change paths.
void collect_pool_queues_locked(WorkerPool& pool, std::vector<Task*>& out) {
  auto drain = [&](WorkDeque& deque) {
    std::lock_guard<std::mutex> lock(deque.mutex);
    for (int32_t priority = 0; priority < 3; ++priority) {
      for (Task* task : deque.queues[priority]) {
        std::lock_guard<std::mutex> task_lock(task->mutex);
        if (task->queued_in == &deque) {
          task->queued_in = nullptr;
          task->queued_priority = -1;
        }
        out.push_back(task);
      }
      deque.queues[priority].clear();
    }
  };
  for (auto& deque : pool.deques) drain(*deque);
  drain(pool.inject);
}

}  // namespace

namespace nirq::runtime {

void shutdown_scheduler(bool wait) noexcept {
  Scheduler& sched = scheduler();
  // Synchronous programs never initialize the scheduler, but shutdown still
  // serializes on the lifecycle lock: a concurrent first spawn may be in the
  // middle of starting the pools, and returning before it publishes
  // `initialized` would leave a live scheduler running after shutdown.
  std::unique_lock<std::mutex> lifecycle_lock(sched.lifecycle_mutex, std::defer_lock);
  if (wait) {
    lifecycle_lock.lock();
  } else if (!lifecycle_lock.try_lock()) {
    return;
  }
  if (!sched.initialized.load(std::memory_order_acquire)) return;

  // Reject new spawns from here until the scheduler is fully torn down. Tasks
  // already created in this generation can still be resumed and drained.
  sched.stopping.store(true, std::memory_order_release);

  auto stop_pool = [](WorkerPool& pool, bool wait) {
    {
      std::lock_guard<std::mutex> lock(pool.wait_mutex);
      pool.draining = wait;
      pool.stopping.store(true, std::memory_order_release);
    }
    pool.cv.notify_all();
    for (std::thread& worker : pool.workers) {
      if (wait && worker.joinable()) worker.join();
      else if (worker.joinable()) worker.detach();
    }
    pool.workers.clear();
    if (!wait) {
      std::lock_guard<std::mutex> lock(pool.wait_mutex);
      pool.draining = false;
    }
  };

  if (wait) {
    // Wake workers blocked on unresolved pending tokens (and prevent a draining
    // step from parking on a fresh one) before joining any worker.
    cancel_pending_tokens_for_shutdown();

    // Ask the timer reactor to cancel timers promptly while keeping it alive:
    // a worker draining a step may still arm and synchronously await a timer,
    // and it must be cancelled rather than waited out to a far deadline.
    {
      std::lock_guard<std::mutex> lock(sched.timer_mutex);
      sched.timer_stopping = true;
    }
    sched.timer_cv.notify_all();

    // Join the worker pools first while the timer reactor still runs, then let
    // the reactor leave once no worker can create a new timer entry.
    stop_pool(sched.cpu_pool, true);
    stop_pool(sched.io_pool, true);

    {
      std::lock_guard<std::mutex> lock(sched.timer_mutex);
      sched.timer_exit = true;
    }
    sched.timer_cv.notify_all();
    if (sched.timer_thread.joinable()) sched.timer_thread.join();

    // Keep `draining` set until the cleanup loop is done: cancelling a leftover
    // or a timer can resume a waiter, and a wake enqueued after the workers
    // exited has to land in a queue that this loop will cancel rather than be
    // dropped.
    auto cancel_leftovers = [](WorkerPool& pool) {
      std::vector<Task*> leftovers;
      {
        std::lock_guard<std::mutex> wait_lock(pool.wait_mutex);
        collect_pool_queues_locked(pool, leftovers);
      }
      for (Task* leftover : leftovers) {
        set_task_cancel_reason(leftover, NRQ_CANCEL_REASON_SHUTDOWN);
        finish_task(leftover, TaskState::Cancelled, 0, 0);
        release_task(leftover);
      }
      return leftovers.size();
    };
    for (;;) {
      const std::size_t processed =
          cancel_leftovers(sched.cpu_pool) + cancel_leftovers(sched.io_pool);
      if (processed == 0) break;
    }
    auto finish_pool = [](WorkerPool& pool) {
      std::vector<Task*> leftovers;
      {
        // Clear `draining` and collect any task enqueued after the last loop
        // iteration under the same lock, so an enqueue either lands in this
        // batch or sees `stopping && !draining` and cancels itself. No queue
        // entry is dropped without finishing its task.
        std::lock_guard<std::mutex> wait_lock(pool.wait_mutex);
        pool.draining = false;
        collect_pool_queues_locked(pool, leftovers);
        pool.deques.clear();
      }
      for (Task* leftover : leftovers) {
        set_task_cancel_reason(leftover, NRQ_CANCEL_REASON_SHUTDOWN);
        finish_task(leftover, TaskState::Cancelled, 0, 0);
        release_task(leftover);
      }
    };
    finish_pool(sched.cpu_pool);
    finish_pool(sched.io_pool);
  } else {
    // The terminating path cannot join: detach everything and let process exit
    // reclaim the threads. Signal the timer reactor first so sleeping tasks can
    // be cancelled before detached workers are torn down.
    {
      std::lock_guard<std::mutex> lock(sched.timer_mutex);
      sched.timer_stopping = true;
      sched.timer_exit = true;
    }
    sched.timer_cv.notify_all();
    if (sched.timer_thread.joinable()) sched.timer_thread.detach();
    stop_pool(sched.cpu_pool, false);
    stop_pool(sched.io_pool, false);
  }

  sched.active_cpu_workers = 0;
  sched.active_io_workers = 0;
  // Retire this run's generation before marking the scheduler uninitialized,
  // then allow a later spawn to start a fresh scheduler.
  sched.generation.fetch_add(1, std::memory_order_acq_rel);
  sched.initialized.store(false, std::memory_order_release);
  sched.stopping.store(false, std::memory_order_release);
}

}  // namespace nirq::runtime

extern "C" {

void nrq_scheduler_configure(int64_t cpu_workers, int64_t io_workers) {
  Scheduler& sched = scheduler();
  std::lock_guard<std::mutex> lock(sched.lifecycle_mutex);
  if (cpu_workers > 0) sched.configured_cpu_workers = cpu_workers;
  if (io_workers > 0) sched.configured_io_workers = io_workers;
}

int64_t nrq_scheduler_is_initialized(void) {
  return scheduler().initialized.load(std::memory_order_acquire) ? 1 : 0;
}

int64_t nrq_scheduler_cpu_worker_count(void) {
  Scheduler& sched = scheduler();
  std::lock_guard<std::mutex> lock(sched.lifecycle_mutex);
  if (sched.initialized.load(std::memory_order_relaxed)) {
    return sched.active_cpu_workers;
  }
  return sched.configured_cpu_workers > 0 ? sched.configured_cpu_workers : 0;
}

int64_t nrq_scheduler_io_worker_count(void) {
  Scheduler& sched = scheduler();
  std::lock_guard<std::mutex> lock(sched.lifecycle_mutex);
  if (sched.initialized.load(std::memory_order_relaxed)) {
    return sched.active_io_workers;
  }
  return sched.configured_io_workers > 0 ? sched.configured_io_workers : 0;
}

int64_t nrq_scheduler_completed_count(void) {
  return scheduler().completed_tasks.load(std::memory_order_acquire);
}

int64_t nrq_scheduler_active_task_count(void) {
  return scheduler().active_tasks.load(std::memory_order_acquire);
}

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
// Development-only observation used by the unit tests to assert that cancelled
// timers leave the wheel promptly. Not part of the runtime's public contract.
int64_t nrq_debug_scheduler_timer_count(void) {
  Scheduler& sched = scheduler();
  std::lock_guard<std::mutex> lock(sched.timer_mutex);
  return static_cast<int64_t>(sched.timers.size());
}

int32_t nrq_debug_scheduler_cancelling_pending_tokens(void) {
  Scheduler& sched = scheduler();
  std::lock_guard<std::mutex> lock(sched.token_mutex);
  return sched.cancelling_pending_tokens ? 1 : 0;
}

int32_t nrq_debug_scheduler_timer_stopping(void) {
  Scheduler& sched = scheduler();
  std::lock_guard<std::mutex> lock(sched.timer_mutex);
  return sched.timer_stopping ? 1 : 0;
}

void nrq_debug_set_scheduler_timer_arm_hook(void (*hook)(void)) {
  debug_timer_arm_hook = hook;
}

void nrq_debug_set_scheduler_priority_hook(void (*hook)(void)) {
  debug_priority_hook = hook;
}

void nrq_debug_set_task_group_wait_hook(void (*hook)(void)) {
  debug_group_wait_hook = hook;
}

void nrq_debug_set_scheduler_init_hook(void (*hook)(void)) {
  debug_scheduler_init_hook = hook;
}
#endif

void nrq_scheduler_shutdown(void) {
  nirq::runtime::shutdown_scheduler(true);
}

static int32_t check_priority(int32_t priority, const char* who) {
  if (priority < NRQ_TASK_PRIORITY_LOW || priority > NRQ_TASK_PRIORITY_HIGH)
    nrq_runtime_fatal(who);
  return priority;
}

static void* spawn_task(const void* initial_frame, size_t frame_size,
                       nrq_task_step_fn step_fn,
                       nrq_task_frame_drop_fn frame_drop, int32_t pool_kind,
                       int32_t priority = NRQ_TASK_PRIORITY_NORMAL) {
  if (!step_fn) nrq_runtime_fatal("nrq_task_spawn received a null step function");
  const bool accepting = ensure_scheduler_initialized();

  Task* task = new Task();
  task->pool_kind = (pool_kind == NRQ_TASK_POOL_IO) ? NRQ_TASK_POOL_IO : NRQ_TASK_POOL_CPU;
  task->priority = priority;
  task->step_fn = step_fn;
  task->frame_drop = frame_drop;
  if (frame_size > 0) {
    task->frame = std::malloc(frame_size);
    if (!task->frame) nrq_runtime_fatal("nrq_task_spawn failed to allocate coroutine frame");
    if (initial_frame) {
      std::memcpy(task->frame, initial_frame, frame_size);
    } else {
      std::memset(task->frame, 0, frame_size);
    }
  }

  Scheduler& sched = scheduler();
  if (!accepting || sched.stopping.load(std::memory_order_acquire)) {
    // A spawn racing shutdown returns a terminal cancelled handle: the step is
    // never queued, and the owning frame is dropped by reject_task.
    return static_cast<void*>(reject_task(task));
  }
  // Stamp the run that created this task. `enqueue_task` refuses a task whose
  // generation no longer matches, so it cannot enter pools from a later run.
  task->scheduler_generation = sched.generation.load(std::memory_order_acquire);
  sched.active_tasks.fetch_add(1, std::memory_order_relaxed);
  attach_task_to_current_scope(task);

  // Child tasks inherit a parent task's deadline and can only narrow it. The
  // bound is armed before the task enters a worker queue, so nested work can
  // never silently run past the inherited deadline.
  int64_t inherited_deadline = 0;
  if (tls_current_task != nullptr) {
    std::lock_guard<std::mutex> parent_lock(tls_current_task->mutex);
    inherited_deadline = tls_current_task->deadline_ns;
  }
  if (inherited_deadline > 0) {
    const int64_t now = nrq_monotonic_ns();
    bool expired_now = false;
    {
      std::lock_guard<std::mutex> task_lock(task->mutex);
      task->deadline_ns = inherited_deadline;
      if (inherited_deadline <= now) {
        task->deadline_expired = true;
        expired_now = true;
      }
    }
    if (expired_now) {
      set_task_cancel_reason(task, NRQ_CANCEL_REASON_DEADLINE);
      task->cancel_requested.store(true, std::memory_order_release);
    } else {
      DeadlineWatch* watch = new DeadlineWatch();
      watch->target = task;
      {
        std::lock_guard<std::mutex> task_lock(task->mutex);
        task->deadline_watch = watch;
      }
      const uint64_t remaining =
          static_cast<uint64_t>(inherited_deadline - now);
      uint64_t delay = remaining / 1000000u;
      if (remaining % 1000000u != 0) ++delay;
      if (delay == 0) delay = 1;
      if (delay > 0x7fffffffffffffffULL) delay = 0x7fffffffffffffffULL;
      Task* timer = spawn_deadline_timer(static_cast<int64_t>(delay), watch);
      if (timer == nullptr ||
          nrq_task_status(static_cast<void*>(timer)) ==
              NRQ_TASK_STATUS_CANCELLED) {
        if (timer != nullptr) {
          nrq_task_release(static_cast<void*>(timer));
        }
        DeadlineWatch* leftover = take_task_deadline_watch(task);
        if (leftover != nullptr) release_deadline_watch(leftover);
        // The deadline could not be enforced (the scheduler is stopping), so
        // the child must not enter a worker queue uncancelled and run past the
        // inherited bound.
        set_task_cancel_reason(task, NRQ_CANCEL_REASON_SHUTDOWN);
        task->cancel_requested.store(true, std::memory_order_release);
      }
    }
  }

  // Retain one ref for the worker queue (caller owns the initial ref).
  retain_task(task);
  task->exec_state.store(ExecScheduled, std::memory_order_release);
  enqueue_task(task);
  return static_cast<void*>(task);
}

void* nrq_task_spawn(const void* initial_frame, size_t frame_size,
                     nrq_task_step_fn step_fn, int32_t pool_kind) {
  // Nothing in the frame is owned, so destroying it only frees its bytes.
  return spawn_task(initial_frame, frame_size, step_fn, nullptr, pool_kind);
}

void* nrq_task_spawn_owning(const void* initial_frame, size_t frame_size,
                           nrq_task_step_fn step_fn,
                           nrq_task_frame_drop_fn frame_drop, int32_t pool_kind) {
  return spawn_task(initial_frame, frame_size, step_fn, frame_drop, pool_kind);
}

void* nrq_task_spawn_priority(const void* initial_frame, size_t frame_size,
                              nrq_task_step_fn step_fn, int32_t pool_kind,
                              int32_t priority) {
  check_priority(priority, "nrq_task_spawn_priority received an invalid priority");
  return spawn_task(initial_frame, frame_size, step_fn, nullptr, pool_kind,
                    priority);
}

void nrq_task_release(void* handle) {
  Task* task = static_cast<Task*>(handle);
  if (!task) return;
  // Releasing a handle drops it from every multi-wait it registered on, even
  // when an internal owner (resolver, timer wheel, scope) keeps the Task alive
  // long enough for a later resolution. Swap under the task lock so a racing
  // completion or wait-any detach cannot double-consume the registrations.
  std::vector<WaitGroup*> groups;
  {
    std::lock_guard<std::mutex> lock(task->mutex);
    groups.swap(task->group_waiters);
  }
  for (WaitGroup* group : groups) drop_wait_group_handle(group, task);
  release_task(task);
}

int32_t nrq_task_set_priority(void* handle, int32_t priority) {
  check_priority(priority, "nrq_task_set_priority received an invalid priority");
  Task* task = static_cast<Task*>(handle);
  if (!task) return NRQ_TASK_PRIORITY_NORMAL;
  // Hold the owning pool's wait_mutex while reading `queued_in` and moving the
  // task: shutdown clears `pool.deques` under this mutex after the workers have
  // joined, so without it a queued pointer captured here could name a deque
  // freed by teardown before the deque lock is taken. Lock order matches the
  // rest of the scheduler: wait_mutex, deque mutex, task mutex.
  Scheduler& sched = scheduler();
  WorkerPool& pool = (task->pool_kind == NRQ_TASK_POOL_IO) ? sched.io_pool
                                                           : sched.cpu_pool;
  std::lock_guard<std::mutex> wait_lock(pool.wait_mutex);
  WorkDeque* deque = nullptr;
  int32_t previous = NRQ_TASK_PRIORITY_NORMAL;
  {
    std::lock_guard<std::mutex> lock(task->mutex);
    previous = task->priority;
    task->priority = priority;
    deque = task->queued_in;
    if (deque == nullptr) return previous;
  }
  run_priority_hook();
  // Move the queued task between lanes under the deque lock. The task might
  // have been popped while this thread waited for that lock; re-checking
  // `queued_in` under the task lock catches that so a running task is never
  // inserted a second time.
  std::lock_guard<std::mutex> deque_lock(deque->mutex);
  std::lock_guard<std::mutex> task_lock(task->mutex);
  if (task->queued_in != deque) return previous;
  const int32_t from = task->queued_priority;
  if (from == priority) return previous;
  if (from >= NRQ_TASK_PRIORITY_LOW && from <= NRQ_TASK_PRIORITY_HIGH) {
    auto& lane = deque->queues[from];
    auto entry = std::find(lane.begin(), lane.end(), task);
    if (entry != lane.end()) lane.erase(entry);
  }
  deque->queues[priority].push_back(task);
  task->queued_priority = priority;
  return previous;
}

int32_t nrq_task_priority(void* handle) {
  Task* task = static_cast<Task*>(handle);
  if (!task) return NRQ_TASK_PRIORITY_NORMAL;
  std::lock_guard<std::mutex> lock(task->mutex);
  return task->priority;
}

int32_t nrq_task_set_current_priority(int32_t priority) {
  check_priority(priority, "nrq_task_set_current_priority received an invalid priority");
  Task* current = tls_current_task;
  if (!current) return NRQ_TASK_PRIORITY_NORMAL;
  return nrq_task_set_priority(static_cast<void*>(current), priority);
}

void* nrq_task_group_create(void) {
  try {
    return static_cast<void*>(new TaskGroup());
  } catch (...) {
    return nullptr;
  }
}

int32_t nrq_task_group_add(void* raw_group, void* handle) {
  TaskGroup* group = static_cast<TaskGroup*>(raw_group);
  Task* task = static_cast<Task*>(handle);
  if (!group || !task) return 0;
  std::lock_guard<std::mutex> group_lock(group->mutex);
  if (group->closing) return 0;
  std::lock_guard<std::mutex> task_lock(task->mutex);
  if (task->is_terminal()) return 0;
  if (std::find(task->group_watchers.begin(), task->group_watchers.end(), group) !=
      task->group_watchers.end()) {
    return 1;
  }
  retain_task(task);
  retain_task_group(group);
  task->group_watchers.push_back(group);
  group->tasks.push_back(task);
  ++group->pending;
  return 1;
}

int32_t nrq_task_group_wait(void* raw_group) {
  TaskGroup* group = static_cast<TaskGroup*>(raw_group);
  if (!group) return 0;
  {
    std::lock_guard<std::mutex> lock(group->mutex);
    ++group->active_waits;
  }
  struct ActiveWaitGuard {
    TaskGroup* group;
    ~ActiveWaitGuard() {
      std::lock_guard<std::mutex> lock(group->mutex);
      --group->active_waits;
      if (group->active_waits == 0) group->cv.notify_all();
    }
  } active_wait{group};
  if (tls_is_worker_thread) {
    for (;;) {
      {
        std::lock_guard<std::mutex> lock(group->mutex);
        if (group->pending == 0) break;
      }
      if (!try_help_one_cpu_task()) {
        std::unique_lock<std::mutex> lock(group->mutex);
        group->cv.wait_for(lock, std::chrono::milliseconds(1),
                           [&] { return group->pending == 0; });
      }
    }
  } else {
    std::unique_lock<std::mutex> lock(group->mutex);
    group->cv.wait(lock, [&] { return group->pending == 0; });
  }
  run_group_wait_hook();
  return 0;
}

void nrq_task_group_cancel(void* raw_group) {
  TaskGroup* group = static_cast<TaskGroup*>(raw_group);
  if (!group) return;
  std::vector<Task*> members;
  {
    std::lock_guard<std::mutex> lock(group->mutex);
    members.reserve(group->tasks.size());
    for (Task* task : group->tasks) {
      retain_task(task);
      members.push_back(task);
    }
  }
  for (Task* task : members) {
    nrq_task_cancel(static_cast<void*>(task));
    release_task(task);
  }
}

int64_t nrq_task_group_count(void* raw_group) {
  TaskGroup* group = static_cast<TaskGroup*>(raw_group);
  if (!group) return 0;
  std::lock_guard<std::mutex> lock(group->mutex);
  return group->pending;
}

void nrq_task_group_destroy(void* raw_group) {
  TaskGroup* group = static_cast<TaskGroup*>(raw_group);
  if (!group) return;
  {
    std::lock_guard<std::mutex> lock(group->mutex);
    if (group->closing) return;
    group->closing = true;
  }
  nrq_task_group_cancel(group);
  nrq_task_group_wait(group);
  // Wait for other threads still inside group.wait to leave before dropping the
  // creator's reference; otherwise they could return into a freed group.
  {
    std::unique_lock<std::mutex> lock(group->mutex);
    group->cv.wait(lock, [&] { return group->active_waits == 0; });
  }
  // The creator's reference is dropped last; watcher registrations hold their
  // own references until their task finishes notifying.
  release_task_group_ref(group);
}

void* nrq_task_pending(void) {
  return spawn_pending_task();
}

int32_t nrq_task_try_resolve(void* handle, int64_t result_bits) {
  Task* task = static_cast<Task*>(handle);
  if (!task) return 0;
  const bool won = finish_task(task, TaskState::Completed, result_bits, 0);
  // The resolver's reference is consumed either way: a token someone already
  // cancelled still has to be dropped by whoever holds the queued entry.
  release_task(task);
  return won ? 1 : 0;
}

void nrq_task_resolve(void* handle, int64_t result_bits) {
  nrq_task_try_resolve(handle, result_bits);
}

static void write_delivery_slot(void* out, int64_t value, int64_t out_size) {
  if (out == nullptr) return;
  const int64_t bytes = out_size <= 0 || out_size > 8 ? 8 : out_size;
  std::memcpy(out, &value, static_cast<std::size_t>(bytes));
}

int32_t nrq_task_try_deliver(void* handle, int64_t value, void* out,
                             int64_t out_size) {
  Task* task = static_cast<Task*>(handle);
  if (!task) return 0;
  bool delivered = false;
  FinishedTask finished;
  {
    // The slot belongs to the waiting coroutine's frame. Writing it and marking
    // the task terminal under one lock makes cancellation atomic with delivery:
    // cancel either wins before the write (slot untouched) or sees the completed
    // task; it cannot slip between the write and the terminal state.
    std::lock_guard<std::mutex> lock(task->mutex);
    if (!task->is_terminal()) {
      write_delivery_slot(out, value, out_size);
      // A receive completes with "performed": the message itself travelled in
      // the slot, not in the token's result word.
      delivered = mark_finished_locked(task, TaskState::Completed, 1, 0,
                                       finished);
    }
  }
  if (delivered) publish_finished(finished);
  // The resolver's reference is consumed whether or not delivery won.
  release_task(task);
  return delivered ? 1 : 0;
}

// Atomically completes a pending rendezvous sender and receiver. Both tokens are
// checked and marked terminal under both task locks, and the receiver's slot is
// written before either publication, so cancellation of either side can never
// lose a value or report a send that had no live receiver. On success both
// resolver references are consumed; on failure neither is, leaving both in
// whatever state the caller finds them (the caller prunes a terminal entry).
int32_t nrq_task_try_rendezvous(void* send_handle, int64_t value,
                                void* recv_handle, void* out,
                                int64_t out_size) {
  Task* sender = static_cast<Task*>(send_handle);
  Task* receiver = static_cast<Task*>(recv_handle);
  if (!sender || !receiver || sender == receiver) return 0;
  FinishedTask send_done;
  FinishedTask recv_done;
  bool committed = false;
  {
    std::unique_lock<std::mutex> first(sender->mutex, std::defer_lock);
    std::unique_lock<std::mutex> second(receiver->mutex, std::defer_lock);
    // Lock in address order so cancellation or an opposite rendezvous pair can
    // never deadlock on the two task mutexes.
    if (reinterpret_cast<uintptr_t>(sender) <
        reinterpret_cast<uintptr_t>(receiver)) {
      first.lock();
      second.lock();
    } else {
      second.lock();
      first.lock();
    }
    if (!sender->is_terminal() && !receiver->is_terminal()) {
      write_delivery_slot(out, value, out_size);
      const bool sender_marked =
          mark_finished_locked(sender, TaskState::Completed, 1, 0, send_done);
      const bool receiver_marked = mark_finished_locked(
          receiver, TaskState::Completed, 1, 0, recv_done);
      committed = sender_marked && receiver_marked;
    }
  }
  if (committed) {
    publish_finished(send_done);
    publish_finished(recv_done);
    release_task(sender);
    release_task(receiver);
  }
  return committed ? 1 : 0;
}

void nrq_task_resolve_cancelled(void* handle) {
  Task* task = static_cast<Task*>(handle);
  if (!task) return;
  set_task_cancel_reason(task, NRQ_CANCEL_REASON_EXPLICIT);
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

  TaskScope* scope = nullptr;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    scope = state->scope;
  }
  if (scope == nullptr) {
    release_timeout_state(state);
    return 0;
  }

  // Keep the scope alive and the deadline armed while the region closes. The
  // scope exit waits for structured children; a deadline expiring during that
  // wait must still cancel them instead of letting them run past the timeout.
  retain_scope(scope);
  nrq_scope_exit(static_cast<void*>(scope));

  Task* timer = nullptr;
  int32_t expired = 0;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    timer = static_cast<Task*>(state->timer);
    state->timer = nullptr;
    expired = state->expired ? 1 : 0;
    // Clearing the scope under the timer timeout's lock closes the race where
    // the deadline fires after the region has already closed.
    state->scope = nullptr;
  }
  if (timer != nullptr) {
    nrq_task_cancel(static_cast<void*>(timer));
    nrq_task_release(static_cast<void*>(timer));
  }
  release_scope(scope);
  release_timeout_state(state);
  return expired;
}

void* nrq_task_sleep(int64_t milliseconds) {
  return spawn_timer_task(milliseconds, 0);
}

void* nrq_task_io_work(int64_t milliseconds, int64_t payload) {
  return spawn_timer_task(milliseconds, payload);
}

void wait_for_completion(Task* task) {
  if (tls_is_worker_thread) {
    // Work-helping loop prevents worker pool starvation when a worker waits
    // synchronously on a child task.
    for (;;) {
      {
        std::lock_guard<std::mutex> lock(task->mutex);
        if (task->is_terminal()) break;
      }
      if (!try_help_one_cpu_task()) {
        std::unique_lock<std::mutex> lock(task->mutex);
        task->done_cv.wait_for(lock, std::chrono::milliseconds(1),
                               [&] { return task->is_terminal(); });
      }
    }
  } else {
    std::unique_lock<std::mutex> lock(task->mutex);
    task->done_cv.wait(lock, [&] { return task->is_terminal(); });
  }
}

int64_t nrq_task_await_sync(void* handle) {
  Task* task = static_cast<Task*>(handle);
  if (!task) return 0;

  wait_for_completion(task);

  int64_t res = 0;
  {
    std::lock_guard<std::mutex> lock(task->mutex);
    res = task->result_bits;
  }
  return res;
}

int64_t nrq_task_await_sync_aggregate(void* handle, void* dst, int64_t size) {
  if (dst == nullptr || size <= 0) return 1;
  std::memset(dst, 0, static_cast<std::size_t>(size));
  Task* task = static_cast<Task*>(handle);
  if (!task) return 1;

  wait_for_completion(task);

  TaskState st = TaskState::Completed;
  int64_t res = 0;
  {
    std::lock_guard<std::mutex> lock(task->mutex);
    st = task->state;
    res = task->result_bits;
  }
  if (st != TaskState::Completed) return 1;
  if (res != 0) {
    std::memcpy(dst, reinterpret_cast<const void*>(static_cast<uintptr_t>(res)),
                static_cast<std::size_t>(size));
  }
  return 0;
}

// Shared body of `nrq_task_suspend_any` and `nrq_task_suspend_all`: register the
// current task against every handle still running, then park it. Answers 1 when
// the caller must suspend and 0 when the wait is already satisfied.
int32_t suspend_many(void** raw_handles, int64_t count, int32_t any_mode) {
  if (raw_handles == nullptr || count <= 0) return 0;

  Task* current = tls_current_task;
  WaitGroup* group = new WaitGroup();
  group->any_mode = any_mode;
  group->handles.reserve(static_cast<size_t>(count));
  group->handle_indices.reserve(static_cast<size_t>(count));
  // Built before anything is published to a handle, so a completion racing the
  // registration loop never sees the list grow underneath it.
  for (int64_t i = 0; i < count; ++i) {
    Task* handle = static_cast<Task*>(raw_handles[i]);
    if (handle == nullptr) continue;
    group->handles.push_back(handle);
    group->handle_indices.push_back(i);
  }

  int64_t registered = 0;
  int64_t satisfied = -1;
  for (std::size_t index = 0; index < group->handles.size(); ++index) {
    Task* handle = group->handles[index];
    std::lock_guard<std::mutex> lock(handle->mutex);
    if (handle->is_terminal()) {
      // A wait-any whose handle is already finished has nothing to park for:
      // the winner is this handle, in argument order.
      if (any_mode != 0 && satisfied < 0) {
        satisfied = group->handle_indices[index];
      }
      continue;
    }
    // Count the registration before publishing it: a completion that follows
    // the publication has to decrement a count that already includes this
    // handle, or a wait-all could clear before the handle is even registered.
    group->remaining.fetch_add(1, std::memory_order_relaxed);
    retain_wait_group(group);
    handle->group_waiters.push_back(group);
    ++registered;
  }

  if (any_mode != 0 && satisfied >= 0) {
    // Drop the registrations gathered on the handles that are still running and
    // name the finished one, so `task.select` reports the right winner without
    // suspending at all.
    for (Task* handle : group->handles) {
      if (detach_wait_group(group, handle)) release_wait_group(group);
    }
    release_wait_group(group);
    if (current != nullptr) {
      current->wait_index.store(satisfied, std::memory_order_relaxed);
    }
    return 0;
  }

  if (any_mode != 0) {
    // A handle can complete while the registration loop is still running. The
    // notifier sees no parked waiter and cannot detach registrations added
    // after it fired, so check `fired` once registration is over, drop every
    // remaining registration, and report the recorded winner without parking.
    bool fired = false;
    int64_t winner = -1;
    {
      std::lock_guard<std::mutex> lock(group->mutex);
      fired = group->fired;
      winner = group->winner_index;
    }
    if (fired) {
      for (Task* handle : group->handles) {
        if (detach_wait_group(group, handle)) release_wait_group(group);
      }
      release_wait_group(group);
      if (current != nullptr) {
        current->wait_index.store(winner, std::memory_order_relaxed);
      }
      return 0;
    }
  }

  if (registered == 0) {
    release_wait_group(group);
    if (current != nullptr) {
      current->wait_index.store(-1, std::memory_order_relaxed);
    }
    return 0;
  }

  if (current == nullptr || task_is_cancelled(current)) {
    // Nothing to park, or the wait is cancelled: drop every registration and
    // report the suspension point so the coroutine's cleanup runs.
    for (Task* handle : group->handles) {
      if (detach_wait_group(group, handle)) release_wait_group(group);
    }
    release_wait_group(group);
    if (current != nullptr) tls_step_status = NRQ_TASK_STEP_CANCELLED;
    return 1;
  }

  if (current != nullptr) {
    current->wait_index.store(-1, std::memory_order_relaxed);
  }

  // Drop the registration bias. A wait whose handles all finished, or were all
  // released before resolving, while the loop was running is satisfied now and
  // must not park.
  if (group->remaining.fetch_sub(1, std::memory_order_acq_rel) == 1) {
    int64_t winner = -1;
    {
      std::lock_guard<std::mutex> lock(group->mutex);
      if (!group->fired) {
        group->fired = true;
        if (any_mode != 0) group->winner_index = -1;
      }
      winner = group->winner_index;
    }
    release_wait_group(group);
    if (any_mode != 0 && current != nullptr) {
      current->wait_index.store(winner, std::memory_order_relaxed);
    }
    return 0;
  }

  retain_task(current);
  // The group keeps a reference of its own while a task is parked in it, so it
  // outlives registrations whose handles had all resolved before the park.
  retain_wait_group(group);
  bool parked = false;
  int64_t fired_winner = -1;
  {
    std::lock_guard<std::mutex> lock(group->mutex);
    // A handle may have finished between registration and here; the group is
    // then already satisfied and the caller must not park.
    if (!group->fired) {
      group->waiter = current;
      parked = true;
    } else {
      fired_winner = group->winner_index;
    }
  }
  if (!parked) {
    release_task(current);
    release_wait_group(group);
    if (any_mode != 0) {
      current->wait_index.store(fired_winner, std::memory_order_relaxed);
    }
    return 0;
  }
  {
    std::lock_guard<std::mutex> lock(current->mutex);
    current->parked_group = group;
  }
  // Registration is over: the caller's reference is no longer needed. A handle
  // that completed during the loop has already released its own, and this is the
  // last one that could keep the group alive without a parked wait.
  release_wait_group(group);
  tls_step_status = NRQ_TASK_STEP_SUSPENDED;
  return 1;
}

int32_t nrq_task_suspend_any(void** handles, int64_t count) {
  return suspend_many(handles, count, 1);
}

// Fixed-arity entry points for the language's `task.join` and `task.select`:
// the compiler passes the handles it already holds and the count it uses, so no
// caller-side array has to be built in generated code. A missing handle is null
// and is skipped by `suspend_many`.
int32_t nrq_task_suspend_many_all(void* h0, void* h1, void* h2, void* h3,
                                  int64_t count) {
  void* handles[4] = {h0, h1, h2, h3};
  // The fixed buffer holds exactly four handles; a larger count used to walk
  // past it.
  if (count > 4) count = 4;
  if (count < 0) count = 0;
  return suspend_many(handles, count, 0);
}

int32_t nrq_task_suspend_many_any(void* h0, void* h1, void* h2, void* h3,
                                  int64_t count) {
  void* handles[4] = {h0, h1, h2, h3};
  if (count > 4) count = 4;
  if (count < 0) count = 0;
  return suspend_many(handles, count, 1);
}

// The handle a `task.select` resumed on: the group records the index it fired
// for, so the coroutine can name the winner without re-deriving it.
int64_t nrq_task_wait_index(void) {
  Task* current = tls_current_task;
  return current ? current->wait_index.load(std::memory_order_relaxed) : -1;
}

int32_t nrq_task_suspend_all(void** handles, int64_t count) {
  return suspend_many(handles, count, 0);
}

int32_t nrq_task_suspend_on(void* target_handle) {
  Task* current = tls_current_task;
  // Manual Phase 10 `.resume()` without a scheduler task: yield to caller.
  if (!current) return 1;

  if (task_is_cancelled(current)) {
    // Report the cancellation without suspending: the caller falls through to
    // the post-suspend cancellation guard, which releases any owned await
    // temporary (such as a just-created sleep timer) before finishing. Returning
    // 1 here would park a machine that the coordinator then treats as already
    // terminal, stranding that temporary until its own deadline.
    tls_step_status = NRQ_TASK_STEP_CANCELLED;
    return 0;
  }

  Task* target = static_cast<Task*>(target_handle);
  if (!target) {
    // Plain suspension point (e.g. `await stage()` or `await task.yield()`).
    tls_step_status = NRQ_TASK_STEP_YIELDED;
    return 1;
  }

  {
    std::lock_guard<std::mutex> lock(target->mutex);
    if (target->is_terminal()) {
      // Target already completed: no need to suspend or bounce through queue.
      return 0;
    }
    retain_task(current);
    target->waiters.push_back(current);
  }
  tls_step_status = NRQ_TASK_STEP_SUSPENDED;
  return 1;
}

void nrq_task_yield_current(void) {
  if (!tls_current_task) return;
  if (task_is_cancelled(tls_current_task)) {
    tls_step_status = NRQ_TASK_STEP_CANCELLED;
  } else {
    tls_step_status = NRQ_TASK_STEP_YIELDED;
  }
}

int32_t nrq_task_check_cancel(void) {
  Task* current = tls_current_task;
  if (!current) return 0;
  if (tls_step_status == NRQ_TASK_STEP_FAILED ||
      tls_step_status == NRQ_TASK_STEP_CANCELLED) {
    return 1;
  }
  if (task_is_cancelled(current)) {
    tls_step_status = NRQ_TASK_STEP_CANCELLED;
    return 1;
  }
  return 0;
}

void nrq_task_set_current_result(int64_t bits) {
  Task* current = tls_current_task;
  if (!current) return;
  std::lock_guard<std::mutex> lock(current->mutex);
  current->result_bits = bits;
}

int64_t nrq_task_poll_step_status(void) {
  return tls_step_status;
}

int64_t nrq_task_extract_result(void* target_handle) {
  Task* target = static_cast<Task*>(target_handle);
  if (!target) return 0;

  TaskState st = TaskState::Completed;
  int64_t res = 0;
  int64_t err = 0;
  {
    std::lock_guard<std::mutex> lock(target->mutex);
    st = target->state;
    res = target->result_bits;
    err = target->error_code;
  }

  Task* current = tls_current_task;
  if (st == TaskState::Failed) {
    if (current) {
      {
        std::lock_guard<std::mutex> lock(current->mutex);
        current->error_code = err != 0 ? err : 1;
      }
      tls_step_status = NRQ_TASK_STEP_FAILED;
    }
    return 0;
  }
  if (st == TaskState::Cancelled) {
    if (current) {
      tls_step_status = NRQ_TASK_STEP_CANCELLED;
    }
    return 0;
  }
  return res;
}

void* nrq_task_result_box(int64_t size) {
  return std::malloc(static_cast<std::size_t>(size > 0 ? size : 1));
}

void nrq_task_set_current_result_box(void* box) {
  Task* current = tls_current_task;
  if (!current) {
    if (box != nullptr) std::free(box);
    return;
  }
  std::lock_guard<std::mutex> lock(current->mutex);
  current->result_bits =
      static_cast<int64_t>(reinterpret_cast<uintptr_t>(box));
  if (current->result_box != box) {
    if (current->result_box != nullptr) std::free(current->result_box);
    current->result_box = box;
  }
}

int64_t nrq_task_extract_aggregate(void* target_handle, void* dst,
                                   int64_t size) {
  if (dst == nullptr || size <= 0) return 1;
  const std::size_t bytes = static_cast<std::size_t>(size);
  std::memset(dst, 0, bytes);

  Task* target = static_cast<Task*>(target_handle);
  if (!target) return 1;

  TaskState st = TaskState::Completed;
  int64_t res = 0;
  int64_t err = 0;
  {
    std::lock_guard<std::mutex> lock(target->mutex);
    st = target->state;
    res = target->result_bits;
    err = target->error_code;
  }

  Task* current = tls_current_task;
  if (st == TaskState::Failed) {
    if (current) {
      {
        std::lock_guard<std::mutex> lock(current->mutex);
        current->error_code = err != 0 ? err : 1;
      }
      tls_step_status = NRQ_TASK_STEP_FAILED;
    }
    return 1;
  }
  if (st == TaskState::Cancelled) {
    if (current) tls_step_status = NRQ_TASK_STEP_CANCELLED;
    return 1;
  }
  if (res != 0) {
    std::memcpy(dst, reinterpret_cast<const void*>(static_cast<uintptr_t>(res)),
                bytes);
  }
  return 0;
}

namespace {

// The handle a `task.select` names as the winner, or null when the index falls
// outside the handles actually passed.
Task* select_winner(void* h0, void* h1, void* h2, void* h3, int64_t count,
                    int64_t index) {
  if (index < 0 || index >= count || count > 4) return nullptr;
  void* handles[4] = {h0, h1, h2, h3};
  return static_cast<Task*>(handles[index]);
}

}  // namespace

int64_t nrq_task_extract_at(void* h0, void* h1, void* h2, void* h3,
                            int64_t count, int64_t index) {
  Task* winner = select_winner(h0, h1, h2, h3, count, index);
  if (!winner) return 0;
  return nrq_task_extract_result(static_cast<void*>(winner));
}

int64_t nrq_task_extract_at_into(void* h0, void* h1, void* h2, void* h3,
                                 int64_t count, int64_t index, void* dst,
                                 int64_t size) {
  Task* winner = select_winner(h0, h1, h2, h3, count, index);
  if (!winner) {
    if (dst != nullptr && size > 0)
      std::memset(dst, 0, static_cast<std::size_t>(size));
    return 1;
  }
  return nrq_task_extract_aggregate(static_cast<void*>(winner), dst, size);
}

int64_t nrq_task_handle_to_i64(void* handle) {
  return static_cast<int64_t>(reinterpret_cast<uintptr_t>(handle));
}

void* nrq_task_handle_from_i64(int64_t raw) {
  return reinterpret_cast<void*>(static_cast<uintptr_t>(raw));
}

void nrq_task_cancel(void* handle) {
  Task* task = static_cast<Task*>(handle);
  if (!task) return;
  set_task_cancel_reason(task, NRQ_CANCEL_REASON_EXPLICIT);
  task->cancel_requested.store(true, std::memory_order_release);

  // If this is a timer/IO task (no step_fn), cancel it immediately so waiting
  // coroutines wake up without waiting for the deadline. An entry still in the
  // timer wheel is removed at the same time: the canceller takes over the
  // wheel's references instead of retaining the task and any TimeoutState until
  // a far-future deadline.
  if (!task->step_fn) {
    TimeoutState* timeout = nullptr;
    const bool removed_from_wheel = detach_armed_timer(task, timeout);
    set_task_cancel_reason(task, NRQ_CANCEL_REASON_EXPLICIT);
    finish_task(task, TaskState::Cancelled, 0, 0);
    if (removed_from_wheel) {
      if (timeout != nullptr) release_timeout_state(timeout);
      release_task(task);
    }
    return;
  }
  schedule_resume(task);
}

void nrq_task_fail_current(int64_t error_code) {
  const int64_t code = error_code != 0 ? error_code : 1;
  Task* current = tls_current_task;
  if (current) {
    {
      std::lock_guard<std::mutex> lock(current->mutex);
      current->error_code = code;
    }
    tls_step_status = NRQ_TASK_STEP_FAILED;
    set_task_cancel_reason(current, NRQ_CANCEL_REASON_FAILURE);
    if (current->parent_scope) {
      cancel_scope_tree(current->parent_scope, code,
                        NRQ_CANCEL_REASON_FAILURE);
    }
  } else if (tls_current_scope) {
    cancel_scope_tree(tls_current_scope, code, NRQ_CANCEL_REASON_FAILURE);
  }
}

int32_t nrq_task_is_cancelled_current(void) {
  if (tls_current_task) return task_is_cancelled(tls_current_task) ? 1 : 0;
  if (tls_current_scope) return scope_is_cancelled(tls_current_scope) ? 1 : 0;
  return 0;
}

int64_t nrq_task_status(void* handle) {
  Task* task = static_cast<Task*>(handle);
  if (!task) return NRQ_TASK_STATUS_CANCELLED;
  std::lock_guard<std::mutex> lock(task->mutex);
  switch (task->state) {
    case TaskState::Completed: return NRQ_TASK_STATUS_COMPLETED;
    case TaskState::Failed: return NRQ_TASK_STATUS_FAILED;
    case TaskState::Cancelled: return NRQ_TASK_STATUS_CANCELLED;
    default: return NRQ_TASK_STATUS_ACTIVE;
  }
}

int64_t nrq_task_error_code(void* handle) {
  Task* task = static_cast<Task*>(handle);
  if (!task) return 0;
  std::lock_guard<std::mutex> lock(task->mutex);
  return task->error_code;
}

void* nrq_scope_enter(void) {
  (void)ensure_scheduler_initialized();
  TaskScope* scope = new TaskScope();
  scope->parent = tls_current_scope;
  scope->owning_task = tls_current_task;
  if (scope->parent) {
    std::lock_guard<std::mutex> lock(scope->parent->mutex);
    scope->parent->child_scopes.push_back(scope);
    // The parent's list keeps the child alive: it exits and unlinks itself at a
    // time of its own choosing.
    retain_scope(scope);
    if (scope->parent->cancelled) scope->cancelled = true;
  }
  if (scope->owning_task) {
    std::lock_guard<std::mutex> lock(scope->owning_task->mutex);
    scope->owning_task->active_scope = scope;
  }
  tls_current_scope = scope;
  return static_cast<void*>(scope);
}

void nrq_scope_exit(void* raw_scope) {
  TaskScope* scope = static_cast<TaskScope*>(raw_scope);
  if (!scope) return;

  // Restore enclosing scope immediately so nested cleanups observe the parent.
  if (scope->owning_task) {
    std::lock_guard<std::mutex> lock(scope->owning_task->mutex);
    if (scope->owning_task->active_scope == scope) {
      scope->owning_task->active_scope = scope->parent;
    }
  }
  tls_current_scope = scope->parent;

  // Strict structured concurrency: wait until every launched child completes.
  if (tls_is_worker_thread) {
    for (;;) {
      {
        std::lock_guard<std::mutex> lock(scope->mutex);
        if (scope->pending_children == 0) break;
      }
      if (!try_help_one_cpu_task()) {
        std::unique_lock<std::mutex> lock(scope->mutex);
        scope->done_cv.wait_for(lock, std::chrono::milliseconds(1),
                                [&] { return scope->pending_children == 0; });
      }
    }
  } else {
    std::unique_lock<std::mutex> lock(scope->mutex);
    scope->done_cv.wait(lock, [&] { return scope->pending_children == 0; });
  }

  int64_t propagated_error = 0;
  std::vector<Task*> to_release;
  {
    std::lock_guard<std::mutex> lock(scope->mutex);
    scope->exiting = true;
    propagated_error = scope->error_code;
    to_release.swap(scope->children);
  }

  bool unlinked = false;
  if (scope->parent) {
    std::lock_guard<std::mutex> lock(scope->parent->mutex);
    auto& siblings = scope->parent->child_scopes;
    auto self = std::find(siblings.begin(), siblings.end(), scope);
    if (self != siblings.end()) {
      siblings.erase(self);
      unlinked = true;
    }
  }
  if (unlinked) release_scope(scope);

  for (Task* child : to_release) {
    release_task(child);
  }

  tls_last_scope_error = propagated_error;
  if (propagated_error != 0) {
    if (scope->parent) {
      cancel_scope_tree(scope->parent, propagated_error,
                        NRQ_CANCEL_REASON_FAILURE);
    }
    if (scope->owning_task) {
      {
        std::lock_guard<std::mutex> lock(scope->owning_task->mutex);
        if (scope->owning_task->error_code == 0)
          scope->owning_task->error_code = propagated_error;
      }
      tls_step_status = NRQ_TASK_STEP_FAILED;
    }
  }

  release_scope(scope);
}

void nrq_scope_cancel_current(void) {
  if (tls_current_scope) {
    cancel_scope_tree(tls_current_scope, 0, NRQ_CANCEL_REASON_PARENT);
  }
}

int64_t nrq_scope_last_error(void) {
  return tls_last_scope_error;
}

int64_t nrq_scope_child_count(void) {
  TaskScope* scope = tls_current_scope;
  if (!scope) return 0;
  std::lock_guard<std::mutex> lock(scope->mutex);
  return static_cast<int64_t>(scope->children.size());
}

// ---------------------------------------------------------------------------
// S9 resilience integration hooks (internal to the runtime library)
// ---------------------------------------------------------------------------

uint64_t nrq_task_internal_id(const void* handle) {
  const Task* task = static_cast<const Task*>(handle);
  if (!task) return 0;
  return task->task_id.load(std::memory_order_relaxed);
}

int32_t nrq_task_internal_snapshot(const void* handle,
                                   NrqTaskInternalSnapshot* out) {
  if (!handle || !out) return -NRQ_RESILIENCE_ERR_INVALID;
  Task* task = const_cast<Task*>(static_cast<const Task*>(handle));
  std::lock_guard<std::mutex> lock(task->mutex);
  switch (task->state) {
    case TaskState::Completed:
      out->scheduler_status = NRQ_TASK_STATUS_COMPLETED;
      break;
    case TaskState::Failed:
      out->scheduler_status = NRQ_TASK_STATUS_FAILED;
      break;
    case TaskState::Cancelled:
      out->scheduler_status = NRQ_TASK_STATUS_CANCELLED;
      break;
    default:
      out->scheduler_status = NRQ_TASK_STATUS_ACTIVE;
      break;
  }
  out->cancel_reason =
      task->cancel_reason.load(std::memory_order_acquire);
  out->cancel_requested =
      task->cancel_requested.load(std::memory_order_acquire) ? 1 : 0;
  out->deadline_expired = task->deadline_expired ? 1 : 0;
  out->failure_propagated = task->failure_propagated ? 1 : 0;
  out->error_code = task->error_code;
  out->result_bits = task->result_bits;
  out->deadline_ns = task->deadline_ns;
  out->transitions = task->transitions;
  return 0;
}

int32_t nrq_task_internal_cancel_reasoned(void* handle, int32_t reason) {
  if (!handle || reason < NRQ_CANCEL_REASON_EXPLICIT ||
      reason > NRQ_CANCEL_REASON_SUPERVISOR) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  Task* task = static_cast<Task*>(handle);
  {
    std::lock_guard<std::mutex> lock(task->mutex);
    if (task->is_terminal()) return 0;
  }
  set_task_cancel_reason(task, reason);
  const bool first =
      !task->cancel_requested.exchange(true, std::memory_order_acq_rel);
  // nrq_task_cancel keeps the sticky reason and performs the actual wakeup or
  // timer cancellation. Repeated requests remain idempotent.
  nrq_task_cancel(static_cast<void*>(task));
  return first ? 1 : 0;
}

int32_t nrq_task_internal_narrow_deadline_ns(void* handle,
                                             int64_t absolute_deadline_ns) {
  if (!handle || absolute_deadline_ns < 0) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  Task* task = static_cast<Task*>(handle);
  bool immediate = false;
  bool changed = false;
  {
    std::lock_guard<std::mutex> deadline_lock(task->deadline_mutex);
    int64_t previous_deadline = 0;
    {
      std::lock_guard<std::mutex> task_lock(task->mutex);
      if (task->is_terminal()) return -NRQ_RESILIENCE_ERR_STATE;
      // A present deadline is stored as a positive value; an absolute zero is
      // already expired and is represented by the smallest positive value.
      const int64_t candidate =
          absolute_deadline_ns <= 0 ? 1 : absolute_deadline_ns;
      if (task->deadline_ns > 0 && task->deadline_ns <= candidate) {
        return 0;  // Nested operations can never extend an inherited bound.
      }
      previous_deadline = task->deadline_ns;
      task->deadline_ns = candidate;
      changed = true;
    }
    const int64_t now = nrq_monotonic_ns();
    int64_t deadline_value = 0;
    {
      std::lock_guard<std::mutex> task_lock(task->mutex);
      deadline_value = task->deadline_ns;
      if (deadline_value <= now) {
        task->deadline_expired = true;
        immediate = true;
      }
    }
    if (!immediate) {
      DeadlineWatch* watch = new DeadlineWatch();
      watch->target = task;
      DeadlineWatch* previous_watch = nullptr;
      {
        std::lock_guard<std::mutex> task_lock(task->mutex);
        previous_watch = task->deadline_watch;
        task->deadline_watch = watch;
      }
      const uint64_t remaining = static_cast<uint64_t>(deadline_value - now);
      uint64_t delay = remaining / 1000000u;
      if (remaining % 1000000u != 0) ++delay;
      if (delay == 0) delay = 1;
      if (delay > 0x7fffffffffffffffULL) delay = 0x7fffffffffffffffULL;
      Task* timer = spawn_deadline_timer(static_cast<int64_t>(delay), watch);
      if (timer == nullptr ||
          nrq_task_status(static_cast<void*>(timer)) ==
              NRQ_TASK_STATUS_CANCELLED) {
        if (timer != nullptr) {
          nrq_task_release(static_cast<void*>(timer));
        }
        // Arming failed because the scheduler stopped accepting timers. Roll
        // the deadline back so the failed call does not leave an unenforced
        // tighter bound, and keep the previous watch armed.
        {
          std::lock_guard<std::mutex> task_lock(task->mutex);
          task->deadline_ns = previous_deadline;
          task->deadline_watch = previous_watch;
        }
        release_deadline_watch(watch);
        return -NRQ_RESILIENCE_ERR_UNAVAILABLE;
      }
      if (previous_watch != nullptr) detach_deadline_watch(previous_watch);
    } else {
      // An already-expired deadline supersedes any previously armed timer.
      DeadlineWatch* previous_watch = take_task_deadline_watch(task);
      if (previous_watch != nullptr) detach_deadline_watch(previous_watch);
    }
  }
  if (immediate) {
    nrq_task_internal_cancel_reasoned(static_cast<void*>(task),
                                      NRQ_CANCEL_REASON_DEADLINE);
  }
  return changed ? 1 : 0;
}

void nrq_task_internal_retain(void* handle) {
  retain_task(static_cast<Task*>(handle));
}

void nrq_task_internal_release(void* handle) {
  release_task(static_cast<Task*>(handle));
}

}  // extern "C"
