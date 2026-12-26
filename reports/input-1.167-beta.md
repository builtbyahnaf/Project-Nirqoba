# Native Input & I/O Foundations Milestone 1.167-beta

Release label `1.163-beta` -> `1.167-beta`. Branch `main`, starting commit
`31afccbe docs(nve): sync 1.163-beta fixture counts with continue regression`.
Target: Windows x64 (`x86_64-pc-windows-msvc`), LLVM/MLIR `23.1.4`. Numeric
project version remains `0.431.0`; only `NIRQOBA_VERSION_LABEL` in the root
`CMakeLists.txt` changed.

## Summary

This milestone adds native input and I/O foundations that a UI framework can
build on, without implementing NirqoTUI architecture in core and without
starting NVE Phase 5:

- A stable runtime C ABI (`nrq_input_*`) and a public Nirqoba module
  (`import input;`) with source kinds, typed events, status/error codes,
  modifiers, buttons, canonical key codes and an owned `Source` wrapper.
- One fixed 80-byte `@repr(C)` event type delivered through a bounded per-source
  ring queue (1024 events, 81,920 bytes) with drop-newest overflow accounting,
  advancing sequence numbers and monotonic timestamps.
- A portable incremental terminal byte-stream parser: lossless UTF-8 text with
  U+FFFD recovery, key and modifier events distinct from text, Kitty CSI-u
  press/repeat/release, focus and resize reports, SGR and legacy X10 mouse,
  deterministic `flush()`, and malformed-input accounting without poisoning
  later input.
- Native Windows console decoding from `ReadConsoleInputW` records with
  save-once/idempotent raw-mode save/restore and restore on destroy/shutdown.
- A feed-driven Win32 window-message decoder for forwarded key, text, mouse,
  wheel, resize, focus and close messages.
- A source-level POSIX Linux backend with native validation explicitly deferred;
  no macOS support or claims.
- Five examples, seven integration fixtures, 31 unit tests, a validated
  benchmark with recorded baseline measurements, and documentation covering the
  API, terminal contract, FFI ABI, I/O integration, NirqoTUI boundary, known
  limits, Linux deferrals and release history.

The legacy `std/terminal` layer is unchanged (`poll_key` still uses
`ReadConsoleInputA` and is lossy for non-ASCII text). Core now owns native
sources, typed events, event interpretation and resource lifecycle; NirqoTUI
still owns its input queues, routing, widget interaction, focus/UI state,
layout, rendering and frame processing.

## Environment and starting point

- Starting commit: `31afccbe` (`docs(nve): sync 1.163-beta fixture counts with
  continue regression`) on `main`.
- Candidate compiler: `Nirqoba version 1.167-beta`, built on Windows x64 with
  MSVC and LLVM/MLIR `23.1.4`; the benchmark records platform `win32`, machine
  `AMD64`.
- Only the release label in the root `CMakeLists.txt` changed
  (`1.163-beta` -> `1.167-beta`); the numeric project version remains `0.431.0`.
- Pre-existing unrelated worktree changes (`compiler/lib/CLI/Driver.cpp`,
  `docs/compiler/cli.md`, `tests/unit/cli_test.cpp`, and the existing Altair
  entries in `docs/TODO.md`) were preserved untouched and are not part of this
  milestone's commits.
- NVE `1.163-beta` behavior is unchanged; **NVE Phase 5 was not started**.

## Phase 0 audit findings and acceptance

The starting audit found that the existing `std/terminal` layer exposed only a
lossy single-character polling path, with no typed event queue, no structured
key/modifier/mouse/resize/focus model, no raw-mode save/restore contract, no
window-message decoder and no input FFI ABI. The runtime had existing
Windows/Linux platform wiring and the `user32` link was not present, so a new
input runtime ABI, stdlib module, platform backends, shutdown hook and link
dependency were required rather than an extension of `poll_key`.

The milestone satisfies the requested foundations:

- physical key events (down/up/repeat, modifiers, scan code where native) are
  distinct from text; terminal text is decoded losslessly through UTF-8;
- mouse motion/buttons/wheel/modifiers, resize, focus and window close are typed
  events; terminal modes have save/restore with destroy/shutdown cleanup;
- terminal/window sources are feed-driven and never block, with polling limits
  documented; the Windows console source can block only within `timeout_ms`;
- invalid, stale, wrong-kind and unsupported operations report documented
  statuses and thread-local `last_error()` rather than silently degrading;
- Windows x64 is validated end to end; Linux is source-level only with a
  deferred native checklist; macOS is out of scope;
- framework-ready examples, fixtures, benchmark and documentation exist, with
  no NirqoTUI queues/routing/widgets/layout/rendering added to core.

## Implemented APIs and file locations

### Runtime ABI and shared machinery

- `runtime/include/nirqoba/runtime/input.h`: public `nrq_input_*` C ABI,
  source kinds (`TERMINAL`, `CONSOLE`, `WINDOW`), event kinds
  (`KEY_DOWN`, `KEY_UP`, `TEXT`, `MOUSE_MOVE`, `MOUSE_DOWN`, `MOUSE_UP`,
  `MOUSE_WHEEL`, `RESIZE`, `FOCUS_GAINED`, `FOCUS_LOST`, `CLOSE`, reserved
  `PASTE`), status codes (`OK`, `TIMEOUT`, `ERR_INVALID`, `ERR_UNSUPPORTED`,
  `ERR_NOT_CONSOLE`, `ERR_IO`), `FLAG_REPEAT`, `MOD_*`, `BUTTON_*`, canonical
  `KEY_*` codes above the Unicode range, and the 80-byte
  `nrq_input_event` layout (compile-time size check).
- `runtime/src/input_internal.h`, `runtime/src/input_common.cpp`: opaque
  generation-token handles in a registry (`nrq_input_live_count`), stale or
  destroyed handles rejected with `ERR_INVALID`, per-source mutex and fixed
  1024-event ring, drop-newest overflow with `overflow_count` and observable
  sequence gaps, monotonic nanosecond timestamps, thread-local
  `nrq_input_last_error()`, and `nirq::runtime::release_input_resources(bool)`
  called from shutdown paths in `runtime/src/io_windows.cpp` and
  `runtime/src/io_linux.cpp`.
- `runtime/CMakeLists.txt`, `tests/CMakeLists.txt`: platform source selection
  (Windows console/window backends, Linux backend), `user32` linked for the
  Windows window decoder (`ScreenToClient` for wheel coordinates), and unit
  test wiring.

### Terminal parser

- `runtime/src/input_terminal.cpp`: incremental UTF-8 decoding with
  deterministic U+FFFD recovery; CR/LF/Tab/Backspace/DEL handling; CSI
  arrows/editing keys and F1-F20, SS3 F1-F4, xterm modifiers, Kitty CSI-u
  press/repeat/release (release emits `KEY_UP` without text); focus
  `CSI I`/`CSI O`; resize `CSI 8;rows;cols t`; SGR mouse and legacy X10 mouse;
  OSC/DCS strings, private-prefix CSI and unknown well-formed CSI ignored;
  malformed/truncated handling and deterministic `flush()`.
- Terminal mouse coordinates are normalized to 0-based cells: SGR parameters
  are 1-based and the parser subtracts 1 (non-positive values clamp to 0);
  legacy X10 coordinate bytes are offset by 32 and then 1. Mouse/focus
  reporting modes remain the framework's responsibility to enable.

### Platform backends

- `runtime/src/input_console_windows.cpp`: `ReadConsoleInputW` decoding for
  key down/up with repeat count/flag and control-key modifiers (including lock
  bits), UTF-16 surrogate-pair text emitted once with repeat metadata, mouse
  buttons/motion/wheel, buffer-size resize and focus events. Raw mode clears
  line/echo/processed/quick-edit/insert/virtual-terminal-input and enables
  extended/mouse/window flags, saves the original mode once, restores
  idempotently, and restores on destroy/shutdown.
- `runtime/src/input_window_windows.cpp`: feed-driven Win32 message decoder for
  `WM_KEYDOWN/UP`, `WM_SYSKEYDOWN/UP` (Alt), `WM_CHAR`, `WM_UNICHAR`, mouse
  move/button/wheel, `WM_SIZE`, `WM_SETFOCUS`, `WM_KILLFOCUS` (clears tracked
  modifiers) and `WM_CLOSE`; repeat from `lParam` bit 30; wheel coordinates
  converted with `ScreenToClient` only when an `HWND` is supplied. Core does
  not create windows, capture the mouse or pump messages.
- `runtime/src/input_linux.cpp`: source-level POSIX `termios`/`poll` backend
  for `TERMINAL`/`CONSOLE` through the shared parser, with `WINDOW` returning
  `ERR_UNSUPPORTED`. It was not built or validated natively in this milestone.

### Standard library

- `lib/std/input.nrqba`: `@repr(C) Event`, source/event/flag/modifier/button/
  key/status constants, helpers (`zero_event`, `is_event`, `event_kind_name`,
  `source_kind_name`, `error_name`, `live_count`, `last_error`), and the owned
  `Source` class (`open_terminal`, `open_console`, `open_window`, `create`,
  `valid`, `kind`, `is_tty`, `enable_raw`/`restore_raw`/`is_raw`, `wait`,
  `next`, `read_into`, `feed`/`feed_bytes`, `flush`, `window_feed`,
  `overflow_count`, `malformed_count`, `last_sequence`, `destroy`, `Drop`).
  Status constants and status-returning members use `int`; `kind()` returns
  `int32`, and `Source.create` takes `int32`, so integer-literal arguments need
  an explicit cast.

## Tests, examples and validation

### Unit tests

`tests/unit/input_lifecycle_test.cpp`, `input_terminal_test.cpp`,
`input_window_test.cpp` and `input_edge_test.cpp` provide **31 tests**:

- `InputTest` (7): source lifecycle and invalid handles, unknown kind/argument
  validation, wrong-kind rejection, thread-local last error, ordered reads,
  queue overflow/drop-newest/sequence advancement, terminal flush.
- `InputTerminalTest` (12): ASCII/Unicode text, split UTF-8 and malformed
  recovery, control keys and lossless text, arrows/editing keys, function keys
  and modifiers, partial sequences across feeds, Kitty press/repeat/release,
  ignored CSI/OSC/DCS, SGR mouse, legacy X10 mouse, focus/resize, rapid mixed
  sequence stress.
- `InputWindowTest` (7 `_WIN32` cases on Windows; the `#else` branch adds a
  non-Windows unsupported-source case): key mapping and repeat, modifier
  tracking/Alt/focus-loss reset, surrogate/Unichar text, mouse
  buttons/motion/wheel/coordinates, resize/focus/close and ignored messages,
  window-feed source-kind rejection and window-feed validation.
- `InputEdgeTest` (5): refill after overflow with sequence gaps, concurrent
  feed/read ordering and accounting, oversized CSI/OSC rejection, ESC followed
  by an ordinary byte, and console creation status with idempotent raw-mode
  toggle and destroy-time restore when a console is available.

Command run: `build/msvc-dev/tests/nirqoba_unit_tests.exe Input` ->
**31/31 passed**.

### Examples and integration fixtures

`examples/input/` contains five runnable examples plus `README.md`:
`01_terminal_keyboard`, `02_terminal_mouse_focus_resize`, `03_console_raw`
(Windows-only), `04_window_messages` (Windows-only) and
`05_framework_event_loop`.

Seven positive integration fixtures under
`tests/integration/positive/input_*` pin example outputs and self-contained
edge cases:

- `input_terminal_keyboard` (example 01);
- `input_terminal_mouse_focus_resize` (example 02; includes ignored private CSI
  and malformed report counting);
- `input_console_raw` (example 03, `platforms: ["win32"]`);
- `input_window_messages` (example 04, `platforms: ["win32"]`);
- `input_framework_event_loop` (example 05);
- `input_terminal_unicode_errors` (self-contained UTF-8 and malformed input);
- `input_errors_and_cleanup` (self-contained error/cleanup cases).

Command run: `python tests/run_tests.py --compiler
build/msvc-dev/bin/nirqoba.exe --skip-memory-model --filter "positive/input_"`
-> **7/7 passed, 0 failed, 0 skipped** on Windows x64. During final
verification the mouse/focus/resize fixture's expected malformed count was
corrected from `2` to `1` (the private `CSI ?25h` is ignored and the truncated
SGR report counts once), and the mouse-coordinate documentation was corrected
to match the parser's 0-based normalization; the fixture was rerun and passed.

### Version check

`build/msvc-dev/bin/nirqoba.exe --version` prints
`Nirqoba version 1.167-beta`, LLVM/MLIR `23.1.4`, target
`x86_64-pc-windows-msvc`.

## Benchmark results

Harness: `benchmarks/input/main.nrqba`, runner
`benchmarks/input/run_benchmark.py`, methodology in
`benchmarks/input/README.md`, recorded baseline in
`benchmarks/input/results.json`. Measurements are from a single Windows x64
host and include the Nirqoba benchmark loop and stdlib call overhead; they are
a baseline for this release, not a portable performance guarantee. The runner
validated `event_bytes == 80`, `queue_capacity == 1024`,
`queue_bytes_per_source == 81920`, `roundtrip_ok == 1`, `lifecycle_ok == 1`,
`cleanup_live_after == 0`, zero overflow outside the overflow phase, and
`window_available == 1` on Windows.

| Workload | Measured work | Elapsed | Derived metric | Invariants |
|---|---:|---:|---:|---|
| Fixed footprint | 80-byte event, 1024-event queue | - | 81,920 queue bytes/source | layout checked |
| Terminal parser feed/drain | 25,600 events from 102,400 bytes | 1,096,100 ns | 42.82 ns/event | overflow 0 |
| Batched feed + read | 102,400 events | 3,546,600 ns | 34.63 ns/event | overflow 0 |
| Single-event round trip | 10,000 iterations | 2,306,600 ns | 230.66 ns average | `roundtrip_ok = 1` |
| Overflow drop path | 4,096 dropped after 1024 fill | 102,000 ns | 24.9 ns/dropped byte | `last_sequence = 5120` |
| Source lifecycle | 2,000 create/destroy cycles | 44,679,800 ns | 22,339.9 ns average | `lifecycle_ok = 1` |
| Win32 window decode | 204,800 `WM_MOUSEMOVE` events | 27,632,500 ns | 134.92 ns/event | overflow 0, available 1 |

`cleanup_live_after` is `0`. Input flow uses the fixed per-source ring with no
per-event heap allocation; lifecycle cost includes allocating and releasing the
fixed 81,920-byte queue. Because `TERMINAL`/`WINDOW` are feed-driven, the
benchmark measures decoding, queueing and reading, not OS read latency.

## Platform status

| Platform | Status |
|---|---|
| Windows x64 MSVC (`x86_64-pc-windows-msvc`), LLVM/MLIR 23.1.4 | **Validated:** runtime/tests build, 31/31 input unit tests, 7/7 input fixtures, benchmark and recorded baseline |
| Linux x64 | **Source-level only; validation deferred:** POSIX terminal/console backend exists in `runtime/src/input_linux.cpp` with `WINDOW` returning `ERR_UNSUPPORTED`, but no native Linux configure/build/unit/fixture/benchmark run was performed; deferred checklist is in `TODO_FOR_LINUX.md` |
| macOS / other targets | **Unsupported and out of scope:** no backend and no support claims |

## Remaining limitations and NirqoTUI impact

These are recorded in `docs/input.md`, `docs/TODO.md` and `TODO_FOR_LINUX.md`:

- `TERMINAL` and `WINDOW` sources never read the OS and never block; a caller
  must run its own byte/message read loop and feed events. `flush()` resolves
  dangling escape state deterministically at an idle boundary.
- `EVENT_PASTE` is reserved; bracketed-paste markers are ignored and pasted
  text arrives as ordinary events. Only the documented terminal sequence
  families are interpreted; unknown/private CSI, OSC and DCS are ignored.
  Key-up requires a protocol/native source that reports releases.
- The window decoder is Win32-only and requires the application's own `WndProc`
  and message pump; core does not create windows, capture the mouse, handle
  enter/leave or render. Linux has no X11/Wayland window source.
- Console raw mode changes input buffering only; output code page, cursor,
  alternate screen, title and ANSI enabling remain the framework session
  guard's job. Destroying a source while another thread is blocked reading that
  source is unsupported.
- Each source has a fixed 1024-event queue; full queues drop the newest event
  and count it while `sequence` advances. `last_error()` is one thread-local
  value shared by input calls on a thread. Calls on one source serialize on an
  internal mutex.
- Native Linux validation remains deferred; macOS is unsupported.

**NirqoTUI impact:** NirqoTUI can build on the typed event stream and source
lifecycle rather than parsing terminal bytes itself. It still owns input
queues, routing/filtering and policy, enabling terminal mouse/focus reporting
modes, bracketed-paste interpretation, widget interaction and focus state, text
editing, mapping core terminal/window/console coordinates to its own logical
cells (terminal mouse cells are already 0-based), layout/rendering/frame
pacing, the session guard and its OS read loop. Core contains no NirqoTUI
architecture.

## Recommended next milestone

Build the framework-facing terminal/window session and input-routing layer in
NirqoTUI on top of `lib/std/input.nrqba` (session guard, reporting-mode
enablement, event routing, widgets/focus and render loop), and run the documented
native Linux validation checklist for the `1.167-beta` input backend when a
Linux environment is available. Do not begin NVE Phase 5 as part of `1.167-beta`.

## Commit history

- Starting commit: `31afccbe docs(nve): sync 1.163-beta fixture counts with
  continue regression`.
- Ending commit: this report is added by the final documentation commit of the
  milestone series on `main`. At the time of writing, 48 atomic commits follow
  the starting commit; the report commit is the 49th. The series covers runtime
  and stdlib implementation, unit tests, examples and fixtures, benchmarks,
  documentation, limitation/deferral records, fixture/doc corrections and the
  release label bump.
- Nothing was pushed, published or released.
