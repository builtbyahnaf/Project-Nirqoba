# Native Input Foundations (`import input;`)

`1.167-beta` adds native keyboard, pointer, terminal and window input
primitives to the core runtime and standard library. The module is
`lib/std/input.nrqba`; the native ABI is
`runtime/include/nirqoba/runtime/input.h` (implemented in
`runtime/src/input_common.cpp`, `input_terminal.cpp`,
`input_console_windows.cpp`, `input_window_windows.cpp` and
`input_linux.cpp`).

Core owns the native sources, event types, terminal byte-stream
interpretation, Win32 console/window decoding, Unicode handling, timing and
resource lifecycle. A UI framework such as NirqoTUI owns its own event queue,
routing, widget interaction, focus management, layout and frame processing.
The runtime does not create windows, render frames, manage widgets or own
application focus state.

## 1. Sources

A `Source` is one of three kinds:

| Kind | Constant | What it is | Windows x64 | Linux | macOS |
|---|---|---|---|---|---|
| Terminal | `SOURCE_TERMINAL` (1) | Portable, caller-fed UTF-8/VT byte stream decoded by the runtime parser. Never blocks. | Validated | Source-level only; native validation deferred | Not supported |
| Console | `SOURCE_CONSOLE` (2) | Process console input. Windows reads native `ReadConsoleInputW` records. Linux reads raw TTY stdin through the same VT parser. | Validated | Source-level only; native validation deferred | Not supported |
| Window | `SOURCE_WINDOW` (3) | Feed-driven Win32 window-message decoder. The application keeps its own window procedure and message pump and forwards messages to `window_feed`. | Validated | Returns `ERR_UNSUPPORTED` | Not supported |

`Source.open_terminal()`, `Source.open_console()`, `Source.open_window()` and
`Source.create(kind)` return an invalid wrapper (`valid() == false`) on
failure. The reason is available from `last_error()`:

- `ERR_NOT_CONSOLE` (-3): the process has no live console/TTY on standard
  input (`open_console`).
- `ERR_UNSUPPORTED` (-2): the source kind is not available on this platform
  (`open_window` on non-Windows).
- `ERR_IO` (-4): allocation or native initialization failed.
- `ERR_INVALID` (-1): unknown source kind.

Linux is source-level only in this release. The POSIX backend
(`input_linux.cpp`) compiles on Linux hosts but has not been built or executed
natively; see `TODO_FOR_LINUX.md` for the deferred checklist. macOS is out of
scope and has no backend.

## 2. Typed events

Every source produces the same `@repr(C) struct Event` value type, mirrored
field-for-field by `nrq_input_event` in `runtime/include/nirqoba/runtime/input.h`
(80 bytes, 8-byte aligned, `static_assert`-checked in C++ and `sizeof(Event)`
checked by the benchmark and unit tests):

| Field | Type | Meaning |
|---|---|---|
| `kind` | `int32` | `EVENT_*` kind |
| `source_kind` | `int32` | `SOURCE_*` that produced the event |
| `modifiers` | `uint32` | `MOD_*` bits active for the event |
| `flags` | `uint32` | `FLAG_REPEAT` for repeated key input |
| `key_code` | `int32` | Canonical key code (`KEY_*`) for key events, else 0 |
| `scan_code` | `int32` | Native scan code when the platform reports one, else 0 |
| `repeat_count` | `int32` | Native repeat count for console key/text events (>= 1); 1 elsewhere |
| `button` | `int32` | `BUTTON_*` for mouse button/wheel/drag events |
| `codepoint` | `uint32` | Unicode scalar for `EVENT_TEXT` |
| `x`, `y` | `int32` | Client coordinates (`WINDOW`), console cell coordinates (`CONSOLE`), or 0-based terminal cell coordinates |
| `wheel_x`, `wheel_y` | `int32` | Signed wheel detents (one notch = 1) |
| `width`, `height` | `int32` | New size for `EVENT_RESIZE` |
| `reserved` | `int32` | Always 0 |
| `timestamp_ns` | `int64` | Monotonic nanoseconds when the runtime processed the event |
| `sequence` | `uint64` | Per-source sequence starting at 1; gaps mean dropped events |

Event kinds:

| Constant | Value | Emitted for |
|---|---|---|
| `EVENT_NONE` | 0 | Empty/placeholder event from `zero_event()` or a timed-out/empty read |
| `EVENT_KEY_DOWN` | 1 | Key press or repeat |
| `EVENT_KEY_UP` | 2 | Key release (Windows records, window messages, Kitty CSI-u release) |
| `EVENT_TEXT` | 3 | One Unicode scalar of text input, kept separate from key events |
| `EVENT_MOUSE_MOVE` | 4 | Pointer movement; `button` is the held/dragged button when known |
| `EVENT_MOUSE_DOWN` | 5 | Button press |
| `EVENT_MOUSE_UP` | 6 | Button release |
| `EVENT_MOUSE_WHEEL` | 7 | Vertical (`wheel_y`) or horizontal (`wheel_x`) wheel detent |
| `EVENT_RESIZE` | 8 | Terminal/console/window size change in `width`/`height` |
| `EVENT_FOCUS_GAINED` | 9 | Focus gained |
| `EVENT_FOCUS_LOST` | 10 | Focus lost |
| `EVENT_CLOSE` | 11 | Window close request (`WM_CLOSE`) |
| `EVENT_PASTE` | 12 | Reserved; no backend emits it in this release |

`EVENT_PASTE` is a stable constant in the ABI and stdlib, but bracketed paste
is not parsed yet. In a terminal, the bracketed-paste markers (`CSI 200~` and
`CSI 201~`) are well-formed unknown CSI sequences and are ignored; pasted text
is delivered as ordinary key/text events. A framework that wants paste
semantics must implement them on top of the delivered events.

Key codes are canonical and platform-independent:

- Printable ASCII keys use their uppercase value (`A`-`Z` = 65-90, `0`-`9`,
  punctuation, space = 32). Letters are uppercased regardless of Shift or
  Caps Lock; Shift state is in `modifiers`.
- Special keys use codes above the Unicode range so they can never collide
  with a text scalar: `KEY_ENTER` (`0x110000`) through `KEY_MENU`
  (`0x11002F`), covering Enter, Escape, Backspace, Tab, Insert, Delete, Home,
  End, PageUp, PageDown, the four arrows, F1-F24, Shift, Control, Alt, Meta,
  CapsLock, NumLock, ScrollLock, PrintScreen, Pause and Menu.
- Non-ASCII printable keys reported through Kitty CSI-u use their Unicode
  scalar; anything unmappable is `KEY_UNKNOWN` (0).

Modifiers (`MOD_*`): `SHIFT 0x1`, `CTRL 0x2`, `ALT 0x4`, `META 0x8`,
`CAPS_LOCK 0x10`, `NUM_LOCK 0x20`, `SCROLL_LOCK 0x40`. Lock bits are reported
where the native record supplies them (Win32 console key records); the
terminal parser only knows the modifiers encoded in a sequence.

Buttons are 1-based with 0 meaning none: `BUTTON_NONE 0`, `LEFT 1`, `RIGHT 2`,
`MIDDLE 3`, `X1 4`, `X2 5`.

### Ownership and lifetime

Events are plain values copied out of the runtime queue. The caller owns the
copy; no pointer into runtime memory escapes. `next(timeout_ms)` returns an
`EVENT_NONE` placeholder on timeout, empty queue or error. `read_into` writes
into caller-owned storage, so steady-state event flow performs no per-event
heap allocation. `zero_event()` returns the all-zero placeholder.

## 3. Source API

| Member | Behavior |
|---|---|
| `Source.create(kind)`, `open_terminal()`, `open_console()`, `open_window()` | Construct a source; invalid wrapper on failure |
| `valid()` | True while this wrapper holds a live runtime source |
| `kind()` | `SOURCE_*` (`int32`), or a negative error for an invalid source |
| `is_tty()` | True when attached to an interactive terminal/console |
| `enable_raw()`, `restore_raw()`, `is_raw()` | Console raw mode; see section 6 |
| `wait(timeout_ms)` | `1` ready, `0` timeout, negative error. `-1` waits without a deadline; other negative values are `ERR_INVALID`. Feed-driven sources never block |
| `next(timeout_ms)` | Reads one event, or returns `zero_event()` |
| `read_into(&buffer[0], capacity, timeout_ms)` | Reads up to `capacity` events in sequence order into caller-owned storage; returns the count read, `0` on timeout/empty, or a negative error |
| `feed(string)`, `feed_bytes(ptr byte, int length)` | TERMINAL only: feed bytes into the incremental parser; returns events generated (some may be dropped if the queue is full) or a negative error |
| `flush()` | TERMINAL only: resolves a dangling escape or incomplete sequence at an idle boundary |
| `window_feed(hwnd, msg, wparam, lparam)` | WINDOW only: decode one Win32 message; returns events generated or a negative error |
| `overflow_count()` | Events dropped because the bounded queue was full; `-1` for an invalid source |
| `malformed_count()` | Malformed terminal sequences or UTF-8 sequences observed; `-1` for an invalid source |
| `last_sequence()` | Sequence number most recently assigned to a generated event (0 if none or invalid) |
| `destroy()` | Release eagerly; safe to call repeatedly |
| `Drop` | Calls the same release on scope exit |

Module helpers: `live_count()`, `last_error()`, `is_event(event)`,
`event_kind_name(kind)`, `source_kind_name(kind)`, `error_name(code)`.

Language note: the status-returning members use `int`, matching `OK`,
`TIMEOUT` and `ERR_*`. `kind()` returns `int32` to match `SOURCE_*`, and
`Source.create` takes `int32`, so integer literals passed to it need a cast
(`Source.create(99 as int32)`).

## 4. Error model

Errors are negative status codes returned from the failing call and recorded
per thread:

| Code | Value | Name (`error_name`) |
|---|---|---|
| `OK` | 0 | `ok` |
| `TIMEOUT` | 1 | `timeout` |
| `ERR_INVALID` | -1 | `invalid` |
| `ERR_UNSUPPORTED` | -2 | `unsupported` |
| `ERR_NOT_CONSOLE` | -3 | `not_console` |
| `ERR_IO` | -4 | `io` |

`last_error()` returns the negative status of the last failing input call on
the calling thread and is reset to `OK` at the start of every public runtime
call, so it always describes the most recent call. Failures never panic or
abort. A failed call leaves the source usable: argument validation (for
example a negative timeout other than -1, a null destination with positive
capacity, or an unknown kind) does not poison later calls. Stale or malformed
handles are rejected with `ERR_INVALID` rather than dereferenced, including
handles used after `destroy()` (the wrapper nulls its handle, so subsequent
member calls see an invalid handle).

## 5. Queueing, ordering, overflow, and concurrency

- Each source owns a fixed ring of `QUEUE_CAPACITY` = 1024 events (81,920
  bytes for the 80-byte event). The ring is allocated once when the source is
  created and reused; reads and writes copy events out of or into it.
- Events from one source are queued and read in generation order. `sequence`
  starts at 1 per source and increases by one per generated event.
- When the queue is full the **newest** event is dropped (`overflow_count()`
  increases) and the sequence number still advances. A consumer that compares
  consecutive `sequence` values sees a gap covering exactly the dropped
  events, and `last_sequence()` reports the highest assigned number.
- `read_into` copies up to `capacity` events and removes them from the queue.
  `capacity == 0` is a valid no-op returning 0. The destination must be
  non-null when capacity is positive.
- Feed-driven sources (`TERMINAL`, `WINDOW`) never block: `wait` reports ready
  when events are queued and times out immediately otherwise, even for
  `timeout_ms == -1`, and `read_into` with a positive timeout returns
  immediately when the queue is empty. This is the unavoidable polling
  boundary for feed-driven input: the caller's own loop reads bytes or
  messages from the OS and feeds them in.
- For a `CONSOLE` source on Windows, `wait` and `read_into` block on the
  console input handle until an event arrives or `timeout_ms` expires, then
  pump native records into the queue and return up to `capacity` events.
- Calls on one source are serialized by an internal mutex; the registry of
  live sources is mutex-protected. `last_error()` is thread-local.
- Destroying a source while another thread is blocked in a read on that same
  source is not supported. Let the reader observe an error/timeout, or stop
  feeding the source, before destroying it. `destroy()` / `Drop` is idempotent.
- Console raw mode is restored when a source that enabled it is destroyed or
  when the runtime shuts down.

## 6. Console raw mode (Windows)

`enable_raw()` on a `CONSOLE` source saves the original console input mode
once and switches the input buffer to raw input. It is idempotent. `restore_raw()`
restores the saved mode; calling it without a previous enable is a no-op.
`is_raw()` reports whether this source currently has raw mode enabled.

- Only `CONSOLE` sources support raw mode. On a `TERMINAL` or `WINDOW` source
  `enable_raw()` and `restore_raw()` return `ERR_INVALID` and leave the source
  usable.
- Destroying a source while raw mode is enabled restores the saved mode
  automatically, as does runtime shutdown. The integration fixture
  `input_console_raw` and the `03_console_raw` example verify line input is
  enabled again after destroying a raw source. They discard pending console
  startup records before injecting synthetic input, since a newly allocated
  console can already contain a `WINDOW_BUFFER_SIZE_EVENT` from console-host
  initialization. The fixture requires a private Win32 console and is skipped
  (not passed) by the test runner on hosts that cannot allocate one.
- Raw mode only changes input buffering: line input, echo input, processed
  input, insert mode, quick-edit mode and virtual-terminal input are disabled,
  and extended flags, mouse input and window input are enabled. It does not
  change the output code page, cursor state, alternate screen or window title.
  A framework session guard still owns those.

## 7. Terminal byte parser

`feed`/`feed_bytes` accept arbitrary byte splits: an incomplete UTF-8 sequence
or escape sequence stays pending across calls. The parser emits typed events
as sequences complete.

**UTF-8 text.** Printable Unicode scalars become `EVENT_TEXT` events with the
decoded `codepoint`. Plain text bytes do not produce key events (a terminal
byte stream does not identify key releases for ordinary typing). Invalid UTF-8
recovers deterministically:

- A bad continuation splits into `U+FFFD` (`65533`) for the offending byte
  plus the following bytes that can still start a valid sequence, for example
  `E2 28 A1` yields `U+FFFD`, `40`, `U+FFFD`.
- Overlong encodings, UTF-16 surrogates, values above `U+10FFFF` and stray
  continuation bytes each become `U+FFFD`.
- Each malformed sequence increments `malformed_count()`. Parser recovery
  continues with the next byte; input is never lost silently.

**Control bytes.**

| Byte | Event(s) |
|---|---|
| CR (`0x0D`), LF (`0x0A`) | `KEY_DOWN` `KEY_ENTER`, then `TEXT` codepoint 13 or 10 |
| Tab (`0x09`) | `KEY_DOWN` `KEY_TAB`, then `TEXT` codepoint 9 |
| Backspace (`0x08`), DEL (`0x7F`) | `KEY_DOWN` `KEY_BACKSPACE` only |
| Other C0 bytes | `TEXT` with that byte as the code point (for example Ctrl+C = 3) |
| Lone ESC (`0x1B`) | `KEY_DOWN` `KEY_ESCAPE` when `flush()` is called |

**Escape sequences.**

- CSI cursor and editing keys: `A/B/C/D` arrows, `H/F` Home/End,
  `P/Q/R/S` F1-F4, and `2~` Insert, `3~` Delete, `5~`/`6~` PageUp/PageDown,
  `7~`/`8~` Home/End, `11~`-`24~` F1-F12, `25~`, `26~`, `28~`, `29~`, `31~`,
  `32~`, `34~`, `35~` F13-F20.
- SS3 (`ESC O`): `A/B/C/D` arrows, `H/F` Home/End, `P/Q/R/S` F1-F4.
- xterm modifier parameters (`;mod`) are decoded to Shift/Alt/Ctrl/Meta bits
  using the standard `param - 1` bit layout.
- Kitty keyboard protocol `CSI codepoint[;modifiers[:event]] u`: press
  (event 1 or omitted) and repeat (event 2) emit `KEY_DOWN` (repeat carries
  `FLAG_REPEAT`) followed by `TEXT` for the code point; release (event 3)
  emits `KEY_UP` only. Codes 13, 27, 8/127 and 9 map to the corresponding
  special `KEY_*` codes.
- Focus reporting: `CSI I` → `EVENT_FOCUS_GAINED`, `CSI O` →
  `EVENT_FOCUS_LOST`.
- Resize report: `CSI 8;rows;cols t` → `EVENT_RESIZE` with `height = rows`
  and `width = cols`. Other `t` sequences and non-positive sizes increment
  `malformed_count()`.
- SGR mouse (`CSI < b;x;y M` press/motion, `m` release) and legacy X10 mouse
  (`CSI M Cb Cx Cy`): button bits map to Left/Middle/Right and X1/X2 (bit
  128); bit 32 is motion (`EVENT_MOUSE_MOVE` with the button, including drags);
  bit 64 is wheel (low 0/1 → `wheel_y` +1/-1, low 2/3 → `wheel_x` -1/+1);
  bits 4/8/16 are Shift/Alt/Ctrl. `x`/`y` are reported as 0-based terminal
  cells: SGR coordinate parameters are 1-based and the parser subtracts 1
  (non-positive SGR values clamp to 0); legacy X10 coordinate bytes are
  offset by 32 and then 1.
  Legacy X10 has no release button, so its release reports
  `EVENT_MOUSE_UP` with `BUTTON_NONE`.
- OSC and DCS strings are consumed and ignored until their terminator.
- CSI sequences with a private prefix (`?`, `>`, `=`, `<` markers such as
  `CSI ?25h` or `CSI >0c`) are ignored without incrementing `malformed_count()`;
  unknown but well-formed CSI sequences are ignored too.
- An unknown SS3 final, malformed CSI, overflowed CSI parameter list, invalid
  Kitty event code or non-numeric byte inside a CSI increment
  `malformed_count()` and abort or drop the sequence deterministically.

**`flush()`.** At an idle boundary (for example a short read timeout),
`flush()` resolves pending state: a lone ESC becomes `KEY_DOWN` `KEY_ESCAPE`;
other incomplete escape sequences are discarded and counted malformed; a
truncated UTF-8 sequence becomes `TEXT` `U+FFFD` and is counted malformed.
The return value is the number of events generated (queued or dropped).

If the queue is full while feeding, generated events are dropped and counted
as overflow exactly like native events; `feed` still returns the number of
events generated, not the number queued.

## 8. Windows console source

`Source.open_console()` requires the process standard input to be a live
console (`GetConsoleMode` succeeds); otherwise it fails with
`ERR_NOT_CONSOLE`. On success `is_tty()` is true.

Reads pump native `ReadConsoleInputW` records without a lossy ANSI round trip:

- `KEY_EVENT`: `bKeyDown` selects `KEY_DOWN`/`KEY_UP`; the virtual key maps to
  the canonical key code and the scan code, `wRepeatCount` fills
  `repeat_count`, and repeats set `FLAG_REPEAT`. Modifier state comes from
  `dwControlKeyState` (Shift, Ctrl, Alt, Caps Lock, Num Lock, Scroll Lock).
  When `UnicodeChar` is non-zero on a key-down, UTF-16 units are decoded into
  `EVENT_TEXT` events (surrogate pairs are combined across records). A repeat
  record produces one TEXT event carrying `repeat_count` and `FLAG_REPEAT`;
  the caller expands it if it wants per-character events.
- `MOUSE_EVENT`: button/motion/wheel state maps to the mouse event kinds and
  `BUTTON_*` with console buffer cell coordinates; drag/move events report
  the held button; wheel deltas are normalized to signed detents.
- `WINDOW_BUFFER_SIZE_EVENT`: `EVENT_RESIZE` with the new buffer width and
  height in cells.
- `FOCUS_EVENT`: `bSetFocus` selects `EVENT_FOCUS_GAINED`/`EVENT_FOCUS_LOST`.
- Other console records (menu events) are ignored.

Console input is created from the process's standard input handle rather than
allocating a new console, so an application hosting its own console (as the
`03_console_raw` example does for deterministic testing) can swap the standard
input handle before creating the source. Console sources are available only on
Windows in this release; the Linux console source is source-level only.

## 9. Windows window-message decoder

`Source.open_window()` creates a `WINDOW` source on Windows. Core never creates
a window or runs a message pump: the application owns its `WndProc` and pump
and forwards messages to `window_feed(hwnd, msg, wparam, lparam)`. Unrelated
messages are ignored and return 0 generated events.

| Messages | Decoded event |
|---|---|
| `WM_KEYDOWN`, `WM_SYSKEYDOWN` | `KEY_DOWN`; `lParam` bit 30 sets `FLAG_REPEAT`; scan code from bits 16-23; `WM_SYSKEYDOWN` adds `MOD_ALT` |
| `WM_KEYUP`, `WM_SYSKEYUP` | `KEY_UP` |
| `WM_CHAR` | `TEXT` from the UTF-16 unit (surrogate pairs combined across messages) |
| `WM_UNICHAR` | `TEXT` for a valid scalar other than `0xFFFF` |
| `WM_MOUSEMOVE` | `MOUSE_MOVE` in client coordinates; `button` is the held button from `wParam` (`MK_LBUTTON` etc.) |
| `WM_LBUTTONDOWN/UP`, `WM_RBUTTONDOWN/UP`, `WM_MBUTTONDOWN/UP`, `WM_XBUTTONDOWN/UP` | `MOUSE_DOWN`/`MOUSE_UP` for Left/Right/Middle/X1/X2 |
| `WM_MOUSEWHEEL`, `WM_MOUSEHWHEEL` | `MOUSE_WHEEL` with signed detents from the wheel delta; screen coordinates are converted with `ScreenToClient` when `hwnd` is non-null, otherwise the raw `lParam` coordinates are reported |
| `WM_SIZE` | `RESIZE` with width/height from the low/high 16-bit words of `lParam` |
| `WM_SETFOCUS` | `FOCUS_GAINED` |
| `WM_KILLFOCUS` | `FOCUS_LOST` and tracked modifiers are cleared so a key pressed after refocusing does not inherit stale Shift/Ctrl/Alt/Meta |
| `WM_CLOSE` | `CLOSE` |

Modifier tracking: key messages for Shift, Ctrl, Alt and the Windows keys
update the source's tracked modifier state (including left/right variants).
Mouse messages combine tracked modifiers with `MK_SHIFT`/`MK_CONTROL` from
`wParam`; Alt is only known from tracked key messages. Mouse coordinates are
window-relative client coordinates for button and move messages. The decoder
does not capture the mouse or synthesize enter/leave messages; the
application's window procedure keeps those responsibilities.

## 10. Linux source-level backend (validation deferred)

`runtime/src/input_linux.cpp` provides the POSIX implementation used when the
runtime is built for Linux:

- `TERMINAL`: the same portable parser as every other target.
- `CONSOLE`: standard input (`fd 0`) when `isatty(0)` succeeds; raw mode saves
  and restores `termios`, and bytes read from the descriptor are parsed by the
  portable VT parser (no `termios`-specific key decoding). Non-TTY stdin fails
  with `ERR_NOT_CONSOLE`.
- `WINDOW`: returns `ERR_UNSUPPORTED` (no emulation of Win32 windows).

This backend has not been compiled or validated natively on Linux in this
milestone. Its compilation and the deferred native checks are listed in
`TODO_FOR_LINUX.md`; do not treat Linux support as validated until those
checks pass.

## 11. Examples, fixtures, and benchmark

Examples in `examples/input/` (see `examples/input/README.md`):

1. `01_terminal_keyboard` — lossless text, split escapes, arrows/function
   keys, modifiers, Kitty press/repeat/release, `flush()`.
2. `02_terminal_mouse_focus_resize` — SGR mouse, wheel, extra buttons,
   modifiers, focus, resize, private CSI and malformed counting.
3. `03_console_raw` — Windows-only: private console, raw-mode toggle/restore,
   injected `KEY_EVENT`/`FOCUS_EVENT`/`WINDOW_BUFFER_SIZE_EVENT` records,
   restore on destroy.
4. `04_window_messages` — Windows-only: `window_feed` decoding for keys,
   repeat, text, modifier tracking with focus clear, mouse, wheel, resize and
   close.
5. `05_framework_event_loop` — batched `read_into` into caller-owned storage,
   overflow drop counts and sequence gaps, routing by kind, error reporting
   and cleanup.

Integration fixtures under `tests/integration/positive/input_*` pin the
outputs of these examples plus self-contained Unicode/error/cleanup cases.
The benchmark in `benchmarks/input/` measures parser throughput, batched
read throughput, single-event round trip, overflow cost, lifecycle cost and
window decoding, with results in `benchmarks/input/results.json`.

## 12. Known limits

- Feed-driven `TERMINAL`/`WINDOW` sources do not read the OS themselves; the
  caller must feed bytes/messages. They never block and are not interruptible
  waits.
- Bracket paste is not parsed; `EVENT_PASTE` is reserved.
- The terminal parser recognizes the sequence families listed above; it does
  not implement every terminal extension (for example modifyOtherKeys beyond
  xterm modifier parameters, SGR-Pixels, or terminal-specific proprietary
  reports). Unknown well-formed sequences are ignored; private CSI sequences
  are ignored by design.
- The terminal parser reports terminal mouse coordinates as 0-based cells
  (SGR parameters minus 1; legacy X10 coordinate bytes minus 33 after the
  32 offset); a framework maps those cells to its own widget/logical
  coordinates.
- The window decoder exposes Win32 messages only; there is no native X11,
  Wayland or macOS event source. Mouse capture, cursor shape, enter/leave and
  raw input devices remain the application's or a future milestone's job.
- Console raw mode only changes input mode; output code page, cursor,
  alternate screen and ANSI enabling stay with the framework session guard.
- Destroying a source while another thread blocks in a read on that source is
  not supported. Windows console reads are bounded by `timeout_ms`.
- One thread-local `last_error()` word is shared by all input calls on a
  thread; capture it immediately after the failing call.
- Native Linux validation and macOS support are deferred; see
  `TODO_FOR_LINUX.md` and `docs/TODO.md`.
