// runtime/src/resilience_queue.cpp
// S9 bounded backpressure queue with cancellation-aware bounded waits.

#include "nirqoba/runtime/resilience.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <new>

#include "nirqoba/runtime/cancel.h"
#include "resilience_internal.h"

namespace {

using Clock = std::chrono::steady_clock;

constexpr uint32_t kMaxQueueCapacity = 65536;

struct BoundedQueue {
  std::mutex mutex;
  std::condition_variable cv;
  std::deque<uint64_t> items;
  uint32_t capacity = 0;
  uint32_t waiters = 0;
  uint64_t pushed = 0;
  uint64_t popped = 0;
  uint64_t rejected = 0;
  bool closing = false;
};

Clock::time_point bounded_deadline(int64_t timeout_ms) {
  const Clock::time_point now = Clock::now();
  const int64_t limit = std::chrono::duration_cast<std::chrono::milliseconds>(
                            Clock::time_point::max() - now)
                            .count();
  if (timeout_ms > limit) timeout_ms = limit;
  return now + std::chrono::milliseconds(timeout_ms);
}

bool token_cancelled(void* token) {
  if (token == nullptr) return false;
  return nrq_cancel_token_is_cancelled(token) != 0;
}

}  // namespace

extern "C" {

int32_t nrq_resilience_queue_create(uint32_t capacity, void** out_queue) {
  if (out_queue == nullptr) return -NRQ_RESILIENCE_ERR_INVALID;
  *out_queue = nullptr;
  if (capacity == 0 || capacity > kMaxQueueCapacity) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  auto* queue = new (std::nothrow) BoundedQueue();
  if (!queue) return -NRQ_RESILIENCE_ERR_EXHAUSTED;
  queue->capacity = capacity;
  *out_queue = queue;
  return 0;
}

int32_t nrq_resilience_queue_push(void* raw_queue, uint64_t item,
                                  int64_t timeout_ms, void* cancel_token) {
  if (raw_queue == nullptr || timeout_ms < 0) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  auto* queue = static_cast<BoundedQueue*>(raw_queue);
  const Clock::time_point deadline = bounded_deadline(timeout_ms);
  std::unique_lock<std::mutex> lock(queue->mutex);
  if (queue->closing) return -NRQ_RESILIENCE_ERR_STATE;
  if (token_cancelled(cancel_token)) {
    ++queue->rejected;
    return -NRQ_RESILIENCE_ERR_CANCELLED;
  }
  if (queue->items.size() >= queue->capacity) {
    ++queue->waiters;
    for (;;) {
      if (queue->closing) {
        --queue->waiters;
        queue->cv.notify_all();
        return -NRQ_RESILIENCE_ERR_STATE;
      }
      if (token_cancelled(cancel_token)) {
        --queue->waiters;
        ++queue->rejected;
        queue->cv.notify_all();
        return -NRQ_RESILIENCE_ERR_CANCELLED;
      }
      if (queue->items.size() < queue->capacity) break;
      const Clock::time_point now = Clock::now();
      if (now >= deadline) {
        --queue->waiters;
        ++queue->rejected;
        queue->cv.notify_all();
        lock.unlock();
        const int32_t emit_status = nirq::resilience::emit_event(
            "runtime.resilience_queue_rejected", "denied", "backpressure",
            "queue.push", "queue", 0);
        return nirq::resilience::audit_blocks(emit_status)
                   ? -NRQ_RESILIENCE_ERR_AUDIT
                   : -NRQ_RESILIENCE_ERR_DEADLINE;
      }
      const Clock::time_point slice =
          std::min(deadline, now + std::chrono::milliseconds(10));
      queue->cv.wait_until(lock, slice);
    }
    --queue->waiters;
  }
  queue->items.push_back(item);
  ++queue->pushed;
  queue->cv.notify_all();
  return 0;
}

int32_t nrq_resilience_queue_pop(void* raw_queue, uint64_t* out_item,
                                 int64_t timeout_ms, void* cancel_token) {
  if (raw_queue == nullptr || out_item == nullptr || timeout_ms < 0) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  auto* queue = static_cast<BoundedQueue*>(raw_queue);
  const Clock::time_point deadline = bounded_deadline(timeout_ms);
  std::unique_lock<std::mutex> lock(queue->mutex);
  if (queue->closing) return -NRQ_RESILIENCE_ERR_STATE;
  if (token_cancelled(cancel_token)) {
    return -NRQ_RESILIENCE_ERR_CANCELLED;
  }
  if (queue->items.empty()) {
    ++queue->waiters;
    for (;;) {
      if (queue->closing) {
        --queue->waiters;
        queue->cv.notify_all();
        return -NRQ_RESILIENCE_ERR_STATE;
      }
      if (token_cancelled(cancel_token)) {
        --queue->waiters;
        queue->cv.notify_all();
        return -NRQ_RESILIENCE_ERR_CANCELLED;
      }
      if (!queue->items.empty()) break;
      const Clock::time_point now = Clock::now();
      if (now >= deadline) {
        --queue->waiters;
        queue->cv.notify_all();
        return -NRQ_RESILIENCE_ERR_DEADLINE;
      }
      const Clock::time_point slice =
          std::min(deadline, now + std::chrono::milliseconds(10));
      queue->cv.wait_until(lock, slice);
    }
    --queue->waiters;
  }
  *out_item = queue->items.front();
  queue->items.pop_front();
  ++queue->popped;
  queue->cv.notify_all();
  return 0;
}

int32_t nrq_resilience_queue_status(void* raw_queue, uint32_t* out_size,
                                    uint32_t* out_capacity,
                                    uint64_t* out_pushed,
                                    uint64_t* out_popped,
                                    uint64_t* out_rejected) {
  if (raw_queue == nullptr) return -NRQ_RESILIENCE_ERR_INVALID;
  auto* queue = static_cast<BoundedQueue*>(raw_queue);
  std::lock_guard<std::mutex> lock(queue->mutex);
  if (out_size != nullptr) {
    *out_size = static_cast<uint32_t>(queue->items.size());
  }
  if (out_capacity != nullptr) *out_capacity = queue->capacity;
  if (out_pushed != nullptr) *out_pushed = queue->pushed;
  if (out_popped != nullptr) *out_popped = queue->popped;
  if (out_rejected != nullptr) *out_rejected = queue->rejected;
  return 0;
}

int32_t nrq_resilience_queue_destroy(void* raw_queue) {
  if (raw_queue == nullptr) return 0;
  auto* queue = static_cast<BoundedQueue*>(raw_queue);
  {
    std::lock_guard<std::mutex> lock(queue->mutex);
    if (queue->closing) return 0;
    if (queue->waiters != 0) return -NRQ_RESILIENCE_ERR_STATE;
    queue->closing = true;
    queue->cv.notify_all();
  }
  // Items are caller-owned opaque 64-bit values; destroying releases storage
  // without interpreting or calling them.
  delete queue;
  return 0;
}

}  // extern "C"
