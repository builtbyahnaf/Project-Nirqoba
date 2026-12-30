# NirqoTUI Integration Guidance

**Status:** `1.143-beta` foundations validated on Windows x64, with
`1.147-beta` runtime callback contexts, events and monotonic timers added as
general-purpose primitives, and `1.167-beta` native keyboard/mouse/terminal/
window input primitives added in core (Windows x64 validated; Linux source-level
only with native validation deferred). NirqoTUI is a separate
repository/framework; no widgets, cell buffers, layout engine, rendering diff,
style engine, event loop, or framework APIs were added to Nirqoba. No
Nirqoba-Graphics functionality was duplicated.

## 1. Boundary

Nirqoba owns:

- Unicode 15.1 strict UTF-8/UTF-16, grapheme segmentation, width and slicing.
- Windows FFI/ABI foundations and real Win32 API reachability.
- Monotonic nanosecond timing, high-resolution sleep, deadlines and timeout-
  aware handle waits.
- Exact-byte unbuffered standard-stream output and ordering.
- Deterministic `Drop`/`defer`/ownership cleanup primitives and `Terminal` mode
  rollback/`Drop`.
- Compile-time capability/cfg contracts, with Linux terminal support explicitly
  unavailable by default.
- `1.167-beta`: native input sources and typed events (`import input;`), a
  terminal byte-stream parser (keys, Unicode text, mouse, focus, resize, Kitty
  key events), Win32 console record decoding with raw-mode save/restore, and a
  feed-driven Win32 window-message decoder. Core interprets input; it does not
  route or render it.

NirqoTUI owns:

- Terminal backend(s), including the future POSIX `termios`/`ioctl` backend.
- Its own input queues, routing and policy on top of core events: widget/focus
  state, filtering/expansion decisions, bracketed-paste interpretation,
  enabling terminal reporting modes through output sequences, mapping core
  terminal/window/console coordinates to its own logical cells and any OS read
  loop that feeds bytes or messages into core.
- Cell buffers, layout, style model/SGR serializer, color-depth fallback,
  alternate screen, cursor visibility/title, synchronized output and
  single-frame batching.
- Frame pacing/optional spin compensation, cancellation policy, session guard
  and control-handler restoration.

## 2. Ten integration probes

All probes are minimal, compilable Nirqoba programs under
`examples/nirqotui/`. Their `expect.json` fixtures under
`tests/integration/positive/nirqotui_*` reuse the example source directly
(`source_file`), so the documented probes are the tested fixtures.

| # | Example path | Primitive demonstrated |
|---|---|---|
| 01 | `examples/nirqotui/01_utf_roundtrip` | UTF-8/UTF-16 round trip and distinct byte/code-point/grapheme/width metrics |
| 02 | `examples/nirqotui/02_surrogate_pair` | UTF-16 surrogate-pair decode/encode and malformed/truncated surrogate errors |
| 03 | `examples/nirqotui/03_grapheme_segmentation` | Combining marks, emoji ZWJ family, regional indicators, safe grapheme slicing and boundary query |
| 04 | `examples/nirqotui/04_display_width` | Display-column width for combining, CJK, emoji, VS16, RI flags, skin-tone modifiers and ZWJ clusters |
| 05 | `examples/nirqotui/05_ffi_read_console_input_w` | Real `WriteConsoleInputW`/`ReadConsoleInputW` UTF-16 key event on a private console; `INPUT_RECORD` layout |
| 06 | `examples/nirqotui/06_ffi_write_console_w` | Real `WriteConsoleW` with surrogate-pair text and `GetConsoleScreenBufferInfo` layout |
| 07 | `examples/nirqotui/07_ffi_callback_lifetime` | `SetConsoleCtrlHandler` callback registration, private-console control event delivery, lifetime/unregistration |
| 08 | `examples/nirqotui/08_deadline_calculations` | Monotonic nanosecond deadlines, saturation, remaining/expired arithmetic and `sleep_us` |
| 09 | `examples/nirqotui/09_timeout_wait` | Timeout-aware native event wait, deadline wait, invalid handle and timeout overflow codes |
| 10 | `examples/nirqotui/10_resource_cleanup` | RAII native handle ownership, `Drop` cleanup on normal/early/error paths, transfer, repeated close, handle-count leak check |

Run an example directly:

```sh
./build/msvc-dev/bin/nirqoba.exe run examples/nirqotui/01_utf_roundtrip/main.nrqba
```

Run all probe fixtures through the integration runner:

```sh
python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe \
  --configuration RelWithDebInfo --filter 'nirqotui_'
```

Console probes 05/06/07 detach from the parent console and allocate a private
console, restoring captured stdout/stderr handles around `AllocConsole`. This
keeps control-event generation isolated to the probe process. The
`input_console_raw` fixture (`03_console_raw`) and probe 05 discard pending
console input with `FlushConsoleInputBuffer` before injecting synthetic
records, because a newly allocated console can already contain a
`WINDOW_BUFFER_SIZE_EVENT` from console-host initialization. They are
Windows-only fixtures (`platforms: ["win32"]`) and declare
`requires_console`. The runner probes `AllocConsole` + `CONIN$` in a throwaway
child and skips these fixtures on hosts that cannot allocate a private console.
A skip is reported as skipped, never as a pass.

## 3. Recommended integration patterns

### Text and layout

- Store text as strict UTF-8; validate incoming bytes with `unicode.utf8_valid`
  before decoding.
- Compute layout columns with `unicode.display_width` / `grapheme_info.width`,
  never with `codepoint_count` or byte length.
- Iterate clusters with `grapheme_boundary`/`grapheme_next` and cut text only
  through `slice_graphemes` or on known cluster boundaries.
- Keep grapheme/width data independent from drawing; NirqoTUI's cell buffer
  should store already segmented clusters or offsets and track each cluster's
  display width.

### Output

- Compose one complete frame in memory and issue one `io.write_stdout(frame)`
  call so bytes are contiguous under the stream lock.
- Alternatively use `WriteConsoleW` via FFI for a Windows console and convert
  text with `unicode.utf8_to_utf16`; this avoids code-page issues for Unicode
  output, at the cost of handling UTF-16 buffer lifetimes yourself.
- Do not mix CRT `printf`-style output with Nirqoba output. Legacy
  `Terminal` ANSI helpers now share `io.write_stdout`, but NirqoTUI should own
  its own SGR serializer and frame writer.
- Check the boolean result of `io.write_stdout`; false indicates a failed or
  partial write was not completed.

### Input and timing

- For new code, use `import input;` (`docs/stdlib/input.md`) instead of raw
  `ReadConsoleInputW`: `Source.open_console()` decodes Windows console records
  into typed events, `Source.open_terminal()` parses fed UTF-8/VT bytes, and
  `Source.open_window()` decodes forwarded Win32 messages. Legacy
  `Terminal.poll_key` remains available and lossy for non-ASCII text.
- Drain events once per frame with `read_into` into a fixed caller-owned
  `Event[N]` buffer (no per-event allocation) and route by `event.kind`. Check
  `sequence` gaps against `overflow_count()`: the queue holds 1024 events and
  drops the newest when full, so a framework that stalls can see gaps.
- Treat `EVENT_KEY_DOWN`/`EVENT_KEY_UP` and `EVENT_TEXT` as separate streams:
  decide in the framework whether text is routed to the focused widget.
  Console repeat records set `FLAG_REPEAT` and `repeat_count` rather than
  expanding into copies.
- On Windows, call `enable_raw()` on a console source when the session needs
  raw input; it is idempotent, rejects non-console sources, and `Drop`/destroy
  restores the saved mode (also on runtime shutdown). It does not touch output
  mode, code page, cursor or alternate screen.
- For windowed applications, forward messages from your own `WndProc` to
  `window_feed` and keep the message pump, mouse capture and window creation in
  the application/framework. The decoder clears tracked modifiers on focus loss
  and converts wheel coordinates with `ScreenToClient` when an `HWND` is given.
- Terminal mouse coordinates are already 0-based cells (SGR parameters minus
  1; legacy X10 bytes offset by 32 then minus 1); window mouse coordinates are
  client-relative and console coordinates are buffer cells. Map them to your
  own logical coordinates in the framework.
- `EVENT_PASTE` is reserved for a future bracketed-paste implementation; the
  current parser ignores the paste markers, so pasted text arrives as ordinary
  events.
- If you keep your own low-level Win32 read loop instead, `ReadConsoleInputW`
  via FFI into a full record layout remains available; handle `KEY_EVENT`,
  `WINDOW_BUFFER_SIZE_EVENT`, `MOUSE_EVENT` and focus records in your own
  queue. Filter key-up and expand `repeat_count` in NirqoTUI.
- Use `time.monotonic_ns` and `time.deadline_after_*` for frame deadlines.
- Wait with `time.wait_handle_until(input_handle, deadline)` or combine a
  native input handle and signal/cancel event; on timeout, render the next
  frame as scheduled. Use `time.sleep_us` for short frame pacing and keep the
  final compensation policy in the framework.
- `1.147-beta` adds runtime `event.*` and `timer.*` builtins (Windows x64
  validated) plus cancellation-aware waits. A framework may use these as
  primitives, but they do not implement an application/TUI event loop, input
  queue or frame scheduler; `event.wait_all` has no cancel parameter, so use a
  cancel-aware wait-any or bounded slices where cancellation is required.
  Monitor waits are blocking OS-thread waits, not coroutine suspension points;
  keep framework-owned loops and dispatch policy in NirqoTUI.
- Never use wall-clock `now_unix_*` for elapsed time or deadlines.

### Cleanup and session guard

- Wrap the terminal session in a NirqoTUI-owned guard class with `Drop`.
  Save original input/output modes, output code page (if changed), cursor
  visibility, SGR state and alternate-screen state before modifying them.
- Use `Terminal` only if its legacy Windows API meets the need; its `Drop`
  restores console modes when raw mode is active. For full restoration, use
  explicit FFI calls in the framework guard and restore in reverse order.
- Register a stateless control handler via FFI while the session is active,
  and unregister it before releasing session state. Because Nirqoba currently
  has no mutable module-level callback context, store state in OS-provided
  slots or plan a small runtime/FFI helper in a future milestone.
  `1.147-beta`'s explicit `ptr void` contexts (`future.then_ctx`/`then_owned`,
  `cancel.on_cancel_ctx`/`on_cancel_owned`) apply to those runtime
  registrations, not to arbitrary raw Win32 callbacks such as
  `SetConsoleCtrlHandler`; owned contexts are released exactly once by the
  runtime, borrowed contexts must outlive the registration or clear call.
- Cleanup is guaranteed on normal scope exit, early return and propagated
  error/Result return. It is not guaranteed after panic/abort, `system.exit`,
  forced process termination or OS crash; document and minimize that risk in
  the framework.

## 4. Deferred work and known gaps

- **POSIX terminal backend:** no `termios`/`ioctl` backend in `1.143-beta`;
  Linux terminal capability remains off by default. Requirements and exact VM
  validation commands are recorded in `TODO_FOR_LINUX.md`. `1.167-beta` adds a
  source-level POSIX input backend (`runtime/src/input_linux.cpp`) for
  `TERMINAL`/`CONSOLE` (raw `termios` on stdin, parsed by the portable VT
  parser), with native Linux validation deferred; `WINDOW` is Win32-only and
  reports `ERR_UNSUPPORTED` on Linux.
- **Bracketed paste:** `EVENT_PASTE` is reserved; paste markers are currently
  ignored and pasted text arrives as ordinary key/text events.
- **Language gaps recorded in `docs/TODO.md`:** C `union` declarations,
  C bitfields, pointer-to-integer casts (handles stay opaque pointers), and
  mutable callback context/global state for callbacks.
- **Legacy `std/terminal` limits:** `poll_key` remains `ReadConsoleInputA`/
  single-`char` for backward compatibility; it does not parse resize, mouse,
  focus or paste; `Terminal` does not set CP65001. NirqoTUI's own backend should
  use `ReadConsoleInputW`/`WriteConsoleW` and its own input/style/session
  layers.
- **Unicode scope:** no normalization, case folding, bidi, line breaking or
  locale tailoring; width uses Unicode 15.1 terminal-column data and cannot
  account for per-terminal font/ambiguous-width settings.
