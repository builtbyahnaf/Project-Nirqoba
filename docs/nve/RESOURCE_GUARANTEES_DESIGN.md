# NVE Phase 8.4 Resource Guarantees Design (`1.207-beta`)

Target baseline: `1.207-beta`. Target platform: Windows x64
(`x86_64-pc-windows-msvc`). This is the Phase 0 design record for the
resource-guarantees milestone required by the NVE roadmap
(`project_context/NVE_ROADMAP_REVISED.md` section 8.4). It describes the
contracted design, verification boundaries, runtime contracts and explicit
limits; qualification evidence, measured results and final status belong in the
corresponding release report (`reports/nve-1.207-beta.md`).

> **S9 update (`1.279-beta`):** This document is retained as the historical
> Phase 8.4 design record for `1.207-beta` and is not rewritten. The `tmr<T>`
> wrapper in `lib/std/resource.nrqba` has since been extended by NVE Phase S9:
> the original status codes `0..6` remain stable, and S9 adds status `7`
> (cancelled), status `8` (failed), explicit `state`, `category`,
> `cancel_reason` and `error_code` fields, and constructors/predicates for
> active, completed, failed, cancelled and timed-out results. The authoritative
> S9 stdlib semantics are in `docs/stdlib/resilience.md`; the runtime ABI,
> supervision, admission, queue, recovery and authority contracts are in
> `docs/runtime/resilience.md`. Statements below about the original Phase 8.4
> `tmr<T>` shape describe the `1.207-beta` baseline, not the current S9 ABI.

## 1. Scope and design principles

Phase 8.4 adds an opt-in static and optional-runtime resource-guarantees model
on top of the existing Phase 6 provenance engine, the Phase 7 runtime NVE
guard architecture, and the Phase 8.1–8.3 opt-in security layers. It covers
explicit budgets for allocation, heap, stack, execution operations and
recursion depth; millisecond deadlines; strict lock ordering for deadlock-related
obligations; and deterministic exhaustion handling.

The design follows the established NVE principles:

- **Zero keywords.** All surface syntax uses the existing `@` annotation form
  and ordinary standard-library types and functions in `lib/std/resource.nrqba`.
  No new language keyword, storage class or grammar production is added.
- **Zero overhead on ordinary code.** Ordinary modules with no resource
  annotation, no `lib/std/resource.nrqba` usage and no opt-in policy flag are
  accepted unchanged: no resource analysis runs, no resource diagnostic is
  emitted, no guard or metadata is generated, and no runtime table entry is
  added.
- **Opt-in policy and precedence.** Resource findings obey the existing NVE
  policy precedence: command line (`--nve-policy=...`) > project manifest
  (`[nve] policy = "..."`) > default (`advisory`).
- **Advisory vs enforced diagnostics.** Under the default `advisory` policy, a
  confirmed resource-guarantee finding emits warning `NRQ4112`. Under `enforce`
  (`--nve-policy=enforce` or `[nve] policy = "enforce"`), the same finding is a
  compile error (`NRQ3064`). `--ignore-warnings` is presentation-only and never
  downgrades or suppresses an `enforce` error.
- **Runtime guards only when explicitly requested.** Static resource analysis
  never silently inserts a runtime check, changes program semantics or adds
  hidden tracking overhead. Runtime enforcement is produced only by explicit
  `verify runtime` / `verify hybrid` clauses or explicit calls to the
  `lib/std/resource.nrqba` runtime bridge helpers.
- **Honest verification limits.** The design makes no claim of proving general
  termination, universal deadlock freedom, OS scheduling or real-time deadline
  guarantees, or universal resource bounds across arbitrary FFI, OS or
  allocator paths.

## 2. Standard library API (`lib/std/resource.nrqba`)

Phase 8.4 defines a small, opt-in standard library module at
`lib/std/resource.nrqba`. It introduces no compiler magic types and can be
ignored completely by code that does not import it.

### 2.1 Core types

- `Budget`: represents a bounded consumable resource counter with its declared
  limit, remaining allowance and kind tag (`alloc`, `heap`, `stack`, `exec`,
  `recursion`). Arithmetic on remaining allowance is overflow-safe and saturates
  or fails closed rather than wrapping.
- `Deadline`: represents a monotonic-clock millisecond deadline derived from a
  duration or parent deadline. Narrowing always computes `min(parent, child)`.
- `tmr<T>`: the deterministic typed-monitored-result wrapper returned by
  fallible resource operations. It carries either a value of type `T` with
  status `0` (`OK`) or a deterministic non-zero status code without leaking
  internal addresses, caller data or environment values.

### 2.2 Status codes

| Code | Name | Meaning |
|---|---|---|
| `0` | `OK` | Operation completed within all declared resource limits. |
| `1` | `ALLOC_EXCEEDED` | Requested or cumulative allocation exceeded an `alloc` budget. |
| `2` | `HEAP_EXCEEDED` | Heap usage exceeded a `heap` budget. |
| `3` | `STACK_EXCEEDED` | Estimated or guarded stack usage exceeded a `stack` budget. |
| `4` | `EXEC_EXCEEDED` | Execution operation count exceeded an `exec` budget. |
| `5` | `RECURSION_EXCEEDED` | Direct or mutual recursion depth exceeded a `recursion` budget. |
| `6` | `DEADLINE_EXCEEDED` | Monotonic deadline expired before the operation completed. |

Status codes `0..6` are part of the documented contract and are stable for
callers matching on `tmr<T>` results. Any invalid runtime limit configuration
is handled separately as a fail-closed `config_error` (Section 7).

### 2.3 Pure helpers

Pure helpers perform no I/O, allocate no heap memory and emit no runtime guard:

- Budget construction and query helpers (creating a `Budget`, reading limit,
  consumed and remaining values, checking `is_exhausted`, computing overflow-safe
  `try_consume`).
- Deadline construction and narrowing helpers (creating a `Deadline` from
  milliseconds, narrowing a child deadline against a parent deadline so a callee
  can never extend a caller's deadline).
- `tmr<T>` inspection and mapping helpers (checking status `0..6`, unwrapping
  on `OK`, propagating non-zero exhaustion status deterministically without
  throwing or leaking context).

### 2.4 Runtime bridge helpers

Runtime bridge helpers are thin wrappers over the NVE C ABI used only when the
caller explicitly opts into runtime budget, deadline or guard enforcement:

- Monotonic timestamp / deadline check bridge (queries remaining time and
  returns `DEADLINE_EXCEEDED` (`6`) when expired).
- Runtime limit lookup bridge (reads configured bounds from the validated
  runtime environment; see Section 7).
- Guard bridge helpers that forward explicit contract violations to the
  existing `nrq_nve_guard(i32, ptr, ptr, ptr)` path (fatal `NRQ3061`, exit 70)
  or safe-rejection path (`NRQ_NVE: Operation rejected.\n`).

## 3. Declaration annotations

Three annotations are supported using the existing `@` annotation syntax. No
keyword is added. All three are valid at **module scope** (placed before the
`module` declaration to state the module-wide ceiling) and at **function scope**
(placed directly before a function declaration to state that function's local
obligation or ceiling).

### 3.1 `@budget("<kind>", N)`

```nrqba
@budget("alloc", 65536)
@budget("heap", 131072)
@budget("stack", 16384)
@budget("exec", 10000)
@budget("recursion", 8)
module worker;

@budget("alloc", 4096)
@budget("exec", 500)
fn parse_header(buf: &[u8]) -> i32 {
    ...
}
```

Supported `<kind>` values are the string literals:

- `"alloc"`: cumulative allocation bytes within the annotated scope.
- `"heap"`: live/requested heap bytes within the annotated scope.
- `"stack"`: stack frame and statically bounded call-chain stack bytes.
- `"exec"`: abstract execution step / loop-iteration operation budget.
- `"recursion"`: maximum call-cycle recursion depth (`0` forbids recursion).

`N` must be a non-negative integer constant literal. Negative values,
non-integer expressions or unknown `<kind>` strings are compile errors. If
both a module-scope and function-scope `@budget` exist for the same `<kind>`,
the function ceiling must not exceed the module ceiling. Multiple `@budget`
annotations of different kinds may appear on the same module or function; if
the same kind is repeated on the same declaration, the stricter (smaller) bound
governs or a conflict diagnostic is reported under the active policy.

### 3.2 `@deadline(ms)`

```nrqba
@deadline(250)
module service;

@deadline(50)
fn handle_ping() -> i32 {
    ...
}
```

`ms` is a non-negative integer constant literal representing the maximum
wall-clock budget in milliseconds under the monotonic clock model. A
function-level `@deadline` narrows (and must not exceed) its enclosing
module-level `@deadline`. At call sites, a callee's declared deadline may not
exceed the caller's remaining declared deadline.

### 3.3 `@lock_order("a", "b", ...)`

```nrqba
@lock_order("config", "cache", "io")
module store;

@lock_order("cache", "io")
fn flush() {
    ...
}
```

`@lock_order` declares a strict total order over named logical locks, ordered
from lowest rank (`"a"`) to highest rank (`"b"`, ...). Lock names are exact,
case-sensitive non-empty string literals. An empty argument list is a parse
error. Duplicate lock names within a single `@lock_order` annotation are
rejected because a strict order cannot rank a lock before itself. Where both
module and function `@lock_order` annotations are present, the function order
must be consistent with (must not invert) the module order.

## 4. Verification model

The static verifier evaluates seven resource-guarantee areas over each opted-in
function and module using fixed-size abstract summaries and overflow-safe
integer arithmetic.

### 4.1 Memory (`alloc`, `heap`, `stack`)

- Tracks statically known allocation sizes, aggregate/container sizing
  expressions and per-function stack frame estimates.
- Keeps `alloc` (cumulative bytes requested) distinct from `heap` (heap-backed
  live/requested bytes) and `stack` (frame and call-chain stack bytes).
- Performs all size addition and multiplication in checked, overflow-safe
  arithmetic; any potential integer overflow is treated conservatively as
  exceeding the budget rather than wrapping to a smaller value.
- Checks that allocations in loops multiply the per-iteration cost by the
  proven iteration bound; unbounded loops with non-zero allocation cannot be
  statically proven within a finite `alloc` or `heap` budget.
- Verifies that cleanup/release paths remain reachable on both normal and
  error/exhaustion returns; it does not claim to replace OS virtual memory
  limits or external allocator behavior.

### 4.2 Execution budgets (`exec`)

- Models abstract operation cost for statements, calls and loop iterations.
- For **constant-bounded loops** (where the verifier can establish a sound
  constant upper bound `K` on iterations), the loop cost is `K * body_cost`
  computed with overflow-safe arithmetic.
- For **unbounded or data-dependent loops** (where no constant upper bound is
  available), the verifier is strictly conservative: it does **not** pretend to
  prove a finite `exec` bound. Unless the loop is paired with an explicit
  runtime budget check or guard, an unbounded loop inside an `@budget("exec", N)`
  scope reports `NRQ4112` (advisory) or `NRQ3064` (enforce).

### 4.3 Deadlines (`@deadline(ms)`)

- Propagates declared deadlines top-down along the static call graph.
- **Narrowing:** a callee deadline is bounded by the caller's deadline; a
  callee declaring a wider `@deadline` than its caller's declared deadline
  triggers `NRQ4112` / `NRQ3064`.
- **Expiration:** modeled blocking/sleep operations (including existing
  `NRQ4109` sites) and explicit deadline checks are validated against the
  enclosing deadline. Dynamic expiration checks return `tmr<T>` status
  `DEADLINE_EXCEEDED` (`6`) or invoke the explicitly requested runtime guard.
- Compile-time analysis reasons only over declared millisecond budgets and
  modeled blocking calls; it does **not** prove CPU execution time or OS
  scheduling latency.

### 4.4 Recursion (`recursion`)

- Builds the static call graph for opted-in modules and functions to detect
  both **direct** (`f -> f`) and **mutual** (`f -> g -> ... -> f`) call cycles.
- Enforces **contradictory `recursion=0`**: any function or module declaring
  `@budget("recursion", 0)` that participates in a direct or mutual recursion
  cycle is immediately reported (`NRQ4112` / `NRQ3064`).
- For `@budget("recursion", N)` with `N > 0`, static recursion depth is
  accepted only when a sound depth bound `<= N` is established or an explicit
  runtime depth guard / `NIRQOBA_NVE_MAX_RECURSION_DEPTH` limit is used;
  unbounded cycles without a guard are reported conservatively.

### 4.5 Exhaustion

Exhaustion handling is deterministic and matches the existing NVE runtime
contract:

- **Typed recovery path (`tmr<T>`):** explicit resource-checked operations
  return the corresponding status code (`1..6`) in `tmr<T>`, allowing callers
  to execute normal cleanup and return deterministically.
- **Fatal runtime guard path:** explicit `verify runtime` / `verify hybrid`
  clauses emit calls to `nrq_nve_guard(i32, ptr, ptr, ptr)`, which writes one
  deterministic `NRQ3061` diagnostic to stderr and terminates with exit code
  `70` without running user cleanup.
- **Safe rejection path:** reject-mode guards write exactly
  `NRQ_NVE: Operation rejected.\n` to stderr and return cleanly to the caller's
  safe fallback path without leaking sensitive values or internal state.

### 4.6 Concurrency and deadlock-related obligations (`@lock_order`)

- Enforces **strict ascending rank order**: within a lock-ordered scope, every
  subsequent lock acquisition while holding a lock of rank `r` must target a
  lock of rank strictly greater than `r`.
- **Duplicate non-reentrant lock detection:** acquiring the same named lock a
  second time while it is already held is reported as a violation
  (`NRQ4112` / `NRQ3064`).
- **Cross-function lock-order inversion:** lock acquisition summaries propagate
  across known call edges so that if `f` holds `"cache"` and calls `g` which
  acquires `"config"` under `@lock_order("config", "cache")`, the inversion is
  detected and reported.
- **Explicit limits:** analysis covers statically named locks and modeled
  synchronization primitives only. Dynamic lock handles, aliased runtime mutex
  pointers, lock identities computed at runtime, external FFI locks and OS
  synchronization primitives are **not** modeled and may conservatively warn
  or fall outside static guarantees.

### 4.7 Composition

Resource obligations compose across program structure using per-function
summaries:

- **Calls:** callee resource requirements (`alloc`, `heap`, `stack`, `exec`,
  `recursion`), deadline demands and acquired lock ranks are substituted into
  the caller.
- **Parameters and returns:** symbolic or bounded size information flows from
  call arguments to callee summaries and back through known return values.
- **Closures:** known closure targets inherit the same summary checks as named
  functions; unresolved indirect calls are treated conservatively.
- **Aliases and aggregates:** field and element sizing is tracked through
  simple local aliases and aggregate construction so that aggregate byte costs
  are not dropped.
- **Containers and generics:** generic instantiations are checked using their
  monomorphized element types and sizes (overflow-safe).
- **Summaries and cross-module boundaries:** each compiled module exports
  resource summaries for its public annotated functions so callers in other
  modules can check budget compatibility, deadline narrowing and lock-order
  consistency. Calls to unannotated external or FFI functions are treated as
  unmodeled boundaries (never assumed zero-cost or deadlock-free).

## 5. Static proof vs runtime enforcement boundary

| Property | Static proof | Runtime enforcement |
|---|---|---|
| Constant-bounded `alloc`/`heap`/`stack` | Proven when all sizes & loop bounds are statically known | Optional via `lib/std/resource.nrqba` or `verify runtime`/`hybrid` |
| Constant-bounded `exec` | Proven when all loops have sound constant bounds | Optional runtime step/budget check |
| Unbounded loops & data-dependent sizes | Conservatively flagged (`NRQ4112` / `NRQ3064`) | Required if enforcement is desired |
| Deadline narrowing & sleep sites | Checked against declared `@deadline(ms)` | Monotonic clock check (`DEADLINE_EXCEEDED` / `6`) |
| Recursion cycles & `recursion=0` | Cycle detection on static call graph | Depth check bounded by `NIRQOBA_NVE_MAX_RECURSION_DEPTH` |
| Static `@lock_order` & duplicates | Strict rank check across known calls | Not enforced by runtime scheduler |
| Arbitrary FFI / OS / allocator paths | Out of scope (unmodeled boundary) | Not guaranteed |

**Optimization and LTO preservation:** runtime guard calls and runtime bridge
enforcement calls in LLVM IR retain the existing Phase 7 attributes:
side-effecting (`OtherReadWriteArgRead`), `nounwind` and **non-`willreturn`**.
Omitting `willreturn` and marking the calls side-effecting prevents LLVM
optimization passes and LTO from dead-code-eliminating, hoisting past side
effects, or folding away explicit runtime resource guards.

## 6. Diagnostic codes

| Code | Severity | Scope | Description |
|---|---|---|---|
| `NRQ3064` | Error | `enforce` policy | Confirmed resource-guarantee violation (budget exceeded, unbounded loop under `@budget("exec", ...)`, deadline widening/violation, recursion cycle/depth violation, lock-order inversion or duplicate lock). |
| `NRQ4112` | Warning | `advisory` policy (default) | Same finding as `NRQ3064` when compiled under the default `advisory` policy. |
| `NRQ3061` | Runtime fatal (exit 70) | Explicit `verify runtime` / `verify hybrid` | Existing deterministic runtime guard violation emitted to stderr by `nrq_nve_guard(i32, ptr, ptr, ptr)`. |
| `NRQ4109` | Warning | Existing resource advisory | Existing advisory diagnostic attached to modeled blocking/sleep APIs. |

**Privacy guarantee on safe rejection:** when a reject-mode guard rejects an
operation, the runtime emits the fixed line:

```text
NRQ_NVE: Operation rejected.
```

followed by a newline, with no variable payload, no secret or user input data,
no stack trace, no internal pointer value and no environment variable contents.
`--ignore-warnings` affects only warning presentation and never suppresses or
downgrades `NRQ3064`.

## 7. Runtime environment configuration

When runtime resource limits are enabled, the runtime reads the following
optional environment variables during initialization:

| Environment variable | Controls | Expected format |
|---|---|---|
| `NIRQOBA_NVE_MAX_ALLOC_BYTES` | Maximum cumulative allocation bytes permitted by runtime allocation checks | Unsigned decimal integer |
| `NIRQOBA_NVE_MAX_EXEC_OPS` | Maximum execution operation count permitted by runtime exec checks | Unsigned decimal integer |
| `NIRQOBA_NVE_MAX_RECURSION_DEPTH` | Maximum recursion depth permitted by runtime recursion checks | Unsigned decimal integer |

**Fail-closed `config_error` behavior:** if any of these variables is set to a
malformed value (empty string when set, non-numeric characters, negative sign,
trailing garbage, or integer overflow), the runtime **fails closed** with a
deterministic `config_error` rather than ignoring the variable, truncating it
or falling back to an unlimited bound. Unset variables apply no implicit
environment override.

## 8. Explicit non-claims and limitations

To keep NVE's security and reliability claims accurate, Phase 8.4 explicitly
does **not** claim to prove or guarantee:

1. **General termination:** the verifier does not solve the halting problem
   and does not prove termination for arbitrary loops or recursive functions.
2. **Universal deadlock freedom:** `@lock_order` checks only statically named
   locks and modeled call edges. It does not cover dynamic lock handles,
   aliased mutexes, condition variables, channels, OS primitives or external
   FFI synchronization.
3. **OS scheduling or real-time deadlines:** `@deadline(ms)` expresses a
   logical monotonic-time budget and narrowing contract, not hard or soft
   real-time scheduling guarantees, WCET bounds or protection against OS
   preemption, paging or I/O stalls.
4. **Universal resource bounds across arbitrary FFI, OS or allocator paths:**
   foreign functions, inline/external runtime code, allocator metadata overhead,
   OS page faults and kernel memory usage are outside the static model.
5. **Hidden runtime tracking on ordinary code:** code that does not opt into
   resource annotations, `lib/std/resource.nrqba` or `verify runtime` /
   `verify hybrid` receives no automatic runtime metering or enforcement.

**Platform qualification scope:**

- **Windows x64 (`x86_64-pc-windows-msvc`):** qualified target platform for
  Phase 8.4 (`1.207-beta`).
- **Native Linux:** deferred and not qualified in this milestone.
- **Debug builds:** unsupported by design for NVE qualification; resource
  guarantee qualification targets optimized/release configurations consistent
  with existing NVE policy.
