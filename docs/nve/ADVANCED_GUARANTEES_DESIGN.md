# NVE Phase 11 Concurrency, Termination and Advanced Guarantees Design (`1.221-beta`)

Target baseline: `1.217-beta`. Target platform for qualification: Windows x64
(`x86_64-pc-windows-msvc`). This design record defines the opt-in model for
NVE Phase 11 (roadmap section 14). Qualification evidence, measured results and
the final status belong in `reports/nve-1.221-beta.md`.

## 1. Scope and principles

Phase 11 adds three opt-in compile-time analyses on top of the existing NVE
architecture:

1. **Concurrency verification** (`@concurrency`): shared-state access
   conflicts, ownership-aware sharing, lock ownership and lock-order cycles,
   modeled atomic operations and memory orders, and conservative handling of
   unknown calls and synchronization.
2. **Progress and timing verification** (`@terminates`, `@liveness("prop")`,
   reusing Phase 8.4 `@budget` and `@deadline`): structural termination
   obligations, counted-loop and recursion bounds, liveness under explicit
   scheduling/timer assumptions, and timing-bound contradictions.
3. **Constant-time analysis** (`@constant_time`): secret-dependent control
   flow, secret-dependent memory indexing, secret-dependent loop bounds and
   secret flow into modeled timing-sensitive operations, using Phase 8.2
   secret classification.

The analyses are compile-time only. They add no runtime metadata, guards,
instrumentation or runtime library calls. Ordinary unannotated programs perform
no Phase 11 analysis and retain zero unrequested verification overhead.

### 1.1 Epistemic categories

Every result is classified as one of:

- **Proven within the documented model**: the analysis has a complete local
  argument under the stated structural and operational assumptions and emits no
  finding.
- **Detected violation**: a definite contradiction with the declared property or
  annotation under the model. It is reported as an error (`NRQ3065`,
  `NRQ3066`, `NRQ3067`) regardless of advisory/enforce policy or
  `--ignore-warnings`.
- **Unproven or unsupported**: the analysis cannot establish the property
  (dynamic bounds, unknown indirect/external calls, unsupported synchronization,
  unsupported timing-sensitive operation, missing structural argument). Under
  the default `advisory` policy this emits a security advisory (`NRQ4113`,
  `NRQ4114`, `NRQ4115`); under `enforce` it fails closed with the matching
  `NRQ3065`/`NRQ3066`/`NRQ3067` error.
- **Runtime detection** and **testing** are separate evidence classes. This
  phase adds no new runtime detector and draws no proof from tests or bounded
  executions.

An unsupported construct is never silently treated as proven.

### 1.2 Policy and compatibility

Findings follow the established precedence: command line
(`--nve-policy=...`) > root manifest `[nve] policy` > default
`advisory`. `--ignore-warnings` is presentation-only. Existing proof
certificate states, manifest format, guard ABI and resource summaries are
unchanged. Phase 11 does not change `verify`/`reject` semantics or insert
guards.

## 2. Surface annotations

All new annotations reuse the existing `@name` annotation syntax. They are
valid only before a function or (except `@liveness`) before a module
declaration; misuse is a parse error.

| Annotation | Scope | Meaning |
|---|---|---|
| `@concurrency` | function or module | Verify the concurrency model for this function/module. |
| `@terminates` | function or module | Require a structural termination argument. |
| `@liveness("property")` | function only | Require liveness under the documented block/timer/fairness assumptions. The string names the property and must be non-empty. |
| `@constant_time` | function or module | Require timing independence for explicitly classified secrets. |

Phase 11 reuses `@deadline(ms)`, `@budget("kind", N)` and
`@lock_order(...)` exactly as defined by Phase 8.4; it introduces no competing
budget, deadline or lock-order annotation. A module-level annotation applies to
every non-external function in the module unless overridden by a function-level
declaration of the same kind.

## 3. Concurrency verification model

### 3.1 Supported concurrent entry points

The verifier models `thread.spawn(...)` closures or direct function targets,
`launch`/`launch_io` calls, and async/worker calls reachable from them as
concurrent execution contexts, together with the enclosing/main execution
context. A function or closure is assigned to a context; direct calls inherit
the caller's context. Locks are identified by frame-aware alias/pointer keys
derived from the receiver/argument expression and from pointer parameters or
captures bound across calls and launches, rather than only by the textual
variable name written in source.

Async functions are lowered by the frontend into a state-machine factory with
generated resume/step/drop helpers. The concurrency verifier skips the
generated helpers, analyzes resume bodies with per-invocation state-machine
field keys (`machine:<context>:<field>` for values and
`machineptr:<context>:<field>` for pointer fields bound to the caller's
pointee key), and treats an `await` as a join boundary that ends the current
invocation's interval. Sibling launches whose intervals are separated by an
`await` of the earlier task do not overlap; launches whose intervals overlap
are compared. Any concurrent entry point the verifier cannot model is reported
as unproven (advisory `NRQ4113`, error `NRQ3065` under `enforce`).

### 3.2 Shared locations and accesses

A shared location is a module-scope mutable binding, a pointer/shared-reference
dereference, an address-taken local (`&x`), a closure capture marked by-cell
or shared, or a parameter/field reached through a shared/pointer value.
Accesses are reads or writes with their source location. Non-shared local
variables are thread-local.

Two accesses to one shared location from distinct concurrent contexts conflict
when at least one is a write, unless either:

- all conflicting accesses are modeled atomic operations (`atomic.load`,
  `atomic.store`, `atomic.exchange`, `atomic.fetch_*`,
  `atomic.compare_exchange`) with valid memory orders; or
- the accesses execute under the same exclusive mutex/rwlock write/semaphore
  ownership model; or
- the conflicting context's access occurs only before spawn (happens-before
  fork) or after join is not modeled as overlapping (join boundaries are
  respected for the spawning context).

A definite conflict is `NRQ3065`. When shared-state evidence is incomplete
(unknown external/indirect call while concurrency is active, unmodeled spawn
target, unsupported atomic operation or synchronization, non-constant memory
order, dynamic lock key, escaped pointer/shared object), the verifier reports
an unproven advisory `NRQ4113` (error under `enforce`). It never reports
"race-free" for such cases.

### 3.3 Ownership and aliasing

Aliases created by simple local copies, address-of, shared references and
closure captures are tracked by name. An owned/mutable capture or argument
transferred into a spawned closure is recorded in the child context; if the
parent context still accesses the same location without a modeled
synchronization edge, that is a detected race/ownership conflict. Unknown
aliasing or unsupported escape is conservatively unproven.

### 3.4 Locks, invariants and deadlock analysis

Modeled operations: `mutex.lock/unlock/try_lock/lock_for`,
`rwlock.read_lock/write_lock/try_*/ *_for/*_unlock`,
`semaphore.acquire/release/try_acquire/acquire_for`, `condvar.wait/wait_for`.
Exclusive acquisitions (`mutex.lock`, `rwlock.write_lock`,
`semaphore.acquire`) protect shared accesses; read locks protect only
read/read pairs. Lock release must be modeled; dynamic lock keys are unproven,
and a function that exits with a modeled lock still held is unproven
(advisory `NRQ4113`, error `NRQ3065` under `enforce`). `@lock_order` is
checked against acquisition order and a lock-order graph built from all
modeled acquisition sequences. A cycle in the combined order (for example
function A acquires x+y while B acquires y+x, or a callee acquires in reversed
order) is a definite deadlock risk (`NRQ3065`). An incomplete lock graph
(dynamic keys, unknown calls, unsupported primitives) is reported as unproven
(`NRQ4113`); absence of a detected cycle is never reported as universal
deadlock freedom.

### 3.5 Atomics and memory ordering

Modeled atomic operations on shared locations are race-free relative to other
modeled atomic operations on the same location. Mixing atomic and non-atomic
accesses to one location across concurrent contexts is a detected race. The
memory-order argument, when a constant literal, must be in the modeled order
set `0..5` (relaxed, consume, acquire, release, acq_rel, seq_cst as exposed by
the standard atomic API); an out-of-range constant is a detected error.
Reasoning about relaxed/acquire/release and seq_cst ordering is limited to
atomic-vs-atomic access classification and the documented synchronization
boundaries; the verifier does not prove arbitrary happens-before or weak-memory
outcomes, and reports unproven when synchronization depends on unsupported
operations. A non-constant memory-order argument is unproven (advisory
`NRQ4113`, error under `enforce`). For `atomic.compare_exchange`, a failure
order of release/acq_rel (`3`/`4`) or a failure order stronger than the
success order is a detected error. An unsupported `atomic.*` operation is
unproven, never silently proven.

## 4. Progress, resource and timing model

### 4.1 Termination (`@terminates`)

For each annotated function, the verifier attempts a structural argument:

- **Loops**: `for i in range(const)` style counted iteration, or a `while`
  loop with a simple induction variable tested against a constant bound and
  stepped monotonically toward it, is proven bounded. `while true` / `for
  (;;)` without a modeled exit, or a loop that cannot be shown to progress, is
  unproven (advisory `NRQ4114`, error `NRQ3066` under `enforce`). A literal
  infinite loop with no `break`/`return` and no non-returning call is a
  detected termination contradiction.
- **Recursion**: direct recursion with a decreasing natural-number parameter
  or a structurally smaller argument toward a base case is proven bounded.
  Mutual recursion is conservatively unproven even when arguments decrease;
  recursion without a recognized measure or with unbounded depth is unproven
  (or a contradiction when `@budget("recursion", 0)` is declared).
- **Calls**: direct calls inherit proofs; unknown indirect calls, FFI calls or
  non-returning primitives are conservatively unproven. Bounded tests and
  `with_timeout` cancellation do not establish termination.
- **Async functions**: an annotated async declaration is the frontend-lowered
  state-machine factory. Termination, liveness and deadline obligations on it
  are reported unproven (advisory `NRQ4114`, error `NRQ3066` under
  `enforce`) because resumption and scheduling are not modeled; generated
  resume/step/drop helpers are skipped, and direct calls to async factories or
  `launch` expressions contribute unmodeled scheduling timing.

### 4.2 Resource bounds

Phase 8.4 `@budget("alloc"/"heap"/"stack"/"exec"/"recursion", N)` remains
the single resource-bound system. Phase 11 reuses its ceilings and adds
structural loop/recursion bounds where it can establish a definite static
execution or recursion bound. A known loop trip count exceeding a declared
`@budget("exec", N)` is a contradiction (`NRQ3066`); dynamic or unsupported
bounds remain unproven under the existing Phase 8.4 rules. In the unified Sema
pipeline the existing Phase 8.4 resource verifier runs before the Phase 11
verifiers, so static operation-count, deadline, recursion and lock-order
findings already reported as `NRQ3064` stop later verifiers for that program.

### 4.3 Liveness and timing

`@liveness("prop")` requires: (a) a modeled terminating path, and (b) no
unbounded blocking wait on `mutex.lock`, `rwlock.read_lock`,
`rwlock.write_lock`, `semaphore.acquire`, `condvar.wait`, `channel.receive`
or `thread.join`. Timed variants (`*_for`, `with_timeout`, timed receive)
are modeled as bounded **under the explicit assumption** that the timer/clock
and scheduler make progress. Untimed blocking waits leave liveness unproven
(advisory `NRQ4114`, error `NRQ3066` under `enforce`). Non-blocking
synchronization management and release operations (`mutex.create/destroy/
unlock/is_locked`, `rwlock.create/destroy/*_unlock`, `sem.create/destroy/
count/release`, `condvar.create/destroy/notify_*`, `channel.create/close`,
`barrier.create/destroy/parties`, `once.create/destroy/is_done/enter/finish`)
and `atomic.*` are modeled as known non-blocking primitives. The property
string is an obligation name, not an LTL formula; no temporal model checking is
claimed.

Timing constraints reuse `@deadline(ms)`. Constant modeled sleeps
(`time.sleep_ms`/`thread.sleep_ms`, `time.sleep_us`) and constant timeout
bounds are accumulated as a lower bound. A known lower bound greater than the
effective deadline is a detected contradiction (`NRQ3066`). Dynamic durations,
unmodeled blocking calls, `launch` scheduling and direct calls to async
factories are unproven (advisory `NRQ4114`, error `NRQ3066` under
`enforce`). Deadlines are static bounds, not a real-time scheduling guarantee.

## 5. Constant-time model

### 5.1 Secrets and taint

Under `@constant_time`, values produced by `secret.classify` (qualified or
imported) are secret; taint propagates through assignments, expressions,
fields, direct-call arguments and returns within the analyzed call graph.
Direct calls are analyzed context-sensitively: only arguments that are actually
secret-tainted taint the matching parameters of each analyzed callee context.
`secret.declassify` (and the other public-boundary intrinsics `redact` and
`require_public`) clear taint only at an explicit declassification point.
Secret confidentiality (Phase 8.2 disclosure rules) is distinct from timing
independence and is not replaced by this analysis.

### 5.2 Supported timing checks

Detected risks (always error `NRQ3067`):

- a secret-tainted condition in `if`, `while`, `for`, `switch`,
  `match` or a conditional expression, including secret-tainted
  short-circuit operands, match guards and error-propagation status;
- secret-tainted index in an `IndexExpr`, secret-tainted pointer dereference
  or pointer member access;
- a loop whose bound or iteration depends on a secret;
- secret flow into a modeled timing-sensitive sink: sleep duration
  (`time.sleep_ms`, `thread.sleep_ms`, `time.sleep_us`), timed-wait
  duration (`*_for` waits) or a `with_timeout(...)` duration.

Unsupported or unproven cases are conservatively reported as advisory
`NRQ4115` (error `NRQ3067` under `enforce`), never silently proven:

- unknown, external, unmodeled or indirect calls that receive or are reachable
  with secret data, and indirect calls with no constant-time summary;
- calls into async functions with secret-tainted data, async spawn with
  secret-tainted data, and `@constant_time` declared on an async factory
  (whose lowered state-machine scheduling is unmodeled);
- variable-latency arithmetic on secret-tainted operands (division,
  remainder, exponentiation);
- recursive calls (treated conservatively, result tainted) and analysis depth
  limit exhaustion.

Arithmetic and comparisons on non-secret operands, and fixed-latency
operations such as addition, subtraction, bitwise and logical operations
without short-circuiting on secrets, are modeled as timing-independent for
this source-level model only.

### 5.3 Explicit non-claims

Source-level checking does not prove constant-time machine execution. Compiler
optimization, code generation, cache/microarchitecture, speculative execution,
branch predictors, variable-latency instructions (multiplication, division,
floating point, `memcmp`-style library routines), interrupts, OS scheduling
and hardware side channels are outside the verified model. The analysis states
its target and operation assumptions explicitly in each finding and makes no
claim of universal constant-time execution or side-channel immunity.

## 6. Trusted computing base and limits

The TCB is the frontend/AST, Sema-produced resolved symbols, the three Phase 11
analyzers and their documented models. The analyses are conservative and
intra-/interprocedural only through direct resolved calls. They do not model
OS scheduling, dynamic dispatch, memory allocator timing, all weak-memory
outcomes, arbitrary FFI effects, or real-time clocks. Unknown or unsupported
constructs never silently pass. Each verifier runs in the Sema static
verification pipeline in the order provenance, memory, resource, concurrency,
progress, constant-time, and each stage is skipped once any earlier stage has
reported an error. Optional statistics line output is enabled only through the
`NIRQOBA_CONCURRENCY_STATS`, `NIRQOBA_PROGRESS_STATS` and
`NIRQOBA_CONSTANT_TIME_STATS` environment variables. Adversarial and
regression qualification is recorded in `reports/nve-1.221-beta.md`.
