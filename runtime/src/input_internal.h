// Internal shared state for the native input runtime (input.h).
//
// Platform backends and the portable terminal parser all feed one bounded
// per-source ring queue through the helpers declared here. No public header
// exposes this layout.
#pragma once

#include "nirqoba/runtime/input.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>

namespace nirq {

namespace input {

constexpr size_t kQueueCapacity = NRQ_INPUT_QUEUE_CAPACITY;

// Incremental parser states for terminal byte streams.
enum ParserState : uint8_t {
  kGround = 0,
  kEscape = 1,
  kCsi = 2,
  kSs3 = 3,
  kString = 4,
  kStringEscape = 5,
  kX10 = 6,
};

struct Source {
  explicit Source(int32_t source_kind);
  ~Source();
  Source(const Source&) = delete;
  Source& operator=(const Source&) = delete;

  int32_t kind = NRQ_INPUT_EVENT_NONE;
  std::mutex mutex;

  // Bounded ring queue. head is the next event to pop; count is live entries.
  std::array<nrq_input_event, kQueueCapacity> queue{};
  size_t head = 0;
  size_t count = 0;
  uint64_t next_sequence = 1;
  int64_t overflow_count = 0;
  int64_t malformed_count = 0;

  // Platform-specific handles/state. Populated by input_platform_source_init.
  void* console_handle = nullptr;
  void* platform_state = nullptr;
  bool console_raw = false;
  uint32_t saved_console_mode = 0;
  uint32_t console_buttons = 0;
  int32_t console_last_x = 0;
  int32_t console_last_y = 0;
  bool console_has_mouse = false;
  int linux_fd = -1;
  // Saved termios storage is kept opaque in the Linux backend's side table to
  // avoid dragging platform headers into this shared header.

  // Decoding state shared by console/window UTF-16 input.
  uint16_t pending_high_surrogate = 0;
  uint32_t window_modifiers = 0;
  int32_t window_last_x = 0;
  int32_t window_last_y = 0;

  // Terminal UTF-8 decoder state.
  uint8_t utf8_need = 0;
  uint8_t utf8_total = 0;
  uint32_t utf8_cp = 0;

  // Terminal escape sequence state.
  uint8_t parser_state = kGround;
  char csi_prefix = 0;
  char csi_intermediate = 0;
  bool csi_overflow = false;
  bool csi_in_sub = false;
  bool csi_have_sub = false;
  bool csi_has_cur = false;
  uint32_t csi_params[8] = {0, 0, 0, 0, 0, 0, 0, 0};
  uint32_t csi_subs[8] = {0, 0, 0, 0, 0, 0, 0, 0};
  uint32_t csi_param_count = 0;
  uint32_t csi_cur = 0;
  uint32_t csi_sub_cur = 0;
  bool vt_string_is_osc = false;
  uint32_t vt_string_len = 0;
  uint8_t x10_bytes[3] = {0, 0, 0};
  uint8_t x10_have = 0;
};

// A shared source pointer obtained from the generation-token registry.
using SourcePtr = std::shared_ptr<Source>;

// Registry helpers. `acquire` returns NRQ_INPUT_OK or a negative error and
// records the error in the thread-local last-error slot.
int32_t acquire(const void* handle, SourcePtr& out, int32_t expected_kind = 0);
void destroy_handle(void* handle);
void set_last_error(int32_t code);
int64_t live_count();
uint64_t new_token();

// Queue helpers. `emit_locked` must be called with `source.mutex` held.
// Returns true when the event was enqueued; false when it was dropped.
bool emit_locked(Source& source, nrq_input_event event, int64_t timestamp_ns);
int32_t pop_locked(Source& source, nrq_input_event* out, int32_t capacity);

// Portable terminal parser helpers (caller holds source.mutex).
int32_t terminal_feed_locked(Source& source, const uint8_t* data, size_t len,
                             int64_t timestamp_ns);
void terminal_flush_locked(Source& source, int64_t timestamp_ns,
                           int32_t* generated);
void terminal_reset_parser(Source& source);

// Decodes UTF-16 code units (with surrogate pairing and U+FFFD recovery) into
// text events. Caller holds source.mutex; `*generated` is incremented for each
// emitted event.
void emit_utf16_unit_locked(Source& source, uint16_t unit, uint32_t modifiers,
                            int32_t repeat_count, bool repeat_flag,
                            int64_t timestamp_ns, int32_t* generated);

// Converts a Win32 wheel delta into signed notches (one notch = 120).
int32_t normalize_wheel_delta(int16_t delta);

// Monotonic timestamp helper.
int64_t monotonic_ns();

}  // namespace input

}  // namespace nirq

// Platform backend hooks implemented by input_console_windows.cpp,
// input_window_windows.cpp and input_linux.cpp.
// `input_platform_source_init` returns true on success; otherwise `*error` is
// set to a negative NRQ_INPUT_ERR_* value.
bool input_platform_source_init(nirq::input::Source& source, int32_t kind,
                                int32_t* error);
void input_platform_source_close(nirq::input::Source& source) noexcept;
int32_t input_platform_is_tty(const nirq::input::Source& source);
int32_t input_platform_console_raw(nirq::input::Source& source, bool enable);
int32_t input_platform_console_is_raw(const nirq::input::Source& source);

// Wait for the console OS handle/descriptor to become readable. `*ready` is
// true when the platform reported readiness (including queued input); the
// return value is NRQ_INPUT_OK or a negative error.
int32_t input_platform_console_wait(nirq::input::Source& source,
                                    int32_t timeout_ms, bool* ready);

// Drain currently available platform input into the shared queue. Called
// without the source mutex held; the implementation locks internally.
int32_t input_platform_console_pump(nirq::input::Source& source,
                                    int64_t timestamp_ns);

int32_t input_platform_window_feed(nirq::input::Source& source, void* hwnd,
                                   uint32_t msg, uint64_t wparam,
                                   int64_t lparam, int64_t timestamp_ns);

namespace nirq::runtime {
void release_input_resources(bool wait) noexcept;
}
