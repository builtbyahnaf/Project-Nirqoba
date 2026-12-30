# Terminal Capability Contracts

**Status:** reviewed and hardened in `1.143-beta`. Windows x64 is validated;
the POSIX terminal backend is explicitly **not implemented** in this milestone
and Linux terminal support is **not available** by default.

## 1. Three separate concepts

1. **OS identity** (`target_os()`, `platform.is_windows()`, `platform.is_linux()`)
   says which operating system the compilation target uses. It does not grant
   terminal APIs.
2. **Compile-time capability contract** (`has_capability("terminal")`,
   `platform.supports_terminal()`, `@cfg(capability("terminal"))`) says whether
   the selected target/capability configuration includes the module's
   declarations. The default Windows target advertises `terminal`; the default
   Linux target does not. `--capability=-terminal` hides it on Windows;
   `--capability=+terminal` opts in for a target where it is not default.
3. **Runtime terminal availability** is whether the process's standard handles
   are attached to a live console at run time. `Terminal.is_tty()` checks this
   on Windows. A compile-time capability can be true for a Windows build while
   `is_tty()` is false when stdout/stdin are redirected (for example in tests
   or pipes).

Never infer runtime availability from capability presence, and never treat
successful cross-target compilation as proof that a platform terminal backend
exists.

## 2. `lib/std/terminal.nrqba` contract

- The module is a **Windows Console backend** guarded by
  `@cfg(capability("terminal"))`. On a target without the capability the module
  resolves as an empty module and its declarations/imports are not compiled.
  On Linux, `--capability=+terminal` would include the declarations but the
  Win32 imports are not available; it is an explicit opt-in, not supported
  Linux terminal functionality.
- Existing public API is preserved: `Terminal.new`, `is_tty`,
  `is_raw_mode`, `enable_raw_mode`, `disable_raw_mode`, `flush`, `write_ansi`,
  `clear_screen`, `move_cursor`, `set_fg_rgb`, `set_bg_rgb`, `reset_style`,
  `hide_cursor`, `show_cursor`, `poll_key`, and `KeyEvent` accessors.
- Unsupported/excluded declarations are diagnosed by the existing `@cfg`
  machinery (`NRQ2017` when using a declaration excluded for the selected
  target; capability/import errors as documented in the capability model).
  Runtime non-console use reports `is_tty() == false` and safe failures rather
  than pretending a terminal exists.

## 3. Audit findings status against the current checkout

The historical `1.1-stable` audit in `docs/TODO.md` is preserved. Current
status:

| Finding | Current `1.143-beta` status |
|---|---|
| **C1** Loose input via `ReadConsoleInputA`, single `char`, no surrogate pairs | **Legacy API unchanged for backward compatibility**. `poll_key` still uses `ReadConsoleInputA` and is documented as lossy for non-ASCII text. New integrations use FFI `ReadConsoleInputW` + `std/unicode` (probe 05 demonstrates UTF-16 key events). NirqoTUI owns its input queue and UTF-16/surrogate handling. |
| **C2** Resize events discarded | **Framework responsibility**; `poll_key` legacy API unchanged. NirqoTUI reads records itself and/or queries `GetConsoleScreenBufferInfo` via FFI (probe 06 verifies the struct layout/call). |
| **C3** Key-up/repeat/no blocking timeout | **Improved core timing**: `sleep_us`, monotonic deadlines and timeout-aware handle waits are now available (probes 08/09). Legacy `poll_key` stays non-blocking/backward compatible; NirqoTUI owns event-loop filtering/repeat expansion and `WaitForSingleObject` integration. |
| **C4** No safe restore/rollback/Drop | **Fixed for `Terminal`**: partial raw-mode rollback on failure, idempotent enable/disable, and `Drop` restores original input/output modes on normal/early/error exits. NirqoTUI still owns full session restoration (cursor, alternate screen, code page, control handler). |
| **C5** Output code page never set | **Not changed in legacy stdlib** to avoid altering existing applications' console state; NirqoTUI should use `WriteConsoleW` via FFI (probe 06 verified) or set/save/restore CP65001 in its session guard. |
| **H1** CRT `printf` vs `io.write_stdout` ordering | **Fixed**: `Terminal` ANSI helpers now build strings and write through `io.write_stdout`, the same runtime lock/complete-write path as `print`. `flush()` is a compatibility no-op; no CRT buffer exists. New fixture `std_terminal_output_ordering` verifies exact byte order. |
| **H2** Truecolor-only style, no fallback/attrs/alt-screen | **Framework responsibility**; no ANSI/style serializer was added to stdlib. NirqoTUI owns its style model and SGR serialization. |
| **H3** `sleep_ms` coarse | **Improved foundation**: `sleep_us` uses high-resolution waitable timers when available and deadlines are monotonic; no exact sleep or 60 FPS claim is made. NirqoTUI owns frame pacing/spin compensation. |
| **H4** Windows-only backend | **Unchanged by design**: no POSIX backend in this milestone. Capability default excludes Linux; Linux work is recorded in `TODO_FOR_LINUX.md`. |
| **H5** No grapheme/width support | **Fixed as reusable foundations**: `std/unicode` provides Unicode 15.1 grapheme segmentation, East Asian width, combining/emoji/ZWJ/RI handling and safe slicing, validated against the official 1187-case fixture. Rendering remains NirqoTUI's job. |
| **M1** No mouse/focus/paste parser | **Framework responsibility**; NirqoTUI owns input parsing and enabling mouse/focus/paste modes. |

## 4. Output ordering and buffering contract

- `io.write_stdout` and `io.write_stderr` write exact UTF-8 bytes through a
  runtime complete-write loop with one mutex per stream. No user-space buffer
  exists.
- `print`/`nrq_print_*` share the stdout lock and direct handle path, so mixing
  `print` with `io.write_stdout` does not reorder calls from one thread.
- `Terminal` ANSI helpers use the same `io.write_stdout` path. Batch/frames
  should be composed in one string and emitted with one `io.write_stdout` call
  (or one `WriteConsoleW` call via FFI) to keep frame bytes contiguous.
- `Terminal.flush()` remains in the API for compatibility but performs no
  flush; successful `io.write_stdout` has already handed all bytes to the OS.
  The OS/console may still have its own buffering.

## 5. What Nirqoba does not implement here

- No POSIX `termios`/`ioctl` backend, no Unix signal/session restore logic.
- No alternate screen, synchronized output (`?2026h/l`), color-depth fallback,
  256/16-color downgrade, cursor-shape/title helpers, mouse/focus/paste parser,
  or widget/cell-buffer/layout/rendering engine.
- No NirqoTUI Win32 wrapper inside core stdlib; NirqoTUI uses documented FFI
  and these foundations directly.

NirqoTUI owns its terminal backend, input processing, output serialization,
frame pacing, alternate-screen handling, and session management. See
`docs/runtime/nirqotui-integration.md` for integration guidance and `TODO_FOR_LINUX.md`
for the deferred POSIX backend requirements.

## 6. `1.167-beta` native input layer

`1.167-beta` adds core input primitives (`lib/std/input.nrqba`, runtime
`runtime/include/nirqoba/runtime/input.h`) that supersede the earlier boundary
where every parser was left to the framework. Sections 3 and 5 above remain the
`1.143-beta` baseline; this section records what core now supplies and what
stays with NirqoTUI.

- **Terminal input interpretation now lives in core** for the documented
  sequence families: UTF-8 text with deterministic U+FFFD recovery, arrow and
  editing keys, F1-F20, xterm modifier parameters, SS3 F1-F4, Kitty CSI-u
  press/repeat/release, focus reports, `CSI 8;rows;cols t` resize reports, SGR
  mouse and legacy X10 mouse (press, release, drag/motion, wheel, X1/X2 and
  modifiers). Unknown well-formed CSI, private-prefix CSI, OSC and DCS are
  ignored; malformed input increments `malformed_count()` without poisoning the
  source. Details are in `docs/stdlib/input.md`.
- **Console input** gains a native Windows source (`Source.open_console()`):
  `ReadConsoleInputW` records decode to the same typed events (key down/up,
  repeat count and flag, Unicode text, mouse, resize, focus), replacing the
  lossy `ReadConsoleInputA` single-char path for new integrations. The legacy
  `std/terminal` `poll_key` is unchanged for backward compatibility.
- **Console raw mode** is available on console sources: save-once, idempotent
  enable/restore and automatic restore on destroy or runtime shutdown. It still
  changes only input buffering, not the output code page, cursor, alternate
  screen or window title.
- **Window messages** can be forwarded to `window_feed` for key, text, repeat,
  mouse, wheel, resize, focus and close decoding without core creating a window
  or owning the message pump.
- **Still NirqoTUI's responsibility:** enabling terminal reporting modes
  (mouse and focus reports, bracketed paste) through output sequences, routing
  and filtering of the event stream, widget interaction and focus state, text
  editing, layout and rendering, frame pacing, style/SGR serialization, the
  cursor/alternate-screen/code-page session guard, bracketed-paste
  interpretation (`EVENT_PASTE` is reserved and not yet emitted), mapping
  core mouse cell coordinates to its own logical coordinates and any polling
  loop that reads bytes or messages from the OS and feeds them in.
- **Platform status:** Windows x64 validated; the Linux terminal/console backend
  is source-level only with native validation deferred (`TODO_FOR_LINUX.md`);
  `WINDOW` is Win32-only and reports `ERR_UNSUPPORTED` elsewhere; macOS is not
  supported. The `1.143-beta` legacy `std/terminal` capability contract above
  is unchanged.
