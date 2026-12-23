// Channel and stream runtime semantics.
//
// The asynchronous operations are exercised through their pending tokens: a call
// returns the task a coroutine would suspend on, and the test inspects the token
// instead of running a scheduler step, which keeps the test deterministic while
// testing the same queue transitions the compiler emits calls into.
#include "test_harness.h"

#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

#include "nirqoba/runtime/channel.h"
#include "nirqoba/runtime/scheduler.h"

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
extern "C" int64_t nrq_debug_channel_waiter_count(nrq_channel* channel);
extern "C" int64_t nrq_debug_stream_waiter_count(nrq_stream* stream);
#endif

namespace {

bool token_done(void* token) {
  return nrq_task_status(token) == NRQ_TASK_STATUS_COMPLETED;
}

int64_t token_result(void* token) { return nrq_task_extract_result(token); }

void shutdown() { nrq_scheduler_shutdown(); }

}  // namespace

TEST(ChannelTest, BoundedBufferKeepsArrivalOrder) {
  nrq_channel* channel = nrq_channel_create(3);
  EXPECT_EQ(nrq_channel_try_send(channel, 10), 1);
  EXPECT_EQ(nrq_channel_try_send(channel, 20), 1);
  EXPECT_EQ(nrq_channel_try_send(channel, 30), 1);
  EXPECT_EQ(nrq_channel_length(channel), 3);

  int64_t value = 0;
  EXPECT_EQ(nrq_channel_try_receive(channel, &value, sizeof(value)), 1);
  EXPECT_EQ(value, 10);
  EXPECT_EQ(nrq_channel_try_receive(channel, &value, sizeof(value)), 1);
  EXPECT_EQ(value, 20);
  EXPECT_EQ(nrq_channel_length(channel), 1);

  nrq_channel_release(channel);
  shutdown();
}

TEST(ChannelTest, FullBufferBackpressuresInsteadOfGrowing) {
  nrq_channel* channel = nrq_channel_create(1);
  EXPECT_EQ(nrq_channel_try_send(channel, 7), 1);
  EXPECT_EQ(nrq_channel_try_send(channel, 8), -1);

  // The asynchronous form parks a token instead of dropping the message, and a
  // receive that frees a slot completes it.
  void* parked = nrq_channel_send(channel, 8);
  EXPECT_FALSE(token_done(parked));

  int64_t value = 0;
  EXPECT_EQ(nrq_channel_try_receive(channel, &value, sizeof(value)), 1);
  EXPECT_EQ(value, 7);
  EXPECT_TRUE(token_done(parked));
  EXPECT_EQ(token_result(parked), 1);
  EXPECT_EQ(nrq_channel_length(channel), 1);

  nrq_task_release(parked);
  nrq_channel_release(channel);
  shutdown();
}

TEST(ChannelTest, RendezvousHandsTheValueStraightOver) {
  nrq_channel* channel = nrq_channel_create(0);
  int64_t value = 0;
  void* receiver = nrq_channel_receive(channel, &value, sizeof(value));
  EXPECT_FALSE(token_done(receiver));

  void* sender = nrq_channel_send(channel, 4242);
  EXPECT_TRUE(token_done(sender));
  EXPECT_TRUE(token_done(receiver));
  EXPECT_EQ(token_result(receiver), 1);
  EXPECT_EQ(value, 4242);
  EXPECT_EQ(nrq_channel_length(channel), 0);

  nrq_task_release(sender);
  nrq_task_release(receiver);
  nrq_channel_release(channel);
  shutdown();
}

TEST(ChannelTest, NarrowElementsKeepTheirLowBytes) {
  nrq_channel* channel = nrq_channel_create(1);
  EXPECT_EQ(nrq_channel_try_send(channel, 300), 1);
  bool flag = false;
  // A one-byte element takes only the low byte, which is what a `bool` payload
  // in a coroutine slot expects.
  EXPECT_EQ(nrq_channel_try_receive(channel, &flag, 1), 1);
  EXPECT_TRUE(flag);

  nrq_channel_release(channel);
  shutdown();
}

TEST(ChannelTest, CloseWakesReceiversWithFailure) {
  nrq_channel* channel = nrq_channel_create(0);
  int64_t value = 0;
  void* receiver = nrq_channel_receive(channel, &value, sizeof(value));
  EXPECT_FALSE(token_done(receiver));

  nrq_channel_close(channel);
  EXPECT_TRUE(nrq_channel_is_closed(channel));
  EXPECT_TRUE(token_done(receiver));
  EXPECT_EQ(token_result(receiver), 0);

  void* late_send = nrq_channel_send(channel, 1);
  EXPECT_TRUE(token_done(late_send));
  EXPECT_EQ(token_result(late_send), 0);

  nrq_task_release(receiver);
  nrq_task_release(late_send);
  nrq_channel_release(channel);
  shutdown();
}

TEST(ChannelTest, CloseFailsSendersThatLostTheirPeer) {
  nrq_channel* channel = nrq_channel_create(1);
  EXPECT_EQ(nrq_channel_try_send(channel, 1), 1);
  void* parked = nrq_channel_send(channel, 2);
  EXPECT_FALSE(token_done(parked));

  nrq_channel_close(channel);
  EXPECT_TRUE(token_done(parked));
  EXPECT_EQ(token_result(parked), 0);

  nrq_task_release(parked);
  nrq_channel_release(channel);
  shutdown();
}

TEST(ChannelTest, ReleaseCancelsOutstandingOperations) {
  nrq_channel* channel = nrq_channel_create(0);
  int64_t value = 0;
  void* receiver = nrq_channel_receive(channel, &value, sizeof(value));
  EXPECT_FALSE(token_done(receiver));

  nrq_channel_release(channel);
  EXPECT_EQ(nrq_task_status(receiver), NRQ_TASK_STATUS_CANCELLED);
  nrq_task_release(receiver);
  shutdown();
}

TEST(ChannelTest, StreamReadyWaitsWithoutConsuming) {
  nrq_stream* stream = nrq_stream_create(1);
  void* ready = nrq_stream_ready(stream);
  EXPECT_FALSE(token_done(ready));

  void* push = nrq_stream_push(stream, 99);
  EXPECT_TRUE(token_done(push));
  EXPECT_TRUE(token_done(ready));
  EXPECT_EQ(token_result(ready), 1);
  EXPECT_EQ(nrq_stream_length(stream), 1);

  int64_t value = 0;
  EXPECT_EQ(nrq_stream_take(stream, &value, sizeof(value)), 1);
  EXPECT_EQ(value, 99);
  // The hand-off slot is empty again, so a second take has nothing to return.
  EXPECT_EQ(nrq_stream_take(stream, &value, sizeof(value)), 0);

  nrq_task_release(push);
  nrq_task_release(ready);
  nrq_stream_release(stream);
  shutdown();
}

TEST(ChannelTest, StreamCloseEndsIterationAfterDraining) {
  nrq_stream* stream = nrq_stream_create(2);
  void* first = nrq_stream_push(stream, 5);
  void* second = nrq_stream_push(stream, 6);
  nrq_stream_close(stream);

  int64_t value = 0;
  EXPECT_TRUE(token_done(nrq_stream_ready(stream)));
  EXPECT_EQ(nrq_stream_take(stream, &value, sizeof(value)), 1);
  EXPECT_EQ(value, 5);
  EXPECT_EQ(nrq_stream_take(stream, &value, sizeof(value)), 1);
  EXPECT_EQ(value, 6);

  // Closed and drained: the next ready resolves to "done" instead of parking.
  void* done = nrq_stream_ready(stream);
  EXPECT_TRUE(token_done(done));
  EXPECT_EQ(token_result(done), 0);

  nrq_task_release(first);
  nrq_task_release(second);
  nrq_task_release(done);
  nrq_stream_release(stream);
  shutdown();
}

TEST(ChannelTest, StreamFailureReachesTheConsumer) {
  nrq_stream* stream = nrq_stream_create(1);
  nrq_stream_fail(stream, 7);
  EXPECT_EQ(nrq_stream_error(stream), 7);
  EXPECT_TRUE(nrq_stream_is_closed(stream));

  void* ready = nrq_stream_ready(stream);
  EXPECT_TRUE(token_done(ready));
  EXPECT_EQ(token_result(ready), 0);
  nrq_task_release(ready);

  nrq_stream_release(stream);
  shutdown();
}
TEST(ChannelTest, SendSkipsACancelledReceiverWithoutLosingTheMessage) {
  nrq_channel* channel = nrq_channel_create(0);
  int64_t cancelled_slot = -12345;
  int64_t live_slot = 0;

  void* cancelled =
      nrq_channel_receive(channel, &cancelled_slot, sizeof(cancelled_slot));
  ASSERT_FALSE(token_done(cancelled));
  nrq_task_cancel(cancelled);
  ASSERT_EQ(nrq_task_status(cancelled), int64_t{NRQ_TASK_STATUS_CANCELLED});

  void* live = nrq_channel_receive(channel, &live_slot, sizeof(live_slot));
  void* send = nrq_channel_send(channel, 77);
  EXPECT_TRUE(token_done(live));
  EXPECT_EQ(live_slot, int64_t{77});
  // The cancelled receiver's slot belongs to a task that no longer exists: the
  // message goes to the next live receiver and never touches that memory.
  EXPECT_EQ(cancelled_slot, int64_t{-12345});
  EXPECT_TRUE(token_done(send));

  nrq_task_release(cancelled);
  nrq_task_release(live);
  nrq_task_release(send);
  nrq_channel_release(channel);
  shutdown();
}

TEST(ChannelTest, StreamTakeTakesAParkedRendezvousSender) {
  nrq_stream* stream = nrq_stream_create(0);
  void* push = nrq_stream_push(stream, 42);
  ASSERT_FALSE(token_done(push));

  // `take` must reach a sender parked before any ready arrived instead of
  // reporting an empty stream while the producer waits.
  int64_t value = 0;
  ASSERT_EQ(nrq_stream_take(stream, &value, sizeof(value)), 1);
  ASSERT_EQ(value, int64_t{42});
  ASSERT_TRUE(token_done(push));
  ASSERT_EQ(nrq_stream_take(stream, &value, sizeof(value)), 0);

  nrq_task_release(push);
  nrq_stream_release(stream);
  shutdown();
}

TEST(ChannelTest, ReadyWaitersShareOneSlotWithoutOverwritingIt) {
  nrq_stream* stream = nrq_stream_create(0);
  void* first_ready = nrq_stream_ready(stream);
  void* second_ready = nrq_stream_ready(stream);
  ASSERT_FALSE(token_done(first_ready));
  ASSERT_FALSE(token_done(second_ready));

  void* first_push = nrq_stream_push(stream, 11);
  EXPECT_TRUE(token_done(first_ready));
  EXPECT_TRUE(token_done(second_ready));
  EXPECT_TRUE(token_done(first_push));

  int64_t value = 0;
  EXPECT_EQ(nrq_stream_take(stream, &value, sizeof(value)), 1);
  EXPECT_EQ(value, int64_t{11});

  // A second value arrives after the slot was consumed: it must not overwrite
  // the value the first ready already handed over.
  void* second_push = nrq_stream_push(stream, 22);
  EXPECT_EQ(nrq_stream_take(stream, &value, sizeof(value)), 1);
  EXPECT_EQ(value, int64_t{22});
  EXPECT_TRUE(token_done(second_push));

  nrq_task_release(first_ready);
  nrq_task_release(second_ready);
  nrq_task_release(first_push);
  nrq_task_release(second_push);
  nrq_stream_release(stream);
  shutdown();
}

TEST(ChannelTest, CancelledSenderDoesNotFillBoundedBuffer) {
  nrq_channel* channel = nrq_channel_create(1);
  EXPECT_EQ(nrq_channel_try_send(channel, 1), 1);
  void* parked = nrq_channel_send(channel, 2);
  ASSERT_FALSE(token_done(parked));
  nrq_task_cancel(parked);
  EXPECT_EQ(nrq_task_status(parked), int64_t{NRQ_TASK_STATUS_CANCELLED});

  int64_t value = 0;
  EXPECT_EQ(nrq_channel_try_receive(channel, &value, sizeof(value)), 1);
  EXPECT_EQ(value, 1);
  // The cancelled sender never committed its value, so freeing the buffer slot
  // must not move that value into the buffer.
  EXPECT_EQ(nrq_channel_length(channel), 0);
  EXPECT_EQ(nrq_channel_try_receive(channel, &value, sizeof(value)), -1);

  nrq_task_release(parked);
  nrq_channel_release(channel);
  shutdown();
}

TEST(ChannelTest, CancelledRendezvousSenderDoesNotDeliverToReceiver) {
  nrq_channel* channel = nrq_channel_create(0);
  const int64_t sentinel = -42;
  int64_t slot = sentinel;
  void* sender = nrq_channel_send(channel, 77);
  ASSERT_FALSE(token_done(sender));
  nrq_task_cancel(sender);

  void* receiver = nrq_channel_receive(channel, &slot, sizeof(slot));
  EXPECT_FALSE(token_done(receiver));
  EXPECT_EQ(slot, sentinel);
  EXPECT_EQ(nrq_channel_length(channel), 0);

  nrq_task_release(sender);
  nrq_task_release(receiver);
  nrq_channel_release(channel);
  shutdown();
}

TEST(ChannelTest, RendezvousCancelRaceNeverPartiallyCommits) {
  constexpr int kRounds = 600;
  for (int round = 0; round < kRounds; ++round) {
    nrq_channel* channel = nrq_channel_create(0);
    const int64_t sentinel = -4242;
    int64_t slot = sentinel;
    void* receiver = nrq_channel_receive(channel, &slot, sizeof(slot));
    ASSERT_FALSE(token_done(receiver));

    std::atomic<bool> go{false};
    std::thread canceller([&] {
      while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
      nrq_task_cancel(receiver);
    });
    go.store(true, std::memory_order_release);
    void* sender = nrq_channel_send(channel, 77);
    canceller.join();

    if (nrq_task_status(sender) == NRQ_TASK_STATUS_COMPLETED) {
      // The send committed only if the receiver completed with the value.
      ASSERT_EQ(token_result(sender), int64_t{1});
      ASSERT_EQ(nrq_task_status(receiver), int64_t{NRQ_TASK_STATUS_COMPLETED});
      ASSERT_EQ(token_result(receiver), int64_t{1});
      ASSERT_EQ(slot, int64_t{77});
    } else {
      // Cancellation won: no partial commit, no lost value. The still-parked
      // sender hands its value to the next receive.
      ASSERT_EQ(nrq_task_status(sender), int64_t{NRQ_TASK_STATUS_ACTIVE});
      ASSERT_EQ(nrq_task_status(receiver), int64_t{NRQ_TASK_STATUS_CANCELLED});
      ASSERT_EQ(slot, sentinel);
      int64_t delivered = sentinel;
      ASSERT_EQ(nrq_channel_try_receive(channel, &delivered, sizeof(delivered)),
                int32_t{1});
      ASSERT_EQ(delivered, int64_t{77});
      ASSERT_EQ(nrq_task_status(sender), int64_t{NRQ_TASK_STATUS_COMPLETED});
      ASSERT_EQ(token_result(sender), int64_t{1});
    }
    nrq_task_release(sender);
    nrq_task_release(receiver);
    nrq_channel_release(channel);
  }
  shutdown();
}

TEST(ChannelTest, CancelledWaitersArePrunedFromQueues) {
#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
  // Receivers behind a live head must not stay queued after an operation.
  nrq_channel* channel = nrq_channel_create(0);
  std::vector<int64_t> slots(64, -1);
  std::vector<void*> receivers;
  for (std::size_t i = 0; i < slots.size(); ++i) {
    receivers.push_back(
        nrq_channel_receive(channel, &slots[i], sizeof(slots[i])));
  }
  ASSERT_EQ(nrq_debug_channel_waiter_count(channel), int64_t{64});
  for (std::size_t i = 1; i < receivers.size(); ++i) {
    nrq_task_cancel(receivers[i]);
  }
  void* sender = nrq_channel_send(channel, 9);
  ASSERT_TRUE(token_done(sender));
  ASSERT_TRUE(token_done(receivers[0]));
  ASSERT_EQ(slots[0], int64_t{9});
  ASSERT_EQ(nrq_debug_channel_waiter_count(channel), int64_t{0});
  for (void* receiver : receivers) nrq_task_release(receiver);
  nrq_task_release(sender);
  nrq_channel_release(channel);

  // Parked senders cancelled behind a full buffer are pruned on the next
  // receive instead of being retained until shutdown.
  nrq_channel* full = nrq_channel_create(1);
  ASSERT_EQ(nrq_channel_try_send(full, 1), int32_t{1});
  std::vector<void*> senders;
  for (int i = 0; i < 32; ++i) senders.push_back(nrq_channel_send(full, 2 + i));
  for (void* parked : senders) nrq_task_cancel(parked);
  int64_t value = 0;
  ASSERT_EQ(nrq_channel_try_receive(full, &value, sizeof(value)), int32_t{1});
  ASSERT_EQ(value, int64_t{1});
  ASSERT_EQ(nrq_debug_channel_waiter_count(full), int64_t{0});
  for (void* parked : senders) nrq_task_release(parked);
  nrq_channel_release(full);

  // Stream ready waiters on the shared slot use the same pruning path.
  nrq_stream* stream = nrq_stream_create(0);
  void* live_ready = nrq_stream_ready(stream);
  std::vector<void*> dead_ready;
  for (int i = 0; i < 32; ++i) dead_ready.push_back(nrq_stream_ready(stream));
  for (void* ready : dead_ready) nrq_task_cancel(ready);
  void* push = nrq_stream_push(stream, 33);
  ASSERT_TRUE(token_done(push));
  ASSERT_TRUE(token_done(live_ready));
  ASSERT_EQ(nrq_debug_stream_waiter_count(stream), int64_t{0});
  for (void* ready : dead_ready) nrq_task_release(ready);
  nrq_task_release(live_ready);
  nrq_task_release(push);
  nrq_stream_release(stream);

  shutdown();
#endif
}

TEST(ChannelTest, CancelledRendezvousReceiverDoesNotCreateBufferSlot) {
  nrq_channel* channel = nrq_channel_create(0);
  const int64_t sentinel = -42;
  int64_t slot = sentinel;
  void* receiver = nrq_channel_receive(channel, &slot, sizeof(slot));
  ASSERT_FALSE(token_done(receiver));
  nrq_task_cancel(receiver);

  // No live receiver remains, so the unbuffered send must stay parked rather
  // than committing its value into a capacity-0 buffer.
  void* sender = nrq_channel_send(channel, 55);
  EXPECT_FALSE(token_done(sender));
  EXPECT_EQ(slot, sentinel);
  EXPECT_EQ(nrq_channel_length(channel), 0);

  // The parked sender still rendezvouses with the next receive.
  int64_t delivered = 0;
  EXPECT_EQ(nrq_channel_try_receive(channel, &delivered, sizeof(delivered)), 1);
  EXPECT_EQ(delivered, 55);
  EXPECT_TRUE(token_done(sender));

  nrq_task_release(sender);
  nrq_task_release(receiver);
  nrq_channel_release(channel);
  shutdown();
}
