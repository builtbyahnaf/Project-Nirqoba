# Event-Driven Programming, Callback Contexts, Events, Cancellation and Timers

**Status:** implemented and validated on Windows x64 in `1.147-beta`. Native
Linux validation is deferred in `TODO_FOR_LINUX.md`; the Linux event backend
is an explicit unsupported stub and no Linux event-wait or timer validation is
claimed. This milestone improves the language/runtime/stdlib themselves. It
does not add a TUI framework, a second scheduler, or a competing
concurrency/ownership model.

This guide covers the builtin `event.*`, `timer.*`, `future.*` and `cancel.*`
surfaces added or extended in `1.147-beta`. Run the matching Nirqoba-only
examples under `examples/events_callbacks/` for complete programs.

## 1. Callback model and explicit context

Native callbacks are **capture-free functions** (or capture-free closures that
degrade to a C function pointer). A capturing closure is still rejected where
a C function pointer or native callback is required. Captures belong to
Nirqoba closure environments and are documented in [closure.md](../language/closure.md).

`1.147-beta` adds explicit context and lifetime control for the runtime's
future continuations and cancellation callbacks. A context is an opaque
`ptr void` supplied by the caller; the runtime never inspects it.

| API | Context ownership | When the release callback runs |
|---|---|---|
| `future.then_ctx(fut, callback, context)` | Borrowed | No release callback. The caller keeps `context` alive until the continuation has run or `future.clear_then` has returned. |
| `future.then_owned(fut, callback, context, release)` | Transferred to the future | Exactly once after the continuation returns, after `future.clear_then` removes a pending registration, or immediately after the callback when registering on an already-settled future. |
| `cancel.on_cancel_ctx(token, callback, context)` | Borrowed | No release callback. The caller keeps `context` alive until the callback has run or `cancel.clear_on_cancel` has returned. |
| `cancel.on_cancel_owned(token, callback, context, release)` | Transferred to the token | Exactly once after the callback returns, after `cancel.clear_on_cancel` removes a pending registration, after `cancel.destroy` retires a still-pending registration, or immediately after the callback when registering on an already-cancelled token. |

Callback signatures:

```nirqoba
// future continuation with context; value is 0 for failed/cancelled futures
void function on_future(int value, ptr void context);

// cancellation callback with context
void function on_cancel(ptr void context);

// owned-context release callback
void function release_context(ptr void context);
```

Rules shared by both registrations:

- Only one pending continuation/callback is kept per future/token. Registering
  replaces the previous pending one. A replaced **owned** context is released
  **before** the replacement is installed; the release callback may therefore
  settle the future, cancel the token, or register another continuation/
  callback, and the runtime re-checks state after every release.
- `future.clear_then(fut)` returns `true` when a pending continuation was
  removed and `false` otherwise. It waits for a continuation already running
  on another thread before returning. Called from inside its own continuation
  it returns `false` without deadlocking.
- `cancel.clear_on_cancel(token)` has the same remove/wait rules for a
  cancellation callback. Called from inside the callback it returns `false`
  without deadlocking.
- `future.clear_then` on an already-settled future with no pending
  continuation is a no-op returning `false`; it does not undo a continuation
  that already ran.
- A release callback runs outside the callback's tracked region. It is still a
  capture-free function pointer and must not assume any runtime lock is held.
- Callback and release failures are the caller's responsibility: both are
  `void` C callbacks with no error channel.
- A future continuation must not destroy its own future. A cancellation
  callback may destroy its own token on its own thread without deadlocking;
  destroying a token from another thread while its callback is running waits
  for the callback to finish (and is a fatal error if that callback is the one
  blocked in the destroy).

These are Nirqoba runtime callback registrations, not a replacement for the
OS context slots used by raw Win32 callbacks such as `SetConsoleCtrlHandler`.
There is still no mutable module-level global state for arbitrary C callbacks;
the explicit context pointer is the supported way to carry state into the
runtime callback APIs.

## 2. Event handles (`event.*`)

`event.*` provides portable language-level manual-reset and auto-reset event
handles. Handles are opaque generation tokens (`ptr byte` at the type-checker
level); they are validated on every call, so stale or malformed handles return
an explicit error result instead of being dereferenced.

```nirqoba
type EventHandle = ptr byte;

let ptr byte manual = event.create(1, 0);   // manual-reset, initially unset
let ptr byte automatic = event.create(0, 1); // auto-reset, initially set
event.set(manual);
let int code = event.wait(manual, 100);      // milliseconds; -1 waits forever
event.reset(manual);
event.destroy(manual);
event.destroy(automatic);
```

### API

| Builtin | Meaning |
|---|---|
| `event.create(manual_reset, initial_state)` | Creates an event. Nonzero `manual_reset` keeps the signal until `event.reset`; zero creates an auto-reset event whose signal is consumed by one successful wait. Nonzero `initial_state` starts signaled. Returns a handle or `nullptr` on failure. |
| `event.set(handle)` | Signals the event. Returns `true` on success, `false` for an invalid/destroyed handle. |
| `event.reset(handle)` | Clears a manual-reset event. Returns `true` on success, `false` for an invalid/destroyed handle. |
| `event.is_set(handle)` | Tri-state query: `1` signaled, `0` not signaled, `-1` invalid/destroyed or auto-reset (auto-reset state cannot be observed without consuming its signal; use `event.wait(handle, 0)`). |
| `event.wait(handle, timeout_ms)` | Waits for one event. Returns `0` (`SIGNALED`) or a negative code. `timeout_ms == -1` waits without a deadline; finite values must be in `0..4294967294`; other values return `INVALID`. |
| `event.wait_cancel(handle, token, timeout_ms)` | Cancellation-aware single wait. Returns `CANCELLED` (`-2`) when the token is cancelled, with priority over a signaled event (an auto-reset signal is not consumed on cancellation). |
| `event.wait_until(handle, deadline_ns)` | Waits against a monotonic deadline (`monotonic_ns` clock). A deadline already reached performs one immediate state check. |
| `event.wait_cancel_until(handle, token, deadline_ns)` | Cancellation-aware monotonic-deadline single wait. |
| `event.wait_any(handles, count, timeout_ms)` | Waits for any of `count` event handles; on success returns the zero-based index of the first signaled event, otherwise a negative code. |
| `event.wait_any_cancel(handles, count, token, timeout_ms)` | Cancellation-aware wait-any. The cancellation signal occupies one OS wait slot, so at most **63** events are accepted; `wait_any` accepts up to **64**. |
| `event.wait_all(handles, count, timeout_ms)` | Returns `SIGNALED` only when every event is signaled at the same time. There is no cancellation parameter; combine a cancel token with a wait-any set or use bounded wait-all slices when cancellation is required. |
| `event.wait_any_until`, `event.wait_any_cancel_until`, `event.wait_all_until` | Monotonic-deadline variants of the array waits. |
| `event.native_handle(handle)` | Borrowed underlying native handle on Windows, or `nullptr` when the backend has no native representation. Valid until the event is destroyed. |
| `event.destroy(handle)` | Destroys the event. `nullptr` is a no-op. A malformed/destroyed handle or an event with a blocked waiter is a runtime fatal. |
| `event.live_count()` | Number of live event handles for diagnostics. |

### Result codes

| Constant | Value | Meaning |
|---|---:|---|
| `SIGNALED` | `0` | Single/array wait satisfied (array wait-any reports the index instead) |
| `TIMEOUT` | `-1` | Timeout or monotonic deadline expired |
| `CANCELLED` | `-2` | Cancellation token was cancelled |
| `ERROR` | `-3` | OS wait failure |
| `INVALID` | `-4` | Invalid/destroyed handle, malformed timeout, null/bad wait array, duplicate handles, or a closing cancellation token |
| `UNSUPPORTED` | `-5` | Platform backend not implemented (Linux event stub) |
| `TOO_MANY` | `-6` | Wait array exceeds the backend limit |

The array must remain valid for the duration of the call. Array waits reject
duplicate handles, zero/negative counts, counts above the limit, null array
pointers and null entries. `wait_all` reports `SIGNALED` only when all events
are signaled; it does not return an index.

### Cancellation priority and waiter safety

Cancellation-aware event waits place the token's native wait signal at slot
zero. An already-cancelled token reports `CANCELLED` even when the event is
also signaled and does not consume an auto-reset signal. During runtime
shutdown, a closing token reports `INVALID` without waiting. A token waiter
lease keeps the token's wait signal alive for the whole wait; destroying a
token with a blocked wait signal is a fatal error.

Destroying an event that still has blocked waiters is a fatal error. During
runtime shutdown the event subsystem marks all events closing, repeatedly
signals every event that has waiters until waiter counts reach zero (so a
`wait_all` drain cannot deadlock), then closes the handles. The underlying
Windows backend maps waits directly to Win32 kernel events and
`WaitForMultipleObjects`; no emulation of auto-reset consumption or wait-all
atomicity is layered on top. The Linux backend in `event_linux.cpp` is an
explicit unsupported stub.

## 3. Cooperative cancellation model

Cancellation is a **cooperative** request carried by a `cancel.*` token, not a
failure and not forced thread termination:

- `cancel.create()` returns a token whose one monotonic bit starts uncancelled.
- `cancel.cancel(token)` is idempotent and returns `true` only for the call
  that performed the cancellation.
- `cancel.is_cancelled(token)` observes the bit; `cancel.wait(token, ms)`
  returns `true` when cancelled and `false` on timeout.
- `cancel.on_cancel_ctx` / `cancel.on_cancel_owned` register a callback that
  runs once on the cancelling thread, or immediately on the registering thread
  when the token is already cancelled.
- `cancel.clear_on_cancel` deregisters a pending callback and waits for an
  already-running callback on another thread before returning.
- `cancel.destroy` drops a pending callback, releases a still-pending owned
  context, waits for callbacks already running on other threads, and allows a
  callback to destroy its own token without deadlocking. Destroy while a
  waiter is blocked is fatal.

Cancellation is distinct from success and failure in cancellation-aware waits:
event waits return `CANCELLED = -2`, timer waits return `CANCELLED = 2`, and a
cancelled token does not consume a pending event/timer notification. Cleanup
is safe along every path: clearing or destroying a pending registration
releases an owned context exactly once. See [concurrency.md](../stdlib/concurrency.md)
for the full token table and task cancellation (`task.cancel`, task scopes),
which is a separate cooperative mechanism.

## 4. Task lifecycle and structured coordination

Coroutine tasks remain coordinated by the existing structured concurrency
surface (see [concurrency.md](../stdlib/concurrency.md)); `1.147-beta` adds examples and
fixtures that show how cancellation, joining and error propagation interact
with events and timer waits:

```nirqoba
async int function worker(borrow ptr byte ready, borrow ptr byte done) {
    event.set(ready);
    return event.wait(done, 3000);
}

int function main() {
    task.configure(2, 2);
    let ptr byte ready = event.create(0, 0);
    let ptr byte done = event.create(0, 0);
    int worker_code = -99;
    task_scope {
        Task<int> job = launch_io worker(ready, done);
        let int ready_code = event.wait(ready, 3000);
        event.set(done);
        worker_code = await job;
    }
    print(worker_code);
    event.destroy(ready);
    event.destroy(done);
    return 0;
}
```

Task lifecycle rules used by the examples:

- `task_scope { ... }` joins/cancels its children on every exit path; a child
  that fails with `task.fail(code)` records `task.status` `2` (`FAILED`),
  `task.error_code` `code`, cancels siblings, and leaves `task.scope_error`
  observable after the scope exits.
- `task.cancel(handle)` requests cooperative cancellation; awaiting the handle
  returns the cancelled result and `task.status` reports `3` (`CANCELLED`).
- Status values are `0` active, `1` completed, `2` failed, `3` cancelled.
- `task.configure(cpu_workers, io_workers)` configures the existing worker
  pools; `launch_io` routes a task through the I/O lane. No second scheduler is
  introduced for events or timers.
- Event and timer waits are blocking OS-thread waits. They cooperate with
  cancellation tokens through their `*_cancel` forms; they are not coroutine
  suspension points by themselves. Do not destroy an event/timer from inside a
  task while another thread is blocked waiting on it.

## 5. Timers and monotonic deadlines (`timer.*`)

`timer.*` provides one-shot and repeating timers independent of any
application event loop. The runtime owns one lazily started service thread
using the monotonic clock and condition variables; it does not create a second
scheduler and does not use a busy-wait loop.

```nirqoba
let ptr byte one_shot = timer.create(15 * 1000000, 0); // 15 ms, one-shot
let ptr byte periodic = timer.create(10 * 1000000, 1); // 10 ms, repeating
timer.wait(one_shot, 2000);   // SIGNALED = 0; one-shot becomes inactive
timer.wait(periodic, 2000);   // consumes one pending notification
let int next = timer.deadline(periodic);
timer.cancel(periodic);
timer.destroy(one_shot);
timer.destroy(periodic);
```

### API

| Builtin | Meaning |
|---|---|
| `timer.create(interval_ns, repeating)` | Creates a timer whose first deadline is `now + interval_ns`. `interval_ns` must be positive; a deadline past `INT64_MAX` saturates. Nonzero `repeating` selects periodic signaling. Returns a handle or `nullptr` on invalid interval/allocation failure. |
| `timer.create_at(deadline_ns, interval_ns)` | Creates a timer at an absolute monotonic deadline. Zero `interval_ns` means one-shot; positive means repeating from that deadline. A deadline at or before now notifies immediately. |
| `timer.arm(handle, interval_ns, repeating)` | Rearms an existing timer relative to now, replacing the schedule and clearing a pending notification. Returns `true` on success, `false` for an invalid handle or interval. |
| `timer.cancel(handle)` | Disarms the timer and discards a pending notification. Returns `true` when it was armed or signaled, `false` when already inactive, `-1` for an invalid handle. Does not wake current waiters. |
| `timer.is_active(handle)` | `1` armed, `0` inactive, `-1` invalid/destroyed. |
| `timer.deadline(handle)` | Next monotonic deadline in nanoseconds; `-1` inactive, `-2` invalid. |
| `timer.wait(handle, timeout_ms)` | Waits for one notification: `0` `SIGNALED` (one notification consumed), `1` `TIMEOUT`, `-2` `INVALID`. `timeout_ms == -1` waits without deadline; finite waits are `0..4294967294`. |
| `timer.wait_cancel(handle, token, timeout_ms)` | Cancellation-aware wait. `2` means `CANCELLED`; an already-cancelled token reports cancellation before a pending notification and does not consume it. |
| `timer.wait_until`, `timer.wait_cancel_until` | Monotonic-deadline variants using the same clock as `monotonic_ns`. |
| `timer.destroy(handle)` | Destroys the timer. `nullptr` is a no-op; a destroyed/malformed handle or a timer with an active or blocked waiter is a runtime fatal. |
| `timer.live_count()` | Number of live timers for diagnostics. |

### Scheduling and precision

- **Monotonic clock:** all deadlines use the same monotonic nanosecond clock as
  `time.monotonic_ns`; wall-clock changes do not affect timers.
- **Overflow-safe durations:** deadline arithmetic saturates at `INT64_MAX`;
  invalid/non-positive intervals are rejected rather than wrapping.
- **Drift-aware repeating timers:** the next deadline is computed from the
  previous deadline plus the interval, not from wake time plus the interval.
  Missed periods are skipped to the phase-preserving next future deadline while
  coalescing into a **single** pending notification; one wait consumes one
  notification. A late waiter does not receive a burst of catch-up signals.
- **OS precision:** timer wakeups are at-least notifications. Scheduler
  resolution, power management, system load and OS wait granularity can delay
  service-thread wakeup and waiter resumption. No exact-interval or real-time
  guarantee is claimed.
- **Cancellation latency:** cancel-aware timer waits poll the cancellation bit
  at slices of at most 10 ms (rather than using a native wait signal), so
  cancellation latency is bounded by that slice plus OS scheduling delay.
- **Waiter/destroy safety:** the whole wait is counted as an active waiter
  (not just individual condition-variable slices). Destroy with an active or
  blocked waiter is fatal. Repeating timers can wake multiple waiters; a
  one-shot notification is consumed once.
- **Shutdown:** the timer service is lazily started and its thread is joined
  at runtime shutdown (and by a process-exit guard when the hosting process
  exits without calling runtime shutdown). Shutdown waits for timer waiters to
  drain before cancellation tokens are retired.

## 6. Cleanup guarantees

- **Owned callback contexts:** released exactly once on callback return,
  pending-registration replacement, `clear_*`, or `destroy`. A borrowed
  context is never released by the runtime; the caller waits for `clear_*` (or
  observes the callback completion) before releasing it.
- **Runtime registrations:** callbacks already running on another thread are
  awaited by `clear_*`/`destroy`; a callback running on its own thread can call
  `clear_*` (returns `false`) or `cancel.destroy` (allowed) without deadlock.
- **Futures/tokens:** destroy a pending future or a token with blocked waiters
  is fatal; settle/cancel or wake waiters first. Runtime shutdown retires
  leftover handles deterministically.
- **Events/timers:** destroy with blocked/active waiters is fatal; the runtime
  shutdown drain wakes waiters and waits for them to leave before closing
  handles. `event.live_count()`/`timer.live_count()`/`future.live_count()`/
  `cancel.live_count()` are diagnostic leak checks.
- **Forced exits and OS teardown:** `system.exit`/`env.exit`, panic/abort,
  `TerminateProcess` and power loss cannot run destructors; shutdown on the
  forced path uses non-blocking `try_lock` and may skip a registry held by
  another thread. OS resources are reclaimed by the kernel, but user cleanup
  is not guaranteed. See [cleanup.md](cleanup.md).

## 7. Platform and WORA details

- **Language surface:** `event.*` and `timer.*` are builtins available to
  Nirqoba code on every target; the source programs in
  `examples/events_callbacks/` are Nirqoba-only and contain no platform FFI.
- **Windows x64:** event waits use real Win32 kernel events and
  `WaitForMultipleObjects`; timers use the portable C++20 runtime service
  thread. This is the only backend validated for `1.147-beta`.
- **Linux:** `runtime/src/event_linux.cpp` deliberately returns `nullptr`/
  `false`/`UNSUPPORTED` for every event entry point instead of pretending to
  provide Win32 semantics. `runtime/src/cancel_signal_linux.cpp` has no native
  cancellation wait signal; cancellation still works through the portable
  condition-variable path. `runtime/src/timer.cpp` is portable source compiled
  on both targets but was not validated natively on Linux for this milestone.
  `std/time.nrqba` handle waiting remains Windows-semantics only and is
  documented in [timing.md](timing.md).
- **WORA:** source portability is preserved at the language level, but
  platform runtime guarantees differ until the POSIX event backend and native
  Linux validation are completed. Do not treat cross-target compilation as
  proof of Linux event/timer behaviour; the deferred work is recorded in
  `../TODO_FOR_LINUX.md`.
- **NirqoTUI/Nirqoba-Graphics:** this milestone adds runtime primitives only.
  It does not implement a TUI framework, terminal queues, rendering,
  application event loops, or GPU/graphics code.

## 8. Examples and tests

Nine independent examples live in `examples/events_callbacks/`:

`01_callback_register_deregister`, `02_callback_context_ownership`,
`03_event_wait_timeout`, `04_cancel_aware_wait`,
`05_timers_one_shot_periodic`, `06_task_cancel_join`,
`07_async_error_propagation`, `08_cleanup_outstanding_registrations`, and
`09_event_coordination_portable`.

Tests added for `1.147-beta`:

- Unit suites: `EventTest` (14/14), `TimerTest` (11/11), `CancelTest` (23/23,
  including 8 callback-context tests), `FutureTest` (24/24, including 10
  callback-context tests).
- Positive integration: `callback_register_deregister`,
  `callback_context_ownership`, `callback_cleanup_outstanding`,
  `event_api_basic`, `event_cancel_aware_wait`, `event_coordination_worker`,
  `timer_api_basic`, `task_cancel_join_basic`, `task_async_error_propagation`,
  `event_timer_shadowed_locals`, and the 100-round `event_callback_timer_stress`.
- Negative integration: `event_create_bad_flag`, `event_wait_bad_timeout`,
  `timer_create_bad_interval`, `callback_then_ctx_bad_context`, and
  `callback_then_owned_missing_release`.
- Regression: local values named `event`/`timer` keep method-call precedence
  over the builtin namespaces; existing `std_cancel_api`, `std_future_api`,
  `task_cancellation_basic` and `task_scope_failure_cancels_siblings` pass.

See [VERSION_LOG_v2.md](../releases/VERSION_LOG_v2.md) for exact Windows x64 validation
results and [../TODO_FOR_LINUX.md](../TODO_FOR_LINUX.md) for deferred Linux
work and limits.
