#include "test_harness.h"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "nirqoba/runtime/input.h"

namespace {

int32_t feed_cstr(void* source, const char* text) {
  return nrq_input_feed_bytes(
      source, reinterpret_cast<const uint8_t*>(text),
      static_cast<int32_t>(std::strlen(text)));
}

}  // namespace

TEST(InputEdgeTest, QueueRefillsAfterOverflowWithSequenceGaps) {
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_TERMINAL);
  ASSERT_NE(source, nullptr);
  ASSERT_EQ(feed_cstr(source, "abc"), int32_t{3});
  ASSERT_EQ(nrq_input_overflow_count(source), int64_t{0});

  // Fill the queue completely, then push eight more events that must be
  // dropped.
  std::vector<nrq_input_event> drained(
      static_cast<size_t>(NRQ_INPUT_QUEUE_CAPACITY));
  ASSERT_EQ(nrq_input_read(source, drained.data(), 3, 0), int32_t{3});
  std::vector<uint8_t> filler(
      static_cast<size_t>(NRQ_INPUT_QUEUE_CAPACITY + 8), 'f');
  ASSERT_EQ(nrq_input_feed_bytes(source, filler.data(),
                                 static_cast<int32_t>(filler.size())),
            NRQ_INPUT_QUEUE_CAPACITY + 8);
  ASSERT_EQ(nrq_input_overflow_count(source), int64_t{8});
  ASSERT_EQ(nrq_input_last_sequence(source),
            static_cast<uint64_t>(3 + NRQ_INPUT_QUEUE_CAPACITY + 8));

  // Pop half, then refill; the refill events are enqueued after the gap.
  ASSERT_EQ(nrq_input_read(source, drained.data(), 500, 0), int32_t{500});
  ASSERT_EQ(drained.front().sequence, uint64_t{4});
  ASSERT_EQ(drained[499].sequence, uint64_t{503});
  ASSERT_EQ(feed_cstr(source, "XY"), int32_t{2});
  ASSERT_EQ(nrq_input_overflow_count(source), int64_t{8});

  ASSERT_EQ(nrq_input_read(source, drained.data(), NRQ_INPUT_QUEUE_CAPACITY, 0),
            NRQ_INPUT_QUEUE_CAPACITY - 500 + 2);
  ASSERT_EQ(nrq_input_read(source, drained.data(), 4, 0), int32_t{0});
  // The last two events are the refill and their sequence numbers follow the
  // dropped range rather than reusing numbers.
  ASSERT_EQ(drained[NRQ_INPUT_QUEUE_CAPACITY - 500].codepoint,
            static_cast<uint32_t>('X'));
  ASSERT_EQ(drained[NRQ_INPUT_QUEUE_CAPACITY - 500].sequence, uint64_t{1036});
  ASSERT_EQ(drained[NRQ_INPUT_QUEUE_CAPACITY - 500 + 1].codepoint,
            static_cast<uint32_t>('Y'));
  ASSERT_EQ(drained[NRQ_INPUT_QUEUE_CAPACITY - 500 + 1].sequence,
            uint64_t{1037});
  // The next event continues after the dropped+refill sequence range.
  nrq_input_event next{};
  ASSERT_EQ(feed_cstr(source, "Z"), int32_t{1});
  ASSERT_EQ(nrq_input_read(source, &next, 1, 0), int32_t{1});
  const uint64_t expected_next =
      static_cast<uint64_t>(3 + NRQ_INPUT_QUEUE_CAPACITY + 8 + 2 + 1);
  ASSERT_EQ(next.codepoint, static_cast<uint32_t>('Z'));
  ASSERT_EQ(next.sequence, expected_next);
  nrq_input_destroy(source);
}

TEST(InputEdgeTest, ConcurrentFeedAndReadPreserveOrderAndAccounting) {
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_TERMINAL);
  ASSERT_NE(source, nullptr);
  constexpr int32_t kTotal = 2000;
  std::atomic<bool> producer_done{false};
  std::atomic<int32_t> produced{0};

  std::thread producer([&]() {
    const uint8_t chunk[25] = {'a', 'a', 'a', 'a', 'a', 'a', 'a', 'a',
                               'a', 'a', 'a', 'a', 'a', 'a', 'a', 'a',
                               'a', 'a', 'a', 'a', 'a', 'a', 'a', 'a', 'a'};
    while (produced.load(std::memory_order_relaxed) < kTotal) {
      const int32_t batch = 25;
      const int32_t got = nrq_input_feed_bytes(source, chunk, batch);
      if (got > 0) produced.fetch_add(got, std::memory_order_relaxed);
      std::this_thread::yield();
    }
    producer_done.store(true, std::memory_order_release);
  });

  int32_t consumed = 0;
  uint64_t previous = 0;
  bool ordered = true;
  nrq_input_event events[64];
  for (;;) {
    const int32_t got = nrq_input_read(source, events, 64, 0);
    for (int32_t index = 0; index < got; ++index) {
      if (events[index].kind != NRQ_INPUT_EVENT_TEXT ||
          events[index].codepoint != static_cast<uint32_t>('a') ||
          events[index].sequence <= previous) {
        ordered = false;
      }
      previous = events[index].sequence;
      consumed += 1;
    }
    if (producer_done.load(std::memory_order_acquire) && got == 0) break;
    if (got == 0) std::this_thread::yield();
  }
  producer.join();

  const int64_t dropped = nrq_input_overflow_count(source);
  ASSERT_TRUE(ordered);
  ASSERT_TRUE(dropped >= 0);
  ASSERT_EQ(static_cast<int64_t>(consumed) + dropped, int64_t{kTotal});
  ASSERT_EQ(nrq_input_last_sequence(source), uint64_t{kTotal});
  // Whatever survived was delivered in strictly increasing sequence order.
  ASSERT_TRUE(previous >= 1);
  nrq_input_destroy(source);
}

TEST(InputEdgeTest, TerminalParserRejectsOversizedCsiAndOsc) {
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_TERMINAL);
  ASSERT_NE(source, nullptr);

  // More parameters than the fixed CSI parameter table holds.
  ASSERT_EQ(feed_cstr(source, "\x1b[1;2;3;4;5;6;7;8;9;10A"), int32_t{0});
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{1});

  // Incomplete SS3 sequence is resolved as malformed at flush.
  ASSERT_EQ(feed_cstr(source, "\x1bO"), int32_t{0});
  ASSERT_EQ(nrq_input_terminal_flush(source), int32_t{0});
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{2});

  // Over-long OSC payload stays pending until flushed, then resets cleanly.
  std::string long_osc = "\x1b]";
  long_osc.append(4096, 'x');
  ASSERT_EQ(nrq_input_feed_bytes(
                source, reinterpret_cast<const uint8_t*>(long_osc.data()),
                static_cast<int32_t>(long_osc.size())),
            int32_t{0});
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{2});
  ASSERT_EQ(nrq_input_terminal_flush(source), int32_t{0});
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{3});

  // Parser is usable again and sequences start from the first emitted event.
  ASSERT_EQ(feed_cstr(source, "ok"), int32_t{2});
  nrq_input_event events[2]{};
  ASSERT_EQ(nrq_input_read(source, events, 2, 0), int32_t{2});
  ASSERT_EQ(events[0].codepoint, static_cast<uint32_t>('o'));
  ASSERT_EQ(events[1].codepoint, static_cast<uint32_t>('k'));
  ASSERT_EQ(events[0].sequence, uint64_t{1});
  ASSERT_EQ(events[1].sequence, uint64_t{2});
  nrq_input_destroy(source);
}

TEST(InputEdgeTest, EscapeFollowedByOrdinaryByteKeepsBoth) {
  void* source = nrq_input_create(NRQ_INPUT_SOURCE_TERMINAL);
  ASSERT_NE(source, nullptr);
  ASSERT_EQ(feed_cstr(source, "\x1bq"), int32_t{2});
  nrq_input_event events[2]{};
  ASSERT_EQ(nrq_input_read(source, events, 2, 0), int32_t{2});
  ASSERT_EQ(events[0].kind, int32_t{NRQ_INPUT_EVENT_KEY_DOWN});
  ASSERT_EQ(events[0].key_code, int32_t{NRQ_INPUT_KEY_ESCAPE});
  ASSERT_EQ(events[1].kind, int32_t{NRQ_INPUT_EVENT_TEXT});
  ASSERT_EQ(events[1].codepoint, static_cast<uint32_t>('q'));
  ASSERT_EQ(nrq_input_malformed_count(source), int64_t{0});
  nrq_input_destroy(source);
}

TEST(InputEdgeTest, ConsoleCreateReportsExpectedStatus) {
  void* console = nrq_input_create(NRQ_INPUT_SOURCE_CONSOLE);
  if (console == nullptr) {
    const int32_t error = nrq_input_last_error();
    ASSERT_TRUE(error == NRQ_INPUT_ERR_NOT_CONSOLE ||
                error == NRQ_INPUT_ERR_IO ||
                error == NRQ_INPUT_ERR_UNSUPPORTED);
    return;
  }
  ASSERT_EQ(nrq_input_kind(console), int32_t{NRQ_INPUT_SOURCE_CONSOLE});
  ASSERT_EQ(nrq_input_is_tty(console), int32_t{1});
  ASSERT_EQ(nrq_input_console_is_raw(console), int32_t{0});
  // Restoring without enabling is a harmless no-op.
  ASSERT_EQ(nrq_input_console_raw(console, 0), int32_t{NRQ_INPUT_OK});
  ASSERT_EQ(nrq_input_console_raw(console, 1), int32_t{NRQ_INPUT_OK});
  ASSERT_EQ(nrq_input_console_is_raw(console), int32_t{1});
  // Enabling twice is idempotent and keeps the original saved mode.
  ASSERT_EQ(nrq_input_console_raw(console, 1), int32_t{NRQ_INPUT_OK});
  ASSERT_EQ(nrq_input_console_raw(console, 0), int32_t{NRQ_INPUT_OK});
  ASSERT_EQ(nrq_input_console_is_raw(console), int32_t{0});
  // Destroying while raw restores the saved mode as part of cleanup.
  ASSERT_EQ(nrq_input_console_raw(console, 1), int32_t{NRQ_INPUT_OK});
  nrq_input_destroy(console);
  ASSERT_EQ(nrq_input_console_is_raw(console), int32_t{NRQ_INPUT_ERR_INVALID});
}
