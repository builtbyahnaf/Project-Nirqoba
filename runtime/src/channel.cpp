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
#include "scheduler_internal.h"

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

bool has_room_locked(const nrq_channel& channel) {
  return channel.capacity != 0 &&
         (channel.capacity < 0 ||
          static_cast<int64_t>(channel.buffer.size()) < channel.capacity);
}

// Hands one message to a waiting receiver. The write happens inside the
// scheduler while the waiter is still pending, so a receiver that was cancelled
// never has its slot (which lives in the coroutine frame) touched, and the
// message stays with the caller for the next live receiver.
bool deliver_to_receiver(const RecvWait& waiter, int64_t value) {
  if (nrq_task_try_deliver(waiter.token, value, waiter.out, waiter.out_size) == 0) {
    return false;
  }
  if (waiter.present_flag != nullptr) *waiter.present_flag = true;
  return true;
}

// Delivers `value` to the first live receiver, dropping entries whose tokens
// were cancelled. Answers false when no live receiver is queued, in which case
// the caller still owns the message.
bool deliver_to_first_receiver_locked(nrq_channel& channel, int64_t value) {
  while (!channel.receivers.empty()) {
    const RecvWait waiter = channel.receivers.front();
    channel.receivers.pop_front();
    if (!deliver_to_receiver(waiter, value)) continue;
    if (waiter.present_flag != nullptr) {
      // A stream's waiters all observe one hand-off slot. Once it holds this
      // value, every other ready parked on the slot is satisfied by the same
      // value and must not write over it.
      for (auto it = channel.receivers.begin(); it != channel.receivers.end();) {
        if (it->present_flag != nullptr) {
          nrq_task_try_resolve(it->token, 1);
          it = channel.receivers.erase(it);
        } else {
          ++it;
        }
      }
    }
    return true;
  }
  return false;
}

// Drops every queued waiter whose token already terminated, consuming the
// queue's resolver reference. Cancelled waiters therefore do not accumulate
// behind a live head of line until some later operation happens to reach them.
void prune_cancelled_locked(nrq_channel& channel) {
  for (auto it = channel.receivers.begin(); it != channel.receivers.end();) {
    if (nrq_task_status(it->token) == NRQ_TASK_STATUS_ACTIVE) {
      ++it;
      continue;
    }
    const RecvWait waiter = *it;
    it = channel.receivers.erase(it);
    nrq_task_try_resolve(waiter.token, 0);
  }
  for (auto it = channel.senders.begin(); it != channel.senders.end();) {
    if (nrq_task_status(it->token) == NRQ_TASK_STATUS_ACTIVE) {
      ++it;
      continue;
    }
    const SendWait waiter = *it;
    it = channel.senders.erase(it);
    nrq_task_try_resolve(waiter.token, 0);
  }
}

// Advances the queue until nothing more can be satisfied. Called with the lock
// held after every state change. Each step is one message movement, so the loop
// drains a buffer into waiting receivers and then lets parked senders refill it.
void wake_waiters(nrq_channel& channel) {
  prune_cancelled_locked(channel);
  for (;;) {
    bool progress = false;

    // Buffered messages go to waiting receivers first. A cancelled receiver is
    // dropped without consuming the value, so it stays for the next one.
    while (!channel.receivers.empty() && !channel.buffer.empty()) {
      const int64_t value = channel.buffer.front();
      if (!deliver_to_first_receiver_locked(channel, value)) break;
      channel.buffer.pop_front();
      progress = true;
    }

    if (channel.closed) {
      while (!channel.receivers.empty()) {
        const RecvWait waiter = channel.receivers.front();
        channel.receivers.pop_front();
        nrq_task_try_resolve(waiter.token, 0);
        progress = true;
      }
      while (!channel.senders.empty()) {
        const SendWait waiter = channel.senders.front();
        channel.senders.pop_front();
        nrq_task_try_resolve(waiter.token, 0);
        progress = true;
      }
      if (!progress) break;
      continue;
    }

    if (!channel.senders.empty()) {
      const SendWait sender = channel.senders.front();
      if (has_room_locked(channel)) {
        // Resolve the sender before committing its value: a sender token that
        // was cancelled in the meantime never sent, so its value must not enter
        // the buffer.
        channel.senders.pop_front();
        if (nrq_task_try_resolve(sender.token, 1) != 0) {
          channel.buffer.push_back(sender.value);
        }
        progress = true;
      } else if (channel.capacity == 0 && !channel.receivers.empty()) {
        // Rendezvous: commit the sender and receiver together so cancellation
        // of either side can never lose the value or complete a send without a
        // live receiver. On failure a still-pending sender stays parked with
        // its resolver reference intact; terminal entries are pruned.
        const RecvWait receiver = channel.receivers.front();
        const int32_t committed = nrq_task_try_rendezvous(
            sender.token, sender.value, receiver.token, receiver.out,
            receiver.out_size);
        if (committed != 0) {
          channel.senders.pop_front();
          channel.receivers.pop_front();
          if (receiver.present_flag != nullptr) {
            // Every ready parked on a stream's hand-off slot is satisfied by
            // the same value; only the first one wrote it.
            *receiver.present_flag = true;
            for (auto it = channel.receivers.begin();
                 it != channel.receivers.end();) {
              if (it->present_flag != nullptr) {
                nrq_task_try_resolve(it->token, 1);
                it = channel.receivers.erase(it);
              } else {
                ++it;
              }
            }
          }
          progress = true;
        } else {
          if (nrq_task_status(sender.token) != NRQ_TASK_STATUS_ACTIVE) {
            channel.senders.pop_front();
            nrq_task_try_resolve(sender.token, 0);
            progress = true;
          }
          if (!channel.receivers.empty() &&
              nrq_task_status(channel.receivers.front().token) !=
                  NRQ_TASK_STATUS_ACTIVE) {
            const RecvWait dead = channel.receivers.front();
            channel.receivers.pop_front();
            nrq_task_try_resolve(dead.token, 0);
            progress = true;
          }
          if (!progress) break;
        }
      }
    }

    if (!progress) break;
  }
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
  prune_cancelled_locked(*channel);
  if (channel->closed) return 0;
  if (deliver_to_first_receiver_locked(*channel, value)) {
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
  prune_cancelled_locked(*channel);
  if (!channel->buffer.empty()) {
    const int64_t value = channel->buffer.front();
    channel->buffer.pop_front();
    write_value(out, value, out_size);
    wake_waiters(*channel);
    return 1;
  }
  // A parked sender's message is available before it is ever buffered. A sender
  // whose token was cancelled never committed its value, so it is skipped and
  // the next live one is tried.
  while (!channel->senders.empty()) {
    const SendWait sender = channel->senders.front();
    channel->senders.pop_front();
    if (nrq_task_try_resolve(sender.token, 1) == 0) continue;
    write_value(out, sender.value, out_size);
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
    prune_cancelled_locked(stream->core);
    if (stream->current_present) {
      value = stream->current;
      stream->current_present = false;
    } else if (!stream->core.buffer.empty()) {
      // Nothing was handed over yet, so the oldest buffered element is next.
      value = stream->core.buffer.front();
      stream->core.buffer.pop_front();
    } else {
      // A rendezvous sender parked before any ready arrived already holds the
      // next element. `take` must reach it directly instead of reporting an
      // empty stream while the producer waits forever. A cancelled sender never
      // committed its value, so it is skipped.
      bool taken = false;
      while (!stream->core.senders.empty()) {
        const SendWait sender = stream->core.senders.front();
        stream->core.senders.pop_front();
        if (nrq_task_try_resolve(sender.token, 1) == 0) continue;
        value = sender.value;
        taken = true;
        break;
      }
      if (!taken) return 0;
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

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
int64_t nrq_debug_channel_waiter_count(nrq_channel* channel) {
  if (channel == nullptr) return 0;
  std::lock_guard<std::mutex> lock(channel->mutex);
  return static_cast<int64_t>(channel->senders.size() + channel->receivers.size());
}

int64_t nrq_debug_stream_waiter_count(nrq_stream* stream) {
  if (stream == nullptr) return 0;
  std::lock_guard<std::mutex> lock(stream->core.mutex);
  return static_cast<int64_t>(stream->core.senders.size() +
                              stream->core.receivers.size());
}
#endif

}  // extern "C"
