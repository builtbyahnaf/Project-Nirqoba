#include "test_harness.h"

#include <cstdint>
#include <cstring>
#include <thread>
#include <vector>

#include "nirqoba/runtime/input.h"

namespace {

int32_t feed_cstr(void* handle, const char* text) {
  return nrq_input_feed_bytes(
      handle, reinterpret_cast<const uint8_t*>(text),
      static_cast<int32_t>(std::strlen(text)));
}

}  // namespace

TEST(InputTest, TerminalSourceLifecycleAndInvalidHandles) {
  const int64_t baseline = nrq_input_live_count();
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_TERMINAL);
  ASSERT_NE(source, nullptr);
  ASSERT_EQ(nrq_input_live_count(), baseline + 1);
  ASSERT_EQ(nrq_input_kind(source), int32_t{NRQ_INPUT_SOURCE_TERMINAL});
  ASSERT_EQ(nrq_input_is_tty(source), int32_t{0});
  ASSERT_EQ(nrq_input_wait(source, 0), int32_t{0});
  ASSERT_EQ(nrq_input_wait(source, -1), int32_t{0});
  ASSERT_EQ(nrq_input_overflow_count(source), int64_t{0});
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{0});
  ASSERT_EQ(nrq_input_last_sequence(source), uint64_t{0});

  nrq_input_destroy(source);
  ASSERT_EQ(nrq_input_live_count(), baseline);

  // Destroying is idempotent and stale tokens are rejected without being
  // dereferenced.
  nrq_input_destroy(source);
  nrq_input_destroy(nullptr);
  ASSERT_EQ(nrq_input_kind(source), int32_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(nrq_input_last_error(), int32_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(nrq_input_is_tty(source), int32_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(nrq_input_overflow_count(source), int64_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(nrq_input_last_sequence(source), uint64_t{0});
  nrq_input_event event{};
  ASSERT_EQ(nrq_input_read(source, &event, 1, 0), int32_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(feed_cstr(source, "a"), int32_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(nrq_input_terminal_flush(source), int32_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(nrq_input_window_feed(source, nullptr, 0x0100, 65, 0),
            int32_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(nrq_input_console_raw(source, 1), int32_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(nrq_input_console_is_raw(source), int32_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(nrq_input_wait(nullptr, 0), int32_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(nrq_input_kind(nullptr), int32_t{NRQ_INPUT_ERR_INVALID});
}

TEST(InputTest, CreateRejectsUnknownKindAndValidatesArguments) {
  ASSERT_EQ(nrq_input_create(0), nullptr);
  ASSERT_EQ(nrq_input_last_error(), int32_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(nrq_input_create(99), nullptr);
  ASSERT_EQ(nrq_input_last_error(), int32_t{NRQ_INPUT_ERR_INVALID});

  void* source = nrq_input_create(NRQ_INPUT_SOURCE_TERMINAL);
  ASSERT_NE(source, nullptr);
  ASSERT_EQ(nrq_input_last_error(), int32_t{NRQ_INPUT_OK});

  ASSERT_EQ(nrq_input_wait(source, -2), int32_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(nrq_input_last_error(), int32_t{NRQ_INPUT_ERR_INVALID});
  // A successful call clears the recorded error.
  ASSERT_EQ(nrq_input_kind(source), int32_t{NRQ_INPUT_SOURCE_TERMINAL});
  ASSERT_EQ(nrq_input_last_error(), int32_t{NRQ_INPUT_OK});

  nrq_input_event event{};
  ASSERT_EQ(nrq_input_read(source, nullptr, 1, 0),
            int32_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(nrq_input_read(source, &event, -1, 0),
            int32_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(nrq_input_read(source, &event, 1, -5),
            int32_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(nrq_input_read(source, nullptr, 0, 0), int32_t{0});
  ASSERT_EQ(nrq_input_read(source, &event, 0, -1), int32_t{0});

  const uint8_t byte = 'x';
  ASSERT_EQ(nrq_input_feed_bytes(source, nullptr, 1),
            int32_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(nrq_input_feed_bytes(source, &byte, -1),
            int32_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(nrq_input_feed_bytes(source, nullptr, 0), int32_t{0});
  nrq_input_destroy(source);
}

TEST(InputTest, WrongSourceKindIsRejected) {
  void* terminal = nrq_input_create(NRQ_INPUT_SOURCE_TERMINAL);
  ASSERT_NE(terminal, nullptr);
  const uint8_t byte = 'a';
  ASSERT_EQ(nrq_input_feed_bytes(terminal, &byte, 1), int32_t{1});
  ASSERT_EQ(nrq_input_terminal_flush(terminal), int32_t{0});
  ASSERT_EQ(nrq_input_console_raw(terminal, 1), int32_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(nrq_input_console_is_raw(terminal),
            int32_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(nrq_input_window_feed(terminal, nullptr, 0, 0, 0),
            int32_t{NRQ_INPUT_ERR_INVALID});

  nrq_input_event event{};
  ASSERT_EQ(nrq_input_read(terminal, &event, 1, 0), int32_t{1});
  nrq_input_destroy(terminal);
}

TEST(InputTest, LastErrorIsThreadLocal) {
  void* bad = reinterpret_cast<void*>(static_cast<uintptr_t>(0xDEADBEEFULL));
  ASSERT_EQ(nrq_input_kind(bad), int32_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(nrq_input_last_error(), int32_t{NRQ_INPUT_ERR_INVALID});

  int32_t seen_before = -99;
  int32_t seen_after = -99;
  std::thread worker([&]() {
    seen_before = nrq_input_last_error();
    nrq_input_kind(bad);
    seen_after = nrq_input_last_error();
  });
  worker.join();
  ASSERT_EQ(seen_before, int32_t{NRQ_INPUT_OK});
  ASSERT_EQ(seen_after, int32_t{NRQ_INPUT_ERR_INVALID});
  ASSERT_EQ(nrq_input_last_error(), int32_t{NRQ_INPUT_ERR_INVALID});
}

TEST(InputTest, ReadCopiesEventsInSequenceOrder) {
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_TERMINAL);
  ASSERT_NE(source, nullptr);
  const char* text = "abc";
  ASSERT_EQ(nrq_input_feed_bytes(source, reinterpret_cast<const uint8_t*>(text),
                                 3),
            int32_t{3});
  ASSERT_EQ(nrq_input_wait(source, -1), int32_t{1});

  nrq_input_event events[4]{};
  ASSERT_EQ(nrq_input_read(source, events, 4, -1), int32_t{3});
  uint64_t previous_time = 0;
  for (int index = 0; index < 3; ++index) {
    ASSERT_EQ(events[index].kind, int32_t{NRQ_INPUT_EVENT_TEXT});
    ASSERT_EQ(events[index].source_kind, int32_t{NRQ_INPUT_SOURCE_TERMINAL});
    ASSERT_EQ(events[index].codepoint, static_cast<uint32_t>('a' + index));
    ASSERT_EQ(events[index].repeat_count, int32_t{1});
    ASSERT_EQ(events[index].modifiers, uint32_t{0});
    ASSERT_EQ(events[index].flags, uint32_t{0});
    ASSERT_EQ(events[index].sequence, static_cast<uint64_t>(index + 1));
    ASSERT_TRUE(events[index].timestamp_ns > 0);
    ASSERT_TRUE(static_cast<uint64_t>(events[index].timestamp_ns) >=
                previous_time);
    previous_time = static_cast<uint64_t>(events[index].timestamp_ns);
  }
  ASSERT_EQ(nrq_input_last_sequence(source), uint64_t{3});
  // The buffer was copied out; the queue is now empty and the caller owns the
  // values without any runtime-side pointers.
  ASSERT_EQ(nrq_input_read(source, events, 4, 0), int32_t{0});
  ASSERT_EQ(nrq_input_wait(source, 0), int32_t{0});
  nrq_input_destroy(source);
}

TEST(InputTest, QueueOverflowDropsNewestAdvancesSequenceAndCounts) {
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_TERMINAL);
  ASSERT_NE(source, nullptr);
  constexpr int32_t kFed = NRQ_INPUT_QUEUE_CAPACITY + 76;
  std::vector<uint8_t> bytes(static_cast<size_t>(kFed), 'q');
  const int32_t generated =
      nrq_input_feed_bytes(source, bytes.data(), static_cast<int32_t>(bytes.size()));
  ASSERT_EQ(generated, kFed);
  ASSERT_EQ(nrq_input_overflow_count(source), int64_t{76});
  ASSERT_EQ(nrq_input_last_sequence(source), static_cast<uint64_t>(kFed));
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{0});

  std::vector<nrq_input_event> events(static_cast<size_t>(NRQ_INPUT_QUEUE_CAPACITY));
  const int32_t popped = nrq_input_read(
      source, events.data(), NRQ_INPUT_QUEUE_CAPACITY, 0);
  ASSERT_EQ(popped, int32_t{NRQ_INPUT_QUEUE_CAPACITY});
  ASSERT_EQ(events.front().sequence, uint64_t{1});
  ASSERT_EQ(events.back().sequence,
            static_cast<uint64_t>(NRQ_INPUT_QUEUE_CAPACITY));
  ASSERT_EQ(events.front().codepoint, static_cast<uint32_t>('q'));
  // Dropped events still consumed sequence numbers, so the next generated event
  // makes the gap observable.
  ASSERT_EQ(feed_cstr(source, "z"), int32_t{1});
  nrq_input_event next{};
  ASSERT_EQ(nrq_input_read(source, &next, 1, 0), int32_t{1});
  ASSERT_EQ(next.codepoint, static_cast<uint32_t>('z'));
  ASSERT_EQ(next.sequence, static_cast<uint64_t>(kFed + 1));
  ASSERT_EQ(nrq_input_overflow_count(source), int64_t{76});
  nrq_input_destroy(source);
}

TEST(InputTest, TerminalFlushResolvesDanglingSequences) {
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_TERMINAL);
  ASSERT_NE(source, nullptr);

  ASSERT_EQ(feed_cstr(source, "\x1b"), int32_t{0});
  ASSERT_EQ(nrq_input_wait(source, 0), int32_t{0});
  ASSERT_EQ(nrq_input_terminal_flush(source), int32_t{1});
  nrq_input_event event{};
  ASSERT_EQ(nrq_input_read(source, &event, 1, 0), int32_t{1});
  ASSERT_EQ(event.kind, int32_t{NRQ_INPUT_EVENT_KEY_DOWN});
  ASSERT_EQ(event.key_code, int32_t{NRQ_INPUT_KEY_ESCAPE});
  ASSERT_EQ(event.sequence, uint64_t{1});
  // Flushing an idle parser is a harmless no-op.
  ASSERT_EQ(nrq_input_terminal_flush(source), int32_t{0});
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{0});

  // A truncated UTF-8 scalar flushes to one replacement character and counts as
  // malformed exactly once.
  ASSERT_EQ(feed_cstr(source, "\xE2\x82"), int32_t{0});
  ASSERT_EQ(nrq_input_terminal_flush(source), int32_t{1});
  ASSERT_EQ(nrq_input_read(source, &event, 1, 0), int32_t{1});
  ASSERT_EQ(event.kind, int32_t{NRQ_INPUT_EVENT_TEXT});
  ASSERT_EQ(event.codepoint, uint32_t{0xFFFD});
  ASSERT_EQ(event.sequence, uint64_t{2});
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{1});
  ASSERT_EQ(nrq_input_terminal_flush(source), int32_t{0});
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{1});

  // An incomplete CSI sequence is discarded and counted as malformed.
  ASSERT_EQ(feed_cstr(source, "\x1b[1;"), int32_t{0});
  ASSERT_EQ(nrq_input_terminal_flush(source), int32_t{0});
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{2});
  ASSERT_EQ(nrq_input_last_sequence(source), uint64_t{2});

  // The parser is clean after flush and accepts ordinary input again.
  ASSERT_EQ(feed_cstr(source, "k"), int32_t{1});
  ASSERT_EQ(nrq_input_read(source, &event, 1, 0), int32_t{1});
  ASSERT_EQ(event.codepoint, static_cast<uint32_t>('k'));
  ASSERT_EQ(event.sequence, uint64_t{3});
  nrq_input_destroy(source);
}
