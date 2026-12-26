// Native input and I/O foundations for desktop and terminal applications.
//
// This C ABI is consumed by `lib/std/input.nrqba`. Event sources have one of
// three kinds:
//
//   TERMINAL  portable byte stream fed by the caller; a native VT sequence
//             parser turns bytes into typed events. No OS handle is used.
//   CONSOLE   the process console input (Win32 console records on Windows,
//             POSIX stdin bytes parsed by the terminal parser on Linux).
//   WINDOW    caller-fed Win32 window messages decoded by the runtime. The
//             application keeps its own window procedure and message pump.
//
// Every source owns a bounded ring queue (NRQ_INPUT_QUEUE_CAPACITY events).
// When the queue is full the newest event is dropped, `overflow_count`
// increases, and the sequence number still advances so consumers can observe
// the gap. Handles are opaque generation tokens: a destroyed or malformed
// handle is rejected with NRQ_INPUT_ERR_INVALID instead of being dereferenced.
//
// Errors are returned as negative status codes. `nrq_input_last_error()`
// returns the negative code of the last failing call on the calling thread
// (0 when the last call succeeded).
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// --- source kinds -----------------------------------------------------------
#define NRQ_INPUT_SOURCE_TERMINAL 1
#define NRQ_INPUT_SOURCE_CONSOLE 2
#define NRQ_INPUT_SOURCE_WINDOW 3

// --- status / error codes ---------------------------------------------------
#define NRQ_INPUT_OK 0
#define NRQ_INPUT_TIMEOUT 1
#define NRQ_INPUT_ERR_INVALID -1
#define NRQ_INPUT_ERR_UNSUPPORTED -2
#define NRQ_INPUT_ERR_NOT_CONSOLE -3
#define NRQ_INPUT_ERR_IO -4

// --- event kinds ------------------------------------------------------------
#define NRQ_INPUT_EVENT_NONE 0
#define NRQ_INPUT_EVENT_KEY_DOWN 1
#define NRQ_INPUT_EVENT_KEY_UP 2
#define NRQ_INPUT_EVENT_TEXT 3
#define NRQ_INPUT_EVENT_MOUSE_MOVE 4
#define NRQ_INPUT_EVENT_MOUSE_DOWN 5
#define NRQ_INPUT_EVENT_MOUSE_UP 6
#define NRQ_INPUT_EVENT_MOUSE_WHEEL 7
#define NRQ_INPUT_EVENT_RESIZE 8
#define NRQ_INPUT_EVENT_FOCUS_GAINED 9
#define NRQ_INPUT_EVENT_FOCUS_LOST 10
#define NRQ_INPUT_EVENT_CLOSE 11
#define NRQ_INPUT_EVENT_PASTE 12

// --- event flags ------------------------------------------------------------
#define NRQ_INPUT_FLAG_REPEAT 0x00000001u

// --- modifier bits ----------------------------------------------------------
#define NRQ_INPUT_MOD_SHIFT 0x00000001u
#define NRQ_INPUT_MOD_CTRL 0x00000002u
#define NRQ_INPUT_MOD_ALT 0x00000004u
#define NRQ_INPUT_MOD_META 0x00000008u
#define NRQ_INPUT_MOD_CAPS_LOCK 0x00000010u
#define NRQ_INPUT_MOD_NUM_LOCK 0x00000020u
#define NRQ_INPUT_MOD_SCROLL_LOCK 0x00000040u

// --- pointer buttons (1-based, 0 means no button) ---------------------------
#define NRQ_INPUT_BUTTON_NONE 0
#define NRQ_INPUT_BUTTON_LEFT 1
#define NRQ_INPUT_BUTTON_RIGHT 2
#define NRQ_INPUT_BUTTON_MIDDLE 3
#define NRQ_INPUT_BUTTON_X1 4
#define NRQ_INPUT_BUTTON_X2 5

// --- canonical key codes ----------------------------------------------------
// Printable keys use the uppercase ASCII value for letters (A-Z = 65..90),
// ASCII digits, punctuation and space (32). Special keys live above the
// Unicode range so they can never collide with a text code point.
#define NRQ_INPUT_KEY_UNKNOWN 0
#define NRQ_INPUT_KEY_ENTER 0x00110000
#define NRQ_INPUT_KEY_ESCAPE 0x00110001
#define NRQ_INPUT_KEY_BACKSPACE 0x00110002
#define NRQ_INPUT_KEY_TAB 0x00110003
#define NRQ_INPUT_KEY_INSERT 0x00110004
#define NRQ_INPUT_KEY_DELETE 0x00110005
#define NRQ_INPUT_KEY_HOME 0x00110006
#define NRQ_INPUT_KEY_END 0x00110007
#define NRQ_INPUT_KEY_PAGE_UP 0x00110008
#define NRQ_INPUT_KEY_PAGE_DOWN 0x00110009
#define NRQ_INPUT_KEY_UP 0x0011000A
#define NRQ_INPUT_KEY_DOWN 0x0011000B
#define NRQ_INPUT_KEY_LEFT 0x0011000C
#define NRQ_INPUT_KEY_RIGHT 0x0011000D
#define NRQ_INPUT_KEY_F1 0x0011000E
#define NRQ_INPUT_KEY_F2 0x0011000F
#define NRQ_INPUT_KEY_F3 0x00110010
#define NRQ_INPUT_KEY_F4 0x00110011
#define NRQ_INPUT_KEY_F5 0x00110012
#define NRQ_INPUT_KEY_F6 0x00110013
#define NRQ_INPUT_KEY_F7 0x00110014
#define NRQ_INPUT_KEY_F8 0x00110015
#define NRQ_INPUT_KEY_F9 0x00110016
#define NRQ_INPUT_KEY_F10 0x00110017
#define NRQ_INPUT_KEY_F11 0x00110018
#define NRQ_INPUT_KEY_F12 0x00110019
#define NRQ_INPUT_KEY_F13 0x0011001A
#define NRQ_INPUT_KEY_F14 0x0011001B
#define NRQ_INPUT_KEY_F15 0x0011001C
#define NRQ_INPUT_KEY_F16 0x0011001D
#define NRQ_INPUT_KEY_F17 0x0011001E
#define NRQ_INPUT_KEY_F18 0x0011001F
#define NRQ_INPUT_KEY_F19 0x00110020
#define NRQ_INPUT_KEY_F20 0x00110021
#define NRQ_INPUT_KEY_F21 0x00110022
#define NRQ_INPUT_KEY_F22 0x00110023
#define NRQ_INPUT_KEY_F23 0x00110024
#define NRQ_INPUT_KEY_F24 0x00110025
#define NRQ_INPUT_KEY_SHIFT 0x00110026
#define NRQ_INPUT_KEY_CONTROL 0x00110027
#define NRQ_INPUT_KEY_ALT 0x00110028
#define NRQ_INPUT_KEY_META 0x00110029
#define NRQ_INPUT_KEY_CAPS_LOCK 0x0011002A
#define NRQ_INPUT_KEY_NUM_LOCK 0x0011002B
#define NRQ_INPUT_KEY_SCROLL_LOCK 0x0011002C
#define NRQ_INPUT_KEY_PRINT_SCREEN 0x0011002D
#define NRQ_INPUT_KEY_PAUSE 0x0011002E
#define NRQ_INPUT_KEY_MENU 0x0011002F

// --- event layout -----------------------------------------------------------
// The layout is fixed and mirrored field-for-field by `@repr(C) struct Event`
// in `lib/std/input.nrqba` (80 bytes, 8-byte aligned).
//
//   kind, source_kind, modifiers, flags
//   key_code, scan_code, repeat_count, button
//   codepoint, x, y, wheel_x, wheel_y, width, height, reserved
//   timestamp_ns, sequence
//
// x/y are 0-based window-relative client coordinates for WINDOW mouse events,
// 0-based console buffer cell coordinates for CONSOLE mouse events, and cell
// coordinates carried by terminal mouse reports for TERMINAL sources.
// wheel_x/wheel_y are signed wheel detents (one notch = 1).
// timestamp_ns is monotonic nanoseconds captured when the runtime processed
// the event. sequence starts at 1 for each source and increases by one per
// generated event, including events dropped by a full queue.
typedef struct nrq_input_event {
  int32_t kind;
  int32_t source_kind;
  uint32_t modifiers;
  uint32_t flags;
  int32_t key_code;
  int32_t scan_code;
  int32_t repeat_count;
  int32_t button;
  uint32_t codepoint;
  int32_t x;
  int32_t y;
  int32_t wheel_x;
  int32_t wheel_y;
  int32_t width;
  int32_t height;
  int32_t reserved;
  int64_t timestamp_ns;
  uint64_t sequence;
} nrq_input_event;

#define NRQ_INPUT_QUEUE_CAPACITY 1024

#if defined(__cplusplus)
static_assert(sizeof(nrq_input_event) == 80,
              "nrq_input_event layout must stay 80 bytes");
#endif

// --- source lifecycle -------------------------------------------------------

// Creates a source. Returns null on failure and sets the calling thread's
// last error (NRQ_INPUT_ERR_NOT_CONSOLE, NRQ_INPUT_ERR_UNSUPPORTED or
// NRQ_INPUT_ERR_IO). TERMINAL succeeds on every supported target. CONSOLE
// requires the process standard input to be a live console on Windows and a
// valid standard input descriptor on Linux. WINDOW is a feed-driven decoder on
// Windows and unsupported on Linux.
void* nrq_input_create(int32_t kind);

// Destroys a source, restoring console raw mode if this source enabled it.
// A null or stale handle is a safe no-op. Destroying a source while another
// thread is blocked in a read is not supported; destroy after the reader has
// observed an error/timeout or unblock it first.
void nrq_input_destroy(void* handle);

// Returns the source kind, or NRQ_INPUT_ERR_INVALID for a bad handle.
int32_t nrq_input_kind(const void* handle);

// Returns 1 when the source is attached to an interactive terminal/console,
// 0 when it is not, or a negative error for a bad handle.
int32_t nrq_input_is_tty(const void* handle);

// Number of live sources in the runtime registry.
int64_t nrq_input_live_count(void);

// Last negative status observed on the calling thread, 0 after a successful
// call.
int32_t nrq_input_last_error(void);

// --- console raw mode -------------------------------------------------------

// Enables (enable != 0) or restores (enable == 0) raw console mode. Enabling
// saves the original mode once and is idempotent. Restoring without a saved
// mode is a no-op. Only CONSOLE sources are supported.
int32_t nrq_input_console_raw(void* handle, int32_t enable);
int32_t nrq_input_console_is_raw(const void* handle);

// --- waiting and reading ----------------------------------------------------

// Waits until at least one event is available or `timeout_ms` elapses.
// timeout_ms == -1 waits without a deadline; other negative values are invalid.
// Returns 1 when ready, 0 on timeout, or a negative error. Feed-driven sources
// (TERMINAL/WINDOW) never block: they report 1 when queued events exist and 0
// immediately otherwise, even for timeout_ms == -1.
int32_t nrq_input_wait(void* handle, int32_t timeout_ms);

// Reads up to `capacity` queued events into `out` in sequence order, waiting
// for the first event up to `timeout_ms` when the source is CONSOLE.
// Returns the number of events read (0 on timeout/empty), or a negative error.
// `capacity == 0` returns 0 immediately. `out` must be non-null when capacity
// is positive. An event copied out is removed from the queue and the caller
// owns that plain value.
int32_t nrq_input_read(void* handle, nrq_input_event* out, int32_t capacity,
                       int32_t timeout_ms);

// --- terminal byte stream ---------------------------------------------------

// Feeds bytes into a TERMINAL source's incremental parser and returns the
// number of events generated (some may be dropped if the queue is full), or a
// negative error. Bytes of an incomplete sequence stay pending across calls.
// Malformed UTF-8/escape sequences recover deterministically with U+FFFD text
// or a discarded sequence and update the malformed counter.
int32_t nrq_input_feed_bytes(void* handle, const uint8_t* data, int32_t len);

// Resolves a dangling ESC or incomplete sequence at an idle boundary. A lone
// ESC becomes an Escape key event; other incomplete sequences are discarded
// and counted as malformed. Returns generated events or a negative error.
int32_t nrq_input_terminal_flush(void* handle);

// --- window message decoder -------------------------------------------------

// Decodes one Win32 window message for a WINDOW source. The caller keeps its
// own WndProc/message pump and forwards messages here. `hwnd` is used only to
// convert wheel screen coordinates into client coordinates; when it is null the
// raw coordinates from lParam are reported. Returns the number of events
// generated or a negative error (UNSUPPORTED on non-Windows targets).
int32_t nrq_input_window_feed(void* handle, void* hwnd, uint32_t msg,
                              uint64_t wparam, int64_t lparam);

// --- queue statistics -------------------------------------------------------

// Number of events dropped because the bounded queue was full; -1 on invalid.
int64_t nrq_input_overflow_count(const void* handle);

// Number of malformed terminal sequences/UTF-8 sequences observed; -1 invalid.
int64_t nrq_input_malformed_count(const void* handle);

// Sequence number most recently assigned to a generated event (0 if none or
// invalid). Gaps between observed events indicate dropped events.
uint64_t nrq_input_last_sequence(const void* handle);

#ifdef __cplusplus
}
#endif
