// runtime/src/resilience_supervisor.cpp
// S9 explicit supervision over existing scheduler tasks. A supervisor observes
// child task handles, applies containment or a bounded idempotent restart
// policy with exponential backoff, and never copies authority, secrets or
// capability handles into a restarted task.

#include "nirqoba/runtime/resilience.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <limits>
#include <new>
#include <list>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "nirqoba/runtime/scheduler.h"
#include "nirqoba/runtime/time_ops.h"
#include "resilience_internal.h"
#include "scheduler_internal.h"

namespace {

constexpr uint32_t kMaxChildrenLimit = 256;
constexpr uint32_t kMaxRestartsPerChild = 64;
constexpr uint32_t kMaxTotalRestarts = 4096;
constexpr uint32_t kMaxBackoffMs = 600000;
constexpr uint32_t kAllowedPolicyFlags =
    NRQ_RESILIENCE_SUPERVISE_CANCEL_SIBLINGS_ON_FAILURE |
    NRQ_RESILIENCE_SUPERVISE_RESTART_ON_FAILURE |
    NRQ_RESILIENCE_SUPERVISE_RESTART_ON_TIMEOUT |
    NRQ_RESILIENCE_SUPERVISE_RESTART_ON_CANCELLED |
    NRQ_RESILIENCE_SUPERVISE_RESTART_IDEMPOTENT;

std::mutex g_supervisor_registry_mutex;
std::vector<void*> g_live_supervisors;

std::atomic<uint64_t> g_next_supervisor_id{1};

int64_t monotonic_ms() {
  const int64_t ns = nrq_monotonic_ns();
  return ns <= 0 ? 0 : ns / 1000000;
}

uint32_t restart_delay_ms(const NrqSupervisionPolicy& policy,
                          uint32_t restarts) {
  if (policy.backoff_base_ms == 0) return 0;
  uint64_t delay = policy.backoff_base_ms;
  const uint32_t shift = std::min<uint32_t>(restarts, 20);
  for (uint32_t i = 0; i < shift; ++i) {
    delay *= 2;
    if (delay >= policy.backoff_max_ms) {
      delay = policy.backoff_max_ms;
      break;
    }
  }
  if (delay > policy.backoff_max_ms) delay = policy.backoff_max_ms;
  return static_cast<uint32_t>(delay);
}

struct Child {
  uint64_t child_id = 0;
  void* handle = nullptr;  // retained scheduler handle while owned
  uint64_t task_id = 0;
  uint32_t restarts = 0;
  bool terminal_recorded = false;
  bool awaiting_restart = false;
  bool restart_in_progress = false;
  bool suppress_restart = false;
  int64_t next_restart_ms = 0;
  int32_t last_state = NRQ_RESILIENCE_TASK_ACTIVE;
  int32_t last_category = NRQ_RESILIENCE_CATEGORY_NONE;
};

struct Supervisor {
  std::atomic<int32_t> refs{1};
  uint64_t id = 0;
  NrqSupervisionPolicy policy{};
  nrq_supervisor_spawn_fn factory = nullptr;
  void* context = nullptr;
  std::mutex mutex;
  std::list<Child> children;
  uint64_t next_child_id = 1;
  uint32_t total_restarts = 0;
  uint32_t failed_children = 0;
  uint32_t cancelled_children = 0;
  uint32_t restarts_refused = 0;
  uint32_t outcome = NRQ_RESILIENCE_SUPERVISOR_OUTCOME_RUNNING;
  int32_t last_failure_category = NRQ_RESILIENCE_CATEGORY_NONE;
  int32_t last_error = 0;
  bool cancel_requested = false;
  bool shutdown = false;
  bool audit_blocked = false;
  bool closing = false;
};

void release_supervisor(Supervisor* sup) {
  if (sup == nullptr) return;
  if (sup->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
    delete sup;
  }
}

Supervisor* acquire_supervisor(const void* raw) {
  if (raw == nullptr) return nullptr;
  std::lock_guard<std::mutex> lock(g_supervisor_registry_mutex);
  if (std::find(g_live_supervisors.begin(), g_live_supervisors.end(), raw) ==
      g_live_supervisors.end()) {
    return nullptr;
  }
  auto* sup = static_cast<Supervisor*>(const_cast<void*>(raw));
  sup->refs.fetch_add(1, std::memory_order_relaxed);
  return sup;
}

struct SupervisorRef {
  Supervisor* sup = nullptr;
  explicit SupervisorRef(void* raw) : sup(acquire_supervisor(raw)) {}
  ~SupervisorRef() { release_supervisor(sup); }
  SupervisorRef(const SupervisorRef&) = delete;
  SupervisorRef& operator=(const SupervisorRef&) = delete;
  explicit operator bool() const { return sup != nullptr; }
};

bool policy_restart_configured(const NrqSupervisionPolicy& policy) {
  return (policy.flags & (NRQ_RESILIENCE_SUPERVISE_RESTART_ON_FAILURE |
                          NRQ_RESILIENCE_SUPERVISE_RESTART_ON_TIMEOUT |
                          NRQ_RESILIENCE_SUPERVISE_RESTART_ON_CANCELLED)) != 0;
}

bool should_restart(const NrqSupervisionPolicy& policy, int32_t state,
                    const Child& child) {
  if (child.suppress_restart) return false;
  if (state == NRQ_RESILIENCE_TASK_FAILED) {
    return (policy.flags & NRQ_RESILIENCE_SUPERVISE_RESTART_ON_FAILURE) != 0;
  }
  if (state == NRQ_RESILIENCE_TASK_TIMED_OUT) {
    return (policy.flags & NRQ_RESILIENCE_SUPERVISE_RESTART_ON_TIMEOUT) != 0;
  }
  if (state == NRQ_RESILIENCE_TASK_CANCELLED) {
    return (policy.flags & NRQ_RESILIENCE_SUPERVISE_RESTART_ON_CANCELLED) != 0;
  }
  return false;
}

void task_snapshot(void* handle, int32_t* out_state, int32_t* out_category) {
  NrqTaskInternalSnapshot snapshot{};
  *out_state = NRQ_RESILIENCE_TASK_ACTIVE;
  *out_category = NRQ_RESILIENCE_CATEGORY_NONE;
  if (handle == nullptr) return;
  if (nrq_task_internal_snapshot(handle, &snapshot) != 0) return;
  switch (snapshot.scheduler_status) {
    case NRQ_TASK_STATUS_COMPLETED:
      *out_state = NRQ_RESILIENCE_TASK_COMPLETED;
      break;
    case NRQ_TASK_STATUS_FAILED:
      *out_state = NRQ_RESILIENCE_TASK_FAILED;
      if (snapshot.cancel_reason == NRQ_CANCEL_REASON_DEADLINE ||
          snapshot.deadline_expired != 0 || snapshot.error_code == 124) {
        *out_category = NRQ_RESILIENCE_CATEGORY_DEADLINE;
      } else {
        *out_category = NRQ_RESILIENCE_CATEGORY_TASK;
      }
      break;
    case NRQ_TASK_STATUS_CANCELLED:
      if (snapshot.deadline_expired != 0 ||
          snapshot.cancel_reason == NRQ_CANCEL_REASON_DEADLINE) {
        *out_state = NRQ_RESILIENCE_TASK_TIMED_OUT;
        *out_category = NRQ_RESILIENCE_CATEGORY_DEADLINE;
      } else {
        *out_state = NRQ_RESILIENCE_TASK_CANCELLED;
        *out_category = NRQ_RESILIENCE_CATEGORY_CANCELLED;
      }
      break;
    default:
      *out_state = NRQ_RESILIENCE_TASK_ACTIVE;
      break;
  }
}

void cancel_child_task(void* handle, int32_t reason) {
  if (handle == nullptr) return;
  (void)nrq_task_internal_cancel_reasoned(handle, reason);
}

struct SpawnRequest {
  bool requested = false;
  uint64_t child_id = 0;
};

// Processes terminal children and identifies at most one restart whose backoff
// has elapsed. Must be called with supervisor.mutex held. Emits audit events
// after releasing? Events are emitted by the caller for restarts; completion
// events are emitted here best-effort.
SpawnRequest poll_locked(Supervisor* sup, bool allow_audit_events) {
  SpawnRequest spawn;
  const NrqSupervisionPolicy& policy = sup->policy;
  const int64_t now = monotonic_ms();
  uint32_t active = 0;
  uint32_t waiting_restarts = 0;
  bool any_restart_due = false;

  for (Child& child : sup->children) {
    if (child.handle != nullptr) {
      int32_t state = NRQ_RESILIENCE_TASK_ACTIVE;
      int32_t category = NRQ_RESILIENCE_CATEGORY_NONE;
      task_snapshot(child.handle, &state, &category);
      if (state == NRQ_RESILIENCE_TASK_ACTIVE) {
        ++active;
        continue;
      }
      // Terminal child: release the retained handle after recording state.
      void* finished = child.handle;
      child.handle = nullptr;
      child.last_state = state;
      child.last_category = category;
      child.terminal_recorded = true;
      nrq_task_internal_release(finished);

      if (state == NRQ_RESILIENCE_TASK_FAILED ||
          state == NRQ_RESILIENCE_TASK_TIMED_OUT) {
        ++sup->failed_children;
        sup->last_failure_category = category;
      } else if (state == NRQ_RESILIENCE_TASK_CANCELLED) {
        ++sup->cancelled_children;
      }

      if (state == NRQ_RESILIENCE_TASK_FAILED ||
          state == NRQ_RESILIENCE_TASK_TIMED_OUT) {
        if ((policy.flags &
             NRQ_RESILIENCE_SUPERVISE_CANCEL_SIBLINGS_ON_FAILURE) != 0) {
          for (Child& sibling : sup->children) {
            if (&sibling == &child || sibling.handle == nullptr) continue;
            int32_t sib_state = NRQ_RESILIENCE_TASK_ACTIVE;
            int32_t sib_cat = NRQ_RESILIENCE_CATEGORY_NONE;
            task_snapshot(sibling.handle, &sib_state, &sib_cat);
            if (sib_state == NRQ_RESILIENCE_TASK_ACTIVE) {
              sibling.suppress_restart = true;
              cancel_child_task(sibling.handle, NRQ_CANCEL_REASON_FAILURE);
            }
          }
        }
      }

      if (sup->cancel_requested || sup->shutdown) {
        child.suppress_restart = true;
      } else if (should_restart(policy, state, child)) {
        if (policy_restart_configured(policy) && sup->factory != nullptr) {
          if (child.restarts >= policy.max_restarts_per_child ||
              sup->total_restarts >= policy.max_total_restarts) {
            ++sup->restarts_refused;
            sup->outcome = NRQ_RESILIENCE_SUPERVISOR_OUTCOME_GAVE_UP;
            sup->last_error = -NRQ_RESILIENCE_ERR_LIMIT;
            if (allow_audit_events) {
              const std::string label =
                  nirq::resilience::supervisor_label(sup->id);
              (void)nirq::resilience::emit_event(
                  "runtime.resilience_supervisor_gave_up", "failure",
                  "restart_budget_exhausted", "supervisor.restart",
                  label.c_str(), static_cast<int64_t>(child.child_id));
            }
          } else {
            const uint32_t delay =
                restart_delay_ms(policy, child.restarts);
            const int64_t target = now + static_cast<int64_t>(delay);
            child.awaiting_restart = true;
            child.terminal_recorded = true;
            child.next_restart_ms = target;
            if (delay == 0 && !any_restart_due) {
              // No backoff is due immediately; schedule it in this poll so a
              // single non-blocking poll makes observable progress. Mark the
              // restart in progress before releasing the lock so another
              // concurrent poll cannot start a second factory for this child.
              child.awaiting_restart = false;
              child.restart_in_progress = true;
              spawn.requested = true;
              spawn.child_id = child.child_id;
              any_restart_due = true;
            } else if (delay > 0) {
              ++waiting_restarts;
            }
          }
        } else if (policy_restart_configured(policy)) {
          ++sup->restarts_refused;
          sup->outcome = NRQ_RESILIENCE_SUPERVISOR_OUTCOME_GAVE_UP;
          sup->last_error = -NRQ_RESILIENCE_ERR_UNAVAILABLE;
        } else {
          // No restart configured: contain the failure and leave the child
          // terminal. Siblings keep running only when containment is not set.
        }
      } else {
        child.awaiting_restart = false;
      }
      continue;
    }

    if (child.restart_in_progress) {
      // Another caller is running the factory. It will publish the fresh
      // handle or clear this flag on every exit path.
      ++waiting_restarts;
      continue;
    }
    if (child.awaiting_restart) {
      if (sup->cancel_requested || sup->shutdown) {
        child.awaiting_restart = false;
        continue;
      }
      if (now >= child.next_restart_ms) {
        if (!any_restart_due) {
          child.awaiting_restart = false;
          child.restart_in_progress = true;
          spawn.requested = true;
          spawn.child_id = child.child_id;
          any_restart_due = true;
        } else {
          ++waiting_restarts;
        }
      } else {
        ++waiting_restarts;
      }
    }
  }

  if (!spawn.requested) {
    if (active == 0 && waiting_restarts == 0) {
      if (sup->shutdown) {
        sup->outcome = NRQ_RESILIENCE_SUPERVISOR_OUTCOME_SHUTDOWN;
      } else if (sup->cancel_requested) {
        sup->outcome = NRQ_RESILIENCE_SUPERVISOR_OUTCOME_CANCELLED;
      } else if (sup->outcome == NRQ_RESILIENCE_SUPERVISOR_OUTCOME_RUNNING) {
        sup->outcome = NRQ_RESILIENCE_SUPERVISOR_OUTCOME_COMPLETED;
      }
    }
  }
  return spawn;
}

Child* find_child_locked(Supervisor* sup, uint64_t child_id) {
  for (Child& child : sup->children) {
    if (child.child_id == child_id) return &child;
  }
  return nullptr;
}

// Performs a due restart: audit first (fail-closed in required mode), then the
// caller factory, then publish the new active handle. Returns 0, -AUDIT when
// required audit delivery blocked the restart, or another negative error.
int32_t perform_restart(Supervisor* sup, uint64_t child_id) {
  std::string label;
  uint64_t restarts_before = 0;
  {
    std::lock_guard<std::mutex> lock(sup->mutex);
    Child* child = find_child_locked(sup, child_id);
    if (child == nullptr) return -NRQ_RESILIENCE_ERR_INVALID;
    if (sup->cancel_requested || sup->shutdown) {
      child->awaiting_restart = false;
      child->restart_in_progress = false;
      return 0;
    }
    label = nirq::resilience::supervisor_label(sup->id);
    restarts_before = child->restarts;
  }
  const int32_t emit_status = nirq::resilience::emit_event(
      "runtime.resilience_supervisor_restart", "transition",
      "bounded_restart", "supervisor.restart", label.c_str(),
      static_cast<int64_t>(restarts_before));
  if (nirq::resilience::audit_blocks(emit_status)) {
    std::lock_guard<std::mutex> lock(sup->mutex);
    Child* child = find_child_locked(sup, child_id);
    if (child != nullptr) {
      child->awaiting_restart = false;
      child->restart_in_progress = false;
    }
    ++sup->restarts_refused;
    sup->audit_blocked = true;
    sup->outcome = NRQ_RESILIENCE_SUPERVISOR_OUTCOME_GAVE_UP;
    sup->last_error = -NRQ_RESILIENCE_ERR_AUDIT;
    // A blocked security audit is best-effort recorded, but the restart itself
    // is not performed.
    (void)nirq::resilience::emit_event(
        "runtime.resilience_supervisor_gave_up", "denied",
        "audit_delivery_failed", "supervisor.restart", label.c_str(), 0);
    return -NRQ_RESILIENCE_ERR_AUDIT;
  }

  void* new_handle = sup->factory(sup->context);
  if (new_handle == nullptr) {
    std::lock_guard<std::mutex> lock(sup->mutex);
    Child* child = find_child_locked(sup, child_id);
    if (child != nullptr) {
      child->awaiting_restart = false;
      child->restart_in_progress = false;
    }
    ++sup->restarts_refused;
    sup->outcome = NRQ_RESILIENCE_SUPERVISOR_OUTCOME_GAVE_UP;
    sup->last_error = -NRQ_RESILIENCE_ERR_UNAVAILABLE;
    return -NRQ_RESILIENCE_ERR_UNAVAILABLE;
  }
  // The replacement may already be terminal if it failed or completed before
  // this function resumed. Accept it as the child's current handle so the next
  // supervisor poll observes that terminal state through the normal policy
  // instead of misclassifying a fast replacement as a factory failure.

  // The factory's initial handle reference is transferred to the supervisor,
  // unless cancellation/shutdown raced the factory call. In that case the
  // replacement task must be cancelled before its handle is released so it
  // cannot keep running unowned after the supervisor stopped.
  bool abandoned = false;
  {
    std::lock_guard<std::mutex> lock(sup->mutex);
    Child* child = find_child_locked(sup, child_id);
    if (child == nullptr || sup->cancel_requested || sup->shutdown) {
      if (child != nullptr) {
        child->awaiting_restart = false;
        child->restart_in_progress = false;
      }
      abandoned = true;
    } else {
      child->handle = new_handle;
      child->task_id = nrq_task_internal_id(new_handle);
      child->awaiting_restart = false;
      child->restart_in_progress = false;
      child->terminal_recorded = false;
      child->suppress_restart = false;
      ++child->restarts;
      ++sup->total_restarts;
      sup->outcome = NRQ_RESILIENCE_SUPERVISOR_OUTCOME_RUNNING;
    }
  }
  if (abandoned) {
    cancel_child_task(new_handle, NRQ_CANCEL_REASON_SUPERVISOR);
    nrq_task_internal_release(new_handle);
    return 0;
  }
  return 0;
}

int32_t supervise_until(Supervisor* sup, int64_t timeout_ms,
                        bool shutdown_wait, uint32_t* out_active) {
  if (sup == nullptr || timeout_ms < 0) return -NRQ_RESILIENCE_ERR_INVALID;
  const int64_t start_ms = monotonic_ms();
  const int64_t deadline_ms =
      timeout_ms > INT64_MAX - start_ms ? INT64_MAX : start_ms + timeout_ms;
  for (;;) {
    bool request_cancel = false;
    bool audit_blocked = false;
    {
      std::lock_guard<std::mutex> lock(sup->mutex);
      if (sup->cancel_requested && !shutdown_wait) {
        if (out_active != nullptr) {
          uint32_t active = 0;
          for (Child& child : sup->children) {
            if (child.handle != nullptr) ++active;
          }
          *out_active = active;
        }
        return -NRQ_RESILIENCE_ERR_CANCELLED;
      }
      audit_blocked = sup->audit_blocked;
    }
    if (audit_blocked && !shutdown_wait) {
      if (out_active != nullptr) *out_active = 0;
      return -NRQ_RESILIENCE_ERR_AUDIT;
    }

    // Poll once without holding the supervisor lock while the factory runs.
    for (;;) {
      SpawnRequest spawn;
      {
        std::lock_guard<std::mutex> lock(sup->mutex);
        spawn = poll_locked(sup, true);
        if (!spawn.requested) {
          uint32_t active = 0;
          uint32_t waiting = 0;
          for (Child& child : sup->children) {
            if (child.handle != nullptr) ++active;
            if (child.awaiting_restart || child.restart_in_progress) ++waiting;
          }
          if (out_active != nullptr) *out_active = active;
          if (active == 0 && waiting == 0) {
            return 0;
          }
          break;
        }
      }
      const int32_t restart_rc = perform_restart(sup, spawn.child_id);
      if (restart_rc != 0) return restart_rc;
    }
    (void)request_cancel;

    const int64_t now = monotonic_ms();
    if (now >= deadline_ms) {
      std::lock_guard<std::mutex> lock(sup->mutex);
      uint32_t active = 0;
      for (Child& child : sup->children) {
        if (child.handle != nullptr) ++active;
      }
      if (out_active != nullptr) *out_active = active;
      // All-terminal can still occur exactly at the deadline; report success.
      bool waiting = false;
      for (Child& child : sup->children) {
        if (child.awaiting_restart || child.restart_in_progress) {
          waiting = true;
          break;
        }
      }
      return (active == 0 && !waiting) ? 0 : -NRQ_RESILIENCE_ERR_DEADLINE;
    }
    // Cooperative bounded poll slice; no busy spin and no real-time claim.
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
}

}  // namespace

extern "C" {

int32_t nrq_supervisor_policy_validate(const NrqSupervisionPolicy* policy) {
  if (policy == nullptr ||
      policy->struct_size != sizeof(NrqSupervisionPolicy) ||
      policy->reserved != 0) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  if ((policy->flags & ~kAllowedPolicyFlags) != 0) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  if (policy_restart_configured(*policy) &&
      (policy->flags & NRQ_RESILIENCE_SUPERVISE_RESTART_IDEMPOTENT) == 0) {
    return -NRQ_RESILIENCE_ERR_NON_IDEMPOTENT;
  }
  if (policy->max_children == 0 || policy->max_children > kMaxChildrenLimit) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  if (policy->max_restarts_per_child > kMaxRestartsPerChild ||
      policy->max_total_restarts > kMaxTotalRestarts) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  if (policy->backoff_max_ms > kMaxBackoffMs ||
      policy->backoff_base_ms > policy->backoff_max_ms) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  return 0;
}

int32_t nrq_supervisor_create(const NrqSupervisionPolicy* policy,
                              nrq_supervisor_spawn_fn factory, void* context,
                              void** out_supervisor) {
  if (out_supervisor == nullptr) return -NRQ_RESILIENCE_ERR_INVALID;
  *out_supervisor = nullptr;
  const int32_t rc = nrq_supervisor_policy_validate(policy);
  if (rc != 0) return rc;
  if (policy_restart_configured(*policy) && factory == nullptr) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  auto* sup = new (std::nothrow) Supervisor();
  if (!sup) return -NRQ_RESILIENCE_ERR_EXHAUSTED;
  sup->id = g_next_supervisor_id.fetch_add(1, std::memory_order_relaxed);
  sup->policy = *policy;
  sup->factory = factory;
  sup->context = context;
  {
    std::lock_guard<std::mutex> lock(g_supervisor_registry_mutex);
    g_live_supervisors.push_back(sup);
  }
  *out_supervisor = sup;
  return 0;
}

int32_t nrq_supervisor_add_task(void* raw_supervisor, void* task) {
  SupervisorRef ref(raw_supervisor);
  if (!ref || task == nullptr) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  Supervisor* sup = ref.sup;
  NrqTaskInternalSnapshot snapshot{};
  if (nrq_task_internal_snapshot(task, &snapshot) != 0) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  if (snapshot.scheduler_status != NRQ_TASK_STATUS_ACTIVE) {
    return -NRQ_RESILIENCE_ERR_STATE;
  }
  std::lock_guard<std::mutex> lock(sup->mutex);
  if (sup->closing || sup->shutdown || sup->cancel_requested) {
    return -NRQ_RESILIENCE_ERR_STATE;
  }
  for (const Child& child : sup->children) {
    if (child.handle == task) return -NRQ_RESILIENCE_ERR_STATE;
  }
  if (sup->children.size() >= sup->policy.max_children) {
    return -NRQ_RESILIENCE_ERR_LIMIT;
  }
  nrq_task_internal_retain(task);
  Child child;
  child.child_id = sup->next_child_id++;
  child.handle = task;
  child.task_id = nrq_task_internal_id(task);
  sup->children.push_back(child);
  sup->outcome = NRQ_RESILIENCE_SUPERVISOR_OUTCOME_RUNNING;
  return 0;
}

int32_t nrq_supervisor_wait(void* raw_supervisor, int64_t timeout_ms) {
  SupervisorRef ref(raw_supervisor);
  if (!ref) return -NRQ_RESILIENCE_ERR_INVALID;
  return supervise_until(ref.sup, timeout_ms, false, nullptr);
}

int32_t nrq_supervisor_poll(void* raw_supervisor) {
  SupervisorRef ref(raw_supervisor);
  if (!ref) return -NRQ_RESILIENCE_ERR_INVALID;
  Supervisor* sup = ref.sup;
  SpawnRequest spawn;
  {
    std::lock_guard<std::mutex> lock(sup->mutex);
    spawn = poll_locked(sup, true);
  }
  if (spawn.requested) {
    const int32_t rc = perform_restart(sup, spawn.child_id);
    if (rc < 0) return rc;
  }
  std::lock_guard<std::mutex> lock(sup->mutex);
  if (sup->audit_blocked) return -NRQ_RESILIENCE_ERR_AUDIT;
  uint32_t active = 0;
  for (Child& child : sup->children) {
    if (child.handle != nullptr) ++active;
  }
  return static_cast<int32_t>(active);
}

int32_t nrq_supervisor_cancel(void* raw_supervisor) {
  SupervisorRef ref(raw_supervisor);
  if (!ref) return -NRQ_RESILIENCE_ERR_INVALID;
  Supervisor* sup = ref.sup;
  std::vector<void*> handles;
  bool newly_cancelled = false;
  {
    std::lock_guard<std::mutex> lock(sup->mutex);
    newly_cancelled = !sup->cancel_requested;
    sup->cancel_requested = true;
    sup->outcome = NRQ_RESILIENCE_SUPERVISOR_OUTCOME_CANCELLED;
    for (Child& child : sup->children) {
      child.suppress_restart = true;
      child.awaiting_restart = false;
      if (child.handle != nullptr) {
        nrq_task_internal_retain(child.handle);
        handles.push_back(child.handle);
      }
    }
  }
  for (void* handle : handles) {
    cancel_child_task(handle, NRQ_CANCEL_REASON_SUPERVISOR);
    nrq_task_internal_release(handle);
  }
  if (newly_cancelled) {
    const std::string label = nirq::resilience::supervisor_label(sup->id);
    (void)nirq::resilience::emit_event(
        "runtime.resilience_supervisor_cancelled", "transition",
        "supervisor_cancel", "supervisor.cancel", label.c_str(), 0);
  }
  return 0;
}

int32_t nrq_supervisor_shutdown(void* raw_supervisor, int64_t timeout_ms) {
  SupervisorRef ref(raw_supervisor);
  if (!ref || timeout_ms < 0) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  Supervisor* sup = ref.sup;
  std::vector<void*> handles;
  {
    std::lock_guard<std::mutex> lock(sup->mutex);
    sup->shutdown = true;
    sup->cancel_requested = true;
    sup->outcome = NRQ_RESILIENCE_SUPERVISOR_OUTCOME_CANCELLED;
    // Gather every live child even when cancellation was requested earlier:
    // shutdown is the final cleanup boundary and must not rely on a previous
    // request having observed the same child set.
    for (Child& child : sup->children) {
      child.suppress_restart = true;
      child.awaiting_restart = false;
      if (child.handle != nullptr) {
        nrq_task_internal_retain(child.handle);
        handles.push_back(child.handle);
      }
    }
  }
  for (void* handle : handles) {
    cancel_child_task(handle, NRQ_CANCEL_REASON_SUPERVISOR);
    nrq_task_internal_release(handle);
  }
  uint32_t active = 0;
  int32_t rc = supervise_until(sup, timeout_ms, true, &active);
  {
    std::lock_guard<std::mutex> lock(sup->mutex);
    if (rc == 0) sup->outcome = NRQ_RESILIENCE_SUPERVISOR_OUTCOME_SHUTDOWN;
  }
  const std::string label = nirq::resilience::supervisor_label(sup->id);
  // Shutdown cleanup is never blocked by audit delivery; the event is
  // best-effort while terminal children have already been released.
  (void)nirq::resilience::emit_event(
      "runtime.resilience_supervisor_shutdown", "transition",
      rc == 0 ? "shutdown_complete" : "shutdown_pending",
      "supervisor.shutdown", label.c_str(),
      static_cast<int64_t>(active));
  return rc;
}

int32_t nrq_supervisor_status(void* raw_supervisor,
                              NrqSupervisorStatus* out) {
  SupervisorRef ref(raw_supervisor);
  if (!ref || out == nullptr ||
      out->struct_size != sizeof(NrqSupervisorStatus)) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  Supervisor* sup = ref.sup;
  std::lock_guard<std::mutex> lock(sup->mutex);
  out->outcome = sup->outcome;
  out->active_children = 0;
  for (const Child& child : sup->children) {
    if (child.handle != nullptr) ++out->active_children;
  }
  out->total_restarts = sup->total_restarts;
  out->failed_children = sup->failed_children;
  out->cancelled_children = sup->cancelled_children;
  out->restarts_refused = sup->restarts_refused;
  out->last_failure_category = sup->last_failure_category;
  out->last_error = sup->last_error;
  out->reserved = 0;
  return 0;
}

int32_t nrq_supervisor_destroy(void* raw_supervisor) {
  if (raw_supervisor == nullptr) return 0;
  SupervisorRef ref(raw_supervisor);
  if (!ref) return -NRQ_RESILIENCE_ERR_INVALID;
  Supervisor* sup = ref.sup;
  {
    std::lock_guard<std::mutex> lock(sup->mutex);
    if (sup->closing) return 0;
    if (!sup->shutdown) return -NRQ_RESILIENCE_ERR_STATE;
    for (Child& child : sup->children) {
      if (child.handle != nullptr || child.awaiting_restart ||
          child.restart_in_progress) {
        return -NRQ_RESILIENCE_ERR_STATE;
      }
    }
    sup->closing = true;
  }
  {
    std::lock_guard<std::mutex> lock(g_supervisor_registry_mutex);
    g_live_supervisors.erase(
        std::remove(g_live_supervisors.begin(), g_live_supervisors.end(),
                    raw_supervisor),
        g_live_supervisors.end());
  }
  // Drop the persistent caller handle reference owned by the registry; the
  // SupervisorRef then drops the temporary operation reference. The object is
  // deleted when every in-flight operation has dropped its reference.
  release_supervisor(sup);
  return 0;
}

}  // extern "C"
