# Phase 0.981-beta - status

The release label is now `0.981-beta` (`CMakeLists.txt`), up from `0.975-beta`.
The three gaps this phase was opened for are closed, and the two earlier ones
(async class methods, tuples) remain in place.

## Async class methods: working

A class method may be `async`, mutate `self` before and after each suspension,
and be started with `launch instance.method(...)`.

`self.method(...)` reaches Sema as the single callee string `self.method`,
because a name before a dot is read as part of the call. The machine rewrite now
splits that string into a receiver expression and a member name
(`CallExpr::set_callee`), so the receiver is projected onto the machine's field
exactly once and method resolution runs against the class. The receiver stays a
borrow on the machine field and is not released when the machine dies.
`positive/async_class_method_state` prints `7` and `7`.

## Tuples: working, including owning elements

Tuples are a native aggregate (`TypeKind::Tuple`). What was missing was
ownership: the aggregate pack carried no release metadata, the teardown walk
looked field types up by declared name (a tuple has none), and a tuple returned
from a function never installed a field walk. All three are fixed:
`AggregatePack.release_fields/release_callees` travel with the value, a tuple
gets a synthetic field table in `expand_aggregate_field_teardowns`, and a
binding that owns elements owns what it carries.
`positive/tuple_basics` and `positive/tuple_owned_string_drop` reach `0` live
text buffers at every scope exit.

## Aggregate task results: boxed, not packed into a word

The exit-139 segfault was the 64-bit result channel: `task.__set_result` packed
the value through `pack_to_i64` and the awaiting side unpacked it through
`unpack_from_i64`, neither of which handles an aggregate.

`Task<(A, B)>` results are now boxed. The producer allocates a box of the
aggregate's size, stores the value in it, and hands the pointer to the task as
its result; the task owns the box and frees it with itself. Extraction copies the
box into a slot of the awaiting frame (`nrq_task_extract_aggregate` for the
coroutine path, `nrq_task_await_sync_aggregate` for a blocking await). The slot is
zeroed first, so a failed or cancelled task leaves a defined aggregate instead of
a null load. Scalar results keep the original one-word path.
`positive/accumulate` returns `(6, 10)` from an async function and awaits it in
`main`.

## Owning elements in the state machine: null start, step-safe exits

`async_zero_value` now starts a `string_owned` as a null owner (a `ConstantNull`
of the text type) and builds a tuple's zero element by element. A null owner owns
nothing, and `nrq_file_text_release` returns early on null, so a cancellation
before the field is filled frees nothing.

Two supporting changes were needed:

- Sema accepts a null literal for an owning string in a direct binding, a named
  struct field (the machine's constructor) and a tuple element that a tuple-typed
  expectation covers.
- A coroutine's suspension return no longer runs the step's lexical cleanups
  (`ReturnStmt::suspends_machine`). Before, the tuple assignment's field teardown
  fired at the suspension return and freed state the next step still read. The
  machine's real exits still run them, so the field is released once.

The teardown registration for an assignment of an aggregate literal also used to
fold a named field back to the struct pointer; that applied a tuple's release
table to the struct's layout. It now folds only a dereference or an element walk,
which is what the region analysis tracks.

`positive/async_owned_tuple_local` hoists `(string_owned, int)` across a
suspension and prints `async-owned`, `3`, `3`.

## `task.join` and `task.select`: expansion at the suspension point

The language cannot suspend inside an expression, so the parser expands the
combinators in `desugar_async_function`, where the labels and gotos live:

- `await task.join(t1, ..., t4)` evaluates one to four named handles, stores each
  handle word in a machine field, stores the machine state, and returns.
  `task.__await_suspend_join` lowers to `nrq_task_suspend_many_all` with the
  handles padded to the runtime's fixed arity of four. On resumption one
  `task.__await_extract` per handle builds the tuple in the order written.
- `await task.select(h1, ..., h4)` uses `task.__await_suspend_select` ->
  `nrq_task_suspend_many_any`, then reads `task.__wait_index`
  (`nrq_task_wait_index`) into a machine field and builds `(index, value)` from
  the winner only (`nrq_task_extract_at`, or `nrq_task_extract_at_into` when the
  payload is an aggregate). The losing task is not touched and can be awaited
  later.

Neither path polls: the coroutine parks in the scheduler's wait group and is
resumed by the handle that finishes. `suspend_many` now also names the winner
when a select handle had already finished before the wait began, so a fast task
does not leave `wait_index` at `-1`. Handles must be names or fields of names;
a `launch` temporary cannot be re-read after the resumption.

Sema enforces that every `select` handle produces the same `T` (`NRQ3015`,
`positive/async_select_heterogeneous` shows the diagnostic) and that a
combinator written in a body that cannot suspend is rejected (`NRQ3038`,
`negative/task_join_outside_async`).

`positive/async_join_combinator` joins `Task<int>` with `Task<double>` and prints
`16`, `4.5`. `positive/async_select_combinator` races a 40 ms task against a 1 ms
task, prints the winner index `1` and its value `20`, then awaits the loser and
prints `10`.

## Runtime surface

- `nrq_task_result_box`, `nrq_task_set_current_result_box`,
  `nrq_task_extract_aggregate`, `nrq_task_await_sync_aggregate` - the boxed
  aggregate result channel.
- `nrq_task_suspend_many_all` / `nrq_task_suspend_many_any` (four handles plus a
  count) and `nrq_task_wait_index`, covered by
  `SchedulerTest.FixedArityAnyWaitResumesOnTheFirstHandle`.
- `nrq_task_extract_at`, `nrq_task_extract_at_into` - the select winner's result.

## Async-state teardown: wired to frame destruction

The generated `AsyncState_<name>` struct now has a generated drop walk
(`__nrq_async_drop_<name>`). It releases each hoisted parameter and local that
owns something - `file.free_text` for a `string_owned`, `aggregate.owned_drop`
for a tuple, an owning pointer or a `List` - in reverse declaration order, so a
release that ends a borrow does not run before a field the next release reads
through it.

The walk is not called from the factory (the machine is moved into the task
frame, and a destructor there would free the fields twice). `nrq_task_spawn_owning`
stores the generated function's address on the task, and `release_task` runs it
before `std::free(frame)`. That is the one place every route reaches:
completion, `task_scope` cancellation and `with_timeout` cancellation all drop
the task's last reference. The result is deliberately not walked - it was handed
to the awaiting side or boxed for the runtime, so the frame no longer owns it -
and a field that was never filled holds null, which every runtime release treats
as "nothing to free".

`positive/async_cancel_drops_owned` hoists a `string_owned` and a `List<int>`,
cancels the parked task through `with_timeout`, and prints `0` for the live text
count and the active task count. `SchedulerTest.FrameDropWalkRunsWhenTheTaskIs
Destroyed` checks the runtime hook directly.

## Generic interfaces: one interface per argument set

The tree already parsed `interface Into<T>` and registered the declaration as a
template, but the instance an annotation named was never materialized, so
`let Into<int> whole = m;` was rejected and `Into<int>` did not resolve.

`instantiate_interface` now builds the instance on demand: the template's
parameters are substituted into its method signatures, and the instance is
registered in `interfaces_` under its written name (`Into<int>`), which also
gives it an object type when an annotation names it. `impl_vtables_` falls back
to the template's method order for an instantiated interface, so the vtable is
built for `Into<int> for Meters`.

Two impls of the template for one type no longer overwrite each other's methods
in the type's plain method table: a call whose destination type names one of the
instances selects that impl before the plain table is consulted.

`positive/generic_interface_multiple_impls` binds one `Meters` value as
`Into<int>` and as `Into<double>` and prints `2500` and `3`, so each object
dispatched through its own vtable.

## Verification

- `nirqoba --version`: `0.981-beta (Phase 16)`.
- Unit suite: green (600).
- Integration suite: green (986, including six new positive fixtures and two
  new negative ones).
