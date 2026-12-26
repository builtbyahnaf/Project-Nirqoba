#include "test_harness.h"

#include <cstdint>
#include <cstring>
#include <string>

#include "nirqoba/runtime/input.h"

namespace {

int32_t feed_text(void* source, const char* text) {
  return nrq_input_feed_bytes(
      source, reinterpret_cast<const uint8_t*>(text),
      static_cast<int32_t>(std::strlen(text)));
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

TEST(InputTerminalTest, PrintableAsciiAndUnicodeText) {
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_TERMINAL);
  ASSERT_NE(source, nullptr);
  ASSERT_EQ(feed_text(source, "Az 09"), int32_t{5});
  ASSERT_EQ(feed_text(source, "\xC3\xA9"), int32_t{1});
  ASSERT_EQ(feed_text(source, "\xE2\x82\xAC"), int32_t{1});
  ASSERT_EQ(feed_text(source, "\xF0\x9F\x98\x80"), int32_t{1});
  nrq_input_event events[8]{};
  ASSERT_EQ(drain(source, events, 8), 8);
  const uint32_t expected[8] = {'A', 'z', ' ', '0', '9', 0x00E9, 0x20AC,
                                0x1F600};
  for (int index = 0; index < 8; ++index) {
    ASSERT_EQ(events[index].kind, int32_t{NRQ_INPUT_EVENT_TEXT});
    ASSERT_EQ(events[index].source_kind, int32_t{NRQ_INPUT_SOURCE_TERMINAL});
    ASSERT_EQ(events[index].codepoint, expected[index]);
    ASSERT_EQ(events[index].key_code, int32_t{0});
    ASSERT_EQ(events[index].repeat_count, int32_t{1});
    ASSERT_EQ(events[index].modifiers, uint32_t{0});
    ASSERT_EQ(events[index].flags, uint32_t{0});
    ASSERT_EQ(events[index].sequence, static_cast<uint64_t>(index + 1));
  }
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{0});
  nrq_input_destroy(source);
}

TEST(InputTerminalTest, Utf8SplitAcrossFeedsAndMalformedRecovery) {
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_TERMINAL);
  ASSERT_NE(source, nullptr);

  const uint8_t euro_a[] = {0xE2};
  const uint8_t euro_b[] = {0x82};
  const uint8_t euro_c[] = {0xAC};
  ASSERT_EQ(nrq_input_feed_bytes(source, euro_a, 1), int32_t{0});
  ASSERT_EQ(nrq_input_feed_bytes(source, euro_b, 1), int32_t{0});
  ASSERT_EQ(nrq_input_feed_bytes(source, euro_c, 1), int32_t{1});
  nrq_input_event events[12]{};
  ASSERT_EQ(drain(source, events, 12), 1);
  ASSERT_EQ(events[0].codepoint, uint32_t{0x20AC});
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{0});

  // Invalid continuation splits into U+FFFD, the ASCII byte, then a second
  // U+FFFD for the stray continuation byte.
  const uint8_t broken[] = {0xE2, 0x28, 0xA1};
  ASSERT_EQ(nrq_input_feed_bytes(source, broken, 3), int32_t{3});
  ASSERT_EQ(drain(source, events, 12), 3);
  ASSERT_EQ(events[0].codepoint, uint32_t{0xFFFD});
  ASSERT_EQ(events[1].codepoint, static_cast<uint32_t>('('));
  ASSERT_EQ(events[2].codepoint, uint32_t{0xFFFD});
  ASSERT_EQ(events[0].sequence, uint64_t{2});
  ASSERT_EQ(events[1].sequence, uint64_t{3});
  ASSERT_EQ(events[2].sequence, uint64_t{4});
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{2});

  // Overlong, surrogate and out-of-range UTF-8 all recover to one U+FFFD.
  const uint8_t overlong[] = {0xE0, 0x80, 0x80};
  const uint8_t surrogate[] = {0xED, 0xA0, 0x80};
  const uint8_t too_high[] = {0xF4, 0x90, 0x80, 0x80};
  const uint8_t bad_lead[] = {0xFF};
  ASSERT_EQ(nrq_input_feed_bytes(source, overlong, 3), int32_t{1});
  ASSERT_EQ(nrq_input_feed_bytes(source, surrogate, 3), int32_t{1});
  ASSERT_EQ(nrq_input_feed_bytes(source, too_high, 4), int32_t{1});
  ASSERT_EQ(nrq_input_feed_bytes(source, bad_lead, 1), int32_t{1});
  ASSERT_EQ(drain(source, events, 12), 4);
  for (int index = 0; index < 4; ++index) {
    ASSERT_EQ(events[index].kind, int32_t{NRQ_INPUT_EVENT_TEXT});
    ASSERT_EQ(events[index].codepoint, uint32_t{0xFFFD});
  }
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{6});
  nrq_input_destroy(source);
}

TEST(InputTerminalTest, ControlKeysEmitKeyEventsAndLosslessText) {
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_TERMINAL);
  ASSERT_NE(source, nullptr);
  const uint8_t input[] = {'\r', '\n', '\t', 0x7F, 0x08, 0x03};
  ASSERT_EQ(nrq_input_feed_bytes(source, input,
                                 static_cast<int32_t>(sizeof(input))),
            int32_t{9});
  nrq_input_event events[12]{};
  ASSERT_EQ(drain(source, events, 12), 9);

  // CR: Enter key-down then text 13.
  ASSERT_EQ(events[0].kind, int32_t{NRQ_INPUT_EVENT_KEY_DOWN});
  ASSERT_EQ(events[0].key_code, int32_t{NRQ_INPUT_KEY_ENTER});
  ASSERT_EQ(events[1].kind, int32_t{NRQ_INPUT_EVENT_TEXT});
  ASSERT_EQ(events[1].codepoint, uint32_t{13});
  // LF: Enter key-down then text 10 (byte preserved).
  ASSERT_EQ(events[2].kind, int32_t{NRQ_INPUT_EVENT_KEY_DOWN});
  ASSERT_EQ(events[2].key_code, int32_t{NRQ_INPUT_KEY_ENTER});
  ASSERT_EQ(events[3].kind, int32_t{NRQ_INPUT_EVENT_TEXT});
  ASSERT_EQ(events[3].codepoint, uint32_t{10});
  // TAB: Tab key-down then text 9.
  ASSERT_EQ(events[4].kind, int32_t{NRQ_INPUT_EVENT_KEY_DOWN});
  ASSERT_EQ(events[4].key_code, int32_t{NRQ_INPUT_KEY_TAB});
  ASSERT_EQ(events[5].kind, int32_t{NRQ_INPUT_EVENT_TEXT});
  ASSERT_EQ(events[5].codepoint, uint32_t{9});
  // DEL and BS: Backspace key-down only, no synthetic text.
  ASSERT_EQ(events[6].kind, int32_t{NRQ_INPUT_EVENT_KEY_DOWN});
  ASSERT_EQ(events[6].key_code, int32_t{NRQ_INPUT_KEY_BACKSPACE});
  ASSERT_EQ(events[7].kind, int32_t{NRQ_INPUT_EVENT_KEY_DOWN});
  ASSERT_EQ(events[7].key_code, int32_t{NRQ_INPUT_KEY_BACKSPACE});
  // Ctrl+C byte is preserved as lossless text.
  ASSERT_EQ(events[8].kind, int32_t{NRQ_INPUT_EVENT_TEXT});
  ASSERT_EQ(events[8].codepoint, uint32_t{3});
  for (int index = 0; index < 9; ++index) {
    ASSERT_EQ(events[index].sequence, static_cast<uint64_t>(index + 1));
  }
  nrq_input_destroy(source);
}

TEST(InputTerminalTest, ArrowAndEditingSequences) {
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_TERMINAL);
  ASSERT_NE(source, nullptr);
  ASSERT_EQ(feed_text(source,
                      "\x1b[A\x1b[B\x1b[C\x1b[D\x1b[H\x1b[F"
                      "\x1b[2~\x1b[3~\x1b[5~\x1b[6~"),
            int32_t{10});
  nrq_input_event events[10]{};
  ASSERT_EQ(drain(source, events, 10), 10);
  const int32_t expected[10] = {
      NRQ_INPUT_KEY_UP,     NRQ_INPUT_KEY_DOWN,    NRQ_INPUT_KEY_RIGHT,
      NRQ_INPUT_KEY_LEFT,   NRQ_INPUT_KEY_HOME,    NRQ_INPUT_KEY_END,
      NRQ_INPUT_KEY_INSERT, NRQ_INPUT_KEY_DELETE,  NRQ_INPUT_KEY_PAGE_UP,
      NRQ_INPUT_KEY_PAGE_DOWN};
  for (int index = 0; index < 10; ++index) {
    ASSERT_EQ(events[index].kind, int32_t{NRQ_INPUT_EVENT_KEY_DOWN});
    ASSERT_EQ(events[index].key_code, expected[index]);
    ASSERT_EQ(events[index].modifiers, uint32_t{0});
    ASSERT_EQ(events[index].repeat_count, int32_t{1});
    ASSERT_EQ(events[index].flags, uint32_t{0});
  }
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{0});
  nrq_input_destroy(source);
}

TEST(InputTerminalTest, FunctionKeysAndModifierCombinations) {
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_TERMINAL);
  ASSERT_NE(source, nullptr);
  ASSERT_EQ(feed_text(source,
                      "\x1bOP\x1bOQ\x1bOR\x1bOS"
                      "\x1b[15~\x1b[24~\x1b[25~\x1b[35~"),
            int32_t{8});
  nrq_input_event events[16]{};
  int count = drain(source, events, 16);
  ASSERT_EQ(count, 8);
  const int32_t keys[8] = {
      NRQ_INPUT_KEY_F1,  NRQ_INPUT_KEY_F2,  NRQ_INPUT_KEY_F3,
      NRQ_INPUT_KEY_F4,  NRQ_INPUT_KEY_F5,  NRQ_INPUT_KEY_F12,
      NRQ_INPUT_KEY_F13, NRQ_INPUT_KEY_F20};
  for (int index = 0; index < 8; ++index) {
    ASSERT_EQ(events[index].kind, int32_t{NRQ_INPUT_EVENT_KEY_DOWN});
    ASSERT_EQ(events[index].key_code, keys[index]);
    ASSERT_EQ(events[index].modifiers, uint32_t{0});
  }

  ASSERT_EQ(feed_text(source, "\x1b[1;5A"), int32_t{1});
  ASSERT_EQ(feed_text(source, "\x1b[1;2C"), int32_t{1});
  ASSERT_EQ(feed_text(source, "\x1b[1;3B"), int32_t{1});
  ASSERT_EQ(feed_text(source, "\x1b[1;9D"), int32_t{1});
  ASSERT_EQ(feed_text(source, "\x1b[15;6~"), int32_t{1});
  count = drain(source, events, 16);
  ASSERT_EQ(count, 5);
  ASSERT_EQ(events[0].key_code, int32_t{NRQ_INPUT_KEY_UP});
  ASSERT_EQ(events[0].modifiers, uint32_t{NRQ_INPUT_MOD_CTRL});
  ASSERT_EQ(events[1].key_code, int32_t{NRQ_INPUT_KEY_RIGHT});
  ASSERT_EQ(events[1].modifiers, uint32_t{NRQ_INPUT_MOD_SHIFT});
  ASSERT_EQ(events[2].key_code, int32_t{NRQ_INPUT_KEY_DOWN});
  ASSERT_EQ(events[2].modifiers, uint32_t{NRQ_INPUT_MOD_ALT});
  ASSERT_EQ(events[3].key_code, int32_t{NRQ_INPUT_KEY_LEFT});
  ASSERT_EQ(events[3].modifiers, uint32_t{NRQ_INPUT_MOD_META});
  ASSERT_EQ(events[4].key_code, int32_t{NRQ_INPUT_KEY_F5});
  ASSERT_EQ(events[4].modifiers,
            uint32_t{NRQ_INPUT_MOD_SHIFT | NRQ_INPUT_MOD_CTRL});
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{0});
  nrq_input_destroy(source);
}

TEST(InputTerminalTest, PartialSequencesStayPendingAcrossFeeds) {
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_TERMINAL);
  ASSERT_NE(source, nullptr);
  ASSERT_EQ(feed_text(source, "\x1b[1;"), int32_t{0});
  ASSERT_EQ(nrq_input_wait(source, 0), int32_t{0});
  ASSERT_EQ(feed_text(source, "5A"), int32_t{1});
  ASSERT_EQ(feed_text(source, "\x1b["), int32_t{0});
  ASSERT_EQ(nrq_input_feed_bytes(source, reinterpret_cast<const uint8_t*>("15"),
                                 2),
            int32_t{0});
  ASSERT_EQ(feed_text(source, "~"), int32_t{1});
  nrq_input_event events[2]{};
  ASSERT_EQ(drain(source, events, 2), 2);
  ASSERT_EQ(events[0].kind, int32_t{NRQ_INPUT_EVENT_KEY_DOWN});
  ASSERT_EQ(events[0].key_code, int32_t{NRQ_INPUT_KEY_UP});
  ASSERT_EQ(events[0].modifiers, uint32_t{NRQ_INPUT_MOD_CTRL});
  ASSERT_EQ(events[1].key_code, int32_t{NRQ_INPUT_KEY_F5});
  ASSERT_EQ(events[1].modifiers, uint32_t{0});
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{0});
  nrq_input_destroy(source);
}

TEST(InputTerminalTest, KittyKeyboardPressRepeatRelease) {
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_TERMINAL);
  ASSERT_NE(source, nullptr);
  ASSERT_EQ(feed_text(source, "\x1b[97;1:1u"), int32_t{2});
  ASSERT_EQ(feed_text(source, "\x1b[97;2:2u"), int32_t{2});
  ASSERT_EQ(feed_text(source, "\x1b[97;1:3u"), int32_t{1});
  ASSERT_EQ(feed_text(source, "\x1b[13;1u"), int32_t{2});
  nrq_input_event events[8]{};
  ASSERT_EQ(drain(source, events, 8), 7);

  ASSERT_EQ(events[0].kind, int32_t{NRQ_INPUT_EVENT_KEY_DOWN});
  ASSERT_EQ(events[0].key_code, static_cast<int32_t>('A'));
  ASSERT_EQ(events[0].flags, uint32_t{0});
  ASSERT_EQ(events[1].kind, int32_t{NRQ_INPUT_EVENT_TEXT});
  ASSERT_EQ(events[1].codepoint, static_cast<uint32_t>('a'));

  ASSERT_EQ(events[2].kind, int32_t{NRQ_INPUT_EVENT_KEY_DOWN});
  ASSERT_EQ(events[2].key_code, static_cast<int32_t>('A'));
  ASSERT_EQ(events[2].modifiers, uint32_t{NRQ_INPUT_MOD_SHIFT});
  ASSERT_EQ(events[2].flags, uint32_t{NRQ_INPUT_FLAG_REPEAT});
  ASSERT_EQ(events[3].kind, int32_t{NRQ_INPUT_EVENT_TEXT});
  ASSERT_EQ(events[3].codepoint, static_cast<uint32_t>('a'));
  ASSERT_EQ(events[3].modifiers, uint32_t{NRQ_INPUT_MOD_SHIFT});
  ASSERT_EQ(events[3].flags, uint32_t{NRQ_INPUT_FLAG_REPEAT});

  ASSERT_EQ(events[4].kind, int32_t{NRQ_INPUT_EVENT_KEY_UP});
  ASSERT_EQ(events[4].key_code, static_cast<int32_t>('A'));
  ASSERT_EQ(events[5].kind, int32_t{NRQ_INPUT_EVENT_KEY_DOWN});
  ASSERT_EQ(events[5].key_code, int32_t{NRQ_INPUT_KEY_ENTER});
  ASSERT_EQ(events[6].kind, int32_t{NRQ_INPUT_EVENT_TEXT});
  ASSERT_EQ(events[6].codepoint, uint32_t{13});

  // Malformed Kitty forms are discarded and counted, not emitted.
  ASSERT_EQ(feed_text(source, "\x1b[u"), int32_t{0});
  ASSERT_EQ(feed_text(source, "\x1b[97;1:9u"), int32_t{0});
  ASSERT_EQ(drain(source, events, 8), 0);
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{2});
  nrq_input_destroy(source);
}

TEST(InputTerminalTest, UnknownCsiOscAndDcsAreIgnored) {
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_TERMINAL);
  ASSERT_NE(source, nullptr);
  ASSERT_EQ(feed_text(source, "\x1b[?25h"), int32_t{0});
  ASSERT_EQ(feed_text(source, "\x1b]0;window title\x07"), int32_t{0});
  ASSERT_EQ(feed_text(source, "\x1b]2;title with ST\x1b\\"), int32_t{0});
  ASSERT_EQ(feed_text(source, "\x1bP1$r0m\x1b\\"), int32_t{0});
  ASSERT_EQ(feed_text(source, "x"), int32_t{1});
  nrq_input_event events[2]{};
  ASSERT_EQ(drain(source, events, 2), 1);
  ASSERT_EQ(events[0].kind, int32_t{NRQ_INPUT_EVENT_TEXT});
  ASSERT_EQ(events[0].codepoint, static_cast<uint32_t>('x'));
  ASSERT_EQ(events[0].sequence, uint64_t{1});
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{0});
  nrq_input_destroy(source);
}

TEST(InputTerminalTest, SgrMouseButtonsMotionWheelAndModifiers) {
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_TERMINAL);
  ASSERT_NE(source, nullptr);
  const char* input =
      "\x1b[<0;10;5M"       // left down at 0-based (9,4)
      "\x1b[<0;10;5m"       // left up
      "\x1b[<2;3;7M"        // right down at (2,6)
      "\x1b[<1;4;8M"        // middle down at (3,7)
      "\x1b[<128;5;9M"      // X1 down at (4,8)
      "\x1b[<129;5;9M"      // X2 down at (4,8)
      "\x1b[<35;11;6M"      // motion, no button, at (10,5)
      "\x1b[<33;11;6M"      // drag, middle held, at (10,5)
      "\x1b[<16;5;5M"       // left down with Ctrl
      "\x1b[<64;5;5M"       // wheel up (+1)
      "\x1b[<65;5;5M"       // wheel down (-1)
      "\x1b[<66;5;5M"       // wheel left (-1 on x)
      "\x1b[<67;5;5M";      // wheel right (+1 on x)
  ASSERT_EQ(feed_text(source, input), int32_t{13});
  nrq_input_event events[13]{};
  ASSERT_EQ(drain(source, events, 13), 13);

  ASSERT_EQ(events[0].kind, int32_t{NRQ_INPUT_EVENT_MOUSE_DOWN});
  ASSERT_EQ(events[0].button, int32_t{NRQ_INPUT_BUTTON_LEFT});
  ASSERT_EQ(events[0].x, int32_t{9});
  ASSERT_EQ(events[0].y, int32_t{4});
  ASSERT_EQ(events[1].kind, int32_t{NRQ_INPUT_EVENT_MOUSE_UP});
  ASSERT_EQ(events[1].button, int32_t{NRQ_INPUT_BUTTON_LEFT});

  ASSERT_EQ(events[2].kind, int32_t{NRQ_INPUT_EVENT_MOUSE_DOWN});
  ASSERT_EQ(events[2].button, int32_t{NRQ_INPUT_BUTTON_RIGHT});
  ASSERT_EQ(events[2].x, int32_t{2});
  ASSERT_EQ(events[2].y, int32_t{6});
  ASSERT_EQ(events[3].button, int32_t{NRQ_INPUT_BUTTON_MIDDLE});
  ASSERT_EQ(events[4].button, int32_t{NRQ_INPUT_BUTTON_X1});
  ASSERT_EQ(events[5].button, int32_t{NRQ_INPUT_BUTTON_X2});

  ASSERT_EQ(events[6].kind, int32_t{NRQ_INPUT_EVENT_MOUSE_MOVE});
  ASSERT_EQ(events[6].button, int32_t{NRQ_INPUT_BUTTON_NONE});
  ASSERT_EQ(events[6].x, int32_t{10});
  ASSERT_EQ(events[6].y, int32_t{5});
  ASSERT_EQ(events[7].kind, int32_t{NRQ_INPUT_EVENT_MOUSE_MOVE});
  ASSERT_EQ(events[7].button, int32_t{NRQ_INPUT_BUTTON_MIDDLE});

  ASSERT_EQ(events[8].modifiers, uint32_t{NRQ_INPUT_MOD_CTRL});
  ASSERT_EQ(events[8].button, int32_t{NRQ_INPUT_BUTTON_LEFT});

  ASSERT_EQ(events[9].kind, int32_t{NRQ_INPUT_EVENT_MOUSE_WHEEL});
  ASSERT_EQ(events[9].wheel_y, int32_t{1});
  ASSERT_EQ(events[9].wheel_x, int32_t{0});
  ASSERT_EQ(events[10].wheel_y, int32_t{-1});
  ASSERT_EQ(events[11].wheel_x, int32_t{-1});
  ASSERT_EQ(events[11].wheel_y, int32_t{0});
  ASSERT_EQ(events[12].wheel_x, int32_t{1});

  // Missing parameters are rejected deterministically.
  ASSERT_EQ(feed_text(source, "\x1b[<0;1M"), int32_t{0});
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{1});
  nrq_input_destroy(source);
}

TEST(InputTerminalTest, LegacyX10MouseReports) {
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_TERMINAL);
  ASSERT_NE(source, nullptr);
  const uint8_t press[] = {0x1b, '[', 'M', 32, 32 + 11, 32 + 6};
  const uint8_t release[] = {0x1b, '[', 'M', 32 + 3, 32 + 11, 32 + 6};
  const uint8_t wheel[] = {0x1b, '[', 'M', 32 + 64, 32 + 2, 32 + 2};
  ASSERT_EQ(nrq_input_feed_bytes(source, press,
                                 static_cast<int32_t>(sizeof(press))),
            int32_t{1});
  ASSERT_EQ(nrq_input_feed_bytes(source, release,
                                 static_cast<int32_t>(sizeof(release))),
            int32_t{1});
  ASSERT_EQ(nrq_input_feed_bytes(source, wheel,
                                 static_cast<int32_t>(sizeof(wheel))),
            int32_t{1});
  nrq_input_event events[3]{};
  ASSERT_EQ(drain(source, events, 3), 3);
  ASSERT_EQ(events[0].kind, int32_t{NRQ_INPUT_EVENT_MOUSE_DOWN});
  ASSERT_EQ(events[0].button, int32_t{NRQ_INPUT_BUTTON_LEFT});
  ASSERT_EQ(events[0].x, int32_t{10});
  ASSERT_EQ(events[0].y, int32_t{5});
  ASSERT_EQ(events[1].kind, int32_t{NRQ_INPUT_EVENT_MOUSE_UP});
  // Legacy X10 reports encode release as button code 3 without identifying the
  // button, so the portable decoder reports BUTTON_NONE rather than guessing.
  ASSERT_EQ(events[1].button, int32_t{NRQ_INPUT_BUTTON_NONE});
  ASSERT_EQ(events[2].kind, int32_t{NRQ_INPUT_EVENT_MOUSE_WHEEL});
  ASSERT_EQ(events[2].wheel_y, int32_t{1});
  ASSERT_EQ(events[2].x, int32_t{1});
  ASSERT_EQ(events[2].y, int32_t{1});
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{0});
  nrq_input_destroy(source);
}

TEST(InputTerminalTest, FocusAndResizeReports) {
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_TERMINAL);
  ASSERT_NE(source, nullptr);
  ASSERT_EQ(feed_text(source, "\x1b[I\x1b[O\x1b[8;24;80t"), int32_t{3});
  nrq_input_event events[6]{};
  ASSERT_EQ(drain(source, events, 6), 3);
  ASSERT_EQ(events[0].kind, int32_t{NRQ_INPUT_EVENT_FOCUS_GAINED});
  ASSERT_EQ(events[1].kind, int32_t{NRQ_INPUT_EVENT_FOCUS_LOST});
  ASSERT_EQ(events[2].kind, int32_t{NRQ_INPUT_EVENT_RESIZE});
  ASSERT_EQ(events[2].width, int32_t{80});
  ASSERT_EQ(events[2].height, int32_t{24});

  ASSERT_EQ(feed_text(source, "\x1b[8;0;80t"), int32_t{0});
  ASSERT_EQ(feed_text(source, "\x1b[2I"), int32_t{0});
  ASSERT_EQ(drain(source, events, 6), 0);
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{2});
  nrq_input_destroy(source);
}

TEST(InputTerminalTest, RapidMixedSequenceStressKeepsOrder) {
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_TERMINAL);
  ASSERT_NE(source, nullptr);
  std::string input;
  input.reserve(300 * 4);
  for (int index = 0; index < 300; ++index) {
    input.push_back('a');
    input += "\x1b[A";
  }
  ASSERT_EQ(feed_text(source, input.c_str()), int32_t{600});
  nrq_input_event events[600]{};
  ASSERT_EQ(drain(source, events, 600), 600);
  for (int index = 0; index < 600; ++index) {
    ASSERT_EQ(events[index].sequence, static_cast<uint64_t>(index + 1));
    if ((index % 2) == 0) {
      ASSERT_EQ(events[index].kind, int32_t{NRQ_INPUT_EVENT_TEXT});
      ASSERT_EQ(events[index].codepoint, static_cast<uint32_t>('a'));
    } else {
      ASSERT_EQ(events[index].kind, int32_t{NRQ_INPUT_EVENT_KEY_DOWN});
      ASSERT_EQ(events[index].key_code, int32_t{NRQ_INPUT_KEY_UP});
    }
  }
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{0});
  nrq_input_destroy(source);
}
