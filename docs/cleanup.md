# Native Resource and Session Cleanup Guarantees

**Status:** audited and validated in `1.143-beta` on Windows x64. This document
describes existing deterministic ownership/Drop/defer semantics and the small
reusable gaps closed in this milestone. It does not introduce a new memory model.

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
| Callback lifetime | Caller responsibility | Keep registered callbacks valid for as long as the OS can call them; unregister before discarding the callback. Stateless top-level functions are process-lifetime. |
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
- Linux signal/cleanup validation is deferred in `TODO_FOR_LINUX.md`.
