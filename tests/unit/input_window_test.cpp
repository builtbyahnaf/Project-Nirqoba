#include "test_harness.h"

#include <cstdint>

#include "nirqoba/runtime/input.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace {

int64_t key_lparam(uint32_t scan, bool repeat, bool previous_down) {
  uint64_t value = static_cast<uint64_t>(scan & 0xFFu) << 16;
  if (repeat) value |= uint64_t{1} << 30;
  if (previous_down) value |= uint64_t{1} << 31;
  return static_cast<int64_t>(value);
}

int64_t point_lparam(int x, int y) {
  const uint64_t packed = static_cast<uint32_t>(static_cast<uint16_t>(x)) |
                          (static_cast<uint64_t>(
                               static_cast<uint16_t>(y))
                           << 16);
  return static_cast<int64_t>(packed);
}

uint64_t wheel_wparam(int16_t delta, uint32_t keys = 0) {
  return (static_cast<uint64_t>(static_cast<uint16_t>(delta)) << 16) |
         static_cast<uint64_t>(keys);
}

int drain(void* source, nrq_input_event* out, int capacity) {
  int total = 0;
  while (total < capacity) {
    const int32_t got = nrq_input_read(source, out + total,
                                       static_cast<int32_t>(capacity - total), 0);
    if (got <= 0) break;
    total += got;
  }
  return total;
}

}  // namespace

TEST(InputWindowTest, KeyDownUpRepeatAndCanonicalMapping) {
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_WINDOW);
  ASSERT_NE(source, nullptr);
  ASSERT_EQ(nrq_input_kind(source), int32_t{NRQ_INPUT_SOURCE_WINDOW});
  ASSERT_EQ(nrq_input_is_tty(source), int32_t{0});

  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_KEYDOWN, 'A',
                                  key_lparam(30, false, false)),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_KEYDOWN, 'A',
                                  key_lparam(30, true, true)),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_CHAR, 'a', 0),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_KEYUP, 'A',
                                  key_lparam(30, false, true)),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_KEYDOWN, VK_F5,
                                  key_lparam(0x3F, false, false)),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_KEYDOWN, VK_NUMPAD3,
                                  key_lparam(0x51, false, false)),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_KEYDOWN, VK_LEFT,
                                  key_lparam(0x4B, false, false)),
            int32_t{1});

  nrq_input_event events[8]{};
  ASSERT_EQ(drain(source, events, 8), 7);
  ASSERT_EQ(events[0].kind, int32_t{NRQ_INPUT_EVENT_KEY_DOWN});
  ASSERT_EQ(events[0].source_kind, int32_t{NRQ_INPUT_SOURCE_WINDOW});
  ASSERT_EQ(events[0].key_code, static_cast<int32_t>('A'));
  ASSERT_EQ(events[0].scan_code, int32_t{30});
  ASSERT_EQ(events[0].flags, uint32_t{0});
  ASSERT_EQ(events[0].repeat_count, int32_t{1});
  ASSERT_EQ(events[0].sequence, uint64_t{1});

  ASSERT_EQ(events[1].kind, int32_t{NRQ_INPUT_EVENT_KEY_DOWN});
  ASSERT_EQ(events[1].flags, uint32_t{NRQ_INPUT_FLAG_REPEAT});
  ASSERT_EQ(events[2].kind, int32_t{NRQ_INPUT_EVENT_TEXT});
  ASSERT_EQ(events[2].codepoint, static_cast<uint32_t>('a'));
  ASSERT_EQ(events[2].sequence, uint64_t{3});
  ASSERT_EQ(events[3].kind, int32_t{NRQ_INPUT_EVENT_KEY_UP});
  ASSERT_EQ(events[3].key_code, static_cast<int32_t>('A'));
  ASSERT_EQ(events[3].flags, uint32_t{0});

  ASSERT_EQ(events[4].key_code, int32_t{NRQ_INPUT_KEY_F5});
  ASSERT_EQ(events[5].key_code, static_cast<int32_t>('3'));
  ASSERT_EQ(events[6].key_code, int32_t{NRQ_INPUT_KEY_LEFT});
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{0});
  nrq_input_destroy(source);
}

TEST(InputWindowTest, ModifierTrackingSysKeysAndFocusLossReset) {
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_WINDOW);
  ASSERT_NE(source, nullptr);
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_KEYDOWN, VK_SHIFT,
                                  key_lparam(0x2A, false, false)),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_KEYDOWN, 'A',
                                  key_lparam(0x1E, false, false)),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_CHAR, 'A', 0),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_KEYUP, VK_SHIFT,
                                  key_lparam(0x2A, false, true)),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_KEYDOWN, VK_CONTROL,
                                  key_lparam(0x1D, false, false)),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_KEYDOWN, VK_LWIN,
                                  key_lparam(0x5B, false, false)),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_KEYDOWN, 'C',
                                  key_lparam(0x2E, false, false)),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_SYSKEYDOWN, VK_MENU,
                                  key_lparam(0x38, false, false)),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_KEYDOWN, 'X',
                                  key_lparam(0x2D, false, false)),
            int32_t{1});

  nrq_input_event events[12]{};
  ASSERT_EQ(drain(source, events, 12), 9);
  ASSERT_EQ(events[0].key_code, int32_t{NRQ_INPUT_KEY_SHIFT});
  ASSERT_EQ(events[0].modifiers, uint32_t{NRQ_INPUT_MOD_SHIFT});
  ASSERT_EQ(events[1].key_code, static_cast<int32_t>('A'));
  ASSERT_EQ(events[1].modifiers, uint32_t{NRQ_INPUT_MOD_SHIFT});
  ASSERT_EQ(events[2].kind, int32_t{NRQ_INPUT_EVENT_TEXT});
  ASSERT_EQ(events[2].codepoint, static_cast<uint32_t>('A'));
  ASSERT_EQ(events[2].modifiers, uint32_t{NRQ_INPUT_MOD_SHIFT});
  ASSERT_EQ(events[3].kind, int32_t{NRQ_INPUT_EVENT_KEY_UP});
  ASSERT_EQ(events[3].key_code, int32_t{NRQ_INPUT_KEY_SHIFT});
  ASSERT_EQ(events[3].modifiers, uint32_t{0});

  ASSERT_EQ(events[4].key_code, int32_t{NRQ_INPUT_KEY_CONTROL});
  ASSERT_EQ(events[4].modifiers, uint32_t{NRQ_INPUT_MOD_CTRL});
  ASSERT_EQ(events[5].key_code, int32_t{NRQ_INPUT_KEY_META});
  ASSERT_EQ(events[5].modifiers,
            uint32_t{NRQ_INPUT_MOD_CTRL | NRQ_INPUT_MOD_META});
  ASSERT_EQ(events[6].key_code, static_cast<int32_t>('C'));
  ASSERT_EQ(events[6].modifiers,
            uint32_t{NRQ_INPUT_MOD_CTRL | NRQ_INPUT_MOD_META});
  ASSERT_EQ(events[7].key_code, int32_t{NRQ_INPUT_KEY_ALT});
  ASSERT_EQ(events[7].modifiers,
            uint32_t{NRQ_INPUT_MOD_CTRL | NRQ_INPUT_MOD_META |
                     NRQ_INPUT_MOD_ALT});
  ASSERT_EQ(events[8].key_code, static_cast<int32_t>('X'));
  ASSERT_EQ(events[8].modifiers,
            uint32_t{NRQ_INPUT_MOD_CTRL | NRQ_INPUT_MOD_META |
                     NRQ_INPUT_MOD_ALT});

  // Focus loss clears tracked modifier state so keys after refocus do not carry
  // stale modifiers.
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_KILLFOCUS, 0, 0),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_SETFOCUS, 0, 0),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_KEYDOWN, 'Q',
                                  key_lparam(0x10, false, false)),
            int32_t{1});
  ASSERT_EQ(drain(source, events, 12), 3);
  ASSERT_EQ(events[0].kind, int32_t{NRQ_INPUT_EVENT_FOCUS_LOST});
  ASSERT_EQ(events[1].kind, int32_t{NRQ_INPUT_EVENT_FOCUS_GAINED});
  ASSERT_EQ(events[2].key_code, static_cast<int32_t>('Q'));
  ASSERT_EQ(events[2].modifiers, uint32_t{0});
  nrq_input_destroy(source);
}

TEST(InputWindowTest, SurrogatePairAndUnicharTextRecovery) {
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_WINDOW);
  ASSERT_NE(source, nullptr);
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_CHAR, 0xD83D, 0),
            int32_t{0});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_CHAR, 0xDE00, 0),
            int32_t{1});
  // Unpaired high surrogate followed by ASCII emits U+FFFD then the ASCII.
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_CHAR, 0xD83D, 0),
            int32_t{0});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_CHAR, 'x', 0),
            int32_t{2});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_CHAR, 0xDE00, 0),
            int32_t{1});

  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_UNICHAR, 0x1F600, 0),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_UNICHAR, 0xFFFF, 0),
            int32_t{0});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_UNICHAR, 0x110000, 0),
            int32_t{0});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_UNICHAR, 0xD800, 0),
            int32_t{0});

  nrq_input_event events[8]{};
  ASSERT_EQ(drain(source, events, 8), 5);
  ASSERT_EQ(events[0].kind, int32_t{NRQ_INPUT_EVENT_TEXT});
  ASSERT_EQ(events[0].codepoint, uint32_t{0x1F600});
  ASSERT_EQ(events[1].codepoint, uint32_t{0xFFFD});
  ASSERT_EQ(events[2].codepoint, static_cast<uint32_t>('x'));
  ASSERT_EQ(events[3].codepoint, uint32_t{0xFFFD});
  ASSERT_EQ(events[4].codepoint, uint32_t{0x1F600});
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{0});
  nrq_input_destroy(source);
}

TEST(InputWindowTest, MouseButtonsMotionWheelAndCoordinates) {
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_WINDOW);
  ASSERT_NE(source, nullptr);

  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_MOUSEMOVE,
                                  MK_LBUTTON | MK_SHIFT,
                                  point_lparam(100, 50)),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_MOUSEMOVE, 0,
                                  point_lparam(-5, -7)),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_LBUTTONDOWN, MK_LBUTTON,
                                  point_lparam(10, 20)),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_LBUTTONUP, 0,
                                  point_lparam(10, 20)),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_RBUTTONDOWN, MK_RBUTTON,
                                  point_lparam(1, 2)),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_RBUTTONUP, 0,
                                  point_lparam(1, 2)),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_MBUTTONDOWN, MK_MBUTTON,
                                  point_lparam(3, 4)),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_XBUTTONDOWN,
                                  static_cast<uint64_t>(XBUTTON1) << 16,
                                  point_lparam(5, 6)),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_XBUTTONDOWN,
                                  static_cast<uint64_t>(XBUTTON2) << 16,
                                  point_lparam(5, 6)),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_XBUTTONUP,
                                  static_cast<uint64_t>(XBUTTON2) << 16,
                                  point_lparam(5, 6)),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_MOUSEWHEEL,
                                  wheel_wparam(120, MK_CONTROL),
                                  point_lparam(9, 8)),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_MOUSEWHEEL,
                                  wheel_wparam(-240),
                                  point_lparam(9, 8)),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_MOUSEHWHEEL,
                                  wheel_wparam(120), point_lparam(9, 8)),
            int32_t{1});

  nrq_input_event events[16]{};
  ASSERT_EQ(drain(source, events, 16), 13);
  ASSERT_EQ(events[0].kind, int32_t{NRQ_INPUT_EVENT_MOUSE_MOVE});
  ASSERT_EQ(events[0].button, int32_t{NRQ_INPUT_BUTTON_LEFT});
  ASSERT_EQ(events[0].modifiers, uint32_t{NRQ_INPUT_MOD_SHIFT});
  ASSERT_EQ(events[0].x, int32_t{100});
  ASSERT_EQ(events[0].y, int32_t{50});
  ASSERT_EQ(events[1].kind, int32_t{NRQ_INPUT_EVENT_MOUSE_MOVE});
  ASSERT_EQ(events[1].button, int32_t{NRQ_INPUT_BUTTON_NONE});
  ASSERT_EQ(events[1].x, int32_t{-5});
  ASSERT_EQ(events[1].y, int32_t{-7});

  ASSERT_EQ(events[2].kind, int32_t{NRQ_INPUT_EVENT_MOUSE_DOWN});
  ASSERT_EQ(events[2].button, int32_t{NRQ_INPUT_BUTTON_LEFT});
  ASSERT_EQ(events[2].x, int32_t{10});
  ASSERT_EQ(events[2].y, int32_t{20});
  ASSERT_EQ(events[3].kind, int32_t{NRQ_INPUT_EVENT_MOUSE_UP});
  ASSERT_EQ(events[3].button, int32_t{NRQ_INPUT_BUTTON_LEFT});
  ASSERT_EQ(events[4].button, int32_t{NRQ_INPUT_BUTTON_RIGHT});
  ASSERT_EQ(events[4].kind, int32_t{NRQ_INPUT_EVENT_MOUSE_DOWN});
  ASSERT_EQ(events[5].kind, int32_t{NRQ_INPUT_EVENT_MOUSE_UP});
  ASSERT_EQ(events[5].button, int32_t{NRQ_INPUT_BUTTON_RIGHT});
  ASSERT_EQ(events[6].button, int32_t{NRQ_INPUT_BUTTON_MIDDLE});
  ASSERT_EQ(events[7].button, int32_t{NRQ_INPUT_BUTTON_X1});
  ASSERT_EQ(events[8].button, int32_t{NRQ_INPUT_BUTTON_X2});
  ASSERT_EQ(events[9].kind, int32_t{NRQ_INPUT_EVENT_MOUSE_UP});
  ASSERT_EQ(events[9].button, int32_t{NRQ_INPUT_BUTTON_X2});

  ASSERT_EQ(events[10].kind, int32_t{NRQ_INPUT_EVENT_MOUSE_WHEEL});
  ASSERT_EQ(events[10].wheel_y, int32_t{1});
  ASSERT_EQ(events[10].modifiers, uint32_t{NRQ_INPUT_MOD_CTRL});
  ASSERT_EQ(events[10].x, int32_t{9});
  ASSERT_EQ(events[10].y, int32_t{8});
  ASSERT_EQ(events[11].kind, int32_t{NRQ_INPUT_EVENT_MOUSE_WHEEL});
  ASSERT_EQ(events[11].wheel_y, int32_t{-2});
  ASSERT_EQ(events[12].kind, int32_t{NRQ_INPUT_EVENT_MOUSE_WHEEL});
  ASSERT_EQ(events[12].wheel_x, int32_t{1});
  ASSERT_EQ(events[12].wheel_y, int32_t{0});
  // Sub-notch deltas still report one deterministic notch.
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_MOUSEWHEEL,
                                  wheel_wparam(30), point_lparam(7, 7)),
            int32_t{1});
  ASSERT_EQ(drain(source, events, 16), 1);
  ASSERT_EQ(events[0].wheel_y, int32_t{1});
  nrq_input_destroy(source);
}

TEST(InputWindowTest, ResizeFocusCloseAndIgnoredMessages) {
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_WINDOW);
  ASSERT_NE(source, nullptr);
  const int64_t lparam_size = static_cast<int64_t>(
      static_cast<uint32_t>(1024u) | (static_cast<uint32_t>(768u) << 16));
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_PAINT, 0, 0),
            int32_t{0});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_SIZE, 0, lparam_size),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_SETFOCUS, 0, 0),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_KILLFOCUS, 0, 0),
            int32_t{1});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, WM_CLOSE, 0, 0),
            int32_t{1});
  nrq_input_event events[4]{};
  ASSERT_EQ(drain(source, events, 4), 4);
  ASSERT_EQ(events[0].kind, int32_t{NRQ_INPUT_EVENT_RESIZE});
  ASSERT_EQ(events[0].width, int32_t{1024});
  ASSERT_EQ(events[0].height, int32_t{768});
  ASSERT_EQ(events[1].kind, int32_t{NRQ_INPUT_EVENT_FOCUS_GAINED});
  ASSERT_EQ(events[2].kind, int32_t{NRQ_INPUT_EVENT_FOCUS_LOST});
  ASSERT_EQ(events[3].kind, int32_t{NRQ_INPUT_EVENT_CLOSE});
  ASSERT_EQ(events[3].sequence, uint64_t{4});
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{0});
  nrq_input_destroy(source);
}

TEST(InputWindowTest, WindowFeedRejectsOtherSourceKinds) {
  void* terminal = nrq_input_create(NRQ_INPUT_SOURCE_TERMINAL);
  ASSERT_NE(terminal, nullptr);
  ASSERT_EQ(nrq_input_window_feed(terminal, nullptr, WM_KEYDOWN, 'A', 0),
            int32_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(nrq_input_last_error(), int32_t{NRQ_INPUT_ERR_INVALID});
  nrq_input_destroy(terminal);

  void* window = nrq_input_create(NRQ_INPUT_SOURCE_WINDOW);
  ASSERT_NE(window, nullptr);
  const uint8_t byte = 'a';
  ASSERT_EQ(nrq_input_feed_bytes(window, &byte, 1),
            int32_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(nrq_input_terminal_flush(window), int32_t{NRQ_INPUT_ERR_INVALID});
  nrq_input_destroy(window);
}

#else  // !_WIN32

TEST(InputWindowTest, WindowSourceUnsupportedOutsideWindows) {
  ASSERT_EQ(nrq_input_create(NRQ_INPUT_SOURCE_WINDOW), nullptr);
  ASSERT_EQ(nrq_input_last_error(), int32_t{NRQ_INPUT_ERR_UNSUPPORTED});
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_TERMINAL);
  ASSERT_NE(source, nullptr);
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, 0, 0, 0),
            int32_t{NRQ_INPUT_ERR_INVALID});
  nrq_input_destroy(source);
}

#endif  // _WIN32
