# Closures, Captures and Environment Lifetimes

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

This document records the V2 Micro-Phase 16 closure semantics implemented for
`1.064-beta`: capture modes, environment ownership, escape rules, cleanup
guarantees, lowering details, diagnostics, tests and limitations. The
`1.147-beta` section at the end extends the same capture model with explicit
context and lifetime control for capture-free native callbacks registered with
the runtime (`future.then_ctx`/`then_owned`,
`cancel.on_cancel_ctx`/`on_cancel_owned`); see
[event-driven.md](../runtime/event-driven.md) for the full callback/event/timer guide.

## Capture Modes

A closure that references a binding from an enclosing scope records a capture
during Sema. The capture mirrors the outer binding inside the closure body.

| Capture | When chosen | Ownership in the environment |
|---|---|---|
| Plain value | Immutable copyable value (for example `let` scalar or plain struct) | Stored by value; no teardown |
| Owned value / `Drop` | Non-mutable binding owning an allocation, owned text/array, or a value with a destructor | Transferred into the environment; the source slot is moved and cleared |
| Shared handle | `shared` allocation/pointer, or an aggregate containing one | Retained for the environment and released once when the environment dies |
| Mutable cell | A captured `var` (or a binding already boxed as a capture) | Shared heap cell created by `closure.alloc_cell`; the cell owns the payload cleanup |
| Nested capture | A closure inside another closure captures a binding held by the outer environment | The inner environment takes or retains the outer environment's field |

A `register` binding or a tracked `readonly` working value cannot be captured
at all. Capturing a `let` binding does not make it assignable inside the
closure; mutating it is still rejected as a mutation of an immutable binding.

## Ownership and Cleanup

- By-value owned and `Drop` captures are moved out of the enclosing frame when
  the closure value is created. The outer binding is left moved, so later use
  is rejected as use-after-move instead of double-freeing.
- Synthesized `ClosureEnv_N` structs group the captures. For each non-cell
  capture that transfers ownership or retains a shared handle, the environment
  also stores a `__nrq_alive_<i>` liveness word.
- Returning, forwarding, or nesting a captured owned value moves it out of the
  environment and clears its liveness word. The environment destructor skips
  dead slots, so the new owner destroys the value exactly once.
- Mutable captures live in a closure cell allocated with `closure.alloc_cell`.
  The cell carries its payload's drop function, so normal scope exit, early
  return, `defer`, user `Drop`, `propagate`, and `attempt` cleanup destroy the
  payload once and in LIFO order with the surrounding scope.
- Shared captures retain the allocation for the environment and release that
  reference once when the environment is destroyed. Captured objects stay live
  across garbage collections while the closure is reachable.
- Escaping environments and cells are finalized through the existing GC
  finalizer path. CDMM arena/pool allocations register the synthesized
  environment/cell destructor directly instead of also registering per-field
  teardowns, avoiding duplicate destruction.

## Escape and Lifetime Rules

A closure that captures borrowed references (`borrowed`/`readonly T&`), a
`manual` allocation, or arena-bound storage is non-escaping. It may be bound
locally and invoked while the defining scope is alive, but it cannot:

- be returned from a function;
- be stored in a struct field, array element, tuple, or shared capture cell;
- cross a function-call boundary as a closure argument.

Escape analysis looks through named bindings, conditionals, casts, `readonly`
and `propagate` wrappers, `match` arms, and `attempt` resolve/fallback blocks.
Only owned, shared, or plain value captures may outlive the defining scope.
Existing move and use-after-move checks still reject use of a captured value
whose allocation was already transferred or released.

## Compiler Architecture

- **Frontend AST (`Ast.h`)**: captures carry non-escaping metadata and reason
  text used by diagnostics.
- **Sema (`TypeChecker.cpp`, `SymbolTable.h`)**:
  - `lookup_symbol_or_capture` classifies capture ownership, records escape
    restrictions, and mirrors outer state for nested closures.
  - `check_closure` isolates function-scoped checker state (loops, labels,
    attempt groups, expected types, borrows) while preserving captures recorded
    for outer closures during nested checking.
  - Closure body rewriting preserves ownership-transfer and shared annotations
    on rewritten capture accesses.
  - Environment structs include `__nrq_alive_<i>` fields only for owned/shared
    by-value captures.
  - `check_return`, assignment, struct initialization and calls enforce the
    escape rules using `closure_escape_reason`.
- **TIR (`Builder.cpp`)**: allocates cells with payload drop callees, writes
  and clears environment liveness words, transfers captures out of outer
  environments during nested closure creation, and clears liveness when a
  capture is moved through member access. Synthesized cell drop functions
  dispatch to the payload's existing teardown.
- **Lowering (`TirToMlir.cpp`)**: registers environment and cell destructors as
  GC finalizers or arena/pool drop callbacks using the existing allocation
  strategies. No public ABI or runtime function signature changed.

There is no per-closure reference count and no new runtime allocation scheme:
environments and cells use the existing CDMM/GC allocation paths, and escape
safety is enforced at compile time.

## Diagnostics

| Code | Meaning |
|---|---|
| `NRQ3043` | Capture mode is not capturable (`register` binding, tracked working value) |
| `NRQ3044` | Non-escaping capture leaves its defining scope through return, storage, assignment or call boundary |
| `NRQ3033` | Existing use-after-move/deallocated-allocation diagnostic, including uses through captures |

Diagnostics point at the capture declaration or the escaping expression,
depending on the rule.

## Tests

- **Unit tests** (`tests/unit/sema_test.cpp`): wrapper escape through `match`,
  call-argument escape through a named binding, struct-field storage escape,
  and returning an owned capture by value.
- **Positive fixtures**:
  `closure_capture_return_transfer` (owned capture returned and nested capture
  provenance, exactly-once drops) and `closure_capture_forward_resource`
  (owned resource forwarded to an owning parameter).
- **Negative fixtures**:
  `closure_capture_match_escape`, `closure_capture_call_escape`,
  `closure_capture_struct_storage_escape`, and
  `closure_capture_arena_name_escape`.
- **Memory-model fixtures**:
  `closure_nested_capture_drop`, `closure_cell_capture_drop`, and
  `closure_shared_capture_retain`.
- **Windows x64 validation**: full fixture suite `1,384` total, `1,382` passed,
  `0` failed, `2` skipped (pre-existing PGO profile-runtime fixtures). Unit suite
  `857` total, `856` passed; the one failure is the pre-existing
  `ProcessRuntimeTest.RunsExecutableCapturesOutputAndWorkingDirectory` cwd test,
  which is affected by the host `pwd` executable and does not exercise closures.
  Build succeeds with the runtime parity check (`435` invariant checks present
  in both configurations).

## Benchmark

`benchmarks/closure/` measures three immutable value captures and one mutable
cell capture invoked four times per iteration over 200,000 iterations
(800,000 invocations), compared with a hand-written baseline that passes the
captured values explicitly. Recorded `1.064-beta` medians over 7 runs on
`Windows-11-10.0.26300-SP0`, `-O2`:

| Metric | Closure workload | Direct baseline |
|---|---:|---:|
| Compile time (median) | 180.578 ms | 155.037 ms |
| Compile delta | +25.541 ms (`1.1647x`) | - |
| Executable size | 207,872 bytes | 122,368 bytes (`1.6987x`) |
| Runtime (median) | 4,600,602 cycles | 2,754,901 cycles |
| Cycles per invocation | 5.7508 | 3.4436 |
| Deterministic checksum | 31,962 | 31,962 |

The checksum matches across all runs and both sources. These numbers reflect
this specific capture/invocation workload and compiler build; no universal
closure cost or speedup is claimed.

## Native callback contexts and lifetime (`1.147-beta`)

Closures that capture state and capture-free native callbacks are separate
mechanisms:

- A **capturing closure** owns or borrows its captured environment as described
  above. It is not converted to a C function pointer, so it cannot be passed
  to `future.then_*`, `cancel.on_cancel*`, `thread.spawn`, or arbitrary FFI.
- A **capture-free function** (or a capture-free closure that degrades to a C
  function pointer, for example in `qsort`) can be registered as a native
  callback. In `1.147-beta` it may receive an explicit opaque context:
  `future.then_ctx`/`then_owned` pass `(value, context)` to the continuation,
  and `cancel.on_cancel_ctx`/`on_cancel_owned` pass `(context)` to the
  cancellation callback. Owned variants also take a capture-free
  `release(context)` callback.
- **Borrowed context** (`*_ctx`): the caller retains ownership and must keep
  the context alive until the callback has run or `clear_then`/
  `clear_on_cancel` has returned. Clearing waits for a callback already
  running on another thread, so the caller can release the context afterwards.
- **Owned context** (`*_owned`): ownership transfers to the runtime. The release
  callback runs exactly once - after a callback returns, when a pending
  registration is cleared, when the future/token is destroyed, or immediately
  after the callback when registering on an already-settled future/cancelled
  token. A replaced registration's owned context is released before the
  replacement is installed.
- **Reentrancy:** only one pending registration is retained per future/token.
  A release callback may settle/cancel the owner or install another
  registration; the runtime re-checks state after release. `clear_then`/
  `clear_on_cancel` called from inside the callback itself returns `false`
  without deadlocking. A continuation must not destroy its own future; a
  cancellation callback may destroy its own token on its own thread.
- **Lifetime limit:** the context is an untyped `ptr void`. The runtime does
  not trace, validate or keep alive a borrowed context, and there is still no
  mutable module-level global state for arbitrary C callbacks. Callback code
  itself must remain valid while registered; top-level functions are
  process-lifetime.

Validation for these APIs is Windows x64 only in `1.147-beta`; native Linux
validation is deferred in `TODO_FOR_LINUX.md`.

## Limitations

- Escape rules are conservative: a closure with any borrowed, manual, or
  arena-bound capture is rejected at every escaping boundary even if a
  particular later invocation could be proven bounded. Local invocation and
  local binding remain allowed.
- Mutable captures share one cell; thread-safety and cross-thread sharing are
  outside this phase (Linux/concurrency work was intentionally not modified).
- GC-managed environment/cell teardown timing follows the existing collector
  and finalizer behavior; deterministic destruction on scope exit applies to
  the existing CDMM stack/arena/pool paths.
- Validation for this phase is Windows x64 only. Linux and macOS were not
  rebuilt or validated here, and no macOS implementation was added.
