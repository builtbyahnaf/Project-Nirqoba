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

## Tuples: working, including owning elements

The frontend already parsed tuple types, literals and `.N` element access, and
the type model already had `TypeKind::Tuple`. What was missing was ownership:
a tuple literal lowered to an aggregate pack with no field-release metadata, so
scope exit freed none of its implementing elements; the teardown walk looked up
field types by declared name and a tuple has no declaration; and a tuple
returned from a function was initialized by a call, so the binding never
installed a field walk at all.

All three are fixed. `tests/integration/positive/tuple_basics` builds, indexes,
passes and returns tuples of mixed element types, and
`tests/integration/positive/tuple_owned_string_drop` holds `string_owned` and a
recursive `List<int>`, reassigns a tuple to prove the replaced value is freed,
returns an owning tuple to a caller, and reaches `0` live text buffers at every
scope exit. `gc_tuple_layout` continues to cover managed pointers inside tuples.

## Async tuple locals: working

A tuple binding now belongs to the async state machine. `async_zero_value`
builds a tuple's zero from its elements' zeros, so a tuple local can be hoisted
across suspensions; `tests/integration/positive/async_tuple_local` mutates both
elements between two `await`s and returns `13` from the resumed machine.

A tuple as a *task result* still crashes the compiler (`--emit=tir` succeeds,
`--emit=mlir` exits 139) because the result channel is one 64-bit word: the
step adapter packs the tuple through `pack_to_i64` and the awaiting side unpacks
it through `unpack_from_i64`, neither of which handles an aggregate. That is the
blocker for returning a joined tuple from an async function.

## Runtime surface for the combinators

`nrq_task_suspend_many_all` / `nrq_task_suspend_many_any` take up to four
handles plus a count, and `nrq_task_wait_index` reports the handle a wait-any
resumed on. They are covered by `SchedulerTest.FixedArityAnyWaitResumesOnTheFirstHandle`.
The parser expansion and Sema rules for `task.join`/`task.select` are not
written, so the combinators remain unavailable.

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
- Unit suite: green (599).
- Integration suite: green (978, including the tuple fixtures, the async
  class-method fixture and the async tuple-local fixture).
