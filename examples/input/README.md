# Native Input Examples

These examples use `import input;` (`lib/std/input.nrqba`), the typed wrapper
around the native input runtime in `runtime/include/nirqoba/runtime/input.h`.
They are deterministic: each one either feeds the portable terminal parser or
injects native records.

Run one with:

```powershell
nirqoba run examples/input/01_terminal_keyboard/main.nrqba --module-path lib/std
```

| Example | Source kind | What it shows |
|---|---|---|
| `01_terminal_keyboard` | `TERMINAL` (portable) | Lossless UTF-8 text, split escape sequences, arrow/function keys, Ctrl/Shift modifiers, Kitty CSI-u press/repeat/release and `flush()`. |
| `02_terminal_mouse_focus_resize` | `TERMINAL` (portable) | SGR mouse press/drag/release, wheel and extra buttons, modifiers, focus gained/lost, resize report, ignored private CSI and malformed counting. |
| `03_console_raw` | `CONSOLE` (Windows only) | Opens a private console, toggles raw mode and restores it, injects `KEY_EVENT`/`FOCUS_EVENT`/`WINDOW_BUFFER_SIZE_EVENT` records with `WriteConsoleInputW`, and checks that destroying a raw source restores the saved console mode. |
| `04_window_messages` | `WINDOW` (Windows only) | Forwards Win32 messages to `window_feed`: key down/up/repeat, `WM_CHAR` text, modifier tracking and focus-loss reset, mouse buttons/wheel, resize and close. No real window or HWND is required. |
| `05_framework_event_loop` | `TERMINAL` (portable) | The boundary a framework builds on: bounded `read_into` batches into caller-owned storage, overflow drop counts and sequence gaps, routing by event kind, error reporting and cleanup. |

Integration fixtures under `tests/integration/positive/input_*` pin the expected
outputs of these examples (and a few additional edge cases). On non-Windows
hosts, `03_console_raw` and `04_window_messages` are Windows-only probes; Linux
terminal input support is source-level only and native Linux validation is
deferred in `TODO_FOR_LINUX.md`.
