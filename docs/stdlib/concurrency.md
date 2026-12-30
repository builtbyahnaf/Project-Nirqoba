# Concurrency Runtime and Language Builtins

**Status:** implemented and validated on Windows x64 in `1.025-beta` and
completed and validated on Linux x86_64 in `1.071-beta`. Phase 17 adds runtime
edge-case fixes plus Linux filtered/timeout and stress test tooling; the
Linux validation record is in `docs/releases/VERSION_LOG_v2.md`. Windows x64 was not
revalidated for the `1.071-beta` label on this Linux host, so Windows-specific
pass claims remain at the prior Windows validation. `1.147-beta` extends this
surface with `event.*`/`timer.*` builtins and explicit callback contexts and
release callbacks; it is validated on Windows x64 only, the Linux event backend
is an explicit unsupported stub, and Linux native validation is deferred in
`TODO_FOR_LINUX.md`. macOS has no native backend and is not claimed. This
document describes the runtime APIs, the language-level builtins, the
guarantees the implementations actually provide, and the remaining limits. See
[event-driven.md](../runtime/event-driven.md) for the full event/callback/timer guide.

## Overview

Nirqoba has two cooperating layers of concurrency:

1. **The existing coroutine task runtime** (`async`/`await`, `launch`,
   `task_scope`, `task.configure`, channels, async sync primitives), extended
   with a work-stealing worker pool, three scheduling priority lanes and task
   groups.
2. **Native concurrency primitives** exposed as `thread.*`, `mutex.*`,
   `rwlock.*`, `condvar.*`, `sem.*`, `barrier.*`, `once.*`, `atomic.*`,
   `future.*`, `cancel.*`, `event.*`, `timer.*` and `group.*` builtins. These
   are ordinary runtime calls over C++20 `std::thread`, `std::mutex`,
   `std::condition_variable`, C++20 atomics, and (for events on Windows) Win32
   kernel events; they do not depend on language-only wrappers.

All handles are opaque values (`ptr byte` in the type checker, or inferred
with `let h = ...;`). Native sync, future, cancel and thread handles are
generation tokens into runtime registries, not raw pointers to OS resources.
A stale, already-retired token is diagnosed with a runtime fatal error instead
of being dereferenced. Program code normally calls the matching destroy/join
function, but runtime shutdown also retires every live handle deterministically.

## Native Threads (`thread.*`)

A thread runs an ordinary C-ABI entry function on its own OS thread. The
runtime wrapper calls `nrq_gc_mutator_enter()` before the body and
`nrq_gc_mutator_leave()` after it, so a Nirqoba thread body can allocate and
publish managed values through the existing collector mutator registry with no
per-object registration or extra header.

- `thread.spawn(fn ...)` returns a thread handle (or a null handle when the OS
  refuses to create the thread). A capture-free `fn() -> void` lowers to the
  no-argument entry form; a `fn(value: int) -> void` body receives its integer
  argument.
- `thread.join(handle)` waits for the thread to finish, then retires the handle.
  Joining the current thread, joining twice, or joining a detached handle is a
  runtime fatal error.
- `thread.detach(handle)` releases the handle without waiting; the detached OS
  thread owns itself and is reclaimed when its body returns. Detaching twice or
  detaching a joined handle is a runtime fatal error.
- `thread.is_finished(handle)` is non-blocking.
- `thread.id(handle)` and `thread.current_id()` return process-unique positive
  identities that are never reused. `thread.id` on a retired handle is fatal.
- `thread.hardware_concurrency()` reports the OS-reported CPU count.
- `thread.sleep_ms(ms)` blocks without polling (negative values act as zero);
  `thread.yield()` offers the remainder of the time slice.
- `thread.live_count()` counts registered threads (running or
  finished-but-unjoined) for diagnostics.

## Synchronization Primitives

Every blocking primitive parks on a condition variable; none spins, polls or
busy-waits. Every token is validated on every operation, and destroying a
resource that is still in use is a fatal error rather than a use-after-free.
An operation that looked up a resource just before a concurrent destroy still
observes the destroyed state under the resource lock and reports the same fatal
error, including notifiers and read-only queries. Tokens encode the resource
type tag (bits 29..31: mutex, rwlock, condvar, semaphore, barrier, once), a
29-bit slot index, and a nonzero process-wide generation; wrong-type,
out-of-range-slot and stale tokens are rejected. Generations are never reused:
once the 32-bit generation counter would wrap, create returns `nullptr`
instead of reissuing old generations.

### Mutex (`mutex.*`)

Exclusive, non-recursive, owner-checked. `mutex.create`, `mutex.lock`,
`mutex.try_lock` (bool), `mutex.lock_for(handle, ms)` (bool; negative waits
without a deadline), `mutex.unlock`, `mutex.is_locked` (bool), `mutex.destroy`.
Re-locking from the thread that already holds the mutex is a fatal error.
Destroy rejects a mutex that is still locked or has an acquirer blocked in
`lock`/`lock_for`, including an acquirer woken by an unlock but not yet resumed.

### Read-write lock (`rwlock.*`)

Shared readers, exclusive writer, writer-preferring so waiting writers are not
starved by new readers. Non-recursive and not upgradable. `rwlock.create`,
`rwlock.read_lock`, `rwlock.try_read_lock`, `rwlock.read_lock_for`,
`rwlock.write_lock`, `rwlock.try_write_lock`, `rwlock.write_lock_for`,
`rwlock.read_unlock`, `rwlock.write_unlock`, `rwlock.destroy`. Destroy rejects
a lock that is held or has a waiting reader or writer, including waiters woken
by an unlock but not yet resumed.

### Condition variable (`condvar.*`)

`condvar.create`, `condvar.wait(cond, mutex)`,
`condvar.wait_for(cond, mutex, ms)` (returns `true` when notified before the
deadline, `false` on timeout; negative waits without a deadline),
`condvar.notify_one` (wakes exactly one waiter), `condvar.notify_all`,
`condvar.destroy`. The mutex must be held by the waiting caller; `wait`
atomically releases it and reacquires it before returning. Notifiers do not
need to hold the associated mutex.

Each blocked condvar waiter has its own waiter record (per-thread
`CondvarWaiter`), so `notify_one` selects exactly one waiter and `notify_all`
wakes every waiter without a shared-waiter fairness bottleneck; a notification
that races with a waiter's deadline is forwarded rather than lost. The
notification's publication timestamp is recorded under the condvar state lock,
and a timed wait succeeds when that timestamp is earlier than its deadline even
if the waiter thread resumes late; notifications published at or after the
deadline remain timeouts and are forwarded. Spurious wakeups are still permitted,
so callers re-check their predicate in a loop. Shared-resource waiter designs
were evaluated for the `1.095-psi` condvar follow-up and rejected because they
were slower and less fair on Linux; the per-thread waiter path is retained.
Stress tests cover notify-one/all, timeout/late forwarding, destroy races and
waiter lifecycle churn.

### Semaphore (`sem.*`)

Counting semaphore. `sem.create(permits)` (non-negative), `sem.acquire`,
`sem.try_acquire` (bool), `sem.acquire_for(handle, ms)` (bool; negative waits
without a deadline), `sem.release`, `sem.count`, `sem.destroy`. Acquiring
blocks only while the count is zero. Destroying a semaphore while an acquirer
is parked is a fatal error, like destroying any other synchronization object
that is still in use.

### Barrier (`barrier.*`)

`barrier.create(parties)` (`parties >= 1`), `barrier.wait` (returns `true` for
the one thread whose arrival tripped the barrier, `false` for the rest),
`barrier.parties`, `barrier.destroy`. The barrier is reusable across
generations: every generation releases all parties together.

### One-time initialization (`once.*`)

`once.create`, `once.enter` (returns `true` for exactly one caller, which must
then call `once.finish`; other callers block until that happens),
`once.is_done`, `once.finish`, `once.destroy`.

## Atomics (`atomic.*`)

Operations work on aligned 1-, 2-, 4- or 8-byte integer/char storage through a
pointer. Memory orderings use the same numeric values as the runtime enum:
`relaxed=0, consume=1, acquire=2, release=3, acq_rel=4, seq_cst=5`; `consume`
is accepted and treated as `acquire`. Invalid widths, misalignment, null
addresses and invalid orderings are runtime fatal errors.

- `atomic.load(address, order)` and `atomic.store(address, value, order)`.
- `atomic.exchange(address, value, order)`.
- `atomic.compare_exchange(address, expected, desired, success_order,
  failure_order)` returns the value observed; the exchange happened exactly
  when the returned raw bits equal `expected`. The failure ordering may not be
  release/acq_rel or stronger than the success ordering.
- `atomic.fetch_add`, `fetch_sub`, `fetch_and`, `fetch_or`, `fetch_xor` each
  return the previous value.
- `atomic.is_lock_free(width)` reports the truth for the running machine;
  on x86-64 Windows and Linux 1/2/4/8-byte operations are lock-free.
- `atomic.fence(order)` orders memory without touching a location.

Modifying operations return raw zero-extended bits in the runtime C ABI; the
language-level result keeps the width of the addressed location. Lock-freedom
is a property of the target, not a promise of this layer, and the runtime does
not claim lock-freedom for anything it cannot verify with `is_lock_free`.

## Futures and Cancellation Tokens

### One-shot futures (`future.*`)

A future starts pending and is settled exactly once: `future.complete(f, value)`,
`future.fail(f, code)` or `future.cancel(f)`. The first settle wins and returns
`true`; later attempts return `false` and change nothing. Status values match
the runtime constants: `0` pending, `1` completed, `2` failed, `3` cancelled.
`future.wait(f, timeout_ms)` returns the observed status (`0` on timeout);
`future.get(f)` blocks and returns the result (`0` for failed or cancelled).
`future.is_ready`, `future.status`, `future.error` and `future.live_count`
complete the surface.

`future.then(f, fn(value: int) -> void { ... })` registers a continuation that
runs exactly once when the future settles: on the settling thread, or
immediately on the registering thread when the future is already settled. A
failed or cancelled future passes `0`. Only the most recently registered
pending callback is kept; registering replaces the previous one. A continuation
must not destroy the future from inside the callback. Destroying a pending
future or one with blocked waiters is a fatal error; settle or cancel it first.
Destroy waits for a continuation already running on another thread to finish
before returning.

`1.147-beta` adds explicit-context variants of the same continuation slot:
`future.then_ctx(f, callback(int, ptr void), context)` borrows the context
until the continuation runs or `future.clear_then(f)` returns;
`future.then_owned(f, callback(int, ptr void), context, release(ptr void))`
transfers the context to the future and releases it exactly once after the
callback, on clear, or immediately when registering on an already-settled
future. `future.clear_then(f)` returns `true` when a pending continuation was
removed and `false` otherwise, waits for a continuation already running on
another thread, and returns `false` without deadlocking from inside its own
continuation. A replaced owned context is released before the replacement is
installed; the runtime re-checks the future state afterwards because the
release callback may settle it or install another registration.

### Cooperative cancellation tokens (`cancel.*`)

A token carries one monotonic bit. `cancel.create`, `cancel.cancel` (idempotent;
returns `true` only for the call that performed the cancellation),
`cancel.is_cancelled`, `cancel.wait(token, timeout_ms)` (`true` when cancelled,
`false` on timeout; negative waits without a deadline),
`cancel.on_cancel(token, fn() -> void { ... })`, `cancel.destroy` and
`cancel.live_count`.

`cancel.on_cancel` registers a callback that runs once on the cancelling thread,
or immediately on the calling thread when the token is already cancelled; it
replaces a previous callback that has not run yet. Destroying the token while
a waiter is blocked is a fatal error. Otherwise destroy drops any callback that
has not fired and waits for callbacks already running on other threads to
finish; a callback may still destroy its own token without deadlocking. Token
waiters are woken on a condition variable, never by polling, and runtime
shutdown wakes them to report the destroyed token.

`1.147-beta` adds the explicit-context callback/release pair
`cancel.on_cancel_ctx(token, callback(ptr void), context)` and
`cancel.on_cancel_owned(token, callback(ptr void), context, release(ptr void))`
plus `cancel.clear_on_cancel(token)`. The borrowed form keeps the context alive
until the callback runs or clear returns; the owned form releases it exactly
once after the callback, on clear, on destroy while pending, or immediately
when registering on an already-cancelled token. `clear_on_cancel` removes a
pending callback (returning `true`/`false`), waits for the callback to finish
before returning when it is already executing on another thread, and returns
`false` without deadlocking from inside the callback itself. A replaced owned
context is released before the replacement is installed; release may cancel
the token or install another callback and the runtime re-checks state
afterwards. Cancellation tokens also expose an internal native manual-reset
wait signal used by cancellation-aware event waits; the token keeps a waiter
lease for the duration of that wait, and destroying a token with a blocked
waiter is fatal.

Cancellation tokens are independent of coroutine task cancellation
(`task.cancel`, task scopes, `task.is_cancelled`); a program can use either or
both. `1.147-beta` adds no second scheduler or ownership model: event/timer
waits are blocking OS-thread waits that observe cancellation through their
`*_cancel` forms, while task cancellation remains the structured-coroutine
mechanism.

### Events (`event.*`) and monotonic timers (`timer.*`)

`event.*` provides manual-reset and auto-reset handles with create/set/reset,
tri-state `is_set`, timed and monotonic-deadline waits, wait-any (zero-based
signaled index) and wait-all, cancellation-aware variants, borrowed
`native_handle`, destroy and live count. On Windows the waits map to Win32
kernel events and `WaitForMultipleObjects`; at most 64 events are accepted by
wait-any and at most 63 by cancel-aware wait-any (the token's native signal
uses one slot). Cancellation has priority over a signaled event and does not
consume an auto-reset signal. Destroy with a blocked waiter is fatal.

`timer.*` provides lazily started one-shot and repeating timers serviced by one
portable C++20 service thread on the monotonic clock. Repeating timers advance
from the previous deadline in whole intervals (drift-aware), skip missed
periods to the next future deadline and coalesce missed notifications into one
pending signal. Cancel-aware timer waits poll cancellation in slices of at most
10 ms. Destroy with an active or blocked waiter is fatal. Result codes, API
tables and deadline rules are in [event-driven.md](../runtime/event-driven.md). The Linux
event backend returns `UNSUPPORTED`; timers are portable source but were not
validated natively on Linux for `1.147-beta`.

## Worker Pools, Priorities and Task Groups

`async` tasks are scheduled on two lazily created worker pools configured with
`task.configure(cpu_workers, io_workers)`:

- **Work-stealing deques.** Each worker has a deque with one lane per priority
  level (`0` low, `1` normal, `2` high, exposed as `task.set_priority`,
  `task.priority`, `task.set_current_priority`, with constants low/normal/high).
  A worker pops its own lane from the back (LIFO so recently yielded work stays
  hot); thieves pop from the front (FIFO, oldest task first); tasks injected
  from outside the pool enter a separate FIFO injector queue. A worker always
  takes the highest non-empty priority lane first.
- **No busy-waiting.** Idle workers sleep on a condition variable guarded by a
  work-sequence counter; a pusher enqueues, bumps the sequence and signals under
  the wait mutex, and a worker re-checks the queues before sleeping so a push
  racing the sleep cannot be lost. The timer reactor uses the same condition
  variable pattern with an ordered set of deadlines. Cancelling a timer removes
  its entry immediately and releases the wheel's task (and timed-region state)
  reference, so far-future cancelled timers do not accumulate until their
  deadline; if the reactor already popped the entry it owns that cleanup.
- **Priorities.** Spawning uses normal priority by default; setting priority on
  a queued task moves it between lanes under the deque lock, while on a running
  or suspended task it takes effect on the next enqueue. An out-of-range value
  is a fatal error. `task.set_current_priority` sets the executing coroutine's
  priority and returns the previous one (`1` outside a coroutine).
- **Releasing a handle before it resolves.** `task.join`/`task.select` and the
  raw `nrq_task_suspend_all`/`nrq_task_suspend_any` waiters drop a handle from
  the wait as soon as the handle is released, even if an internal owner (such
  as a pending-token resolver or the timer wheel) keeps the task alive for a
  later resolution. A wait-all resumes after the remaining live handles resolve
  or are released; a wait-any resumes only on a live handle's terminal state.
  If every handle of a wait-any is released, the waiter resumes with
  `task.wait_index()` `-1` instead of parking forever. A destroyed unresolved
  task also wakes any single-handle waiters as cancelled before dropping their
  registration references.
- **Pending tokens during shutdown.** `shutdown_scheduler(true)` cancels every
  unresolved pending completion token before joining workers, waking a worker
  blocked in `nrq_task_await_sync`/`nrq_task_group_wait` instead of hanging the
  join. A token created by a step while shutdown is draining is cancelled on
  creation; its resolver reference stays with the subsystem that queued it so
  the later resolve/abort consumes it safely.
- **Priority changes and queue teardown.** Changing a task's priority takes
  its pool's queue lock before reading the task's queue membership and holds it
  across the lane move. Shutdown clears a pool's deques under the same lock
  after joining its workers, so a priority change cannot capture a deque that
  teardown then frees.
- **Spawns during shutdown.** Once shutdown starts, a concurrent spawn of a
  task, timer, timed region or pending token is rejected with an already
  terminal cancelled handle (the normal resolver reference is still retained
  for a rejected pending token, and an owning task frame is dropped through its
  teardown hook). Timer arming re-checks the scheduler generation and teardown
  flags under the timer lock before publishing a wheel entry, so a timer that
  passed the pre-check before shutdown cannot land in a retired (or restarted)
  wheel; a rejected timer or timed region releases its task, scope and
  `TimeoutState` accounting immediately. No queue entry, timer-wheel entry or
  active task is left behind. Tasks, timers and resumptions created in the
  retiring run carry a scheduler generation and cannot enter a later restart;
  a spawn after shutdown completes starts a fresh scheduler generation
  normally.
- **Channel delivery and rendezvous.** A direct hand-off writes the receiver's
  slot and marks both the sender and receiver terminal in one atomic commit:
  cancellation of either side cannot slip between the slot write and terminal
  publication, so a send never completes without a live receiver and a
  cancelled receiver never sees a partially delivered value. A failed commit
  consumes neither resolver reference; the still-pending side stays queued and
  a terminal side is pruned. Queue operations also prune cancelled waiters
  anywhere in the queue (not only at the head), consuming their resolver
  reference, so cancelled senders/receivers and stream-ready waiters do not
  accumulate behind a live head of line.
- **Async mutex and semaphore hand-off.** An immediate acquisition (`lock` or
  `acquire` when the resource is free) resolves its token non-blockingly; if
  the token was cancelled before that resolution, the lock is released or the
  permit returned to the count/next live waiter, so a cancellation racing an
  immediate acquisition cannot strand the resource. Cancelled waiters are
  removed eagerly when the task reaches a terminal state through the scheduler
  terminal observer and shared token map/ownership, consuming the queue's
  resolver reference; queue paths also prune cancelled waiters when they pop or
  release them, without waiting for a later public operation.
- **Task groups (`group.*`).** `group.create`, `group.add(group, task)`,
  `group.wait`, `group.cancel`, `group.count`, `group.destroy`. A group is a
  join point over a dynamic set of tasks: it keeps each added active task
  pending until that task reaches a terminal state. Adding an already-finished
  task is allowed and returns `false` without making it pending again;
  duplicate adds of a still-pending task are ignored without double counting.
  `group.wait` blocks on a condition variable while worker threads help run
  queued CPU work instead of stalling the pool; `group.cancel` cancels every
  still-pending member; `group.destroy` cancels and waits for pending members,
  then waits for concurrent `group.wait` callers to leave before releasing the
  group.

Task frames generated for owning state still use the compiler's frame-drop
hook (`nrq_task_spawn_owning`), so CDMM field teardown runs before a task's
bytes are freed, including tasks cancelled before their body runs.

## Memory Management Integration

- New native concurrency handles are **not** registered for automatic
  type-checker insertion of destroy calls. Callers explicitly destroy/join/detach
  them; handles left live at exit are retired by runtime shutdown.
- Thread bodies participate in the GC mutator protocol, so managed allocations
  from native threads require no per-object overhead or special object headers.
- Coroutine task frames keep the existing CDMM teardown path; the scheduler
  only owns the raw frame bytes and invokes the generated drop hook.
- The portable sync/future/cancel registries are independent of the GC.

## Deterministic Shutdown

Thread spawn publishes the handle and live count before the OS thread starts,
so an entry body observes itself in `nrq_thread_live_count()` while its handle
is still live (join or detach retires the handle and drops the count, and
detached threads keep running unregistered). Registration and OS thread
construction happen under the same registry lock the shutdown drain takes, so a
drain either rejects the spawn or joins the constructed thread; it cannot collect
a slot whose `std::thread` object is still empty and let the OS thread start
after shutdown returned. Spawns that race a shutdown drain fail with a null
handle instead of registering a thread the drain already passed.

At normal program return, `nrq_runtime_shutdown` runs these steps in order:

1. `release_timer_resources(true)` - marks timers closing and drains timer
   waiters before the cancellation tokens they poll are retired; the timer
   service thread is stopped/joined (and a process-exit guard joins it if a
   host exits without calling runtime shutdown).
2. `release_event_resources(true)` - marks every event closing, signals events
   with waiters until all waiter counts reach zero (so wait-all drain cannot
   deadlock), then closes the native handles and releases token wait-signal
   leases.
3. `release_cancel_resources(true)` - drops unreleased cancellation tokens,
   pending callbacks, waits for callbacks already running on other threads,
   and wakes threads blocked in `cancel.wait`; token destroy with a blocked
   wait signal is fatal, which is why timer/event waiters are drained first.
4. `release_future_resources(true)` - wakes threads blocked in
   `future.wait`/`future.get`, waits for continuations already running on
   other threads, and leaves a woken waiter on a destroyed future fatal.
5. `release_mutex_resources(true)` - retires sync handles and wakes threads
   parked in sync waits.
6. `shutdown_scheduler(true)` - rejects new spawns, cancels unresolved pending
   tokens, tells the timer reactor to cancel existing timers promptly while
   keeping the reactor alive, stops and joins both worker pools (so a draining
   step that synchronously awaits an already-armed deadline has it cancelled
   instead of waiting it out), then retires the timer reactor, cancels/drains
   any unexecuted queued tasks so frames leak nothing, retires the scheduler
   generation, and resets scheduler state.
7. `release_thread_resources(true)` - retires remaining thread handles and
   joins still-joinable threads so no user thread outlives the runtime it may
   allocate from. A thread that is itself shutting the runtime down is detached
   instead of joined, and handles already detached earlier are no longer in the
   registry. Spawns that race the drain fail with a null handle instead of
   registering a thread the drain already passed.
8. `drain_gc_finalizers(true)`.
9. `release_file_resources(true)` and `release_mapping_resources(true)`.

Waking and draining parked timer/event/cancel/future/sync waiters happens
before thread join so a live waiter produces a deterministic
destroyed-resource fatal error instead of hanging the join forever. Only one
thread performs shutdown at a time; a second caller returns without walking the
registries (a worker that calls shutdown while the shutdown thread is joining
it must not deadlock).

The `system.exit` path uses the non-blocking `wait = false` form: each registry
uses `try_lock` and is skipped if another thread holds it, because process
termination must not block on a thread parked in a blocking operation. On
Windows it retires scheduler, thread, timer, event, cancel, future, file,
mapping and mutex resources in that order; the OS reclaims skipped handles.

## Platform Status and Limitations

- **`1.147-beta` event/callback/timer scope:** Windows x64 is the only
  validated target for the new `event.*`/`timer.*` builtins and explicit
  callback contexts. `runtime/src/event_linux.cpp` is an explicit unsupported
  backend (`create` returns null, waits return `NRQ_EVENT_UNSUPPORTED`);
  `runtime/src/cancel_signal_linux.cpp` has no native wait signal;
  `runtime/src/timer.cpp` is portable C++20 source compiled on both targets but
  was not validated natively on Linux in this milestone. Linux validation is
  deferred in `TODO_FOR_LINUX.md`. Linux native validation recorded below for
  earlier milestones remains history and does not validate these additions.
- **Windows x64 and Linux x86_64 validated (different releases):** the
  portable C++20 implementations compile and link on both platforms. `1.095-psi`
  was built, unit-tested (`1008/1008`), integration/memory-model-tested
  (final serial run: `1492` total, `1481` passed, `0` failed,
  `11` platform/Vulkan skips), stress-run (`3/3`, `3,024` passes) and
  PGO-checked (`2/2`) natively on Linux x86_64 (Zorin OS 18.2, Linux
  7.0.0-44-generic, GCC 13.3.0, 4 logical CPUs, LLVM/MLIR 23.1.4).
  Windows x64 was not built/tested for `1.095-psi`; its last recorded result is
  `1.093-psi`. Earlier Linux `1.071-beta` validation passed the full `877/877`
  unit suite and full integration/memory-model suite (`1,375/1,386`, `11`
  platform/Vulkan skips) on the same distro family. Phase 17 fixes negative timed waits, a cancelled
  channel sender commit race, rendezvous capacity-0 behavior, atomic ordering
  validation, cancel/future/thread teardown edges, scheduler cancellation
  frame-drop and wait-any races, task timeout scope handling, and async sync
  cancellation handoff rollback. The prior Linux concurrency stall under an
  external Ubuntu 24.04 QEMU TCG VM was not reproduced natively and no
  reproducible QEMU harness is stored in the repository; the native stress and
  filtered-timeout harness found and fixed real scheduler/cancellation defects,
  but no claim is made about QEMU TCG behavior.
- **macOS:** no native backend or validation; not supported and not claimed.
  The portable C++20 implementations should be a starting point, but Darwin
  integration is untested.
- **No async I/O completion ports/reactor:** `task.io_work`/`task.sleep` remain
  timer-backed; native sockets and files stay blocking. Cancellation tokens can
  wake a parked waiter, but they do not interrupt an in-progress blocking
  syscall by themselves.
- **Native concurrency handles and ownership:** there is no automatic destroy
  insertion for the new handle types yet; explicit destroy/join/detach is
  required for deterministic resource release before exit, though shutdown
  retires leftovers. Owned strings captured by native thread bodies are not
  automatically retained; keep thread entry closures capture-free as supported
  by `thread.spawn`.
- **Future continuations:** only one pending continuation is retained per
  future, callbacks run on the settling thread or immediately if already
  settled, and destroying a future from inside its own continuation is
  forbidden. Results are 64-bit values with a separate error code; there are no
  typed payloads.
- **Task priorities are best-effort scheduling hints** between lanes of a
  deque; they are not OS thread priorities and do not preempt a running task.
- **Scheduler counters:** `nrq_scheduler_active_task_count()` includes
  suspended pending tokens from async primitives. A worker may release its task
  reference shortly after completion is published, so active counts settle
  asynchronously. Tests should compare against a captured baseline rather than
  assuming absolute zero.
- **Atomics:** only 1/2/4/8-byte aligned integer/char storage. There is no
  atomic pointer type, no 16-byte operation, and `consume` is strengthened to
  `acquire`. Lock-freedom is reported per width by the platform, never assumed
  for wider or unaligned storage.
- **Runtime C ABI benchmark:** `benchmarks/runtime_concurrency/` provides a
  paired A/B benchmark of the synchronization, atomic, future, cancellation
  and thread primitives through the public C ABI, with a runner
  (`run_benchmark.py`) that alternates two prebuilt binaries, warms up, pins
  CPUs where available, verifies checksums, records per-session raw samples and
  dispersion, and digests both libraries. The `1.093-psi` Windows result is in
  its README and `results.json`; the `1.095-psi` Linux paired comparisons
  against `1.091-psi` (`9cdce858`) and `1.093-psi` (`86b95573`) are recorded in
  its README and the `1.095-psi` version log with raw JSON paths. The
  per-waiter condvar wake cost remains the main deliberate trade-off.
- **Benchmark observations:** `benchmarks/concurrency/` provides a local-only
  loopback TCP and task benchmark runner (`run_benchmark.py`). Phase 17
  measured three runs on the 4-CPU native Linux host; medians with observed
  ranges recorded in `docs/releases/VERSION_LOG_v2.md`: `tcp_small_avg_us` `65.08`
  (`51.188` to `74.662`), `tcp_bulk_mib_s` `291.822` (`245.068` to `325.945`),
  `tasks_per_s` `263643.554` (`161995.788` to `288766.965`), and
  `task_iterations_per_s` `263643553.915` (`161995788.11` to
  `288766965.059`). Results vary widely between runs; these are local
  single-machine observations and no universal performance claim is made.
  Existing networking benchmark numbers remain unrelated to this runtime.
- **Async sync rollback coverage:** cancellation observed after awaiting
  `mutex.lock(resource)` or `semaphore.acquire(resource)` is rolled back for
  direct awaited calls by capturing the one-argument resource expression once
  before prepare into a state-machine field, including aliases, call results
  and other complex expressions. Rollback still does not cover indirect
  wrappers or arbitrary user code that acquires resources internally, and it
  applies only to the cancellation guard of that await hand-off: once a task
  resumes holding a lock/permit, releasing it on later cancellation or error
  paths is the task body's responsibility. The `1.155-beta` audit re-checked
  the parser's direct-call capture, the cancel guards around prepare/extract,
  and the runtime rollback entry; no compiler/runtime change was made because
  inferring arbitrary indirect ownership is not sound in general. Safe
  workaround: await `mutex.lock`/`semaphore.acquire` directly in the task that
  will release the resource, do not hide acquisition behind a helper whose
  ownership hand-off the caller cannot observe, and unlock on every normal and
  error path after acquisition.
  `1.095-psi` cancels pending async tokens before the rollback handoff status
  check, serializes scheduler first-initialization with shutdown through a
  lifecycle mutex, and prunes cancelled waiters eagerly; see the integration
  fixtures `async_sync_cancel_handoff_rollback`,
  `async_sync_cancel_rollback_complex_resource` (aliases and call-result
  resources), and `async_sync_cancel_guard_before_handoff`, re-run on Windows
  x64 in `1.155-beta`.
- **Suspended-coroutine waiter list:** cancellation removes a suspended waiter
  from the awaited token's queue eagerly when the task becomes terminal (via
  the scheduler terminal observer and shared token map/ownership), consuming
  the resolver reference; queue paths also prune cancelled waiters on pop or
  release, so dead entries do not accumulate behind a live head of line.

## Tests

- Unit suites: `ThreadTest`, `AtomicTest`, `FutureTest`, `CancelTest`,
  `EventTest`, `TimerTest`, `SyncTest` (including `AsyncSyncTest`) and
  `SchedulerTest` in `tests/unit/`. They cover handle lifecycle, stale/double-
  retire fatal paths, widths and memory orderings, concurrent fetch/CAS
  contention, first-settle semantics, continuation/callback replacement,
  explicit context ownership/release ordering, clear/destroy reentrancy and
  cross-thread waits, cancellation callback once-only and replacement,
  cross-thread timeouts and wakeups, event manual/auto-reset/wait-any/wait-all
  and cancellation priority, one-shot/repeating drift-aware timers, timer
  waiter drain and static-destruction shutdown, barrier generations, work
  stealing across 600 yielding tasks, priority queries/moves/per-task
  priorities, dynamic group membership, group cancellation/destroy, worker
  helping while a group wait blocks, and scheduler shutdown/reinitialization.
- Integration fixtures: `tests/integration/positive/std_thread_api`,
  `std_sync_api`, `std_atomic_api`, `std_future_api`, `std_cancel_api` and
  `task_group_api`, the async-sync cancellation rollback fixtures
  (`async_sync_cancel_handoff_rollback`,
  `async_sync_cancel_rollback_complex_resource`,
  `async_sync_cancel_guard_before_handoff`), plus the `1.147-beta`
  `callback_*`, `event_*`, `timer_*` and `task_*` fixtures listed in
  [event-driven.md](../runtime/event-driven.md).
- Memory model: `tests/memory_model/concurrency_cleanup` leaves live thread,
  future, cancellation, sync and group handles for runtime shutdown.

### Linux validation tooling

- Filtered integration and memory-model run:
  `python3 tests/run_tests.py --compiler PATH --filter REGEX --timeout SECONDS`
  selects integration and memory-model cases by relative-path regex and
  enforces a per-case wall-clock timeout (default 120 seconds; `0` disables).
  Timed-out cases kill their child process group and fail rather than hang.
- Repeated unit stress run:
  `python3 tests/stress/run_linux_stress.py --binary PATH --filter SUBSTRING
  --repeat N --timeout SECONDS --fail-fast` runs the unit binary in fresh
  processes with per-run timeouts, reports timeouts as failures, and rejects a
  filter that executes zero tests.
- Focused concurrency selection: pass the relevant `ThreadTest`, `AtomicTest`,
  `FutureTest`, `CancelTest`, `SyncTest`, `SchedulerTest`, `ChannelTest` or
  `TaskTest` name as the `--filter` substring; run unit selection and
  integration selection separately.
- Benchmark: `python3 benchmarks/concurrency/run_benchmark.py --compiler PATH
  --out PATH --timeout SECONDS` builds and runs `benchmarks/concurrency/main.nrqba`
  over a local ephemeral-port TCP echo server and task workload, validates the
  program metrics, and writes JSON results. Phase 17 medians and ranges are
  recorded in `docs/releases/VERSION_LOG_v2.md`; raw result files are not committed.
