# NirqoTUI integration probes

Ten minimal Nirqoba probes demonstrating the `1.143-beta` foundations that the
separate NirqoTUI project will consume. These are interoperability examples,
not an implementation of NirqoTUI.

| Probe | Demonstrates |
|---|---|
| `01_utf_roundtrip` | UTF-8/UTF-16 conversion and distinct byte/code-point/grapheme/width metrics |
| `02_surrogate_pair` | UTF-16 surrogate-pair encode/decode and malformed/truncated errors |
| `03_grapheme_segmentation` | Combining marks, emoji ZWJ, regional indicators, boundaries and grapheme-safe slicing |
| `04_display_width` | CJK/emoji/combining/VS16/modifier/ZWJ display widths |
| `05_ffi_read_console_input_w` | Real `ReadConsoleInputW`/`WriteConsoleInputW` UTF-16 key event and `INPUT_RECORD` layout |
| `06_ffi_write_console_w` | Real `WriteConsoleW` UTF-16 output and `GetConsoleScreenBufferInfo` layout |
| `07_ffi_callback_lifetime` | `SetConsoleCtrlHandler` registration, private-console event delivery and unregistration |
| `08_deadline_calculations` | Monotonic nanosecond deadline arithmetic, saturation and sleep |
| `09_timeout_wait` | Timeout-aware native event wait and deadline wait |
| `10_resource_cleanup` | Native handle owner with `Drop`, early/error paths, transfer, repeated close and handle-count check |

## Run

```sh
nirqoba run examples/nirqotui/01_utf_roundtrip/main.nrqba
```

On Windows x64 the console probes (05, 06, 07) detach from the parent console
and allocate a private console so test output stays captured and generated
control events cannot reach the parent shell. They are validated only on
Windows x64 in this milestone.

The matching integration fixtures live under
`tests/integration/positive/nirqotui_*` and reuse these source files. See
`docs/nirqotui-integration.md` for integration guidance and
`docs/TODO_FOR_LINUX.md` for deferred POSIX backend work.
