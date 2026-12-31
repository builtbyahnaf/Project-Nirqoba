// runtime/src/resilience_task.cpp
// S9 task lifecycle diagnostics and reasoned cancellation/deadline wrappers over
// the existing scheduler tasks. This file does not own or duplicate task state.

#include "nirqoba/runtime/resilience.h"

#include <cstdint>
#include <limits>

#include "nirqoba/runtime/scheduler.h"
#include "nirqoba/runtime/time_ops.h"
#include "resilience_internal.h"
#include "scheduler_internal.h"

namespace {

int64_t task_remaining_ms(int64_t deadline_ns) {
  if (deadline_ns <= 0) return -1;
  const int64_t now = nrq_monotonic_ns();
  if (now < 0 || deadline_ns <= now) return 0;
  const uint64_t diff =
      static_cast<uint64_t>(deadline_ns) - static_cast<uint64_t>(now);
  uint64_t ms = diff / 1000000ull;
  if (diff % 1000000ull != 0) ++ms;
  const uint64_t limit =
      static_cast<uint64_t>(std::numeric_limits<int64_t>::max());
  return static_cast<int64_t>(ms > limit ? limit : ms);
}

bool valid_reason(int32_t reason) {
  return reason >= NRQ_CANCEL_REASON_EXPLICIT &&
         reason <= NRQ_CANCEL_REASON_SUPERVISOR;
}

int32_t narrow_task_deadline_ns(void* task, int64_t absolute_deadline_ns) {
  return nrq_task_internal_narrow_deadline_ns(task, absolute_deadline_ns);
}

int32_t clamp_error_code(int64_t error_code) {
  if (error_code > std::numeric_limits<int32_t>::max()) {
    return std::numeric_limits<int32_t>::max();
  }
  if (error_code < std::numeric_limits<int32_t>::min()) {
    return std::numeric_limits<int32_t>::min();
  }
  return static_cast<int32_t>(error_code);
}

}  // namespace

extern "C" {

uint64_t nrq_resilience_task_id(const void* task) {
  if (task == nullptr) return 0;
  return nrq_task_internal_id(task);
}

int32_t nrq_resilience_task_status(const void* task,
                                   NrqTaskResilienceStatus* out) {
  if (task == nullptr || out == nullptr ||
      out->struct_size != sizeof(NrqTaskResilienceStatus)) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  NrqTaskInternalSnapshot snapshot{};
  const int32_t rc = nrq_task_internal_snapshot(task, &snapshot);
  if (rc != 0) return rc;

  out->task_id = nrq_task_internal_id(task);
  out->flags = 0;
  out->cancel_reason = snapshot.cancel_reason;
  out->error_code = clamp_error_code(snapshot.error_code);
  out->deadline_ns = snapshot.deadline_ns;
  out->remaining_ms = task_remaining_ms(snapshot.deadline_ns);
  out->transitions = snapshot.transitions;
  out->cancel_requested = static_cast<uint32_t>(snapshot.cancel_requested);
  out->deadline_expired = static_cast<uint32_t>(snapshot.deadline_expired);
  out->result_bits = 0;

  if (snapshot.cancel_requested != 0) {
    out->flags |= NRQ_RESILIENCE_TASK_FLAG_CANCEL_REQUESTED;
  }
  if (snapshot.deadline_expired != 0) {
    out->flags |= NRQ_RESILIENCE_TASK_FLAG_DEADLINE_EXPIRED;
  }
  if (snapshot.failure_propagated != 0) {
    out->flags |= NRQ_RESILIENCE_TASK_FLAG_FAILURE_PROPAGATED;
  }

  switch (snapshot.scheduler_status) {
    case NRQ_TASK_STATUS_COMPLETED:
      out->state = NRQ_RESILIENCE_TASK_COMPLETED;
      out->category = NRQ_RESILIENCE_CATEGORY_NONE;
      out->result_bits = snapshot.result_bits;
      out->flags |= NRQ_RESILIENCE_TASK_FLAG_TERMINAL |
                    NRQ_RESILIENCE_TASK_FLAG_COMPLETED;
      break;
    case NRQ_TASK_STATUS_FAILED:
      out->state = NRQ_RESILIENCE_TASK_FAILED;
      out->category = snapshot.cancel_reason == NRQ_CANCEL_REASON_DEADLINE ||
                              snapshot.deadline_expired != 0 ||
                              snapshot.error_code == 124
                          ? NRQ_RESILIENCE_CATEGORY_DEADLINE
                          : NRQ_RESILIENCE_CATEGORY_TASK;
      out->flags |= NRQ_RESILIENCE_TASK_FLAG_TERMINAL |
                    NRQ_RESILIENCE_TASK_FLAG_FAILED;
      break;
    case NRQ_TASK_STATUS_CANCELLED:
      if (snapshot.deadline_expired != 0 ||
          snapshot.cancel_reason == NRQ_CANCEL_REASON_DEADLINE) {
        out->state = NRQ_RESILIENCE_TASK_TIMED_OUT;
        out->category = NRQ_RESILIENCE_CATEGORY_DEADLINE;
        out->flags |= NRQ_RESILIENCE_TASK_FLAG_TIMED_OUT;
      } else {
        out->state = NRQ_RESILIENCE_TASK_CANCELLED;
        out->category = NRQ_RESILIENCE_CATEGORY_CANCELLED;
        out->flags |= NRQ_RESILIENCE_TASK_FLAG_CANCELLED;
      }
      out->flags |= NRQ_RESILIENCE_TASK_FLAG_TERMINAL;
      break;
    default:
      out->state = NRQ_RESILIENCE_TASK_ACTIVE;
      out->category = NRQ_RESILIENCE_CATEGORY_NONE;
      break;
  }
  return 0;
}

int32_t nrq_resilience_task_cancel(void* task, int32_t reason) {
  if (task == nullptr || !valid_reason(reason)) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  const int32_t rc = nrq_task_internal_cancel_reasoned(task, reason);
  if (rc < 0) return rc;
  if (rc == 1) {
    const std::string label = nirq::resilience::task_label(
        nrq_task_internal_id(task));
    (void)nirq::resilience::emit_event(
        "runtime.resilience_task_cancelled", "transition",
        nrq_resilience_cancel_reason_name(reason), "task.cancel", label.c_str(),
        static_cast<int64_t>(reason));
  }
  // Cancellation was already recorded or the task is already terminal:
  // repeated requests are idempotent and report 0.
  return rc == 1 ? 1 : 0;
}

int32_t nrq_resilience_task_narrow_deadline_ms(void* task,
                                               int64_t timeout_ms) {
  if (task == nullptr || timeout_ms < 0) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  NrqDeadline deadline{};
  const int32_t rc = nrq_deadline_after_ms(timeout_ms, &deadline);
  if (rc != 0) return rc;
  const int32_t result = narrow_task_deadline_ns(task, deadline.deadline_ns);
  if (result == 1) {
    const std::string label = nirq::resilience::task_label(
        nrq_task_internal_id(task));
    (void)nirq::resilience::emit_event(
        "runtime.resilience_deadline_set", "success", "deadline_narrowed",
        "task.deadline", label.c_str(), timeout_ms);
  }
  return result;
}

int32_t nrq_resilience_task_set_deadline(void* task,
                                         const NrqDeadline* deadline) {
  if (task == nullptr || deadline == nullptr || deadline->reserved != 0 ||
      (deadline->flags & ~NRQ_RESILIENCE_DEADLINE_FLAG_HAS) != 0) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  if ((deadline->flags & NRQ_RESILIENCE_DEADLINE_FLAG_HAS) == 0) {
    // A no-deadline input cannot clear or extend an existing bound; it is a
    // no-op that preserves the current deadline.
    return 0;
  }
  if (deadline->deadline_ns < 0) return -NRQ_RESILIENCE_ERR_INVALID;
  const int32_t result = narrow_task_deadline_ns(task, deadline->deadline_ns);
  if (result == 1) {
    const std::string label = nirq::resilience::task_label(
        nrq_task_internal_id(task));
    (void)nirq::resilience::emit_event(
        "runtime.resilience_deadline_set", "success", "deadline_narrowed",
        "task.deadline", label.c_str(), 0);
  }
  return result;
}

int64_t nrq_resilience_task_deadline_ns(const void* task) {
  if (task == nullptr) return -1;
  NrqTaskInternalSnapshot snapshot{};
  if (nrq_task_internal_snapshot(task, &snapshot) != 0) return -1;
  return snapshot.deadline_ns;
}

int32_t nrq_resilience_task_result_bits(const void* task, int64_t* out_bits) {
  if (task == nullptr || out_bits == nullptr) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  NrqTaskInternalSnapshot snapshot{};
  const int32_t rc = nrq_task_internal_snapshot(task, &snapshot);
  if (rc != 0) return rc;
  if (snapshot.scheduler_status != NRQ_TASK_STATUS_COMPLETED) {
    return -NRQ_RESILIENCE_ERR_STATE;
  }
  *out_bits = snapshot.result_bits;
  return 0;
}

}  // extern "C"
