// runtime/src/resilience_deadline.cpp
// S9 monotonic deadlines, overflow-safe narrowing and stable diagnostic names.

#include "nirqoba/runtime/resilience.h"

#include <cstdint>
#include <limits>

#include "nirqoba/runtime/time_ops.h"
#include "resilience_internal.h"

namespace {

constexpr int64_t kMaxNs = std::numeric_limits<int64_t>::max();

bool valid_deadline(const NrqDeadline* deadline) {
  if (deadline == nullptr) return false;
  if (deadline->reserved != 0) return false;
  if ((deadline->flags & ~NRQ_RESILIENCE_DEADLINE_FLAG_HAS) != 0) return false;
  if ((deadline->flags & NRQ_RESILIENCE_DEADLINE_FLAG_HAS) != 0 &&
      deadline->deadline_ns < 0) {
    return false;
  }
  return true;
}

int64_t now_ns() {
  int64_t now = nrq_monotonic_ns();
  return now < 0 ? 0 : now;
}

int64_t saturated_now_plus_ms(int64_t timeout_ms) {
  const int64_t now = now_ns();
  if (timeout_ms <= 0) return now;
  const uint64_t ms = static_cast<uint64_t>(timeout_ms);
  const uint64_t max_ns = static_cast<uint64_t>(kMaxNs);
  const uint64_t limit_ms = max_ns / 1000000ull;
  if (ms >= limit_ms) return kMaxNs;
  const uint64_t add = ms * 1000000ull;
  const uint64_t base = static_cast<uint64_t>(now);
  if (base > max_ns - add) return kMaxNs;
  return static_cast<int64_t>(base + add);
}

}  // namespace

namespace nirq::resilience {

int32_t emit_event(const char* event, const char* outcome, const char* reason,
                   const char* operation, const char* resource,
                   int64_t detail) {
  return nirq::audit::emit_trusted(nirq::audit::Component::Runtime, event,
                                   outcome, reason, operation, resource,
                                   nullptr, nullptr, detail);
}

bool audit_blocks(int32_t emit_status) {
  return nirq::audit::delivery_required_failure(emit_status);
}

}  // namespace nirq::resilience

extern "C" {

int32_t nrq_resilience_available(void) {
#if defined(_WIN32) || defined(__linux__)
  return 1;
#else
  return 0;
#endif
}

uint32_t nrq_resilience_guarantees(void) {
  return NRQ_RESILIENCE_GUARANTEE_TASK_LIFECYCLE |
         NRQ_RESILIENCE_GUARANTEE_CANCEL_SCOPES |
         NRQ_RESILIENCE_GUARANTEE_DEADLINES |
         NRQ_RESILIENCE_GUARANTEE_SUPERVISION |
         NRQ_RESILIENCE_GUARANTEE_ADMISSION |
         NRQ_RESILIENCE_GUARANTEE_BOUNDED_QUEUE |
         NRQ_RESILIENCE_GUARANTEE_RECOVERY_POLICY |
         NRQ_RESILIENCE_GUARANTEE_AUTHORITY_GATES |
         NRQ_RESILIENCE_GUARANTEE_AUDIT;
}

const char* nrq_resilience_task_state_name(int32_t state) {
  switch (state) {
    case NRQ_RESILIENCE_TASK_ACTIVE: return "active";
    case NRQ_RESILIENCE_TASK_COMPLETED: return "completed";
    case NRQ_RESILIENCE_TASK_FAILED: return "failed";
    case NRQ_RESILIENCE_TASK_CANCELLED: return "cancelled";
    case NRQ_RESILIENCE_TASK_TIMED_OUT: return "timed_out";
    default: return "unknown";
  }
}

const char* nrq_resilience_category_name(int32_t category) {
  switch (category) {
    case NRQ_RESILIENCE_CATEGORY_NONE: return "none";
    case NRQ_RESILIENCE_CATEGORY_CANCELLED: return "cancelled";
    case NRQ_RESILIENCE_CATEGORY_DEADLINE: return "deadline";
    case NRQ_RESILIENCE_CATEGORY_EXHAUSTED: return "exhausted";
    case NRQ_RESILIENCE_CATEGORY_ALLOCATION: return "allocation";
    case NRQ_RESILIENCE_CATEGORY_IO: return "io";
    case NRQ_RESILIENCE_CATEGORY_IPC: return "ipc";
    case NRQ_RESILIENCE_CATEGORY_TASK: return "task";
    case NRQ_RESILIENCE_CATEGORY_UNAVAILABLE: return "unavailable";
    case NRQ_RESILIENCE_CATEGORY_CORRUPT: return "corrupt";
    case NRQ_RESILIENCE_CATEGORY_PARTIAL: return "partial";
    case NRQ_RESILIENCE_CATEGORY_SECURITY: return "security";
    case NRQ_RESILIENCE_CATEGORY_SUPERVISION: return "supervision";
    default: return "unknown";
  }
}

const char* nrq_resilience_cancel_reason_name(int32_t reason) {
  switch (reason) {
    case NRQ_CANCEL_REASON_NONE: return "none";
    case NRQ_CANCEL_REASON_EXPLICIT: return "explicit";
    case NRQ_CANCEL_REASON_PARENT: return "parent";
    case NRQ_CANCEL_REASON_DEADLINE: return "deadline";
    case NRQ_CANCEL_REASON_SHUTDOWN: return "shutdown";
    case NRQ_CANCEL_REASON_FAILURE: return "failure";
    case NRQ_CANCEL_REASON_SUPERVISOR: return "supervisor";
    default: return "unknown";
  }
}

int32_t nrq_resilience_monotonic_ns(int64_t* out_ns) {
  if (out_ns == nullptr) return -NRQ_RESILIENCE_ERR_INVALID;
  *out_ns = now_ns();
  return 0;
}

int32_t nrq_deadline_none(NrqDeadline* out) {
  if (out == nullptr) return -NRQ_RESILIENCE_ERR_INVALID;
  out->deadline_ns = 0;
  out->flags = 0;
  out->reserved = 0;
  return 0;
}

int32_t nrq_deadline_after_ms(int64_t timeout_ms, NrqDeadline* out) {
  if (out == nullptr || timeout_ms < 0) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  out->deadline_ns = saturated_now_plus_ms(timeout_ms);
  out->flags = NRQ_RESILIENCE_DEADLINE_FLAG_HAS;
  out->reserved = 0;
  return 0;
}

int32_t nrq_deadline_from_ns(int64_t deadline_ns, NrqDeadline* out) {
  if (out == nullptr || deadline_ns < 0) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  out->deadline_ns = deadline_ns;
  out->flags = NRQ_RESILIENCE_DEADLINE_FLAG_HAS;
  out->reserved = 0;
  return 0;
}

int32_t nrq_deadline_inherit(const NrqDeadline* parent, NrqDeadline* out) {
  if (out == nullptr) return -NRQ_RESILIENCE_ERR_INVALID;
  if (parent == nullptr) {
    (void)nrq_deadline_none(out);
    return 0;
  }
  if (!valid_deadline(parent)) return -NRQ_RESILIENCE_ERR_INVALID;
  *out = *parent;
  out->reserved = 0;
  return 0;
}

int32_t nrq_deadline_narrow_ms(const NrqDeadline* parent, int64_t timeout_ms,
                               NrqDeadline* out) {
  if (out == nullptr || timeout_ms < 0) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  if (parent != nullptr && !valid_deadline(parent)) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  NrqDeadline child{};
  const int32_t rc = nrq_deadline_after_ms(timeout_ms, &child);
  if (rc != 0) return rc;
  if (parent == nullptr ||
      (parent->flags & NRQ_RESILIENCE_DEADLINE_FLAG_HAS) == 0) {
    *out = child;
    return 0;
  }
  out->deadline_ns =
      parent->deadline_ns < child.deadline_ns ? parent->deadline_ns
                                              : child.deadline_ns;
  out->flags = NRQ_RESILIENCE_DEADLINE_FLAG_HAS;
  out->reserved = 0;
  return 0;
}

int32_t nrq_deadline_narrow(const NrqDeadline* parent,
                            const NrqDeadline* limit, NrqDeadline* out) {
  if (out == nullptr) return -NRQ_RESILIENCE_ERR_INVALID;
  if (parent != nullptr && !valid_deadline(parent)) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  if (limit != nullptr && !valid_deadline(limit)) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  const bool has_parent =
      parent != nullptr &&
      (parent->flags & NRQ_RESILIENCE_DEADLINE_FLAG_HAS) != 0;
  const bool has_limit =
      limit != nullptr &&
      (limit->flags & NRQ_RESILIENCE_DEADLINE_FLAG_HAS) != 0;
  if (!has_parent && !has_limit) {
    (void)nrq_deadline_none(out);
    return 0;
  }
  int64_t chosen = 0;
  if (!has_parent) {
    chosen = limit->deadline_ns;
  } else if (!has_limit) {
    chosen = parent->deadline_ns;
  } else {
    chosen = parent->deadline_ns < limit->deadline_ns ? parent->deadline_ns
                                                      : limit->deadline_ns;
  }
  out->deadline_ns = chosen;
  out->flags = NRQ_RESILIENCE_DEADLINE_FLAG_HAS;
  out->reserved = 0;
  return 0;
}

int64_t nrq_deadline_remaining_ms(const NrqDeadline* deadline) {
  // -1 means no deadline, -2 means invalid input (see header contract).
  if (!valid_deadline(deadline)) return -2;
  if ((deadline->flags & NRQ_RESILIENCE_DEADLINE_FLAG_HAS) == 0) return -1;
  const int64_t now = now_ns();
  if (deadline->deadline_ns <= now) return 0;
  const uint64_t diff =
      static_cast<uint64_t>(deadline->deadline_ns) - static_cast<uint64_t>(now);
  uint64_t ms = diff / 1000000ull;
  if (diff % 1000000ull != 0) ++ms;
  if (ms > static_cast<uint64_t>(kMaxNs)) return kMaxNs;
  return static_cast<int64_t>(ms);
}

int32_t nrq_deadline_expired(const NrqDeadline* deadline) {
  if (!valid_deadline(deadline)) return -NRQ_RESILIENCE_ERR_INVALID;
  if ((deadline->flags & NRQ_RESILIENCE_DEADLINE_FLAG_HAS) == 0) return 0;
  return deadline->deadline_ns <= now_ns() ? 1 : 0;
}

}  // extern "C"
