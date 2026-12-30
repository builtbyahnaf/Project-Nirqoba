# FFI and Windows x64 ABI Foundations

**Status:** validated in `1.143-beta` on Windows x64 through compiled Nirqoba
probes making real Win32 calls. Linux ABI validation remains deferred in
`TODO_FOR_LINUX.md`.

This document covers the FFI surface needed by terminal and system
applications. It is not a Win32 wrapper library; Nirqoba core adds no
NirqoTUI-specific console abstraction.

## 1. Supported FFI model

| Capability | Support in `1.143-beta` | Notes |
|---|---|---|
| `extern "C"` declarations | Supported | Library functions resolve from the standard system libraries already linked by the runtime; Win32 probes needed no extra link flags. |
| Calling conventions | `__stdcall` and `__cdecl` supported | Win32 APIs use `__stdcall`; C runtime APIs use `__cdecl`. x64 has one unified call ABI, but the declaration records the intended convention. |
| Fixed-width integers | `int8`/`uint8`/`int16`/`uint16`/`int32`/`uint32`/`int64`/`uint64` | Use exact-width types matching the C/Win32 declaration (`DWORD` -> `uint32`, `BOOL` -> `int32`, `WCHAR` -> `uint16`, `DWORD_PTR`-like values -> `uint64`). |
| Handles and opaque pointers | `ptr void`, `ptr byte` | Handles are opaque pointers, not integers. Passing a handle to a runtime helper uses `ptr void` so no pointer-to-integer cast is needed. |
| Pointers and out-pointers | `ptr T` and `borrow`/`borrow mut ptr T` | Out parameters are written through `&local`; public library functions mark caller-owned buffers `borrow mut ptr` so no ownership transfer is implied. |
| Structs by value and by pointer | Supported with `@repr(C)` | `@repr(C)` preserves declaration order, C alignment and padding. Without it, Nirqoba's own layout rules apply and C ABI use is unsupported (rejected in memory-model tests). |
| Struct nested fields | Supported | `Coord` inside `ConsoleScreenBufferInfo` and `SmallRect` matches the SDK layout. |
| Arrays and buffers | Fixed arrays, addresses of elements, `ptr T` buffers | UTF-16 buffers are `uint16[N]`; bytes are `byte[N]` or `uint8` lists. |
| UTF-16 buffers | Via `unicode` module | `utf8_to_utf16` writes UTF-16 code units into a caller array; initialize to zero for NUL termination. Surrogate pairs are preserved. |
| Capture-free callbacks | Supported | A capture-free closure or named function converts to a C function pointer (`fn(...) -> T` or `ptr fn(...) -> T`). Capturing closures are rejected for FFI. |
| Native error retrieval | Supported | Call `GetLastError` directly after a failing Win32 call; runtime wrappers map native failures to documented negative codes. |
| C `union` declarations | **Not supported** | See section 6. Layout-compatible `@repr(C)` structs are used for the active arm only. |
| C bitfields | **Not supported** | No bitfield declaration syntax; use explicit integer fields and masks. |

## 2. Real Windows API probes

The milestone validation compiles and runs Nirqoba-only probes on real Windows
x64. Console probes detach from the test runner console with `FreeConsole`,
allocate a private console with `AllocConsole`, restore the saved stdout/stderr
handles so output is captured, and open `CONIN$`/`CONOUT$` through
`CreateFileW` where needed. This avoids mocking Win32 and avoids affecting the
parent console.

| Probe / fixture | Real APIs called | Verified result |
|---|---|---|
| `examples/nirqotui/05_ffi_read_console_input_w` | `WriteConsoleInputW`, `ReadConsoleInputW`, `CreateFileW("CONIN$")`, `CloseHandle` | `sizeof(InputRecord) == 20`; one injected `KEY_EVENT` with `uChar = U+4E2D` round-trips: event type `1`, key-down `1`, repeat `1`, virtual key `65`, `unicode_char = 20013`. |
| `examples/nirqotui/06_ffi_write_console_w` | `WriteConsoleW`, `GetConsoleScreenBufferInfo`, `CreateFileW("CONOUT$")`, `CloseHandle` | `sizeof(ConsoleScreenBufferInfo) == 22`; screen-buffer query succeeds; `"Aé中😀"` encodes to 5 UTF-16 units and `WriteConsoleW` reports 5 units written. |
| `examples/nirqotui/07_ffi_callback_lifetime` | `SetConsoleCtrlHandler`, `GenerateConsoleCtrlEvent`, `FreeConsole`, `AllocConsole` | Stateless static callback registers, survives a private-console `CTRL_C_EVENT` (handled, process stays alive), and unregisters successfully. |
| `examples/nirqotui/09_timeout_wait` | `CreateEventW`, `SetEvent`, `ResetEvent`, `CloseHandle`; runtime uses `WaitForSingleObject` | Timeout `1`, signaled `0`, reset timeout `1`, deadline timeout `1`, closed/null handle `-1`, overflow timeout `-2`. |
| `ffi_win32_error_propagation` fixture | `GetFileAttributesW`, `GetLastError`, `SetLastError`, `CloseHandle` | Failed native calls are observable through `GetLastError` (invalid attributes, error code 6 for a null close). |
| `examples/nirqotui/10_resource_cleanup` | `CreateEventW`, `SetEvent`, `CloseHandle`, `GetProcessHandleCount` | `Drop` and idempotent close release handles; 500 create/drop rounds keep the process handle count within a small stable margin. |

Existing FFI fixtures continue to cover `@repr(C)` struct by value,
out-pointers, unowned returned pointers, struct ownership, `qsort` callbacks
and variadic calls. Memory-model fixtures reject by-value non-`@repr(C)`
structs and FFI declaration/borrow misuse.

## 3. Layout details used by probes

### `InputRecord` (Win32 `INPUT_RECORD`, KEY_EVENT arm)

`INPUT_RECORD` begins with `WORD EventType` and a union. On x64 the union
starts at offset 4; the key-event fields are:

| Offset | Size | Field |
|---:|---:|---|
| 0 | 2 | `event_type` (`WORD`) |
| 2 | 2 | padding (`reserved_pad`) |
| 4 | 4 | `key_down` (`BOOL`/`int32`) |
| 8 | 2 | `repeat_count` (`WORD`) |
| 10 | 2 | `virtual_key_code` (`WORD`) |
| 12 | 2 | `virtual_scan_code` (`WORD`) |
| 14 | 2 | `unicode_char` (`WCHAR`) |
| 16 | 4 | `control_key_state` (`DWORD`) |
| 20 | — | total size |

Nirqoba has no C `union` syntax, so the struct above places the KEY_EVENT arm
fields at their ABI offsets. This is exact for KEY_EVENT records. It is not a
general C union and must not be used to read other arms (mouse/window/focus
records) as key events.

### `ConsoleScreenBufferInfo` (22 bytes)

| Field | Size/offset |
|---|---|---|
| `COORD dwSize` | 4 bytes (two `int16`) |
| `COORD dwCursorPosition` | 4 bytes |
| `WORD wAttributes` | 2 bytes |
| `SMALL_RECT srWindow` | 8 bytes (four `int16`) |
| `COORD dwMaximumWindowSize` | 4 bytes |

Nested `@repr(C)` `Coord` and `SmallRect` structs produce the exact layout.

## 4. Callbacks and lifetime safety

- A capture-free function with a matching signature converts to a C function
  pointer. Capturing closures are rejected before code generation.
- A registered callback must remain valid for as long as the OS can invoke it.
  In Nirqoba modules, a public top-level function (for example
  `ctrl_handler`) has process lifetime; do not unregister after the callback is
  unreachable or unload a module while it is registered.
- Keep a callback registered only while needed; the callback-lifetime probe
  registers a handler, waits for the control event to be delivered, then
  unregisters before returning.
- Win32 control handlers are process-wide. Use a private console for probes
  that generate `CTRL_C_EVENT` so the parent shell/test runner is not affected.
- Callback parameters and out-pointers are raw borrowed native memory. Do not
  retain them after the native call returns unless the OS contract explicitly
  gives the callback ownership.
- Callback state: Nirqoba still has no mutable module-level globals for C
  callback state. Stateless callbacks and OS-provided context slots (for
  example `GWLP_USERDATA` in `lib/win32/window.nrqba`) remain the pattern for
  arbitrary Win32 callbacks such as `SetConsoleCtrlHandler`.
- **Runtime callback contexts (`1.147-beta`):** for runtime-owned
  registrations, `future.then_ctx`/`then_owned` and
  `cancel.on_cancel_ctx`/`on_cancel_owned` carry an explicit `ptr void`
  context into a capture-free callback. Borrowed-context registrations require
  the caller to wait for callback completion or call `clear_then`/
  `clear_on_cancel` before releasing the context; owned registrations transfer
  release responsibility to the runtime via a capture-free `release(context)`
  callback that runs exactly once. These are Nirqoba runtime APIs, not a
  general solution for arbitrary C callbacks; see
  [event-driven.md](event-driven.md) and [closure.md](../language/closure.md).

## 5. Native error propagation

There are two levels:

1. **Direct FFI:** call `GetLastError()` immediately after the failing API.
   Do not call another Win32 API between the failure and `GetLastError`,
   because many APIs overwrite the thread error value.
2. **Runtime wrappers:** `time.wait_handle_ms/us/until` return `WAIT_OBJECT`
   (`0`), `WAIT_TIMEOUT` (`1`), `WAIT_ABANDONED` (`2`), `WAIT_ERROR` (`-1`) or
   `WAIT_INVALID` (`-2`). These codes are independent of `GetLastError` and are
   documented in `docs/runtime/timing.md`.

Native Win32 error codes remain raw `int`/`uint32` values; the runtime does not
rewrite them to POSIX errno values. UTF-8/UTF-16 conversion errors from the
Unicode module use explicit negative statuses/`Result` errors.

## 6. Missing capabilities recorded in `docs/TODO.md`

- **C `union` declarations:** not supported by the Nirqoba type system. This
  matters for `INPUT_RECORD` arms other than key events and other Win32
  records with unions. The milestone uses layout-compatible `@repr(C)` structs
  for the active arm and records a real union type as future language work.
- **C bitfields:** no bitfield syntax; explicit masks are required.
- **Pointer-to-integer / integer-to-pointer casts:** not needed for this
  milestone because handles remain opaque pointers and wait helpers accept
  `ptr void`. APIs that demand integer handles would need an explicit native
  helper or future cast support.
- **Callback context state:** capture-free function pointers are available, but
  mutable module-level callback state/global variables are not. `1.147-beta`
  adds explicit `ptr void` context and owned-release callbacks for the runtime
  `future.*`/`cancel.*` registration APIs; arbitrary Win32 C callbacks still
  must use OS context slots (for example `GWLP_USERDATA`) until a general
  FFI-callback context mechanism exists.

## 7. Validation summary

On Windows x64:

- `examples/nirqotui/05`, `06`, `07`, `09`, `10` and the matching integration
  fixtures pass (`12/12` new/existing focused fixtures in the `nirqotui_`
  group; `103/103` total focused terminal/time/IO/FFI/platform fixtures).
- No mocked FFI was used as ABI proof: each probe compiles and calls the real
  Windows APIs listed above.
- Linux ABI and POSIX native calls are deferred to `TODO_FOR_LINUX.md`.

## 8. Native input ABI (`1.167-beta`)

The input runtime exposes a small C ABI in
`runtime/include/nirqoba/runtime/input.h`; `lib/std/input.nrqba` binds it with
`extern "C" __cdecl` and mirrors the event layout as `@repr(C) struct Event`.
The API, event fields and error model are documented in `docs/stdlib/input.md`.

- **Opaque handles:** `nrq_input_create(kind)` returns a generation token as
  `ptr void`. Callers never dereference it; stale, destroyed or unknown handles
  are rejected with `NRQ_INPUT_ERR_INVALID`. `nrq_input_live_count()` supports
  leak checks.
- **Event layout:** `nrq_input_event` is 80 bytes with 8-byte alignment and is
  mirrored field-for-field by `Event`. The header enforces the size with a
  `static_assert`; the `event_bytes` benchmark metric checks the Nirqoba side.
- **Call arguments:** the ABI uses only scalars, `ptr void` handles, byte
  pointers with an explicit `int32` length, and a caller-owned
  `nrq_input_event*` plus capacity for batched reads. Events are copied out as
  plain values; no pointer into runtime memory escapes.
- **Errors:** negative status codes (`NRQ_INPUT_ERR_*`) are returned and also
  stored per thread, readable with `nrq_input_last_error()` and reset at the
  start of each public call.
- **Unicode:** UTF-16 units from Win32 console records and `WM_CHAR` are
  combined into Unicode scalars inside the runtime (surrogate pairs are joined;
  orphan surrogates become U+FFFD), so consumers receive lossless
  `EVENT_TEXT` code points.
- **Native calls and link dependencies:** Windows console decoding uses
  `ReadConsoleInputW`, `GetConsoleMode`, `SetConsoleMode`,
  `GetNumberOfConsoleInputEvents` and `WaitForSingleObject`; the runtime links
  `user32` for the window decoder (`ScreenToClient` for wheel coordinates).
  Applications keep their own `WndProc` and message pump and call
  `window_feed`; core registers no window or callback.
- **FFI interop in examples:** `examples/input/03_console_raw/main.nrqba`
  allocates a private console and injects `KEY_EVENT`, `FOCUS_EVENT` and
  `WINDOW_BUFFER_SIZE_EVENT` records with `WriteConsoleInputW`, then observes
  the same decoded events through `Source`. `04_window_messages` exercises the
  decoder through `window_feed` with Win32 message constants and `lParam`
  packing.
- **Platform status:** Windows x64 validated; the POSIX source-level backend
  (`runtime/src/input_linux.cpp`) compiles on Linux targets but native
  validation is deferred in `TODO_FOR_LINUX.md`.
