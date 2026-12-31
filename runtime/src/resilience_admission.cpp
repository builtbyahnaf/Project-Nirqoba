// runtime/src/resilience_admission.cpp
// S9 resource-aware admission control and explicit degraded/recovery states.

#include "nirqoba/runtime/resilience.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <limits>
#include <mutex>
#include <new>
#include <string>

#include "nirqoba/runtime/cancel.h"
#include "resilience_internal.h"

namespace {

using Clock = std::chrono::steady_clock;

constexpr uint32_t kMaxSlots = 65536;

struct Admission {
  std::mutex mutex;
  std::condition_variable cv;
  uint32_t max_inflight = 0;
  uint32_t max_pending = 0;
  uint32_t inflight = 0;
  uint32_t pending = 0;
  uint32_t state = NRQ_RESILIENCE_ADMISSION_NORMAL;
  uint64_t granted = 0;
  uint64_t completed = 0;
  uint64_t rejected_exhausted = 0;
  uint64_t rejected_degraded = 0;
  uint64_t rejected_cancelled = 0;
  uint64_t rejected_deadline = 0;
  int32_t last_error = 0;
  bool closing = false;
};

int32_t emit_rejection(const char* reason, const char* outcome,
                       int32_t error_code) {
  const int32_t emit_status = nirq::resilience::emit_event(
      "runtime.resilience_admission_rejected", outcome, reason,
      "admission.acquire", "admission", static_cast<int64_t>(error_code));
  return nirq::resilience::audit_blocks(emit_status)
             ? -NRQ_RESILIENCE_ERR_AUDIT
             : error_code;
}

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

int32_t nrq_admission_create(uint32_t max_inflight, uint32_t max_pending,
                             void** out_admission) {
  if (out_admission == nullptr) return -NRQ_RESILIENCE_ERR_INVALID;
  *out_admission = nullptr;
  if (max_inflight == 0 || max_inflight > kMaxSlots ||
      max_pending > kMaxSlots) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  auto* admission = new (std::nothrow) Admission();
  if (!admission) return -NRQ_RESILIENCE_ERR_EXHAUSTED;
  admission->max_inflight = max_inflight;
  admission->max_pending = max_pending;
  *out_admission = admission;
  return 0;
}

int32_t nrq_admission_acquire(void* raw_admission, int64_t timeout_ms,
                              void* cancel_token) {
  if (raw_admission == nullptr || timeout_ms < 0) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  auto* admission = static_cast<Admission*>(raw_admission);
  if (token_cancelled(cancel_token)) {
    {
      std::lock_guard<std::mutex> lock(admission->mutex);
      if (admission->closing) return -NRQ_RESILIENCE_ERR_STATE;
      ++admission->rejected_cancelled;
      admission->last_error = -NRQ_RESILIENCE_ERR_CANCELLED;
    }
    return emit_rejection("cancelled", "denied",
                          -NRQ_RESILIENCE_ERR_CANCELLED);
  }
  const Clock::time_point deadline = bounded_deadline(timeout_ms);
  std::unique_lock<std::mutex> lock(admission->mutex);
  if (admission->closing) return -NRQ_RESILIENCE_ERR_STATE;
  if (admission->state == NRQ_RESILIENCE_ADMISSION_DEGRADED) {
    ++admission->rejected_degraded;
    admission->last_error = -NRQ_RESILIENCE_ERR_DEGRADED;
    lock.unlock();
    return emit_rejection("degraded", "denied",
                          -NRQ_RESILIENCE_ERR_DEGRADED);
  }
  if (admission->inflight < admission->max_inflight &&
      admission->pending == 0) {
    ++admission->inflight;
    ++admission->granted;
    return 0;
  }
  if (admission->pending >= admission->max_pending) {
    ++admission->rejected_exhausted;
    admission->last_error = -NRQ_RESILIENCE_ERR_EXHAUSTED;
    lock.unlock();
    return emit_rejection("exhausted", "denied",
                          -NRQ_RESILIENCE_ERR_EXHAUSTED);
  }
  ++admission->pending;
  for (;;) {
    if (admission->closing) {
      --admission->pending;
      admission->cv.notify_all();
      return -NRQ_RESILIENCE_ERR_STATE;
    }
    if (token_cancelled(cancel_token)) {
      --admission->pending;
      ++admission->rejected_cancelled;
      admission->last_error = -NRQ_RESILIENCE_ERR_CANCELLED;
      admission->cv.notify_all();
      lock.unlock();
      return emit_rejection("cancelled", "denied",
                            -NRQ_RESILIENCE_ERR_CANCELLED);
    }
    if (admission->state == NRQ_RESILIENCE_ADMISSION_DEGRADED) {
      --admission->pending;
      ++admission->rejected_degraded;
      admission->last_error = -NRQ_RESILIENCE_ERR_DEGRADED;
      admission->cv.notify_all();
      lock.unlock();
      return emit_rejection("degraded", "denied",
                            -NRQ_RESILIENCE_ERR_DEGRADED);
    }
    if (admission->inflight < admission->max_inflight) {
      --admission->pending;
      ++admission->inflight;
      ++admission->granted;
      admission->cv.notify_all();
      return 0;
    }
    const Clock::time_point now = Clock::now();
    if (now >= deadline) {
      --admission->pending;
      ++admission->rejected_deadline;
      admission->last_error = -NRQ_RESILIENCE_ERR_DEADLINE;
      admission->cv.notify_all();
      lock.unlock();
      return emit_rejection("deadline", "denied",
                            -NRQ_RESILIENCE_ERR_DEADLINE);
    }
    // Cancellation is observed by a bounded wait slice (same 10 ms bound used
    // by existing cancel-aware timer waits). No unbounded wait is possible.
    const Clock::time_point slice =
        std::min(deadline, now + std::chrono::milliseconds(10));
    admission->cv.wait_until(lock, slice);
  }
}

int32_t nrq_admission_release(void* raw_admission) {
  if (raw_admission == nullptr) return -NRQ_RESILIENCE_ERR_INVALID;
  auto* admission = static_cast<Admission*>(raw_admission);
  std::lock_guard<std::mutex> lock(admission->mutex);
  if (admission->closing) return -NRQ_RESILIENCE_ERR_STATE;
  if (admission->inflight == 0) return -NRQ_RESILIENCE_ERR_STATE;
  --admission->inflight;
  ++admission->completed;
  admission->cv.notify_all();
  return 0;
}

int32_t nrq_admission_set_state(void* raw_admission, int32_t state) {
  if (raw_admission == nullptr) return -NRQ_RESILIENCE_ERR_INVALID;
  if (state != NRQ_RESILIENCE_ADMISSION_NORMAL &&
      state != NRQ_RESILIENCE_ADMISSION_DEGRADED &&
      state != NRQ_RESILIENCE_ADMISSION_RECOVERING) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  auto* admission = static_cast<Admission*>(raw_admission);
  std::lock_guard<std::mutex> lock(admission->mutex);
  if (admission->closing) return -NRQ_RESILIENCE_ERR_STATE;
  const uint32_t current = admission->state;
  if (current == static_cast<uint32_t>(state)) return 0;
  const bool valid =
      (current == NRQ_RESILIENCE_ADMISSION_NORMAL &&
       state == NRQ_RESILIENCE_ADMISSION_DEGRADED) ||
      (current == NRQ_RESILIENCE_ADMISSION_DEGRADED &&
       state == NRQ_RESILIENCE_ADMISSION_RECOVERING) ||
      (current == NRQ_RESILIENCE_ADMISSION_RECOVERING &&
       state == NRQ_RESILIENCE_ADMISSION_NORMAL);
  if (!valid) {
    admission->last_error = -NRQ_RESILIENCE_ERR_STATE;
    return -NRQ_RESILIENCE_ERR_STATE;
  }
  const char* event = "runtime.resilience_degraded";
  const char* outcome = "detected";
  const char* reason = "explicit_degradation";
  if (state == NRQ_RESILIENCE_ADMISSION_RECOVERING) {
    event = "runtime.resilience_recovering";
    outcome = "transition";
    reason = "recovery_started";
  } else if (state == NRQ_RESILIENCE_ADMISSION_NORMAL) {
    event = "runtime.resilience_recovered";
    outcome = "success";
    reason = "recovery_confirmed";
  }
  const int32_t emit_status = nirq::resilience::emit_event(
      event, outcome, reason, "admission.state", "admission",
      static_cast<int64_t>(state));
  if (nirq::resilience::audit_blocks(emit_status)) {
    admission->last_error = -NRQ_RESILIENCE_ERR_AUDIT;
    // Required audit delivery failed: leave the state unchanged.
    return -NRQ_RESILIENCE_ERR_AUDIT;
  }
  admission->state = static_cast<uint32_t>(state);
  admission->cv.notify_all();
  return 0;
}

int32_t nrq_admission_get_state(void* raw_admission) {
  if (raw_admission == nullptr) return -NRQ_RESILIENCE_ERR_INVALID;
  auto* admission = static_cast<Admission*>(raw_admission);
  std::lock_guard<std::mutex> lock(admission->mutex);
  return static_cast<int32_t>(admission->state);
}

int32_t nrq_admission_status(void* raw_admission,
                             NrqAdmissionStatus* out) {
  if (raw_admission == nullptr || out == nullptr ||
      out->struct_size != sizeof(NrqAdmissionStatus)) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  auto* admission = static_cast<Admission*>(raw_admission);
  std::lock_guard<std::mutex> lock(admission->mutex);
  out->state = admission->state;
  out->flags = 0;
  if (admission->inflight >= admission->max_inflight ||
      admission->pending > 0) {
    out->flags |= NRQ_RESILIENCE_ADMISSION_FLAG_PRESSURE;
  }
  out->max_inflight = admission->max_inflight;
  out->max_pending = admission->max_pending;
  out->inflight = admission->inflight;
  out->pending = admission->pending;
  out->granted = admission->granted;
  out->completed = admission->completed;
  out->rejected_exhausted = admission->rejected_exhausted;
  out->rejected_degraded = admission->rejected_degraded;
  out->rejected_cancelled = admission->rejected_cancelled;
  out->rejected_deadline = admission->rejected_deadline;
  out->last_error = admission->last_error;
  out->reserved = 0;
  return 0;
}

int32_t nrq_admission_destroy(void* raw_admission) {
  if (raw_admission == nullptr) return 0;
  auto* admission = static_cast<Admission*>(raw_admission);
  {
    std::lock_guard<std::mutex> lock(admission->mutex);
    if (admission->closing) return 0;
    if (admission->inflight != 0 || admission->pending != 0) {
      return -NRQ_RESILIENCE_ERR_STATE;
    }
    admission->closing = true;
  }
  delete admission;
  return 0;
}

}  // extern "C"
