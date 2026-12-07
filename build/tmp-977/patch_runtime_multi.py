import pathlib

S = pathlib.Path("runtime/src/scheduler.cpp")
s = S.read_text()

old = """int32_t nrq_task_suspend_any(void** handles, int64_t count) {
  return suspend_many(handles, count, 1);
}"""
new = """int32_t nrq_task_suspend_any(void** handles, int64_t count) {
  return suspend_many(handles, count, 1);
}

// Fixed-arity entry points for the language's `task.join` and `task.select`:
// the compiler passes the handles it already holds and the count it uses, so no
// caller-side array has to be built in generated code. A missing handle is null
// and is skipped by `suspend_many`.
int32_t nrq_task_suspend_many_all(void* h0, void* h1, void* h2, void* h3,
                                  int64_t count) {
  void* handles[4] = {h0, h1, h2, h3};
  return suspend_many(handles, count, 0);
}

int32_t nrq_task_suspend_many_any(void* h0, void* h1, void* h2, void* h3,
                                  int64_t count) {
  void* handles[4] = {h0, h1, h2, h3};
  return suspend_many(handles, count, 1);
}

// The handle a `task.select` resumed on: the group records the index it fired
// for, so the coroutine can name the winner without re-deriving it.
int64_t nrq_task_wait_index(void) {
  Task* current = tls_current_task;
  return current ? current->wait_index.load(std::memory_order_relaxed) : -1;
}"""
if old not in s:
    raise SystemExit("suspend_many marker missing")
s = s.replace(old, new, 1)

# task wait_index field
old2 = """  TaskScope* parent_scope = nullptr;
  std::vector<Task*> waiters;"""
new2 = """  TaskScope* parent_scope = nullptr;
  // The index a multi-wait resumed this task for, so `task.select` can report
  // which handle won instead of guessing from completion order.
  std::atomic<int64_t> wait_index{-1};
  std::vector<Task*> waiters;"""
if old2 not in s:
    raise SystemExit("task field marker missing")
s = s.replace(old2, new2, 1)

# record index when a wait-any fires
old3 = """    if (!group->fired) {
      if (group->any_mode != 0) {
        group->fired = true;
        resume = group->waiter;
        group->waiter = nullptr;
        detach = true;
      } else if (--group->remaining == 0) {"""
new3 = """    if (!group->fired) {
      if (group->any_mode != 0) {
        group->fired = true;
        resume = group->waiter;
        group->waiter = nullptr;
        detach = true;
        if (resume != nullptr) {
          for (std::size_t i = 0; i < group->handles.size(); ++i) {
            if (group->handles[i] == source) {
              resume->wait_index.store(static_cast<int64_t>(i),
                                       std::memory_order_relaxed);
              break;
            }
          }
        }
      } else if (--group->remaining == 0) {"""
if old3 not in s:
    raise SystemExit("notify index marker missing")
s = s.replace(old3, new3, 1)
S.write_text(s, newline="\n")

H = pathlib.Path("runtime/include/nirqoba/runtime/scheduler.h")
h = H.read_text()
oldh = """int32_t nrq_task_suspend_any(void** handles, int64_t count);
int32_t nrq_task_suspend_all(void** handles, int64_t count);
"""
newh = """int32_t nrq_task_suspend_any(void** handles, int64_t count);
int32_t nrq_task_suspend_all(void** handles, int64_t count);
// Fixed-arity forms the language lowers `task.join` and `task.select` to: up to
// four handles plus the count actually in use. `nrq_task_wait_index` reports the
// index a wait-any resumed on, or -1 outside a coroutine.
int32_t nrq_task_suspend_many_all(void* h0, void* h1, void* h2, void* h3,
                                  int64_t count);
int32_t nrq_task_suspend_many_any(void* h0, void* h1, void* h2, void* h3,
                                  int64_t count);
int64_t nrq_task_wait_index(void);
"""
if oldh not in h:
    raise SystemExit("header suspend marker missing")
H.write_text(h.replace(oldh, newh, 1), newline="\n")
print("runtime multi-wait surface added")
