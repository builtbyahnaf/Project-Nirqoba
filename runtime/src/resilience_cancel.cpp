// runtime/src/resilience_cancel.cpp
// S9 cancellation scopes. Each scope owns one existing runtime cancel token,
// propagates sticky reasoned requests down a parent/child scope tree, and can
// bind live scheduler tasks so they are cancelled with the same reason.

#include "nirqoba/runtime/resilience.h"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "cancel_internal.h"
#include "nirqoba/runtime/cancel.h"
#include "resilience_internal.h"
#include "scheduler_internal.h"

namespace {

constexpr uint32_t kMaxBoundTasks = 64;

std::atomic<uint64_t> g_next_scope_id{1};

struct CancelScope {
  std::atomic<int32_t> refs{1};
  std::mutex mutex;
  uint64_t id = 0;
  CancelScope* parent = nullptr;
  std::vector<CancelScope*> children;
  std::vector<void*> tasks;
  void* token = nullptr;
  int32_t reason = NRQ_CANCEL_REASON_NONE;
  bool requested = false;
  bool closing = false;
  int32_t active_requests = 0;
};

void retain_scope(CancelScope* scope) {
  if (scope) scope->refs.fetch_add(1, std::memory_order_relaxed);
}

void release_scope(CancelScope* scope) {
  if (scope && scope->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
    delete scope;
  }
}

bool valid_reason(int32_t reason) {
  return reason >= NRQ_CANCEL_REASON_EXPLICIT &&
         reason <= NRQ_CANCEL_REASON_SUPERVISOR;
}

int32_t request_scope_tree(CancelScope* root, int32_t reason) {
  if (root == nullptr || !valid_reason(reason)) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  struct WorkItem {
    CancelScope* scope;
    int32_t reason;
    bool is_root;
  };
  std::vector<WorkItem> stack;
  retain_scope(root);
  stack.push_back({root, reason, true});
  int32_t root_result = 0;

  while (!stack.empty()) {
    WorkItem item = stack.back();
    stack.pop_back();
    CancelScope* scope = item.scope;

    bool newly_requested = false;
    bool already_closing = false;
    bool counted = false;
    void* token = nullptr;
    std::vector<CancelScope*> children;
    std::vector<void*> tasks;
    {
      std::lock_guard<std::mutex> lock(scope->mutex);
      already_closing = scope->closing;
      if (!already_closing) {
        ++scope->active_requests;
        counted = true;
        if (!scope->requested) {
          scope->requested = true;
          scope->reason = item.reason;
          newly_requested = true;
        }
        token = scope->token;
        children = scope->children;
        for (CancelScope* child : children) retain_scope(child);
        tasks = scope->tasks;
        for (void* task : tasks) nrq_task_internal_retain(task);
      }
    }
    if (item.is_root) {
      if (newly_requested) {
        root_result = 1;
      } else if (already_closing) {
        root_result = -NRQ_RESILIENCE_ERR_STATE;
      } else {
        root_result = 0;
      }
    }
    if (token != nullptr) {
      (void)nrq_cancel_token_cancel(token);
    }
    for (CancelScope* child : children) {
      // Descendants record PARENT; their own first sticky reason wins if they
      // were already requested directly or by a deadline.
      retain_scope(child);
      stack.push_back({child, NRQ_CANCEL_REASON_PARENT, false});
    }
    for (CancelScope* child : children) release_scope(child);
    for (void* task : tasks) {
      (void)nrq_task_internal_cancel_reasoned(task, item.reason);
      nrq_task_internal_release(task);
    }
    if (counted) {
      std::lock_guard<std::mutex> lock(scope->mutex);
      --scope->active_requests;
    }
    release_scope(scope);
  }
  return root_result;
}

}  // namespace

extern "C" {

void* nrq_cancel_scope_create(void* parent_raw) {
  auto* scope = new (std::nothrow) CancelScope();
  if (!scope) return nullptr;
  scope->id = g_next_scope_id.fetch_add(1, std::memory_order_relaxed);
  scope->token = nrq_cancel_token_create();
  if (scope->token == nullptr) {
    delete scope;
    return nullptr;
  }
  bool parent_requested = false;
  if (parent_raw != nullptr) {
    auto* parent = static_cast<CancelScope*>(parent_raw);
    std::lock_guard<std::mutex> lock(parent->mutex);
    if (parent->closing) {
      nrq_cancel_token_destroy(scope->token);
      delete scope;
      return nullptr;
    }
    scope->parent = parent;
    parent->children.push_back(scope);
    retain_scope(scope);  // parent's child-list reference
    retain_scope(parent);  // child's parent back-reference
    parent_requested = parent->requested;
  }
  if (parent_requested) {
    (void)request_scope_tree(scope, NRQ_CANCEL_REASON_PARENT);
  }
  return static_cast<void*>(scope);
}

int32_t nrq_cancel_scope_request(void* raw_scope, int32_t reason) {
  if (raw_scope == nullptr) return -NRQ_RESILIENCE_ERR_INVALID;
  if (!valid_reason(reason)) return -NRQ_RESILIENCE_ERR_INVALID;
  auto* scope = static_cast<CancelScope*>(raw_scope);
  const int32_t rc = request_scope_tree(scope, reason);
  if (rc == 1) {
    const std::string label = "scope-" + std::to_string(scope->id);
    (void)nirq::resilience::emit_event(
        "runtime.resilience_scope_cancelled", "transition",
        nrq_resilience_cancel_reason_name(reason), "cancel.scope",
        label.c_str(), static_cast<int64_t>(reason));
  }
  return rc;
}

int32_t nrq_cancel_scope_is_requested(void* raw_scope) {
  if (raw_scope == nullptr) return -NRQ_RESILIENCE_ERR_INVALID;
  auto* scope = static_cast<CancelScope*>(raw_scope);
  std::lock_guard<std::mutex> lock(scope->mutex);
  return scope->requested ? 1 : 0;
}

int32_t nrq_cancel_scope_reason(void* raw_scope) {
  if (raw_scope == nullptr) return -NRQ_RESILIENCE_ERR_INVALID;
  auto* scope = static_cast<CancelScope*>(raw_scope);
  std::lock_guard<std::mutex> lock(scope->mutex);
  return scope->reason;
}

void* nrq_cancel_scope_token(void* raw_scope) {
  if (raw_scope == nullptr) return nullptr;
  auto* scope = static_cast<CancelScope*>(raw_scope);
  std::lock_guard<std::mutex> lock(scope->mutex);
  if (scope->closing) return nullptr;
  return scope->token;
}

int32_t nrq_cancel_scope_child_count(void* raw_scope) {
  if (raw_scope == nullptr) return -NRQ_RESILIENCE_ERR_INVALID;
  auto* scope = static_cast<CancelScope*>(raw_scope);
  std::lock_guard<std::mutex> lock(scope->mutex);
  return static_cast<int32_t>(scope->children.size());
}

int32_t nrq_cancel_scope_bind_task(void* raw_scope, void* task) {
  if (raw_scope == nullptr || task == nullptr) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  auto* scope = static_cast<CancelScope*>(raw_scope);
  bool duplicate = false;
  bool limit = false;
  bool requested = false;
  int32_t reason = NRQ_CANCEL_REASON_NONE;
  {
    std::lock_guard<std::mutex> lock(scope->mutex);
    if (scope->closing) return -NRQ_RESILIENCE_ERR_STATE;
    for (void* existing : scope->tasks) {
      if (existing == task) {
        duplicate = true;
        break;
      }
    }
    if (!duplicate) {
      if (scope->tasks.size() >= kMaxBoundTasks) {
        limit = true;
      } else {
        nrq_task_internal_retain(task);
        scope->tasks.push_back(task);
        requested = scope->requested;
        reason = scope->reason;
        if (requested) {
          // Hold an independent reference while cancelling after unlocking so
          // a concurrent scope destroy cannot release the task underneath us.
          nrq_task_internal_retain(task);
        }
      }
    }
  }
  if (limit) return -NRQ_RESILIENCE_ERR_LIMIT;
  if (duplicate) return 0;
  if (requested) {
    (void)nrq_task_internal_cancel_reasoned(task, reason);
    nrq_task_internal_release(task);
  }
  return 0;
}

int32_t nrq_cancel_scope_unbind_task(void* raw_scope, void* task) {
  if (raw_scope == nullptr || task == nullptr) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  auto* scope = static_cast<CancelScope*>(raw_scope);
  bool found = false;
  {
    std::lock_guard<std::mutex> lock(scope->mutex);
    for (auto it = scope->tasks.begin(); it != scope->tasks.end(); ++it) {
      if (*it == task) {
        scope->tasks.erase(it);
        found = true;
        break;
      }
    }
  }
  if (!found) return -NRQ_RESILIENCE_ERR_STATE;
  nrq_task_internal_release(task);
  return 0;
}

int32_t nrq_cancel_scope_destroy(void* raw_scope) {
  if (raw_scope == nullptr) return 0;
  auto* scope = static_cast<CancelScope*>(raw_scope);
  CancelScope* parent = nullptr;
  std::vector<CancelScope*> children;
  std::vector<void*> tasks;
  void* token = nullptr;
  {
    std::lock_guard<std::mutex> lock(scope->mutex);
    if (scope->closing) return 0;
    // Propagation operations hold a temporary scope reference through the
    // active_requests count; destroying the token underneath a concurrent
    // propagation would race the borrowed token handle.
    if (scope->active_requests != 0) {
      return -NRQ_RESILIENCE_ERR_STATE;
    }
    // The public token destroy is fatal for an active waiter; the scope ABI
    // reports that condition as -STATE and leaves the scope usable so callers
    // can stop waits, cancel, and retry destruction.
    if (scope->token != nullptr &&
        nrq_cancel_token_internal_waiter_count(scope->token) > 0) {
      return -NRQ_RESILIENCE_ERR_STATE;
    }
    scope->closing = true;
    parent = scope->parent;
    scope->parent = nullptr;
    children.swap(scope->children);
    tasks.swap(scope->tasks);
    token = scope->token;
    scope->token = nullptr;
  }
  if (parent != nullptr) {
    bool removed = false;
    {
      std::lock_guard<std::mutex> lock(parent->mutex);
      for (auto it = parent->children.begin(); it != parent->children.end();
           ++it) {
        if (*it == scope) {
          parent->children.erase(it);
          removed = true;
          break;
        }
      }
    }
    if (removed) release_scope(scope);  // parent child-list reference
    // This scope owns one parent reference until it detaches. The parent may
    // be concurrently destroying, in which case it cleared scope->parent and
    // already consumed that reference.
    release_scope(parent);
  }
  for (CancelScope* child : children) {
    bool release_parent_ref = false;
    {
      std::lock_guard<std::mutex> lock(child->mutex);
      if (child->parent == scope) {
        child->parent = nullptr;
        release_parent_ref = true;
      }
    }
    if (release_parent_ref) release_scope(scope);
    release_scope(child);  // parent child-list reference
  }
  if (token != nullptr) nrq_cancel_token_destroy(token);
  for (void* task : tasks) nrq_task_internal_release(task);
  release_scope(scope);  // caller handle reference
  return 0;
}

}  // extern "C"
