import pathlib

S = pathlib.Path("runtime/src/scheduler.cpp")


def patch(old, new):
    s = S.read_text()
    if old not in s:
        raise SystemExit("MARKER MISSING:\n" + old[:200])
    S.write_text(s.replace(old, new, 1), newline="\n")


patch(
    "struct TaskScope;\nstruct TimeoutState;\n",
    "struct TaskScope;\nstruct TimeoutState;\nstruct WaitGroup;\n",
)

patch(
    "  TaskScope* parent_scope = nullptr;\n  std::vector<Task*> waiters;\n",
    """  TaskScope* parent_scope = nullptr;
  std::vector<Task*> waiters;
  // Multi-wait registrations: each entry is a group waiting for this handle to
  // reach a terminal state, alongside the single-handle `waiters` above.
  std::vector<WaitGroup*> group_waiters;
  // The group this task is parked in, if any. Finishing the task for another
  // reason (cancellation, timeout) detaches it so it is not resumed twice.
  WaitGroup* parked_group = nullptr;
""",
)

patch(
    "struct TaskScope {\n  std::mutex mutex;",
    """// One wait over several handles. `refs` counts the registrations that still
// point at this group, so the group lives exactly as long as they do: neither a
// resumption nor a cancellation of the waiting task can leave it behind.
// `remaining` counts the handles a wait-all has not seen finish yet.
struct WaitGroup {
  std::atomic<int32_t> refs{0};
  std::mutex mutex;
  Task* waiter = nullptr;
  int32_t any_mode = 0;
  int64_t remaining = 0;
  bool fired = false;
  std::vector<Task*> handles;
};

struct TaskScope {
  std::mutex mutex;""",
)

patch(
    "void retain_task(Task* task) {",
    """void retain_wait_group(WaitGroup* group) {
  if (group) group->refs.fetch_add(1, std::memory_order_relaxed);
}

void release_wait_group(WaitGroup* group) {
  if (group && group->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
    delete group;
  }
}

void retain_task(Task* task) {""",
)

patch(
    """void release_task(Task* task) {
  if (!task) return;
  if (task->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
    if (task->frame) std::free(task->frame);
    delete task;
  }
}""",
    """void release_task(Task* task) {
  if (!task) return;
  if (task->refs.fetch_sub(1, std::memory_order_acq_rel) == 1) {
    // A handle released without ever resolving cannot wake the waits registered
    // on it, so their registrations are dropped here rather than leaked.
    std::vector<WaitGroup*> groups;
    {
      std::lock_guard<std::mutex> lock(task->mutex);
      groups.swap(task->group_waiters);
    }
    for (WaitGroup* group : groups) release_wait_group(group);
    if (task->frame) std::free(task->frame);
    delete task;
  }
}""",
)

patch(
    """void finish_task(Task* task, TaskState terminal_state, int64_t result_bits,
                 int64_t error_code) {""",
    """// Removes a group's registration from a handle that has not completed yet, so
// a wait already satisfied elsewhere cannot resume its task a second time.
bool detach_wait_group(WaitGroup* group, Task* handle) {
  std::lock_guard<std::mutex> lock(handle->mutex);
  auto& list = handle->group_waiters;
  for (auto it = list.begin(); it != list.end(); ++it) {
    if (*it == group) {
      list.erase(it);
      return true;
    }
  }
  return false;
}

// Called once per handle registration when that handle reaches a terminal state.
// A wait-any resumes on the first one and detaches from the rest; a wait-all
// resumes only when the last one arrives.
void notify_wait_group(WaitGroup* group, Task* source) {
  Task* resume = nullptr;
  bool detach = false;
  {
    std::lock_guard<std::mutex> lock(group->mutex);
    if (!group->fired) {
      if (group->any_mode != 0) {
        group->fired = true;
        resume = group->waiter;
        group->waiter = nullptr;
        detach = true;
      } else if (--group->remaining == 0) {
        group->fired = true;
        resume = group->waiter;
        group->waiter = nullptr;
      }
    }
  }
  if (detach) {
    for (Task* handle : group->handles) {
      if (handle == source) continue;
      if (detach_wait_group(group, handle)) release_wait_group(group);
    }
  }
  if (resume) {
    schedule_resume(resume);
    release_task(resume);
  }
  release_wait_group(group);
}

void finish_task(Task* task, TaskState terminal_state, int64_t result_bits,
                 int64_t error_code) {""",
)

patch(
    """  std::vector<Task*> to_wake;
  TaskScope* scope = nullptr;
  {
    std::lock_guard<std::mutex> lock(task->mutex);
    if (task->is_terminal()) return;
    task->state = terminal_state;
    task->result_bits = result_bits;
    task->error_code = error_code;
    task->exec_state.store(ExecIdle, std::memory_order_release);
    to_wake.swap(task->waiters);
    scope = task->parent_scope;
  }""",
    """  std::vector<Task*> to_wake;
  std::vector<WaitGroup*> groups_to_notify;
  TaskScope* scope = nullptr;
  WaitGroup* parked = nullptr;
  {
    std::lock_guard<std::mutex> lock(task->mutex);
    if (task->is_terminal()) return;
    task->state = terminal_state;
    task->result_bits = result_bits;
    task->error_code = error_code;
    task->exec_state.store(ExecIdle, std::memory_order_release);
    to_wake.swap(task->waiters);
    groups_to_notify.swap(task->group_waiters);
    parked = task->parked_group;
    task->parked_group = nullptr;
    scope = task->parent_scope;
  }""",
)

patch(
    """  for (Task* waiter : to_wake) {
    schedule_resume(waiter);
    release_task(waiter);
  }

  if (scope != nullptr) {
    notify_scope_child_done(scope);
  }
}""",
    """  for (Task* waiter : to_wake) {
    schedule_resume(waiter);
    release_task(waiter);
  }
  for (WaitGroup* group : groups_to_notify) {
    notify_wait_group(group, task);
  }

  if (scope != nullptr) {
    notify_scope_child_done(scope);
  }

  // This task was parked in a multi-wait that did not fire (cancellation or a
  // timeout resumed it): drop the group's reference on it.
  if (parked != nullptr) {
    bool was_waiter = false;
    {
      std::lock_guard<std::mutex> lock(parked->mutex);
      if (parked->waiter == task) {
        parked->waiter = nullptr;
        was_waiter = true;
      }
    }
    if (was_waiter) release_task(task);
    release_wait_group(parked);
  }
}""",
)

patch(
    "int32_t nrq_task_suspend_on(void* target_handle) {",
    """// Shared body of `nrq_task_suspend_any` and `nrq_task_suspend_all`: register the
// current task against every handle still running, then park it. Answers 1 when
// the caller must suspend and 0 when the wait is already satisfied.
int32_t suspend_many(void** raw_handles, int64_t count, int32_t any_mode) {
  if (raw_handles == nullptr || count <= 0) return 0;

  Task* current = tls_current_task;
  WaitGroup* group = new WaitGroup();
  group->any_mode = any_mode;
  group->handles.reserve(static_cast<size_t>(count));

  int64_t registered = 0;
  for (int64_t i = 0; i < count; ++i) {
    Task* handle = static_cast<Task*>(raw_handles[i]);
    if (handle == nullptr) continue;
    group->handles.push_back(handle);
    std::lock_guard<std::mutex> lock(handle->mutex);
    if (handle->is_terminal()) continue;
    retain_wait_group(group);
    handle->group_waiters.push_back(group);
    ++registered;
  }

  if (registered == 0) {
    delete group;
    return 0;
  }

  if (current == nullptr || task_is_cancelled(current)) {
    // Nothing to park, or the wait is cancelled: drop every registration and
    // report the suspension point so the coroutine's cleanup runs.
    for (Task* handle : group->handles) {
      if (detach_wait_group(group, handle)) release_wait_group(group);
    }
    delete group;
    if (current != nullptr) tls_step_status = NRQ_TASK_STEP_CANCELLED;
    return 1;
  }

  group->remaining = registered;
  retain_task(current);
  // The group keeps a reference of its own while a task is parked in it, so it
  // outlives registrations whose handles had all resolved before the park.
  retain_wait_group(group);
  bool parked = false;
  {
    std::lock_guard<std::mutex> lock(group->mutex);
    // A handle may have finished between registration and here; the group is
    // then already satisfied and the caller must not park.
    if (!group->fired) {
      group->waiter = current;
      parked = true;
    }
  }
  if (!parked) {
    release_task(current);
    release_wait_group(group);
    return 0;
  }
  {
    std::lock_guard<std::mutex> lock(current->mutex);
    current->parked_group = group;
  }
  tls_step_status = NRQ_TASK_STEP_SUSPENDED;
  return 1;
}

int32_t nrq_task_suspend_any(void** handles, int64_t count) {
  return suspend_many(handles, count, 1);
}

int32_t nrq_task_suspend_all(void** handles, int64_t count) {
  return suspend_many(handles, count, 0);
}

int32_t nrq_task_suspend_on(void* target_handle) {""",
)

print("scheduler patched")
