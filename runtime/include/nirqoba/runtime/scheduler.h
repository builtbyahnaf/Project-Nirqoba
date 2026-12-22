// runtime/include/nirqoba/runtime/scheduler.h
// Lazy coroutine task scheduler, configurable CPU/IO worker pools,
// structured concurrency scopes, and cooperative cancellation.
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Step return codes produced by generated coroutine step adapters.
#define NRQ_TASK_STEP_COMPLETED  0
#define NRQ_TASK_STEP_SUSPENDED  1
#define NRQ_TASK_STEP_YIELDED    2
#define NRQ_TASK_STEP_FAILED    -1
#define NRQ_TASK_STEP_CANCELLED -2

// Public task status codes returned by nrq_task_status().
#define NRQ_TASK_STATUS_ACTIVE    0
#define NRQ_TASK_STATUS_COMPLETED 1
#define NRQ_TASK_STATUS_FAILED    2
#define NRQ_TASK_STATUS_CANCELLED 3

// Pool selectors for nrq_task_spawn().
#define NRQ_TASK_POOL_CPU 0
#define NRQ_TASK_POOL_IO  1

// Scheduling priorities: lower numbers are lower priority. Every deque has one
// lane per level and workers always pick the highest non-empty lane first; a
// worker's own lane is LIFO, stolen work is FIFO (the oldest task goes first).
// A priority change on a queued task moves it between lanes under the deque
// lock; on a running or suspended task it takes effect on its next enqueue.
#define NRQ_TASK_PRIORITY_LOW    0
#define NRQ_TASK_PRIORITY_NORMAL 1
#define NRQ_TASK_PRIORITY_HIGH   2

typedef int64_t (*nrq_task_step_fn)(void* frame);
// Runs the frame's CDMM field teardown walk when the task reaches a terminal
// state (before waiters, scopes or task groups observe completion), or when an
// unfinished task is destroyed, before the frame's memory goes. A frame
// generated for an `async` function carries owning state (`string_owned`,
// tuples, `List`), and only this hook knows how to release it: the runtime sees
// raw bytes.
typedef void (*nrq_task_frame_drop_fn)(void* frame);

// Configuration and telemetry (do not lazily initialize the scheduler).
void nrq_scheduler_configure(int64_t cpu_workers, int64_t io_workers);
int64_t nrq_scheduler_is_initialized(void);
int64_t nrq_scheduler_cpu_worker_count(void);
int64_t nrq_scheduler_io_worker_count(void);
int64_t nrq_scheduler_completed_count(void);
int64_t nrq_scheduler_active_task_count(void);
void nrq_scheduler_shutdown(void);

// Task spawning and handle lifetime.
void* nrq_task_spawn(const void* initial_frame, size_t frame_size,
                     nrq_task_step_fn step_fn, int32_t pool_kind);
// Spawns a task whose frame owns state, so its teardown has to run when the
// task is destroyed. Only a compiler-generated frame needs this.
void* nrq_task_spawn_owning(const void* initial_frame, size_t frame_size,
                           nrq_task_step_fn step_fn,
                           nrq_task_frame_drop_fn frame_drop, int32_t pool_kind);
// Spawn with an explicit initial priority (LOW/NORMAL/HIGH). An out-of-range
// priority is a runtime fatal error.
void* nrq_task_spawn_priority(const void* initial_frame, size_t frame_size,
                              nrq_task_step_fn step_fn, int32_t pool_kind,
                              int32_t priority);
void nrq_task_release(void* handle);

// Priority of a task handle (NORMAL for an unknown handle). Setting the
// priority answers the previous one; an out-of-range value is a runtime fatal.
int32_t nrq_task_set_priority(void* handle, int32_t priority);
int32_t nrq_task_priority(void* handle);
// Sets the priority of the coroutine task executing on this thread; answers the
// previous priority, or NORMAL outside a coroutine.
int32_t nrq_task_set_current_priority(int32_t priority);

// Task groups: a join point over a dynamic set of tasks. A group holds one
// reference to every task added while it is still active, and counts it as
// pending until it reaches a terminal state. `wait` blocks on a condition
// variable (worker threads help run queued work instead of blocking the pool);
// `cancel` cancels every still-pending member; `destroy` cancels and waits for
// pending members, then releases the group. Adding a task that already finished
// is allowed and does not make it pending again.
void* nrq_task_group_create(void);
int32_t nrq_task_group_add(void* group, void* handle);
int32_t nrq_task_group_wait(void* group);
void nrq_task_group_cancel(void* group);
int64_t nrq_task_group_count(void* group);
void nrq_task_group_destroy(void* group);

// Non-blocking timer / async I/O tasks backed by the I/O reactor.
void* nrq_task_sleep(int64_t milliseconds);
void* nrq_task_io_work(int64_t milliseconds, int64_t payload);

// A pending completion token: a suspended task with no step of its own that a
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
// Non-blocking resolution: answers 1 when this call moved the token to
// completed and 0 when it had already been cancelled or completed. The
// resolver's reference is consumed either way, so a subsystem that queued a
// token can call this on a waiter that was cancelled in the meantime and then
// forget the entry.
int32_t nrq_task_try_resolve(void* handle, int64_t result_bits);
// Delivers `value` into the slot a waiting coroutine named and completes the
// token with a success result, but only while the token is still pending. A
// cancelled waiter's slot belongs to a frame that is going away, so nothing is
// written and the caller keeps the value. Answers 1 when it was delivered.
int32_t nrq_task_try_deliver(void* handle, int64_t value, void* out,
                             int64_t out_size);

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
int64_t nrq_task_await_sync(void* handle);
int32_t nrq_task_suspend_on(void* target_handle);
// Multi-wait: park the current coroutine until one of the handles reaches a
// terminal state (`nrq_task_suspend_any`) or all of them do
// (`nrq_task_suspend_all`). Both answer 1 when the caller must suspend and 0
// when the wait is already satisfied, so a lowering can fall through without a
// spurious step. Handles may be spawned tasks, timers or pending tokens; a
// handle released before it resolves is dropped from the wait.
int32_t nrq_task_suspend_any(void** handles, int64_t count);
int32_t nrq_task_suspend_all(void** handles, int64_t count);
// Fixed-arity forms the language lowers `task.join` and `task.select` to: up to
// four handles plus the count actually in use. `nrq_task_wait_index` reports the
// index a wait-any resumed on, or -1 outside a coroutine.
int32_t nrq_task_suspend_many_all(void* h0, void* h1, void* h2, void* h3,
                                  int64_t count);
int32_t nrq_task_suspend_many_any(void* h0, void* h1, void* h2, void* h3,
                                  int64_t count);
int64_t nrq_task_wait_index(void);

// Aggregate task results. A `Task<(A, B)>` cannot travel in the single 64-bit
// word the scalar result channel uses, so the producer boxes the value and the
// consumer copies it back out. The box belongs to the task and is released with
// it, which keeps a result readable more than once and frees a result nobody
// awaited.
void* nrq_task_result_box(int64_t size);
void nrq_task_set_current_result_box(void* box);
// Copies a completed aggregate result into `dst`, zeroing the slot first and
// answering 1 when the task failed or was cancelled, so the caller can read its
// slot on every path.
int64_t nrq_task_extract_aggregate(void* target_handle, void* dst, int64_t size);
int64_t nrq_task_await_sync_aggregate(void* handle, void* dst, int64_t size);
// `task.select`: read the result of the handle the wait resumed on. `count` is
// the number of handles named, `index` the one `nrq_task_wait_index` reported.
int64_t nrq_task_extract_at(void* h0, void* h1, void* h2, void* h3,
                            int64_t count, int64_t index);
int64_t nrq_task_extract_at_into(void* h0, void* h1, void* h2, void* h3,
                                 int64_t count, int64_t index, void* dst,
                                 int64_t size);
void nrq_task_yield_current(void);
int32_t nrq_task_check_cancel(void);
void nrq_task_set_current_result(int64_t bits);
int64_t nrq_task_poll_step_status(void);
int64_t nrq_task_extract_result(void* target_handle);
int64_t nrq_task_handle_to_i64(void* handle);
void* nrq_task_handle_from_i64(int64_t raw);

// Task cancellation, failure, and status queries.
void nrq_task_cancel(void* handle);
void nrq_task_fail_current(int64_t error_code);
int32_t nrq_task_is_cancelled_current(void);
int64_t nrq_task_status(void* handle);
int64_t nrq_task_error_code(void* handle);

// Structured concurrency scopes (`task_scope { ... }`).
void* nrq_scope_enter(void);
void nrq_scope_exit(void* scope);
void nrq_scope_cancel_current(void);
int64_t nrq_scope_last_error(void);
// How many children the innermost `task_scope` of this thread is still
// tracking. A completed child is dropped as it finishes, so the count stays
// bounded however long the scope's loop runs.
int64_t nrq_scope_child_count(void);

#ifdef __cplusplus
}
#endif
