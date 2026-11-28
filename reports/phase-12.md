# Macro Phase 12 Report: Coroutine Runtime & Structured Concurrency

**Release:** `0.777-beta`  
**Starting Baseline:** `0.763-beta` (`8ed54f3`)  
**Status:** Complete — Ready for V1.0 Stabilization Freeze

---

## 1. Objective & Scope

Macro Phase 10 lowered `async` functions into stackless coroutine state machines (`AsyncState_<name>`). Macro Phase 12 delivers the runtime task scheduler, typed task handles, explicit `launch` / `launch_io` execution, non-blocking `await` continuation registration, structured concurrency scopes (`task_scope`), cooperative cancellation, and sibling error propagation — while keeping synchronous programs completely free of mandatory background scheduling.

---

## 2. Runtime Scheduler Architecture (`runtime/src/scheduler.cpp`)

### 2.1 Synchronous Isolation (Zero-Cost Lazy Initialization)
- The scheduler holds a single `std::atomic<bool> initialized{false}` gate.
- Ordinary synchronous programs never allocate queues, never create worker pools, and never spawn background threads. At program shutdown (`nrq_runtime_shutdown` / `nrq_runtime_shutdown_for_exit`), synchronous binaries perform a single acquire load on `initialized` and return immediately.
- Pool sizes can be configured beforehand via `task.configure(cpu_workers, io_workers)` without initializing threads; workers start lazily only when a `task_scope`, `launch`, `launch_io`, `task.sleep`, or `task.io_work` operation executes.

### 2.2 Configurable CPU & I/O Worker Pools + Non-Blocking Timer/I/O Reactor
- **CPU Pool (`NRQ_TASK_POOL_CPU`):** Dedicated worker threads for compute-bound coroutine steps (`launch fn(...)`).
- **I/O Pool (`NRQ_TASK_POOL_IO`):** Separate configurable worker pool for I/O-oriented tasks (`launch_io fn(...)`).
- **Non-Blocking Timer / Async I/O Reactor:** A dedicated min-heap timer reactor thread drives `nrq_task_sleep` and `nrq_task_io_work` without occupying any CPU or I/O worker thread. Suspended coroutines register continuations on target handles (`nrq_task_suspend_on`) and release their worker thread immediately until woken by target completion or cancellation.
- **Race-Free Resumption Protocol:** Each `Task` uses a two-phase atomic execution state machine (`ExecIdle`, `ExecRunning`, `ExecSuspended`, `ExecScheduled`, `ExecReschedulePending`) preventing both concurrent `step_fn` execution and lost wakeups when a target finishes or cancels concurrently with coroutine suspension.
- **Deadlock-Free Work-Helping:** When synchronous synchronization (`nrq_task_await_sync` or `nrq_scope_exit`) runs on a worker thread (e.g., nested `task_scope` inside an `async` task), the thread helps drain pending CPU and I/O tasks instead of starving the worker pool.

### 2.3 Explicit Shutdown & Cleanup Semantics
- `nrq_scheduler_shutdown()` (and automatic integration into `nrq_runtime_shutdown` / `nrq_runtime_shutdown_for_exit` in `runtime/src/io_windows.cpp`) signals the timer reactor first, drains and cancels pending timers/queued tasks, joins worker threads cleanly (no thread leaks at exit), frees reference-counted task frames, and resets `initialized = false` so subsequent async regions can cleanly re-initialize with fresh pool settings.

---

## 3. Language & Compiler Integration

### 3.1 Typed Task Handles (`Task<T>`) & Explicit Launch (`launch` / `launch_io`)
- **Type System (`Common/Type.h`, `Common/Type.cpp`):** Added `TypeKind::Task` (`Task<T>`, 8-byte opaque runtime handle, mangled `TK_<T>`).
- **AST & Parser (`Frontend/Ast.h`, `Frontend/Parser.cpp`):**
  - Added `LaunchExpr` (`launch fn(args...)` and `launch_io fn(args...)`), `TaskScopeStmt` (`task_scope { ... }`), and `Program::AsyncLink`.
  - Enhanced `desugar_async_function` to emit a companion C-callable step adapter `__nrq_async_step_<name>(borrow mut AsyncState_<name>* self)` that drives `self.resume()`, publishes typed results via `task.__set_result(...)`, and returns scheduler step status codes (`COMPLETED`, `SUSPENDED`, `YIELDED`, `FAILED`, `CANCELLED`).
  - Manual Phase 10 state-machine driving (`var AsyncState_fetch m = fetch(1); m.resume();`) remains 100% intact and never initializes the scheduler.
- **Non-Blocking `await` Lowering:**
  - Inside `async` functions, both standalone `await expr;` and value-binding `T x = await expr;` / `x = await expr;` suspend without blocking worker threads: if the target `Task<T>` is not yet terminal, `nrq_task_suspend_on` registers the current coroutine as a continuation waiter and returns immediately to the worker loop; if already terminal, execution falls straight through without re-queuing.
  - Outside `async` functions (or inside a `task_scope`), `await h` on a `Task<T>` synchronizes via `nrq_task_await_sync` (with work-helping on worker threads). Awaiting non-`Task` values outside `async` or in value position continues to diagnose `[NRQ3038]`.
- **TIR & MLIR Lowering (`TIR/Builder.cpp`, `Lowering/TirToMlir.cpp`):**
  - `launch` / `launch_io` constructs the initial `AsyncState_<name>` frame, spills it to a stack slot, emits an internal LLVM-dialect trampoline `__nrq_trampoline_<step>` (`int64_t (*)(void*)`), takes its address via `llvm.mlir.addressof`, and calls `nrq_task_spawn`.
  - Typed results (`int`, `f64`, `f32`, `bool`, `char`, `string`, pointers, and nested `Task<U>`) pack and unpack losslessly across the `int64_t` runtime result slot.
  - Local `Task<T>` bindings initialized from `launch` or `task.*` producers automatically release their reference on lexical scope exit (unless returned), preventing handle leaks.

### 3.2 Structured Concurrency Scopes (`task_scope`), Cancellation & Error Propagation
- **`task_scope { ... }` Lowering:** Emits `nrq_scope_enter()` on entry and registers `nrq_scope_exit(scope)` as a scope-bound deferred cleanup so normal exit, `return`, `break`, and `continue` all strictly wait until every child task launched in the scope completes.
- **Parent-Child Tree & Failure Propagation:** Each `TaskScope` tracks its child tasks and child scopes. When any child calls `task.fail(code)`:
  1. The task transitions to `Failed` with `error_code = code`.
  2. `cancel_scope_tree` immediately marks the enclosing scope and all child scopes cancelled and cancels every sibling task (including waking pending timer/IO tasks immediately so suspended siblings exit promptly rather than waiting for deadlines).
  3. On `nrq_scope_exit`, the propagated error code is recorded for `task.scope_error()` and propagated upward to any enclosing parent scope and owning coroutine task.
- **Runtime API (`task.*`):** `task.configure`, `task.is_initialized`, `task.cpu_workers`, `task.io_workers`, `task.completed_count`, `task.active_count`, `task.shutdown`, `task.sleep`, `task.io_work`, `task.yield`, `task.cancel`, `task.fail`, `task.is_cancelled`, `task.status`, `task.error_code`, `task.cancel_scope`, `task.scope_error`, `task.release`.

---

## 4. Exit Criteria & Verification Summary

| Exit Criterion | Verification Coverage | Result |
|---|---|---|
| Coroutine suspension separated from OS thread blocking | `SchedulerTest.MultiStepSuspendAndResumeWithoutBlocking`, `positive/async_multi_task_suspend_resume`, `positive/async_io_nonblocking_pool` | Pass |
| Distinct, configurable CPU & I/O worker pools | `SchedulerTest.ConfigurePoolsAndLazyInit`, `positive/scheduler_configure_and_shutdown` | Pass |
| Zero-cost synchronous isolation (lazy init) | `SchedulerTest.SynchronousIsolationBeforeUse`, `positive/sync_no_scheduler_init`, all Phase 10 manual `.resume()` tests | Pass |
| Explicit shutdown & zero thread/handle leaks | `SchedulerTest.ConfigurePoolsAndLazyInit`, `positive/scheduler_configure_and_shutdown`, `nrq_runtime_shutdown` hook | Pass |
| Parent `task_scope` waits for all children & propagates results | `SchedulerTest.ScopeWaitsForUnawaitedChildren`, `positive/task_scope_wait_and_results`, `positive/task_scope_nested_hierarchy` | Pass |
| Cancellation, child failure, & sibling cleanup | `SchedulerTest.ChildFailureCancelsSiblingsAndPropagatesError`, `SchedulerTest.ExplicitTaskCancelWakesSuspendedTask`, `positive/task_cancellation_basic`, `positive/task_scope_failure_cancels_siblings`, `positive/task_scope_failure_nested_propagation` | Pass |
| Async I/O does not block worker threads | `SchedulerTest.AsyncIoDoesNotBlockCpuWorkers` (30x 40ms timers on 2 workers), `positive/async_io_nonblocking_pool` (24x 40ms jobs on 2 workers) | Pass |
| Stress test with thousands of lightweight tasks | `SchedulerTest.StressThousandsOfLightweightTasks` (4,000 tasks), `positive/async_stress_thousands_tasks` (2,000 tasks) | Pass |
| Negative type-safety diagnostics | `negative/launch_non_async_function`, `negative/task_fail_non_int`, `negative/task_cancel_non_task`, `negative/task_status_non_task`, plus preserved Phase 10 `negative/await_outside_async` & `negative/await_not_statement` | Pass |
| Runtime invariant parity check | `python scripts/check_runtime_check_parity.py` (171 invariant checks across production & debug runtimes) | Pass |

- **Unit Test Suite:** `549/549` passing (8 new `SchedulerTest` tests added to the 541 baseline).
- **Integration Test Suite:** `804/804` passing (14 new structured concurrency fixtures — 10 positive, 4 negative — added to the 790 baseline).
- **Compiler Version:** `nirqoba --version` reports `0.777-beta`.

The tree is green and ready for the **V1.0 Stabilization Freeze**.
