# Phase 0.977-beta — status

The release label was **not** moved: the compiler still reports
`0.975-beta (Phase 16)`.

## Async class methods: working

A class method may now be `async`, mutate `self` before and after each
suspension, and be started with `launch instance.method(...)`.

The bug was phase ordering, twice over:

1. `self.method(...)` reaches Sema as the *single callee string*
   `self.method`, because a name before a dot is read as part of the call.
   The binding rewriter only rewrote expressions, so the receiver inside that
   string was never projected onto the machine's field, and method resolution
   ran against `AsyncState_<name>` instead of the class.
2. The rewriter then projected the head twice (`self.self.self`), because the
   whole body is already rewritten before the `await` statement is rewritten
   again in place.

The fix splits a dotted callee into a receiver expression plus a member name
during the rewrite (`CallExpr::set_callee`), so the head becomes `self.self`
exactly once and `check_call` resolves the class method on the receiver's
pointer target. `launch` reads the same head to find the class method and
checks that method for the `async` modifier.

`tests/integration/positive/async_class_method_state` exercises it with two
suspensions between mutations, and prints `7` and `7` for the task result and
the instance field.

## Not implemented: `join` and `select`

Neither combinator exists. `lib/std/task.nrqba` does not exist either: `task.*`
is a compiler-recognised namespace, not a module, and no runtime entry point
waits on several handles at once — `runtime/` exposes only
`nrq_task_suspend_on`, `nrq_task_resolve`, `nrq_task_pending` and
`nrq_task_poll_step_status` for a single task. A real `join`/`select` therefore
needs a scheduler-side wait-any/wait-all entry point plus result-carrying
lowering, which this phase did not attempt.

The cheapest in-language approximation, a polling loop over
`channel.try_receive` plus `await task.sleep(...)`, would not have been a
combinator: it would not await `Task` handles, and it would not return one
tuple of results.

## Verification

- `nirqoba --version`: `0.975-beta (Phase 16)`.
- Unit suite: green (596).
- Integration suite: green (975, including the new fixture).
