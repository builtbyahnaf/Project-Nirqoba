// Typed channels and asynchronous streams.
//
// Both are built on one queue core. A send either finds a waiting receiver (a
// direct hand-off), fits in the buffer, or parks a pending token; a receive
// either takes a buffered message, takes a parked sender's message, or parks a
// pending token of its own. Parking is never a thread block: it is a suspended
// task the scheduler wakes, so a worker thread stays free while a coroutine
// waits on a channel.
//
// The lock is per channel and is never held across a scheduler wait: resolving a
// token takes the schedular's own locks but never a channel's, so there is no
// lock cycle between the two.
#include "nirqoba/runtime/channel.h"

#include <cstring>
#include <deque>
#include <mutex>

#include "nirqoba/runtime/scheduler.h"

namespace {

struct RecvWait {
  void* token = nullptr;
  void* out = nullptr;
  int64_t out_size = 0;
  // Set when the waiter writes into a stream's hand-off slot rather than into a
  // coroutine local.
  bool* present_flag = nullptr;
};

struct SendWait {
  void* token = nullptr;
  int64_t value = 0;
};

// Messages travel as their 64-bit representation. Narrow element types keep only
// the low bytes, which is what the compiler's unpacking expects.
void write_value(void* out, int64_t bits, int64_t size) {
  if (out == nullptr) return;
  if (size <= 0 || size > 8) size = 8;
  std::memcpy(out, &bits, static_cast<std::size_t>(size));
}

}  // namespace

struct nrq_channel {
  std::mutex mutex;
  std::deque<int64_t> buffer;
  std::deque<SendWait> senders;
  std::deque<RecvWait> receivers;
  int64_t capacity = 0;
  bool closed = false;
};

namespace {

// Advances the queue until nothing more can be satisfied. Called with the lock
// held after every state change. Each step is one message movement, so the loop
// drains a buffer into waiting receivers and then lets parked senders refill it.
void wake_waiters(nrq_channel& channel) {
  for (;;) {
    bool progress = false;

    if (!channel.receivers.empty()) {
      const RecvWait waiter = channel.receivers.front();
      if (!channel.buffer.empty()) {
        const int64_t value = channel.buffer.front();
        channel.buffer.pop_front();
        channel.receivers.pop_front();
        write_value(waiter.out, value, waiter.out_size);
        if (waiter.present_flag != nullptr) *waiter.present_flag = true;
        nrq_task_resolve(waiter.token, 1);
        progress = true;
      } else if (channel.closed) {
        channel.receivers.pop_front();
        nrq_task_resolve(waiter.token, 0);
        progress = true;
      }
    }

    if (!channel.senders.empty()) {
      const SendWait waiter = channel.senders.front();
      if (channel.closed) {
        channel.senders.pop_front();
        nrq_task_resolve(waiter.token, 0);
        progress = true;
      } else if (channel.capacity != 0 &&
                 (channel.capacity < 0 ||
                  static_cast<int64_t>(channel.buffer.size()) < channel.capacity)) {
        channel.senders.pop_front();
        channel.buffer.push_back(waiter.value);
        nrq_task_resolve(waiter.token, 1);
        progress = true;
      } else if (channel.capacity == 0 && !channel.receivers.empty()) {
        // Rendezvous: the value goes straight from the sender to the receiver,
        // so neither side needs a buffer slot to hold it in between.
        const RecvWait receiver = channel.receivers.front();
        channel.receivers.pop_front();
        channel.senders.pop_front();
        write_value(receiver.out, waiter.value, receiver.out_size);
        if (receiver.present_flag != nullptr) *receiver.present_flag = true;
        nrq_task_resolve(receiver.token, 1);
        nrq_task_resolve(waiter.token, 1);
        progress = true;
      }
    }

    if (!progress) break;
  }
}

bool has_room_locked(const nrq_channel& channel) {
  return channel.capacity != 0 &&
         (channel.capacity < 0 ||
          static_cast<int64_t>(channel.buffer.size()) < channel.capacity);
}

void* send_locked(nrq_channel& channel, int64_t value) {
  void* token = nrq_task_pending();
  channel.senders.push_back(SendWait{token, value});
  wake_waiters(channel);
  return token;
}

void* receive_locked(nrq_channel& channel, void* out, int64_t out_size,
                     bool* present_flag) {
  void* token = nrq_task_pending();
  channel.receivers.push_back(RecvWait{token, out, out_size, present_flag});
  wake_waiters(channel);
  return token;
}

// Cancels every operation still queued on a channel that is going away, so no
// coroutine is left waiting on a queue nobody will feed.
void abort_waiters_locked(nrq_channel& channel, std::deque<SendWait>& senders,
                          std::deque<RecvWait>& receivers) {
  senders.swap(channel.senders);
  receivers.swap(channel.receivers);
  channel.closed = true;
}

}  // namespace

extern "C" {

nrq_channel* nrq_channel_create(int64_t capacity) {
  auto* channel = new nrq_channel();
  channel->capacity = capacity < 0 ? -1 : capacity;
  return channel;
}

void nrq_channel_release(nrq_channel* channel) {
  if (channel == nullptr) return;
  std::deque<SendWait> senders;
  std::deque<RecvWait> receivers;
  {
    std::lock_guard<std::mutex> lock(channel->mutex);
    abort_waiters_locked(*channel, senders, receivers);
  }
  for (const SendWait& waiter : senders) nrq_task_resolve_cancelled(waiter.token);
  for (const RecvWait& waiter : receivers) nrq_task_resolve_cancelled(waiter.token);
  delete channel;
}

void* nrq_channel_send(nrq_channel* channel, int64_t value) {
  if (channel == nullptr) return nullptr;
  std::lock_guard<std::mutex> lock(channel->mutex);
  return send_locked(*channel, value);
}

void* nrq_channel_receive(nrq_channel* channel, void* out, int64_t out_size) {
  if (channel == nullptr) return nullptr;
  std::lock_guard<std::mutex> lock(channel->mutex);
  return receive_locked(*channel, out, out_size, nullptr);
}

int32_t nrq_channel_try_send(nrq_channel* channel, int64_t value) {
  if (channel == nullptr) return 0;
  std::lock_guard<std::mutex> lock(channel->mutex);
  if (channel->closed) return 0;
  if (!channel->receivers.empty()) {
    const RecvWait receiver = channel->receivers.front();
    channel->receivers.pop_front();
    write_value(receiver.out, value, receiver.out_size);
    if (receiver.present_flag != nullptr) *receiver.present_flag = true;
    nrq_task_resolve(receiver.token, 1);
    wake_waiters(*channel);
    return 1;
  }
  if (has_room_locked(*channel)) {
    channel->buffer.push_back(value);
    wake_waiters(*channel);
    return 1;
  }
  return -1;
}

int32_t nrq_channel_try_receive(nrq_channel* channel, void* out, int64_t out_size) {
  if (channel == nullptr) return 0;
  std::lock_guard<std::mutex> lock(channel->mutex);
  if (!channel->buffer.empty()) {
    const int64_t value = channel->buffer.front();
    channel->buffer.pop_front();
    write_value(out, value, out_size);
    wake_waiters(*channel);
    return 1;
  }
  if (!channel->senders.empty()) {
    const SendWait sender = channel->senders.front();
    channel->senders.pop_front();
    write_value(out, sender.value, out_size);
    nrq_task_resolve(sender.token, 1);
    wake_waiters(*channel);
    return 1;
  }
  if (channel->closed) return 0;
  return -1;
}

void nrq_channel_close(nrq_channel* channel) {
  if (channel == nullptr) return;
  std::lock_guard<std::mutex> lock(channel->mutex);
  channel->closed = true;
  wake_waiters(*channel);
}

int64_t nrq_channel_length(nrq_channel* channel) {
  if (channel == nullptr) return 0;
  std::lock_guard<std::mutex> lock(channel->mutex);
  return static_cast<int64_t>(channel->buffer.size());
}

int32_t nrq_channel_is_closed(nrq_channel* channel) {
  if (channel == nullptr) return 1;
  std::lock_guard<std::mutex> lock(channel->mutex);
  return channel->closed ? 1 : 0;
}

}  // extern "C"

// A stream is a channel whose receive side writes into one hand-off slot. That
// is what lets `ready` wait for a value without consuming it: the value is
// already in the stream's own slot when the await returns, so `take` is a plain
// non-suspending pop.
struct nrq_stream {
  nrq_channel core;
  int64_t current = 0;
  bool current_present = false;
  int64_t error_code = 0;
};

extern "C" {

nrq_stream* nrq_stream_create(int64_t capacity) {
  auto* stream = new nrq_stream();
  stream->core.capacity = capacity < 0 ? -1 : capacity;
  return stream;
}

void nrq_stream_release(nrq_stream* stream) {
  if (stream == nullptr) return;
  std::deque<SendWait> senders;
  std::deque<RecvWait> receivers;
  {
    std::lock_guard<std::mutex> lock(stream->core.mutex);
    abort_waiters_locked(stream->core, senders, receivers);
  }
  for (const SendWait& waiter : senders) nrq_task_resolve_cancelled(waiter.token);
  for (const RecvWait& waiter : receivers) nrq_task_resolve_cancelled(waiter.token);
  delete stream;
}

void* nrq_stream_push(nrq_stream* stream, int64_t value) {
  if (stream == nullptr) return nullptr;
  std::lock_guard<std::mutex> lock(stream->core.mutex);
  return send_locked(stream->core, value);
}

void* nrq_stream_ready(nrq_stream* stream) {
  if (stream == nullptr) return nullptr;
  std::lock_guard<std::mutex> lock(stream->core.mutex);
  void* token = nrq_task_pending();
  if (stream->current_present) {
    nrq_task_resolve(token, 1);
    return token;
  }
  stream->core.receivers.push_back(
      RecvWait{token, &stream->current, 8, &stream->current_present});
  wake_waiters(stream->core);
  return token;
}

int32_t nrq_stream_take(nrq_stream* stream, void* out, int64_t out_size) {
  if (stream == nullptr) return 0;
  int64_t value = 0;
  {
    std::lock_guard<std::mutex> lock(stream->core.mutex);
    if (stream->current_present) {
      value = stream->current;
      stream->current_present = false;
    } else if (!stream->core.buffer.empty()) {
      // Nothing was handed over yet, so the oldest buffered element is next.
      value = stream->core.buffer.front();
      stream->core.buffer.pop_front();
    } else {
      return 0;
    }
    // The slot is free again, so a sender parked on a rendezvous can move in.
    wake_waiters(stream->core);
  }
  write_value(out, value, out_size);
  return 1;
}

void nrq_stream_close(nrq_stream* stream) {
  if (stream == nullptr) return;
  std::lock_guard<std::mutex> lock(stream->core.mutex);
  stream->core.closed = true;
  wake_waiters(stream->core);
}

void nrq_stream_fail(nrq_stream* stream, int64_t error_code) {
  if (stream == nullptr) return;
  std::lock_guard<std::mutex> lock(stream->core.mutex);
  stream->error_code = error_code != 0 ? error_code : 1;
  stream->core.closed = true;
  wake_waiters(stream->core);
}

int64_t nrq_stream_error(nrq_stream* stream) {
  if (stream == nullptr) return 0;
  std::lock_guard<std::mutex> lock(stream->core.mutex);
  return stream->error_code;
}

int64_t nrq_stream_length(nrq_stream* stream) {
  if (stream == nullptr) return 0;
  std::lock_guard<std::mutex> lock(stream->core.mutex);
  const int64_t buffered = static_cast<int64_t>(stream->core.buffer.size());
  return stream->current_present ? buffered + 1 : buffered;
}

int32_t nrq_stream_is_closed(nrq_stream* stream) {
  if (stream == nullptr) return 1;
  std::lock_guard<std::mutex> lock(stream->core.mutex);
  return stream->core.closed ? 1 : 0;
}

}  // extern "C"
