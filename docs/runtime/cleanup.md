# Native Resource and Session Cleanup Guarantees

**Status:** audited and validated in `1.143-beta` on Windows x64, and extended
in `1.147-beta` with explicit callback-context ownership/release plus event and
timer runtime cleanup, validated on Windows x64 only. This document describes
existing deterministic ownership/Drop/defer semantics and the reusable runtime
gaps closed in these milestones. It does not introduce a new memory model.
Linux native validation remains deferred in `TODO_FOR_LINUX.md`.

## 1. Existing mechanisms

Nirqoba's CDMM ownership model already provides deterministic cleanup:

- **`Drop` implementations:** `impl Drop for T { void function drop() { ... } }`
  runs at the end of an owned value's scope. Standard-library classes such as
  `fs.File`, `process.Command`, `process.Process`, `net.TcpStream`,
  `sqlite.Database`, `audio.AudioEngine` and others own native handles and close
  them in `Drop`, with explicit idempotent `close` methods.
- **`defer`:** schedules a call to run when the current scope exits (used for
  mutex unlock/release in existing stdlib code).
- **Ownership transfer:** returning or moving an owned value transfers
  responsibility to the new owner; the moved-from binding does not drop the
  transferred field/value. Per-field liveness prevents double drop.
- **Partial initialization:** `uninit` bindings track which fields were
  assigned; only initialized owning fields are torn down, and user `Drop` runs
  for the initialized wrapper.
- **Error propagation:** the `propagate` keyword and `Result`/`Option` early
  returns run outstanding `defer`s, automatic cleanup and `Drop` before leaving
  the frame.
- **Repeated cleanup:** explicit close methods are designed to be idempotent
  (for example `fs.File.close`, `Terminal.disable_raw_mode`, and the probe's
  `NativeEvent.close`), and `Drop` checks whether the resource is still open.

These semantics were already covered by existing memory-model and integration
fixtures before `1.143-beta`; this milestone audited them against native-
resource needs and added native-handle probes rather than a second cleanup
model.

## 2. Guarantees by control-flow path

| Path | Guarantee | Notes |
|---|---|---|
| Normal scope exit | Yes | `Drop` and `defer` run in reverse declaration/ownership order; all owning fields are released. |
| Early `return` | Yes | Locals and moved values are destroyed on the returning path; moved-out values are skipped by the source binding. |
| Propagated error / `Result`/`Option` return | Yes | `propagate` and normal error returns unwind the frame and run cleanup; existing memory-model fixture checks live allocator counts return to zero. |
| Partial initialization | Yes for owned fields assigned before the exit | `uninit` field tracking plus user `Drop`; see `uninit_user_drop_partial`. |
| Ownership transfer | Yes | The destination owner becomes responsible; transfer does not trigger premature `Drop`. |
| Repeated cleanup | Yes when the resource implements idempotent close | `Terminal.disable_raw_mode`, `fs.File.close` and `NativeEvent.close` check/clear state. |
| Callback lifetime (arbitrary OS/FFI callbacks) | Caller responsibility | Keep registered callbacks valid for as long as the OS can call them; unregister before discarding the callback. Stateless top-level functions are process-lifetime; OS context slots remain the pattern for stateful Win32 callbacks. |
| Runtime callback lifetime (`1.147-beta`) | Guaranteed by borrowed/owned registration | `future.then_ctx`/`cancel.on_cancel_ctx` borrow the `ptr void` context: keep it alive until the callback has run or `clear_then`/`clear_on_cancel` has returned (those calls wait for an already-running callback on another thread). `future.then_owned`/`cancel.on_cancel_owned` transfer ownership: the capture-free `release(context)` callback runs exactly once after callback return, replacement, clear, destroy, or immediately when registering on an already-settled future/cancelled token. A replaced owned context is released before the replacement is installed, and the runtime re-checks state afterwards. |
| Modified system state (console modes, cursor, code page) | `Terminal` restores modes on `Drop` when raw mode is active | Call `disable_raw_mode` explicitly when the restore result must be checked. Cursor/code-page/alternate-screen restoration belongs to NirqoTUI's session guard. |

## 3. Paths where cleanup is NOT guaranteed

Be explicit about limits:

- **Panic / abort:** Nirqoba's fatal/abort path does not guarantee running
  user `Drop` handlers. A framework that must restore terminal state after an
  unexpected panic needs a separate recovery/signal strategy (NirqoTUI's
  session guard) and should minimize state that can be left modified.
- **`system.exit` / `env.exit`:** forced process exit terminates immediately
  and does not run destructors (the `env.exit` documentation already states
  this). Flush/restore explicitly before calling it when restoration matters.
- **Forced process termination:** `TerminateProcess`, task manager kill,
  power loss, debugger kill or OS crash cannot run user or runtime cleanup.
- **OS/kernel teardown:** OS resources are reclaimed by the kernel at process
  termination, but modified terminal/console state may persist for the parent
  console after a forced kill.
- **A failed cleanup call itself:** if `CloseHandle`/`SetConsoleMode` returns
  failure, the runtime reports it where an API returns a result; `Drop` cannot
  propagate a failure, so use explicit `close`/`disable_raw_mode` when the
  caller must observe failure.
- **Callbacks after library/process unload:** callback code must remain valid
  while registered; the OS cannot recover from an invalid function pointer.

## 4. Terminal session cleanup

`lib/std/terminal.nrqba` (Windows-only legacy backend) now:

- Fixes partial initialization of raw mode: if setting the stdout VT mode
  succeeds but setting the stdin raw mode fails, the original stdout mode is
  restored before returning `false`.
- Makes `enable_raw_mode` idempotent while already active and
  `disable_raw_mode` idempotent/repeat-safe when no raw mode is active.
- Implements `Drop for Terminal`: if raw mode is still active, both saved
  console modes are restored when the value leaves scope normally, through an
  early return, or through an error path.
- Replaces CRT `printf`/`fflush` output with the shared unbuffered
  `io.write_stdout` path, fixing ordering relative to direct writes.

NirqoTUI owns its full session guard: alternate screen, cursor visibility,
colors/SGR state, code page choice, input queue, control handler
registration/restoration, and restoration after panic/termination as far as the
OS allows. Nirqoba provides the `Drop`/`defer`/ownership primitives and
`Terminal`'s mode restoration; it does not implement the framework's session
manager.

## 5. Native-resource guidance

- Wrap one native handle in one owning class/struct with an idempotent
  `close()` and a `Drop` implementation. Set the handle field to `nullptr`
  after closing so `Drop` and repeated close are no-ops.
- Keep borrowed raw pointers (`ptr void`/`ptr T`) unowned. Do not call
  `CloseHandle` on a handle that the OS or another owner still owns.
- For partially constructed multi-resource sessions, assign fields in order to
  an initialized wrapper and let field-level `Drop` cleanup release the
  assigned prefix on failure; alternatively explicitly close in reverse order
  before returning an error.
- Keep callback functions top-level and capture-free. Register only after all
  state they need is ready; unregister before releasing state they rely on.
- Use `file.text_live_count()` / `memory.array_live_count()` and OS handle
  counts in tests to catch leaks. `examples/nirqotui/10_resource_cleanup`
  checks a 500-round native event create/drop loop against
  `GetProcessHandleCount`.

## 5a. TIR cleanup audit (`1.151-beta`)

The `1.151-beta` audit re-checked early returns, propagated errors, nesting,
partial initialization, reassignment, aliasing and exceptional cleanup against
the existing TIR cleanup implementation and its memory-model fixtures. No TIR
cleanup change was made in this milestone, and no per-element runtime guard was
added; the compiler remains responsible for proving cleanup at compile time.

The documented limits therefore remain unchanged and are recorded in
`docs/TODO.md`:

- generic owning-element teardown for an `owned_array` stays with container
  `Drop`/`OwnedSlab<T>` (the automatic scan covers `string_owned` slots);
- foreign-returned nested managed aggregates skip cleanup to avoid invalid free
  across allocator provenance;
- borrowed/deferred temporary pointee cleanup stays live to scope exit instead
  of expression exit;
- QA2-03 dynamic-index fixed-array element moves, per-element owned/ADT
  teardown guards, owned-array element overwrite destruction and full closure
  nested-move support remain as recorded in `docs/TODO.md`; SC-02/SC-03 remain
  source-only candidates without a concrete failing fixture.

The existing targeted cleanup fixtures (early return, error propagation,
partial initialization, drops, closures, ADT/attempt drop walks and owned-array
overwrite) are re-run as regression evidence for the release; passing them does
not turn the documented unsupported cases into closures.

The `1.155-beta` audit re-checked the same limits against the unchanged TIR
cleanup implementation and again made no code change. No cheap direct fix
exists that preserves compile-time-proven cleanup without adding per-element
runtime guards to every container operation (the expensive universal fallback
this project rejects for rare shapes); generic owning-element teardown remains
the container `Drop`'s job and the three documented TIR limits stand as
accepted trade-offs. `SC-02` (flow-insensitive alias collection in
`BorrowFlow::collect_aliases`) and `SC-03` (backward-branch loop spans in
lifetime/loop-scoping analysis) were re-inspected and still have no concrete
failing source repro; loop spans are derived from backward branches and remain
conservative (a wider or unscoped answer only declines pool/region promotion,
never accepts an escaping storage as bounded). They stay source-only
candidates rather than speculative compiler changes. Regression evidence:
`BorrowFlowTest` `14/14`, `OwnershipTest` `46/46`, and the targeted cleanup
memory-model selection on Windows x64 in `1.155-beta`; these pass and do not
close the documented unsupported cases.

## 5b. Runtime callback contexts, events and timers (`1.147-beta`)

The explicit-context callback registrations and the `event.*`/`timer.*`
builtins add deterministic runtime cleanup without changing `Drop`/ownership
rules for user values:

- **Owned callback contexts** are released exactly once on every path: after
  the callback returns, when a pending registration is replaced, when
  `clear_then`/`clear_on_cancel` removes a pending registration, when a token
  still holding one is destroyed, or immediately after the callback when
  registering on an already-settled future/cancelled token. Releasing a
  replaced registration happens before the replacement is installed, so the
  release callback may re-enter the future/token; the runtime re-checks state
  after each release. Borrowed contexts are never released by the runtime.
- **Clear/destroy waits:** `future.clear_then` and `cancel.clear_on_cancel`
  wait for a callback already running on another thread before returning.
  Called from inside their own callback they return `false` without
  deadlocking. A future continuation must not destroy its own future; a
  cancellation callback may destroy its own token on its own thread.
- **Events and timers:** destroying an event with blocked waiters or a timer
  with an active/blocked waiter is a runtime fatal; wake/finish waiters first.
  Runtime shutdown handles this deterministically: it marks timers closing and
  drains timer waiters, then marks events closing and signals every event with
  waiters until all waiter counts reach zero (so a `wait_all` drain cannot
  deadlock), then closes handles, then retires cancellation tokens (whose
  native wait signals are leased by cancellation-aware event waits).
- **Resource checks:** `event.live_count()`, `timer.live_count()`,
  `future.live_count()` and `cancel.live_count()` expose live-handle counts for
  diagnostics and leak checks; the timer service thread is lazily started and
  joined at runtime shutdown (and by a process-exit guard when a host exits
  without calling runtime shutdown).
- **Forced exits:** `system.exit`/`env.exit`, panic/abort, `TerminateProcess`
  and power loss still cannot run destructors. The non-blocking shutdown path
  skips a registry held by another thread rather than blocking process exit;
  the kernel reclaims OS handles, but user cleanup is not guaranteed.

This section covers the runtime registrations only. Arbitrary Win32/FFI
callbacks still use OS-provided context slots, because mutable module-level
callback state and general C-callback contexts remain open language/FFI gaps
recorded in `docs/TODO.md` and `docs/runtime/ffi-abi.md`.

## 6. Validation

Windows x64 validation for `1.143-beta`:

- `examples/nirqotui/10_resource_cleanup` and its fixture: normal scope exit,
  early return, `Result` error return, ownership transfer, repeated close,
  `Drop` cleanup, and handle-count stability across 500 events.
- Existing cleanup memory-model fixtures pass (`10/10` selected:
  `concurrency_cleanup`, `discarded_temporary_drop`, `field_move_early_return`,
  `field_move_error_propagation`, `generic_owned_text_cleanup`,
  `manual_automatic_cleanup`, `propagate_result_cleanup`,
  `std_io_process_cleanup`, `std_process_stream_cleanup`,
  `uninit_user_drop_partial`).
- Existing `drop_*` integration fixtures continue to cover scope order, early
  return, parameter drop, loop iteration, return transfer and cleanup at O0.

Windows x64 validation added for `1.147-beta`:

- `CancelTest` **23/23** and `FutureTest` **24/24**, including explicit-context
  callback ownership, replacement/release ordering, clear/destroy reentrancy
  and cross-thread completion.
- `EventTest` **14/14** and `TimerTest` **11/11**, including live counts,
  destroy-with-waiter fatal behavior, runtime-shutdown drain of wait-any,
  wait-all and cancellation-aware waits, and timer waiter drain.
- Integration fixtures `callback_register_deregister`,
  `callback_context_ownership`, `callback_cleanup_outstanding`,
  `event_api_basic`, `event_cancel_aware_wait`, `timer_api_basic` and the
  100-round `event_callback_timer_stress` (owned callbacks, events and
  one-shot timers with live-count baselines restored) verify cleanup through
  the Nirqoba-facing builtins.
- Linux signal/cleanup validation and the POSIX event backend are deferred in
  `TODO_FOR_LINUX.md`; no Linux validation is claimed for these additions.
