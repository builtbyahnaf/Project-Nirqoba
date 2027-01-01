# NVE Architecture (`1.202-beta`)

This document describes how Nirqoba Verified Execution (NVE) is integrated
into the compiler. It covers NVE Phase 5 (`1.171-beta`), the `1.175-beta`
compiler-correctness maintenance update, the **Phase 6 provenance and taint
engine** (`1.178-beta`), **Phase 6.1 standard-library sink coverage closure**
(`1.181-beta`), the **Phase 7 runtime enforcement engine** (`1.185-beta`),
Phase 8.1 memory-safety integration (`1.189-beta`), the `1.193-beta`
compiler-only opt-in policy, advisory security warning catalog and fixed
runtime rejection event, Phase 8.2 secret handling (`1.197-beta`) and Phase
8.3 capability security (`1.202-beta`), including the static engine,
contracts and invariants, the rejection engine, the runtime policy and guard
layer, the verification IR, the lowering pipeline, the provenance analysis
layer and the integrity checks that keep verification obligations visible
from source to LLVM IR.

NVE Phase 5 (introduced in `1.171-beta` and maintained in `1.175-beta` and
`1.178-beta`) implements **strict static verification** including function
contracts, `old()`, loop/scoped/object-state invariants, mutation-aware
postconditions, compositional summaries and the **Phase 5 rejection engine**
(`verify { reject P; }` and standalone `reject { forbid P; }`). In static
`verify { ... }` / `reject { ... }` mode, verification conditions and rejection
policies are checked at compile time and emit no runtime code. Phase 7 adds
explicit `verify runtime` / `verify hybrid` and `reject runtime` /
`reject hybrid` blocks whose unresolved clauses are enforced by mandatory
compiler-emitted runtime guards; static mode is unchanged.

NVE Phase 6 (`1.178-beta`) adds a **compile-time provenance and taint
engine**. It classifies data origins, propagates provenance through the typed
AST with a flow-sensitive, path- and alias-aware analysis, enforces
context-specific reviewed sanitizer contracts, and reports confirmed
source-to-sensitive-sink flows. Since `1.193-beta`, the compiler-only opt-in
policy reports those flows as `NRQ4100`-`NRQ4110` advisory security warnings by
default (`--nve-policy=advisory`); `--nve-policy=enforce` or manifest
`[nve] policy = "enforce"` restores `NRQ3060` errors. The analysis runs after
static verification, attaches no runtime provenance metadata to values, adds
no TIR obligations or verification-table entries, and therefore preserves
`NVE-MANIFEST-V5` integrity and existing NVE proofs/rejections. Phase 6.1
(`1.181-beta`) closes the deferred standard-library source, sink and sanitizer
integrations: URL destination/path/query components, HTTP/TLS/socket
destinations, JSON/TOML/archive/compression deserialization sources, process
argv versus executable program, filesystem stream reads, GPU shader dynamic
code and reviewed URL sanitizers. Phase 7 (`1.185-beta`) adds grammar-visible
runtime/hybrid verification and rejection modes plus the runtime enforcement
engine; it does not add runtime taint tracking, an `assume` clause, conditional
or operation-form rejection policies, or a proof-certificate system.

## Pipeline position

```
source (.nrqba)
  |
Lexer / Parser  -> VerifyStmt, VerifyClause, OldExpr, ResultExpr
  |               Reject clause / standalone reject { forbid ...; }
  |               verify [runtime|hybrid] { ... }, reject [runtime|hybrid] { ... }
  |               NRQ2021 malformed block, NRQ2022 unsupported clause/policy form
Sema / TypeChecker -> check_verify
  |               NRQ3049 placement, condition type, old()/result restrictions
  |               runtime/hybrid allow require/assert/reject; ensure/invariant rejected
  |               run_static_verification -> nve::StaticVerifier
  |                 static: Proven/Contradicted/Unproven/Unsupported
  |                 runtime/hybrid: Proven/Contradicted or RuntimeEnforced
  |               then nve::ProvenanceEngine (Phase 6, fully typed AST)
  |               policy advisory (default): NRQ4100-NRQ4110 security warnings
  |               policy enforce: NRQ3060 provenance violations (source, trace, sink, missing guarantee)
  |               no runtime provenance metadata, no TIR obligations, no manifest entries
Program::verifications() -> durable nve::FunctionVerification / Obligation
  |                          contract_id, contract_scope, trust classification
  |                          NRQ3050 / NRQ3051 / NRQ3052 diagnostics; NRQ3061 at runtime
  |                          static clauses stop compilation unless discharged
  |                          RuntimeEnforced clauses get a mandatory guard
TIR Builder -> VerifyObligation bookkeeping + Function::verification()
  |             RuntimeEnforced require/assert evaluate the condition once and call
  |             nrq_nve_guard(passed, metadata, obligation_id, predicate_category)
  |             RuntimeEnforced reject/forbid call nve.reject_guard -> nrq_nve_reject_guard
  |             and branch to a safe zero/void return after fixed rejection event
  |             TIR Verifier cross-checks markers against the table (NRQ3053)
TIR -> MLIR (TirToMlir)
  |             per-function `nirqoba.nve_obligations`
  |             module `nirqoba.nve_manifest` (NVE-MANIFEST-V5; V4 in 1.185-beta)
  |             VerifyObligation emits no runtime code; guard call is preserved
MLIR passes -> manifest attribute checked after translation, optimization, lowering
LLVM IR (LLVMEmitter)
  |             module named metadata `nirqoba.nve` carrying the manifest string
  |             `nrq_nve_guard` has side-effecting attributes and no willreturn
  |             checked after translation and after LLVM optimization/LTO
object / executable -> static clauses only; runtime/hybrid add mandatory guard calls
```

## Components

### Parser (`compiler/lib/Frontend/Parser.cpp`, `Ast.h`)

`parse_verify` parses the contract and runtime-guard forms:

- `verify { require <bool-expr>; assert <bool-expr>; ensure <bool-expr>;
  invariant <bool-expr>; reject <bool-expr>; }` (static mode).
- `verify runtime { ... }` and `verify hybrid { ... }` accept `require`,
  `assert` and `reject` clauses as clause-point guards. `ensure` and
  `invariant` in runtime/hybrid mode are explicitly rejected with `NRQ2022`.
- `reject { forbid <bool-expr>; ... }` is a standalone static rejection block;
  `reject runtime { forbid ...; }` and `reject hybrid { forbid ...; }` are
  standalone runtime-guard rejection blocks.
- At least one clause is required (`NRQ2021`).
- Every verify clause must be one of `require`, `assert`, `ensure`, `invariant`
  or `reject`, terminated by `;` (`NRQ2021`); a standalone reject block accepts
  only `forbid <bool-expr>;` clauses.
- Conditional `reject/forbid ... if|when`, operation-form `reject <expr> ...`,
  `reject runtime`/`reject hybrid` without a block, and `forbid` inside
  `verify` are rejected explicitly with `NRQ2022`. `assume` and other
  future-phase clause keywords remain rejected with `NRQ2022`; they are not
  accepted merely to parse.
- `old(expression)` and `result` are parsed as dedicated AST expressions,
  including inside `reject` clauses, so Sema can enforce where they are valid
  and report precise `NRQ3049` context errors.
- `verify` and `reject` are contextual keywords: identifiers named `verify` or
  `reject` remain valid when not followed by a block/mode form.
- Blocks written inside an `async` or `comptime` function are rejected before
  the coroutine transform rewrites locals (`NRQ3049`), including nested blocks
  and standalone reject blocks.

### Type checker (`compiler/lib/Sema/TypeChecker.cpp`)

`check_verify` validates every clause condition and its placement:

- Conditions must have type `bool` (`NRQ3049` otherwise), including `reject`
  and `forbid` conditions.
- `verify` and standalone `reject` blocks (static or runtime/hybrid) are
  rejected in compile-time and async functions (`NRQ3049`).
- Runtime/hybrid blocks allow only `require`, `assert` and `reject` (standalone
  `reject` uses `forbid`); `ensure` and `invariant` there are rejected with
  `NRQ2022`. Runtime/hybrid `require` is a clause-point guard, never an assumed
  entry precondition or a call-site contract.
- `ensure` must be written directly in a function-body static `verify` block;
  it is rejected in nested blocks and loop bodies (`NRQ3049`).
- `invariant` gets its scope from the block role: function-body with a `self`
  receiver -> object-state; directly in a loop body -> loop; nested block ->
  scoped. A function-body `invariant` without `self` is rejected.
- `old(path)` is allowed only in `ensure` and object-state `invariant`, only
  around a trackable state path (variable, field access, fixed-array constant
  index), and may not nest `old` or wrap `result`. It is invalid in `reject` and
  `forbid` clauses (`NRQ3049`).
- `result` is allowed only in `ensure` in a non-void function; it is invalid in
  `reject` and `forbid` clauses (`NRQ3049`).
- At statement level, `reject`/`forbid` placement follows local
  `require`/`assert` rules (`FunctionScope`, `Loop`, `ScopedBlock`). Reject is
  never a special assumption-like entry fact.
- The source text of each condition is retained for diagnostics and the
  durable obligation record.

After semantic analysis of a compilation unit, `run_static_verification`
constructs `nve::StaticVerifier` with link-symbol-to-declaration maps covering
all modules and runs it over every program that contains a `verify` or
`reject` clause. The verifier stores `nve::FunctionVerification` records on
`Program`. In static mode, each obligation that cannot be discharged emits a
structured diagnostic and compilation fails. In runtime/hybrid mode, unresolved
clauses are recorded as `RuntimeEnforced` for mandatory guard lowering, while
contradicted clauses still fail compilation.

### Integer domain (`compiler/include/nirqoba/NVE/IntegerDomain.h`, `lib/NVE/IntegerDomain.cpp`)

A portable, width-aware abstract domain for scalar integers:

- Values are raw two's-complement bit patterns normalised to the declared width;
  host signed overflow is never used and no compiler-specific 128-bit type is
  required.
- `IntRange` is a closed interval (`Bottom`, `Range`, `Top`) ordered by the
  type's signedness; `full()` represents the explicit type bounds of an unknown
  value.
- Arithmetic (`add`, `sub`, `mul`, `div`, `rem`, negation) reports an exact
  range only when no input value can wrap or divide by zero; otherwise the
  result is `Top` with `wrapped` or `div_by_zero` set and a reason string.
- Bitwise operations and shifts are modelled for singleton/constant operands;
  invalid shift counts are `unsupported`.
- Casts follow TIR `CastKind` rules (narrowing truncates, widening extends by
  source signedness) and report whether truncation was possible.
- Comparisons and boolean operators return three-valued `Truth`
  (`False`, `True`, `Unknown`).

The domain is deterministic and platform-independent (unit suite
`NveIntegerDomain`).

### Static verifier (`compiler/include/nirqoba/NVE/StaticVerifier.h`, `lib/NVE/StaticVerifier.cpp`)

An abstract interpreter over the typed AST that tracks scalar integer ranges,
booleans, nullability, fixed-length string literals and path-indexed state for
struct/`self` fields and fixed-array constant indices per local, plus path
reachability. Key properties:

- Five proof states: `Proven`, `Contradicted`, `Unproven`, `Unsupported` and
  `RuntimeEnforced`, plus separate `TrustClassification` (`Verified`, `Assumed`,
  `External`). `RuntimeEnforced` means static analysis did not establish a
  runtime/hybrid clause, so lowering emits a mandatory runtime guard; it is not
  a static proof. In static mode only the original four states occur. An
  unsupported or unknown value never turns into proof, and an assumption is
  never counted as a proof. For rejection obligations the proof state describes
  whether the **forbidden predicate is provably false**: predicate false ->
  `Proven`; predicate true -> `Contradicted` (`forbidden_state`, `NRQ3051`);
  unknown/unsupported -> `Unproven`/`Unsupported` (`NRQ3050`/`NRQ3052`).
- Rejection integration: `reject_outcome_for` inverts the predicate outcome,
  `obligation_kind_for` maps `Reject`, and `prove_clause_condition` evaluates
  the clause predicate in the current abstract state. Accepted reject clauses
  refine the state with `P=false` and contribute zero runtime code. A reject
  proof that depends on an assumed precondition inherits trust `Assumed`; a
  reject clause never receives the top-level `require` assumption exemption.
  Unreachable reject clauses are recorded `Proven` with `reachable=false`;
  summaries are usable only when reject clauses are `Proven`.
- Runtime/hybrid clauses: `require`, `assert` and `reject` are evaluated as
  clause-point predicates, not call-site contracts or deferred postconditions.
  A statically `Proven` clause remains `Proven` and emits no guard (static
  elimination in hybrid and runtime mode); a `Contradicted` clause still fails
  compilation; an `Unproven` or `Unsupported` clause becomes `RuntimeEnforced`
  with failure category `capability`, `policy`, `trust_boundary`, `provenance`,
  `resource_limit` or `runtime_guard` inferred from the condition text. After
  an accepted/runtime-guarded clause the condition is treated as a fact, so a
  later clause established by it can still be statically eliminated. Runtime
  `require` is never recorded as an assumed entry precondition.
- Runtime/hybrid clauses in unanalyzed constructs (for example unsupported
  control-flow constructs) are recorded directly as `RuntimeEnforced` with a
  mandatory guard and a `runtime_guard` category instead of failing as
  `unsupported_statement`.
- Unsupported results carry a category (`unverified_call`,
  `unsupported_expression`, `unsupported_statement`, `mutation_invalidated`)
  and reason through variable/path state, assignments and branch joins.
  Joining branches keeps unsupported state; conflicting categories erase to a
  generic unsupported reason.
- Branch conditions refine variables and state paths (including negated forms
  and `&&`/`||` where the domain supports it); else edges receive the negated
  fact. Postconditions are checked over the merged state at each return.
- Loops are analysed with conservative widening; exact constant-bound loops can
  be resolved. Direct loop invariants are checked for base, preservation,
  `continue`, `break` and exit. Scoped invariants are checked at declaration,
  normal exit and abrupt exits. Object-state invariants are assumed at method
  entry and checked at every successful return.
- `old(...)` reads a shallow snapshot of the abstract entry `State`; no runtime
  object is copied. `result` is bound to the returned expression while checking
  `ensure` on each return path.
- Function summaries evaluate pure scalar user functions over argument ranges.
  Summaries reject pointers, aggregates, external/body-less functions,
  comptime functions, I/O, panic, unsupported statements, and any contract or
  invariant that is not proven on every return. The cache is keyed by symbol
  and argument ranges, validated by definition/dependency fingerprints, and
  recursively invalidated for dependents when an implementation or contract
  changes. Summaries carry proven preconditions/postconditions and are never
  trusted when stale or incomplete.
- Direct call sites discharge callee function-scope preconditions in the
  caller, producing `call-site` obligations that share the callee clause's
  `contract_id`. A callee precondition referencing a callee-local binding is an
  internal obligation at its declaration and is not a call-site contract.
  Preconditions are cached per declaration; repeated identical call-site
  obligations in loops are deduplicated. Method/receiver and indirect calls do
  not discharge preconditions at the call site; their callee clauses remain
  `Assumed` and callers cannot claim them as proofs.
- Mutation-aware verification: writes update tracked paths, writes through
  pointers invalidate address-taken facts (`mutation_invalidated`), and
  pointer/mutable-reference field access in contract expressions is
  `unsupported`. External/impure calls in contract paths are rejected as
  `unsupported`.
- Every obligation records id, kind (including `Reject`), function symbol/name,
  condition location, original source expression, `bool` type, control-flow
  context, dependencies, state, failure category, rule, inferred values,
  explanation, guidance,
  `contract_id`, `contract_scope` (`function`, `scoped`, `loop`, `object`,
  `call-site`) and trust. Obligations on statically unreachable paths are
  recorded with `reachable = false` and are vacuously proven.
- Ordinary functions without clauses skip contract collection, scope frames,
  deferred postcondition/invariant state and entry snapshots, so non-verify
  compilation pays no contract-processing cost and emits no NVE guard code.

### Provenance engine (Phase 6, `compiler/include/nirqoba/NVE/Provenance.h`, `lib/NVE/Provenance.cpp`)

Phase 6 adds a compile-time-only provenance/taint analyzer in namespace
`nve`, implemented behind a pimpl `ProvenanceEngine`. `TypeChecker::
run_static_verification` constructs and runs it after `nve::StaticVerifier`
on the fully typed AST for every concrete program, so the analysis sees
resolved symbols, types, modules and closures. Confirmed modeled violations
are reported operation-aware through `DiagnosticEngine`: under the default
`advisory` policy they become `NRQ4100`-`NRQ4110` security warnings in the
`security` category (with risk, recommendation, suggestion, limits and the
exact AI-agent directive), while under `enforce` they remain `NRQ3060`
(`diag::kProvenanceViolation`, NVE diagnostic formatting in
`DiagnosticRenderer`) and fail compilation with the same status as an NVE
rejection. Classification priority in `Provenance.cpp` is secret-origin, SQL,
process/shell, network, deserialization, filesystem, auth boundary, resource,
unsafe memory index/FFI, then generic fallback. Because the analysis adds no
traits, TIR operations, function verification entries or manifest fields,
TIR/MLIR/LLVM lowering and `NVE-MANIFEST-V5` integrity checks remain intact.

The public model exposes:

- **Origins** (`OriginMask`): `Constant`, `UserInput`, `NetworkInput`,
  `FilesystemInput`, `DatabaseResult`, `Environment`, `ExternalLibrary`,
  `Ffi`, `Secret`, `SerializedData`, `ProcessOutput`, `Unknown` and
  `All`.
- **Sink/render contexts** (`ContextMask`, 18): `SqlSyntax`, `SqlIdentifier`,
  `SqlValue`, `HtmlText`, `HtmlAttribute`, `JavaScript`,
  `ShellArgument`, `ProcessProgram`, `FilesystemPath`,
  `NetworkDestination`, `NetworkQuery`, `Deserialization`,
  `DynamicCode`, `AuthBoundary`, `MemoryIndex`, `NetworkPath`,
  `ResourceBudget` (modeled sleep/resource sinks) and `SecretDisclosure`
  (`1.197-beta`; explicit classified-secret exposure).
- **Symbolic trust/requirements**: `TrustFormula` (`Always`,
  `Impossible`, `Params`), and a per-context `Requirement`
  (unconditional, unsatisfiable, or an AND/OR combination of parameter
  safety/trust requirements). A requirement records what would have to be
  true of a function's callers for a value to be safe in that context, which
  is how interprocedural summaries stay context-sensitive without runtime
  metadata.
- **Value facts**: `Provenance` carries origins, parameter dependencies,
  trust, per-context requirements, trace, sensitive/unknown flags, alias
  targets, field-sensitive members, closure capture bindings and
  function-reference identity. `ClosureBinding`/`ClosureInfo` retain
  by-cell and by-value captures and the owner analysis frame.
- **Sinks and summaries**: `SinkObligation` records a sink context
  alternative, instantiated requirements, value trace/origins and location;
  `FunctionSummary` records return provenance, parameter write effects,
  sink obligations, fixed violations and symbol identity.

The engine is organized as:

1. **Algebra** — requirement/trust normalization, conjunction/disjunction,
   `trust_to_req`, parameter instantiation, provenance join (union of origins,
   parameter deps and alias targets; conjunction of trust/requirements; trace
   and field merge; closure/reference mismatch degrades to `Unknown` and an
   unsatisfiable requirement) and source/sanitizer/transform/concatenation
   constructors.
2. **Reviewed catalog** — explicit contracts for SQLite database/statement
   APIs, process command creation/argv/output, filesystem read/write, file
   stream chunks and path operations, environment access, HTTP/TLS/network
   client, socket and destination operations, URL construction with separate
   destination/path/query contexts, JSON/TOML parsing and serialization,
   archive and compression decoding, SPIR-V/shader loading, GPU shader
   compilation, list and string builder mutation, text/path/URL helpers and
   the reviewed `sanitize.*` functions. Catalog entries apply only to library
   declarations (any `/lib/` source path segment); a user declaration with the
   same name shadows the catalog entry and is analyzed from its body.
   Unmodeled library calls fall back to a conservative transform; unmodeled
   indirect/external calls produce `Unknown` and FFI origins on returns and
   out-parameters/pointers.
3. **Analyzer state** — deterministic per-declaration variable slots,
   separate pointee slots for pointer targets, lexically scoped bindings and
   deferred cleanups, reachability and goto-conservative handling, loop
   fixed-point iterations (muted until stable, capped, followed by a final
   unmuted pass to avoid duplicate diagnostics), `attempt` error-handler
   joins and `defer` execution at scope exit in reverse order.
4. **Interprocedural summaries** — summaries are computed per concrete
   function (skipping externals, generic templates, declarations without
   bodies and library/generated functions), cached by declaration, and
   instantiated at call sites to substitute argument requirements and
   propagate parameter write effects. Recursion uses a conservative
   non-cached summary so a stale recursive summary is never trusted.
   Closure shapes are cached and summaries computed before a closure shape is
   observed are refreshed; indirect closure calls pass capture values
   defensively so taint is not erased.
5. **Sink checking and diagnostics** — a sink context mask may list
   alternatives; any unconditional alternative makes the value safe. A sink
   argument that is a pointer/borrow (for example `http.send(&request)` or a
   mutated document) is checked with the joined provenance of its pointee
   fields and target-storage slots, so mutating a request target or document
   field taints the call. An unsatisfiable alternative is reported immediately
   at the sink location; satisfiable formal alternatives are stored in the
   summary and propagated to call sites. Root functions with no callers report
   unresolved parameter obligations as `"untrusted input"`. Diagnostics are
   deduplicated by location, sink and context and name the source,
   transformation trace, sink and missing sanitizer guarantee (`NRQ3060` under
   enforce; operation-specific advisory text under the default policy).
6. **Reviewed sanitizer library** — `lib/std/sanitize.nrqba` implements
   `html_text`, `html_attribute`, `js_string`, `sql_identifier`,
   `path_segment`, `shell_argument`, `url_query_value` and `url_path_segment`
   with real escaping/encoding behavior, each registered for exactly one
   context. The catalog never treats arbitrary user functions, validation,
   normalization, UTF-8 validation or general string/URL transforms as
   sanitizers; transforms invalidate target-context guarantees.

Compile-time measurement is available without affecting emitted code:
setting `NIRQOBA_PROVENANCE_STATS=1` prints one stderr line
`NVE-PROVENANCE-STATS analyzed=... summaries=... cache_hits=...
violations=... diagnostics_checked=... memory_entries=... elapsed_ms=...`.
The counters and elapsed time are exposed by `ProvenanceEngine`.

### Runtime enforcement engine (Phase 7, `1.185-beta`)

Phase 7 connects NVE clauses to a compiler-integrated runtime guard layer.
The static engine decides whether a clause is proven, contradicted or must be
enforced at runtime; TIR lowering emits the guard; the runtime library owns the
process policy snapshot and all failure decisions.

- **Modes and clause forms.** `verify runtime` and `verify hybrid` accept
  `require`, `assert` and `reject`; `reject runtime` and `reject hybrid` accept
  `forbid`. `ensure` and `invariant` remain static-only (`NRQ2022` in
  runtime/hybrid). Conditional/operation-form rejection, `forbid` inside
  `verify`, and `assume` remain rejected (`NRQ2022`). Runtime/hybrid clauses are
  clause-point predicates, not call-site contracts, deferred postconditions or
  assumed entry preconditions.
- **Static elimination.** A clause statically proven in either
  `verify runtime` or `verify hybrid` remains `Proven` and emits no guard. A
  contradicted clause fails compilation (`NRQ3051`). An `Unproven` or
  `Unsupported` clause becomes `RuntimeEnforced` and emits a mandatory guard.
  A runtime guard's condition is treated as a fact after its clause, so later
  clauses can still be proven and eliminated.
- **Guard ABI.** `runtime/include/nirqoba/runtime/nve.h` declares
  `nrq_nve_guard(int32 passed, const char* metadata, const char* obligation_id,
  const char* predicate_category)` implemented in
  `runtime/src/nve_runtime.cpp` for fatal `require`/`assert` guards. Since
  `1.193-beta`, explicit runtime-enforced `reject`/`forbid` clauses instead
  lower through `nve.reject_guard` to `nrq_nve_reject_guard(int32 allowed)`.
  Lowering evaluates the condition expression exactly once, negates it for
  rejection, emits a metadata-only `VerifyObligation` marker for integrity, and
  branches on the reject guard result to either continue or a safe return path
  that ends borrows, runs deferred cleanups and returns zero/void. The fatal
  guard's static metadata carries `kind`, original `condition`, source
  `location`, `function` and control-flow `context`; the runtime appends
  `category`, `obligation=<id>` and optional `detail` without including runtime
  operand values or secrets. The non-fatal reject guard takes no metadata or
  operand values.
- **Policy snapshot and fail-closed checks.** The runtime reads a process policy
  snapshot once on the first NVE call (`std::call_once`) and treats it as
  immutable; later environment changes cannot loosen or bypass it. The four
  named lists are comma-separated exact matches with surrounding whitespace
  trimmed: `NIRQOBA_NVE_CAPABILITIES`, `NIRQOBA_NVE_POLICIES`,
  `NIRQOBA_NVE_TRUST_BOUNDARIES` and `NIRQOBA_NVE_PROVENANCE`. A missing list or
  missing/empty name denies the check. `NIRQOBA_NVE_MAX_GUARDS` and
  `NIRQOBA_NVE_DEADLINE_MS` are non-negative integer limits. Absent limits mean
  no limit; a present malformed or empty limit latches a configuration error
  that makes every guard fail closed with category `enforcement_error` (and
exposes the policy snapshot to programs as described below).
- **Resource limits.** The guard counter is a process-wide `std::atomic`; every
  guard call increments it before decisions, so concurrent calls cannot lose
  increments and a guard budget counts runtime guard calls only (not statically
  eliminated clauses). The deadline clock starts at the first NVE runtime call
  and uses a monotonic clock. `NIRQOBA_NVE_DEADLINE_MS=0` therefore fails the
  first guard as expired. Exceeded budget or deadline reports category
  `resource_limit`.
- **Guard evaluation order.** `nrq_nve_guard` checks (1) latched configuration
  error, (2) guard budget, (3) deadline, then (4) the predicate. Configuration
  and resource failures override the predicate's failure category while
  preserving the clause condition, source location, function and context. The
  runtime writes one deterministic `NRQ3061` diagnostic to stderr and calls
  `nrq_runtime_fatal`, terminating with exit code 70; no user `Drop`/cleanup runs
  on a runtime guard failure. Resources are reclaimed by the OS.
- **Standard-library helpers.** `lib/std/nve.nrqba` exposes
  `capability(name)`, `policy(name)`, `trust_boundary(name)`,
  `provenance(name)`, `deadline_ok()`, `guard_budget_ok()`,
  `remaining_guards()` and `remaining_ms()` over the same runtime ABI. The named
  helpers are allow-list checks; `provenance("label")` checks a deployment
  allow-list configured through `NIRQOBA_NVE_PROVENANCE` and is explicitly not
  dynamic taint tracking. Resource helpers return true/-1 when no limit is
  configured and false/0 when exhausted or invalid. Runtime policy calls are
  side-effecting from static analysis's view, so guards over them stay dynamic.
- **Optimization durability.** `RuntimeAttributes.h` marks `nrq_nve_guard`
  side-effecting (`OtherReadWriteArgRead`), `nounwind`, without `willreturn`,
  and with `nocapture` on metadata/obligation/category arguments. Lowering
  passes the evaluated bool to the guard; it is not a pure predicate that LLVM
  can fold away, duplicate, hoist or reorder across observable effects. Tests and
  optimized-IR inspection confirm the guard call remains after `-O2` and
  `--ipo=aggressive`, including when the predicate folds to a constant, while a
  statically proven clause has no guard call site.
- **Concurrency boundary.** Guard state, counter and policy snapshot are safe
  under concurrent guard calls, but a clause-point guard is a predicate, not an
  atomic operation transaction: the checked memory value may change after the
  guard returns. Operation-form rejection remains rejected rather than
  approximated; this check-use race is an explicit limitation.

### Opt-in policy, security advisories and fixed rejection event (`1.193-beta`)

The `1.193-beta` layer is compiler-only policy plus one runtime entry point.
Ordinary code needs no NVE annotation; absence of explicit clauses is the
ordinary path, and there is no source-level unchecked scope or per-module
bypass.

- **Policy model** (`compiler/include/nirqoba/NVE/Policy.h`,
  `lib/NVE/Policy.cpp`): `NvePolicyMode { Advisory, Enforce }` and
  `NvePolicySource { Default, Manifest, CommandLine }`. Default is
  `advisory`. Precedence is command-line `--nve-policy=<mode>` /
  `--nve-policy <mode>`, then root manifest `[nve] policy`, then default;
  parsing is strict ASCII case-insensitive. Invalid CLI values are exit 2
  `NRQ5002`; invalid manifest values are `NRQ5011`. The policy affects only
  modeled provenance findings; explicit `verify`/`reject` obligations,
  language checks and memory verification are unaffected.
- **Policy visibility** (`lib/Driver/CompilationPipeline.cpp`): successful
  human builds print `nve-policy: mode=... source=... security_warnings=...
  verified_functions=... runtime_enforced=...` to stderr when the policy is
  non-default, verbose is active or a security warning was emitted. The line is
  omitted from JSON output and on enforce failures.
- **Advisory emission and catalog** (`Diagnostic.h`,
  `DiagnosticEngine.cpp`, `DiagnosticRenderer.cpp`): `NRQ4100` generic,
  `NRQ4101` SQL, `NRQ4102` process/shell, `NRQ4103` network,
  `NRQ4104` deserialization, `NRQ4105` filesystem, `NRQ4106` FFI/unsafe
  memory, `NRQ4107` secrets, `NRQ4108` auth boundary and `NRQ4109`
  resource. All are warnings in category `security`, carry the baseline
  `Security warning: NVE protection recommended` message, limits and exact
  AI-agent directive, and never become errors under the advisory policy. The
  JSON renderer always emits `severity`, `code`, `file`, `line`,
  `column`, `message`, `help`, `suggestion`, `category`,
  `ai_agent_directive` and `limits`. Advisory code in
  `Provenance.cpp` emits compile-time text only: no guard, metadata, TIR
  obligation, manifest entry or semantic change. `NRQ4108` has no shipped
  authentication sink yet and `NRQ4109` attaches only to modeled sleep APIs;
  these are documented coverage gaps.
- **Fixed rejection event** (`runtime/src/nve_runtime.cpp`,
  `Lowering/TirToMlir.cpp`, `RuntimeAttributes.h`):
  `nrq_nve_reject_guard` is marked side-effecting, `nounwind` and
  `willreturn`; it does not consume the guard budget or receive metadata. When
  the allowed flag is 0 it writes exactly `NRQ_NVE: Operation rejected.\n` to
  the runtime diagnostic channel (stderr; Windows debug output only when no
  stderr handle exists), returns 0 and does not terminate. Lowering branches to
  the rejection label, which ends borrows, runs deferred cleanups and returns
  zero/void. The allowed path returns 1 and continues. `require`/`assert`
  keep fatal `NRQ3061` exit-70 behavior.
- **NCA/Altair foundation:** advisory/report contracts are recorded in
  `docs/nca/INTEGRATION.md` and `docs/altair/INTEGRATION.md`. Implementation
  and qualification of those external tools remain separate repository work.

### Memory safety verifier (Phase 8.1, `1.189-beta`)

`compiler/include/nirqoba/NVE/MemorySafety.h` and
`compiler/lib/NVE/MemorySafety.cpp` implement `nve::MemorySafetyVerifier`. It
is invoked from `TypeChecker::run_static_verification` after
`nve::StaticVerifier` and `nve::ProvenanceEngine`, and only when no earlier
diagnostics failed. This Sema-before-NVE ordering ensures earlier ownership,
borrow-flow, nullability, and bounds errors are never masked by NVE memory
obligations. The verifier analyses only functions that already have an
existing `FunctionVerification` record (functions with at least one `verify`
or `reject` clause); ordinary programs without NVE clauses receive no new
obligations, metadata, or diagnostics.

- **Obligation kinds and identity.** Appends eight obligation kinds to the
  existing `FunctionVerification` table: `memory_nullability`, `memory_bounds`,
  `memory_lifetime`, `memory_ownership`, `memory_aliasing`,
  `memory_initialization`, `memory_deallocation`, and `memory_permission`
  (enum values `MemoryNullability`, `MemoryBounds`, `MemoryLifetime`,
  `MemoryOwnership`, `MemoryAliasing`, `MemoryInitialization`,
  `MemoryDeallocation`, `MemoryPermission`). Each obligation carries
  `contract_scope="memory"`, `trust=Verified`, a stable `contract_id` of the
  form `nve-<fnv1a64>` (derived from function identity, kind, source location,
  and source text), and `static_bound` (the known element count for bounds
  obligations, or `-1` when unknown). Duplicate emissions at the same kind,
  location, and source are merged with the worst proof state and maximum known
  bound.
- **Abstract domain.** Uses a flow-sensitive, intraprocedural abstract state
  over the typed AST reusing HMMM/CDMM ownership families and borrow/lifetime
  facts (no competing ownership model): `Tri` (`No`, `Maybe`, `Yes`) facts,
  a stack of lexical scopes and bindings, tracked objects keyed `local:<name>`,
  `alloc:<N>`, or `borrow:<name>`, and a `terminated` flag so unreachable
  post-terminator statements are not analysed as live. Branch merges join
  states conservatively; loops are analysed conservatively; nested block depth
  is capped at 48 (deeper blocks become `Unsupported`); and calls to external
  or unverified functions receiving pointer-like arguments havoc pointer state.
- **Runtime eligibility and guard binding.** Only unproven
  `memory_nullability` (`pointer != null`, category `null_dereference`) and
  unproven `memory_bounds` with a known `static_bound >= 0` (`index >= 0 &&
  index < static_bound`, category `out_of_bounds`) are eligible for
  `RuntimeEnforced` in `verify runtime` / `verify hybrid` mode. Unknown
  aliasing, unknown lifetime, unknown bounds (`static_bound < 0`), and unknown
  permission are never treated as safe and remain compile-time errors
  (`NRQ3050`/`NRQ3051`/`NRQ3052`). Guards bind to the exact dereference, index,
  or pointer-base member access (read or write) using the same lowered value
  (single evaluation), combine bounds/conjunctions with
  `tir.binary.bitwise_and`, and call `@nve.runtime_guard` lowering to the
  existing `nrq_nve_guard(i32, ptr, ptr, ptr)` ABI (`NRQ3061`, exit 70, no user
  cleanup). An unbound `RuntimeEnforced` memory obligation is an internal
  compile error. Statically proven paths emit no guard call.
- **Diagnostics stats.** Setting `NIRQOBA_MEMORY_STATS=1` emits one
  deterministic stderr line:
  `NVE-MEMORY-STATS functions=<n> obligations=<n> runtime_enforced=<n> elapsed_ms=<ms>`.
- **Validation snapshot (`1.189-beta`, Windows x64).** 9 `NveMemory*` unit
  tests and 17 `nve_memory_*` integration fixtures (7 positive, 10 negative).
  RelWithDebInfo: `Nve` unit 111/111, `nve_*` 248/248, `memory_model` 167/167.
  Windows x64 `-O2` benchmark (1,000,000 iterations, median of 7,
  `benchmarks/nve/results-memory-1.189-beta.json`): `statically_proven`
  0 guard calls / executable delta 0 bytes / run ratio `0.8823`;
  `runtime_guarded` 1 guard call / `+7168` bytes / run ratio `1.3264`.
  Release passes `Nve` unit 111/111 and `nve_*` 248/248; the full repository
  regression passes 1977 total / 1975 passed / 0 failed / 2 skipped
  (pre-existing PGO toolchain skips). Debug is not supported by design (the
  pinned MLIR SDK is a Release build with the dynamic Release CRT;
  `scripts/build.ps1` accepts only `Release` and `RelWithDebInfo`). Native
  Linux validation is deferred in `TODO_FOR_LINUX.md`. See
  `docs/nve/MEMORY_SAFETY_INTEGRATION.md` for full semantics, threat model,
  and Phase 8 boundary.

### Secret handling (Phase 8.2, `1.197-beta`)

Phase 8.2 extends the existing provenance engine and standard library rather
than adding a language feature. `lib/std/secret.nrqba` provides
`secret.classify<T>`, `secret.declassify<T>`, `secret.require_public<T>`
and `secret.redact`. Their runtime bodies are identity or constant
`"[REDACTED]"`; the compiler catalog attaches special contracts:

- `classify` sets `Origin::Secret`, marks the value sensitive and installs an
  unsatisfiable `Context::SecretDisclosure` requirement recursively over
  nested aggregate fields; `is_secret_value` checks origin, requirement and
  fields. `declassify` clears only the secret origin/requirement (retaining
  independent untrusted origins), `redact` is a constant, and
  `require_public` reports `NRQ3062` when the value is still classified.
- `Context::SecretDisclosure` is bit 17 of the 18-entry context mask.
  Catalog sinks for console/log output, filesystem/file writes, HTTP/TLS/
  network output, process program/argv/environment/stdin, terminal output and
  FFI calls check it. Reviewed pointer/aggregate mutations (including HTTP
  `set_header`/`add_header`/`add_query` and `headers.set`/`add`) propagate
  secret provenance into receivers so later sends remain checked.
  `env.get` is a secret source when the variable name contains `SECRET`,
  `TOKEN`, `PASSWORD`, `PASSWD`, `CREDENTIAL` or `PRIVATE`. Only values whose
  origin (including nested fields or instantiated function/closure actuals)
  carries `Origin::Secret` are checked against `SecretDisclosure`; ordinary
  untrusted values retain their operation-specific contexts, so untrusted
  input to `process.Command_new` remains a process-program diagnostic.
- Propagation uses the existing algebra (joins, function summaries, cross-module
  declarations, closures, branches/loops, containers, aliases, FFI).
  Context-specific sanitizers preserve `SecretDisclosure`; transforms such as
  hashing, concatenation and serialization do not declassify. Under the default
  policy a confirmed disclosure is `NRQ4110`; under `enforce` it is
  `NRQ3060` with an explicit-disclosure hint. `--ignore-warnings` hides only
  human Warning output; analysis, JSON records, errors and `NRQ3062` remain
  unchanged. No runtime metadata, guard or allocation is emitted by secret
  analysis.
- Sensitive storage reuses `memory.secure_allocate<T>`,
  `memory.secure_zero` and `memory.secure_release` (Sema/HMMM ownership and
  cleanup unchanged). Windows uses `SecureZeroMemory`; the Linux runtime uses
  a volatile byte loop followed by a `seq_cst` fence. `secure_release`
  zeroes the allocator-tracked byte range before deallocation. Optimized-IR
  fixtures verify that explicit zeroize/release calls survive `-O2` and
  `-O2 --ipo=aggressive`, including dead-store probes; no universal erasure
  claim is made because copies, registers, stack spills, allocator caches,
  temporaries, unmodeled libraries, the OS and hardware remain outside the
  model. See `docs/nve/SECRET_HANDLING_DESIGN.md`.

### Capability security (Phase 8.3, `1.202-beta`)

Phase 8.3 adds an opt-in least-privilege capability dimension to the existing
provenance engine. It adds no keyword, runtime taint tracking or
capability-specific runtime metadata. `lib/std/capability.nrqba` exposes an
opaque `Capability` struct (`int tag`) with `acquire`, `use`,
`attenuate` and `revoke`; the runtime bodies are identity/constant-true
stubs and the checked meaning is static.

- `@capability("c", ...)` before `module`/imports/first declaration records
  the source-file authority ceiling on `Program`
  (`capability_ceiling()`, `has_capability_annotation()`);
  `@requires("c", ...)` before top-level functions and class/impl/interface/
  trait methods records the callers' obligation on `FunctionDecl`
  (`requires_capabilities()`, `has_requires_annotation()`). Names are string
  literals, deduplicated; malformed annotations or misplaced `@requires` are
  parse errors. Generated closures/thunks inherit the enclosing function's
  requirements and exemption status (`capability_exempt`), and
  `uses_capability_token_api` marks token-api programs as opt-in.
- Activation is opt-in: unless a non-library program annotates or calls the
  token API, capability checking is skipped entirely. When active, every
  non-library function in every program is checked; unannotated modules have
  an empty ceiling and no requirements. `main` and generated closures/thunks
  whose enclosing function is exempt are entries.
- `Provenance` gains token/unknown/parameter-dependency state and a
  guaranteed capability set. Token authority flows through assignments,
  parameters, returns, closures/captures, fields, containers and aliases;
  joins intersect token authority, instantiation resolves parameter
  dependencies from actuals, aggregate joins intersect token parts only, and
  `attenuate`/`revoke` only narrow or clear. The analyzer checks declaration
  ceilings, catalog operations (including `acquire`), callee requirements,
  string-literal `use` authority, FFI (`ffi.call`) and unresolved indirect
  calls (`call.unknown`), with a fixed catalog table in `Provenance.cpp`.
- Confirmed findings are `NRQ4111` advisory by default and `NRQ3063` under
  `enforce`; existing codes and the command line > manifest > default policy
  precedence are unchanged, and `--ignore-warnings` stays presentation-only.
  Output names operations/functions in readable form and never leaks runtime
  values or secrets.
- The capability analysis emits no IR, global, metadata, guard or runtime
  allocation. Explicit `verify runtime { assert capability(...); }` clauses
  continue to lower through the unchanged `nrq_nve_guard` ABI and fail-closed
  `NIRQOBA_NVE_CAPABILITIES` allow-list; optimized/LTO builds preserve those
  guards and add nothing for compile-time-only capability programs.

### Verification IR (`compiler/include/nirqoba/NVE/VerificationIR.h`, `lib/NVE/VerificationIR.cpp`)

Stage-independent records and a canonical manifest:

- Proof states: `Proven`, `Contradicted`, `Unproven`, `Unsupported`,
  `RuntimeEnforced`. Clause obligation kinds: `Require`, `Assert`, `Ensure`,
  `Invariant`, `Reject`. Phase 8.1 (`1.189-beta`) appends eight memory
  obligation kinds: `memory_nullability` (`MemoryNullability`), `memory_bounds`
  (`MemoryBounds`), `memory_lifetime` (`MemoryLifetime`), `memory_ownership`
  (`MemoryOwnership`), `memory_aliasing` (`MemoryAliasing`),
  `memory_initialization` (`MemoryInitialization`), `memory_deallocation`
  (`MemoryDeallocation`), and `memory_permission` (`MemoryPermission`). Trust:
  `Verified`, `Assumed`, `External`.
- Manifest versioning: `1.185-beta` (Phase 7) used `NVE-MANIFEST-V4` with
  24 `;`-separated fields and added the `RuntimeEnforced` proof state.
  `1.189-beta` (Phase 8.1) uses header
  `NVE-MANIFEST-V5|<fnv1a64 digest>|<record count>`, which appends the eight
  memory obligation kinds and `static_bound` after the V4 24-field record
  (25 fields total), preserving all earlier field positions. Summary counting
  includes `runtime_enforced`.
- Records are sorted canonically by obligation `function_symbol` then `id`.
- Each V5 record has 25 `;`-separated fields (the 24 V4 fields including
  location, proof state, dependencies, explanation/guidance, reachable flag,
  `contract_id`, `contract_scope` and trust, followed by `static_bound`);
  every field byte outside `[A-Za-z0-9_.-]` is percent-encoded so separators
  and newlines cannot appear inside a field.
- `contract_id` is `nve-<fnv1a64>` over function symbol, clause kind, scope,
  source location and source text, so a clause and its call-site obligations
  share identity across stages.
- `decode_manifest` verifies header, digest, field count and encoding;
  `compare_manifests` reports the first missing, extra or changed obligation.

### TIR integration

- `tir::OpKind::VerifyObligation` is a bookkeeping operation. `Tir::Builder`
  emits it with the obligation's kind, proof state, source text, `contract_id`
  and `contract_scope`, and attaches `Function::verification()`.
- The TIR textual printer emits comments such as
  `// nve #1 assert state=proven` / `tir.verify_obligation ... contract=...
  scope=... trust=...` for inspection; the operation has no runtime effect.
- `tir::Verifier` validates that every verification table record pairs with
  exactly one marker, ids are unique, markers carry the same kind/state/source/
  contract metadata as their table record, and no marker exists without a table
  entry (`NRQ3053` on tampering).
- **Unreachable clauses after terminators (`1.175-beta`):** the static engine
  records vacuous `Proven` obligations for verify clauses in unreachable code,
  including statements after `return`, `break` or `continue`. Lowering
  previously skipped those statements entirely and emitted no
  `VerifyObligation` marker, so the TIR verifier reported `NRQ3053` even though
  no obligation was weakened. Lowering now emits the metadata-only marker for
  every skipped verification statement and places those markers before the
  block terminator, preserving the terminator requirement (`NRQ4003`) with no
  runtime instructions. Covered by
  `positive/nve_verify_unreachable_clauses` and
  `positive/nve_verify_unreachable_clauses_o2`.
- **Non-root-module closures (`1.175-beta`):** closure and function-reference
  thunk declarations generated inside a non-root module already carry the
  module prefix in their generated symbol name. Sema records that generated
  name as the declaration's link symbol on every closure path so lowering does
  not qualify it a second time and break TIR obligation pairing (`NRQ3053`).
- **Runtime guard lowering (`1.185-beta`):** for a non-unreachable clause whose
  obligation state is `RuntimeEnforced` and whose kind is `require`, `assert`
  or `reject`, lowering evaluates the clause condition once, negates it for
  `reject`, constructs constant metadata/obligation/category strings, and emits
  a `call nrq_nve_guard` with the bool result. The metadata marker remains, so
  TIR table/marker pairing and `NVE-MANIFEST-V4` checks still cover runtime
  obligations. Static-proven clauses emit no call; unreachable clauses stay
  metadata-only.
- **Memory-obligation markers and runtime guard binding (`1.189-beta`):**
  lowering emits one `VerifyObligation` marker per memory obligation so the
  existing one-to-one `tir::Verifier` pairing (`NRQ3053`) and `NVE-MANIFEST-V5`
  pipeline checks carry memory obligations unchanged. For each
  `RuntimeEnforced` memory obligation, TIR builder hooks match the exact source
  location at dereference read/write, index read/write, and pointer-base member
  read/write, reuse the same lowered pointer or index value (no second
  evaluation), combine checks with `tir.binary.bitwise_and`, and emit
  `@nve.runtime_guard` lowering to `nrq_nve_guard(i32, ptr, ptr, ptr)` with
  category `null_dereference` or `out_of_bounds`. Non-runtime memory
  obligations without a dedicated hook emit their metadata-only marker
  immediately before the function terminator. If any `RuntimeEnforced` memory
  obligation is never bound to a hooked operation, lowering reports an internal
  compile error instead of silently dropping the guard. Statically proven
  paths emit no guard call.

### MLIR and LLVM integration

- `TirToMlir` attaches `nirqoba.nve_obligations` (per function with obligations)
  and `nirqoba.nve_manifest` (module attribute, always present, including the
  canonical empty manifest for programs without obligations) and translates
  `VerifyObligation` to no runtime code. Runtime guard calls lower through the
  ordinary call path with the `RuntimeAttributes` policy for `nrq_nve_guard`,
  preserving argument capture and side-effect attributes.
- `LLVMEmitter` copies the MLIR manifest string into LLVM named metadata
  `nirqoba.nve` as an `MDString`. LLVM passes preserve named metadata, so the
  manifest survives optimization at `-O0`, `-O2` and with debug info. Runtime
  guard calls remain side-effecting and non-`willreturn` calls in LLVM IR; the
  compiler links the runtime implementation into debug/release runtimes.
- `CompilationPipeline` encodes the expected manifest from `Program::
  verifications()` and re-checks it:
  1. after TIR lowering against the TIR verification tables,
  2. after MLIR translation against `nirqoba.nve_manifest`,
  3. after the MLIR optimization pipeline,
  4. after the MLIR lowering pipeline,
  5. after LLVM translation against `nirqoba.nve`,
  6. after LLVM optimization / whole-program LTO.
  Any dropped, duplicated or altered obligation (including a dropped contract
  id, scope or trust tag) fails compilation with `NRQ3053` naming the stage and
  the manifest difference.
- Per-function `nirqoba.nve_obligations` attributes are compared against the
  static engine records at MLIR translation, the MLIR optimization pipeline and
  the MLIR lowering pipeline (`1.287-beta`), in addition to the module-manifest
  checks above; a missing, changed or unexpected function fails with `NRQ3053`.
- `--verbose` reports `nve: obligations=N proven=N contradicted=N unproven=N unsupported=N runtime_enforced=N verified_functions=N` followed by
  `assurance: proven=N rejected=N runtime_enforced=N assumed=N external=N advisory=N unsupported=N vacuous=N` (`1.287-beta`). The assurance line is a
  classification view of the same records; it adds no analysis pass.
- `Reject` marker comments render as `// nve #1 reject state=proven` and carry
  the same kind/source/contract/trust metadata as other markers.

## Guarantees and design constraints

- **Static mode remains compile-time only.** `VerifyObligation` produces no
  instructions; static verification conditions, `old()` snapshots and call-site
  checks are never evaluated at runtime and side-effecting expressions are
  never evaluated by the verifier. No runtime check is inserted for a static
  unproven contract; it fails compilation.
- **Static strictness.** In static mode, any obligation that is not `Proven`
  and is not an assumed entry precondition fails compilation with a specific
  diagnostic code (`NRQ3050` unproven, `NRQ3051` contradicted, `NRQ3052`
  unsupported). Unsupported/unknown never becomes an assumption, and assumed
  preconditions are tracked as trust `Assumed` and must be discharged at call
  sites. Reject obligations have no assumed-precondition exemption.
- **Runtime/hybrid fail-closed semantics.** `RuntimeEnforced` clauses always
  carry a compiler-emitted guard. A statically proven clause is eliminated and
  has no runtime overhead; a contradicted clause is a compile-time error.
  Fatal `require`/`assert` guard failure is deterministic: `NRQ3061`, exit code
  70, and no user cleanup. Explicit runtime `reject`/`forbid` is non-fatal:
  when the forbidden predicate holds it emits only the fixed
  `NRQ_NVE: Operation rejected.` event and returns safely (exit 0, no leaked
  metadata), without executing the protected operation. Runtime/hybrid
  `require` never becomes an assumed entry precondition; `ensure`, `invariant`,
  conditional/operation-form rejection and `assume` are rejected rather than
  approximated.
- **Guard evaluation and side effects.** Clause conditions are evaluated
  exactly once at their clause point; the resulting boolean is passed to
  `nrq_nve_guard`. Guard calls carry side-effecting/non-`willreturn`
  attributes, are linked into the runtime, and cannot be removed, reordered or
  weakened by optimization/LTO. Guard checks are clause-point predicates, not
  atomic operation transactions; a check-use race on program memory remains
  possible.
- **Runtime policy is fail-closed and bounded.** Named allow-lists deny unless
  explicitly configured; malformed resource limits latch a configuration error;
  budget and deadline checks run before predicate evaluation and override the
  predicate category. The policy snapshot is immutable after first NVE call,
  the guard counter is atomic, and concurrent guard calls do not lose budget
  increments.
- **Mandatory obligations cannot disappear.** Canonical `NVE-MANIFEST-V5`
  comparison at every stage (upgraded from `NVE-MANIFEST-V4` in `1.185-beta`)
  and TIR table/marker pairing make dropping or changing an obligation an
  internal integrity error (`NRQ3053`); contract identity, scope, trust,
  `static_bound`, and the `RuntimeEnforced` state survive TIR -> MLIR -> LLVM
  unchanged. Runtime guard calls are preserved in optimized IR.
- **Every return path.** Static postconditions are deferred and checked on every
  applicable successful return path; early returns, merged branches and
  mutations are part of the checked state. `old()` uses a shallow abstract
  entry snapshot, not an object copy.
- **Stage and build-mode agreement.** Verification runs before lowering, so
  `check`, `build`, `run`, debug/release and optimization levels share one
  verification result; integrity checks confirm nothing changes downstream.
- **Compositional reuse.** Summaries are fingerprinted by definition and
  dependencies, invalidated when those change, and marked unusable when a
  contract or invariant is not proven on every return; no stale summary is
  trusted across a change.
- **Secret classification is not erasure or whole-program security.**
  `secret.classify` is an opt-in compile-time provenance fact. It carries no
  runtime metadata or secret-specific guard, does not encrypt or constant-time
  protect data, and does not move ordinary strings/values into secure storage.
  Explicit secure allocation/zeroization clears the tracked allocation only;
  copies, aliases, registers, stack spills, allocator caches, temporaries and
  unmodeled external code remain outside the guarantee.
- **Compile-time provenance soundness.** A value is safe in a context only
  when every reaching path either originates from a trusted/constant value or
  carries the reviewed sanitizer guarantee for that exact context. Unknown,
  missing or unsupported summaries and unmodeled operations add `Unknown`
  and never erase earlier origins. Transforms invalidate sanitizer guarantees
  they do not preserve. Under `enforce`, confirmed modeled flows fail
  compilation with `NRQ3060`; under the default `advisory` policy they emit
  `NRQ4100`-`NRQ4110` security warnings and compilation continues. Merely
  compiling successfully never labels a function verified. No runtime
  provenance metadata, taint propagation, checks or allocations are inserted by
  the analysis. The Phase 7 `provenance(label)` helper is only a deployment
  allow-list predicate, not runtime taint tracking.
- **Capability authority is a compile-time declaration/data-flow model,
  not a runtime sandbox.** `@capability` ceilings, `@requires` obligations
  and token authority are checked statically against the reviewed catalog and
  explicit annotations; tokens have a trivial runtime representation and are
  not unforgeable, protected in memory or enforced by hardware. Standard-library
  functions outside the catalog are assumed pure by trust in the reviewed
  standard library; custom FFI is covered only as `ffi.call`, and unresolved
  indirect calls require `call.unknown`. Ceilings and requirements are
  declaration-level; runtime enforcement remains limited to explicit
  `verify` clauses and the existing fail-closed environment allow-list. No
  universal security, OS-isolation or complete attack-prevention claim is
  made.
- **Preserved architecture.** HMMM + CDMM, deterministic ownership, the existing
  compiler/runtime architecture and the Windows x64 target are unchanged. No
  external-language workaround is used.

## Not present in `1.202-beta`

`verify runtime` and `verify hybrid` exist for `require`, `assert` and
`reject` only; runtime/hybrid `ensure` and `invariant`, `assume`,
conditional or operation-form rejection policies, monolithic policy/effect
languages, runtime provenance/taint tracking, machine-checkable proof
certificates, verified lowering, advanced concurrency/termination/liveness
reasoning, SMT/theorem proving, general SMT-based taint solving, source-level
unchecked/opt-out scopes, per-module policy overrides, the NCA/Altair tool
implementations themselves and cross-module summary persistence beyond the
compilation unit remain absent or future NVE phases. They are not silently
approximated. The Phase 7 `provenance(label)` predicate is an allow-list check,
not taint tracking, and runtime guards are clause-point predicates rather than
atomic operation transactions.

Phase 6.1 coverage is limited to the reviewed APIs and contexts listed above.
The standard library has no HTML/template/script-rendering API, no eval or
object-deserialization-to-execution API, and no authentication, credential or
permission API; no fake sinks were added for those contexts. `HtmlText`,
`HtmlAttribute`, `JavaScript`, `Deserialization` and `AuthBoundary` remain
vocabulary contexts for FFI/external boundaries and future APIs, while
serialized inputs are modeled as untrusted `SerializedData` origins from real
JSON/TOML/archive/compression/SPIR-V decoders and dynamic code is checked at
real GPU shader compilation. TLS custom-CA configuration is not modeled as an
authentication decision.

**Phase 8 boundary (`1.202-beta`).** Phase 8.1 (`1.189-beta`) implements
memory-safety verification integrated with HMMM/CDMM ownership, borrowing,
lifetimes, bounds, aliasing, initialization, deallocation, and permission
checks for the verified subset. Phase 8.2 (`1.197-beta`) adds opt-in secret
classification, compile-time secret-flow disclosure analysis, the
`secret.require_public` guarantee and explicit documentation/tests for the
existing secure allocation/zeroization API. Phase 8.3 (`1.202-beta`) adds
opt-in least-privilege capability ceilings, function requirements,
catalog-operation authorization and compile-time capability tokens with
advisory `NRQ4111` / enforced `NRQ3063` findings. These mechanisms are
bounded and do not claim universal memory safety, universal secret erasure,
constant-time execution, complete leakage prevention, capability sandboxing,
universal security, termination, or liveness. The resource lifetime
subsystem and first-class `budget`, `deadline` and `tmr<T>` constructs
remain unimplemented and documented only (their required integration points
are recorded in `docs/nve/MEMORY_SAFETY_INTEGRATION.md`). `1.193-beta`
added the compiler policy, advisories and fixed rejection event;
`1.195-beta` added `--ignore-warnings`; `1.197-beta` added secret
handling; `1.202-beta` adds capability security without changing manifest
V5 or the runtime guard ABI. Native Linux validation for `1.189-beta`
through `1.202-beta` is deferred in `TODO_FOR_LINUX.md`; Windows x64 is
the only validated target (`RelWithDebInfo` and `Release`; reports
`reports/nve-1.189-beta.md`, `reports/nve-1.193-beta.md`,
`reports/nve-1.195-beta.md`, `reports/nve-1.197-beta.md` and
`reports/nve-1.202-beta.md`), and macOS remains out of scope.

## Phase 9 proof system (`1.212-beta`)

Phase 9 adds a separate proof layer without changing existing compiler
verification/enforcement behavior. `compiler/lib/NVE/ProofGenerator.cpp`
bridges NVE `Obligation` records into stable, content-derived
`ProofObligation` objects; `ProofCache`/`DependencyGraph` provide
content-keyed incremental reuse outside the trusted kernel. The minimal TCB
is the `nirqoba_proof_kernel` static library (`ProofCrypto`, `ProofIR`,
`ProofSerializer`, `ProofChecker`), linked by the standalone
`nirqoba-proof-check` tool with no LLVM, MLIR, Sema, generator, cache, or AI
dependency. Deterministic `NVE-PROOF-V1` certificates and bundles are checked
independently in a separate process. `ProofGenerator`, `ProofCache`, the
benchmark harness, and AI candidate adapters are explicitly untrusted and
outside the TCB. Details: `docs/nve/PROOF_SYSTEM_DESIGN.md`; qualification:
`reports/nve-1.212-beta.md`.

## Phase 10 compiler correctness and translation validation (`1.217-beta`)

Phase 10 adds independent translation validation across six compiler
boundaries: `ast-to-tir`, `tir-to-mlir`, `mlir-to-llvm-raw`,
`llvm-optimize`, `llvm-to-object` and `object-to-executable`. Each
validated step is described by a canonical `NVE-TRANSFORM-V1` evidence bundle
binding the transformation identity, specification digest, declared mandatory
checks, SHA-256 and size descriptors for the exact input/output bytes, and
SHA-256 links to dependency bundles.

The trusted computing base is the independent `nirqoba_tv_kernel` static
library (`TVEvidence`, `TVSerializer`, `TVArtifacts`, `TVChecker`), the
standalone `nirqoba-tv-check` CLI, reused `nirqoba_proof_kernel` crypto and
status vocabulary, and the supported-subset semantics plus fixed mandatory
check table compiled into the checker. The compiler, its emitters,
`nirqoba-tv-gen`, tests and all other bundle producers are untrusted and
outside the TCB; a bundle's `producer_kind` is reported as metadata and
`generator_trusted` is always `false`. The checker parses artifact bytes
independently (AST/TIR text, unlowered+lowered MLIR, LLVM IR, COFF/PE binary
structure) rather than trusting compiler-internal data structures.

The Phase 9 proof kernel is reused unchanged: TV does not fork or duplicate
proof serialization/checking, and `nirqoba-proof-check` remains independently
usable. `compiler/lib/NVE/TVGenerator.cpp` is an untrusted convenience
producer used by tests and tools. Design and limits:
`docs/nve/COMPILER_CORRECTNESS_DESIGN.md`; qualification:
`reports/nve-1.217-beta.md`. This is translation validation for the supported
subset, not a fully verified compiler; Windows x64 `RelWithDebInfo` remains
the only qualified platform, native Linux is deferred and Debug is unsupported
by design.

## Phase 11 concurrency, termination and advanced guarantees (`1.221-beta`)

Phase 11 adds three opt-in compile-time analyzers on top of the existing NVE
pipeline. None of them emits guards, IR attributes, metadata or runtime calls,
and unannotated code performs no Phase 11 analysis.

- `ConcurrencyVerifier` (`compiler/include/nirqoba/NVE/ConcurrencyVerifier.h`,
  `compiler/lib/NVE/ConcurrencyVerifier.cpp`) models `thread.spawn` closures
  and direct targets, `launch`/async state machines and `task_scope`
  contexts, pointer/shared aliases and ownership transfer across frames,
  modeled locks (mutex, rwlock, semaphore, condvar), atomics with validated
  memory orders, and interprocedural lock-order graphs checked against
  `@lock_order`.
- `ProgressVerifier` (`ProgressVerifier.h/.cpp`) attempts structural
  termination arguments for bounded loops and decreasing direct recursion,
  liveness obligations under documented timer/scheduler assumptions, and
  lower-bound timing checks against `@deadline`. It reuses Phase 8.4
  `@budget`/`@deadline`/`@lock_order` annotations and reports at the
  obligation location.
- `ConstantTimeVerifier` (`ConstantTimeVerifier.h/.cpp`) performs
  context-sensitive taint tracking from the Phase 8.2 secret classification API
  through branches, indexes, loop bounds, timing-sensitive sinks and direct
  calls.

Frontend support lives in `Ast.h` and `Parser.cpp` (`@concurrency`,
`@terminates`, `@liveness("prop")`, `@constant_time`), with diagnostics and
security-catalog entries in `Diagnostic.h`/`DiagnosticEngine.cpp`
(`NRQ3065`-`NRQ3067`, `NRQ4113`-`NRQ4115`).
`TypeChecker::run_static_verification` runs the three verifiers after
`ResourceGuaranteesVerifier`, honoring CLI > manifest > default policy and
skipping later stages once an earlier stage reports errors. Optional statistics
output is gated by the `NIRQOBA_CONCURRENCY_STATS`, `NIRQOBA_PROGRESS_STATS`
and `NIRQOBA_CONSTANT_TIME_STATS` environment variables. Design, semantics
and limits are in `docs/nve/ADVANCED_GUARANTEES_DESIGN.md` and
`docs/nve/SEMANTICS.md`; qualification evidence is in `reports/nve-1.221-beta.md`.

## Phase 12 FFI, dependencies and ecosystem trust (`1.226-beta`)

Phase 12 extends NVE across foreign-function interfaces and external
dependencies with a standalone trust kernel (`nirqoba_dep_trust_kernel`) and
compiler-integrated verifier (`FfiTrustVerifier`):

- `FfiTrust.h/.cpp` defines the five explicit trust levels
  (`independently_verified`, `contract_verified`, `runtime_enforced`,
  `explicitly_trusted`, `prohibited`), non-escalation transitions, external
  effect flags, ownership/pointer/alias/lifetime/release vocabularies, target
  ABI specs, and canonical percent-encoding helpers.
- `FfiContract.h/.cpp` defines the canonical LF-terminated
  `NVE-FFI-CONTRACT-V1` contract format, strict parser with constant-time
  SHA-256 footer verification, ABI compatibility checker, and ownership /
  aliasing / lifetime / callback validator.
- `DependencyMetadata.h/.cpp` defines the canonical `NVE-DEP-META-V1` metadata
  format binding exact dependency identity, version, content SHA-256/size,
  contract version, ABI triple, sorted unique contract references, evidence
  entries (refusing `verified_by_kernel=1` on `checksum`, `signature`, and
  `registry_claim`), sorted unique transitive pins, and transitive cache
  invalidation (`compute_invalidation_set`).
- `FfiTrustVerifier.h/.cpp` runs in `TypeChecker::run_static_verification`
  after `ConstantTimeVerifier` only when strict trust mode, metadata paths, or
  explicit overrides are configured (zero overhead for ordinary code).
- `nirqoba-dep-check` is a standalone CLI linked only to
  `nirqoba_dep_trust_kernel` and `nirqoba_proof_kernel` (no LLVM/MLIR or
  compiler internals).

Design: `docs/nve/FFI_TRUST_DESIGN.md`; qualification:
`reports/nve-1.226-beta.md`.

## Phase S11 security verification and assurance (`1.287-beta`)

S11 adds a deterministic assurance classification vocabulary and inventory over
the existing verification records (`NVE/Assurance.h`, `NVE/Assurance.cpp`),
explicit structural/classification invariant validation with error diagnostic
`NRQ3078` in the static and TIR verifiers, and per-function MLIR
`nirqoba.nve_obligations` comparison at the existing MLIR translation,
optimization and lowering boundaries. It adds no parallel verifier, no runtime
monitoring or instrumentation, no new runtime cost and no replacement for
S2-S10 runtime/platform guarantees. See
`docs/nve/SECURITY_ASSURANCE_ARCHITECTURE.md` and
`reports/nve-1.287-beta.md`.

## Phase S12 deep security hardening and boundary closure (`1.289-beta`)

S12 closes enforcement, lifecycle, concurrency and hostile-input gaps across
the existing compiler, NVE, runtime, platform, audit and supply-chain
boundaries. It adds no parallel verifier, runtime monitor, new security
framework, replacement crypto provider or language semantics change, and it
leaves S11 guarantee classifications unchanged. Driver evidence, scaffold and
staging outputs use exclusive no-follow creation and atomic replacement;
Windows children inherit only the standard handles through
`PROC_THREAD_ATTRIBUTE_HANDLE_LIST` with fail-closed setup; verification/TV
manifests and FFI/dependency metadata are validated for canonical form,
duplicates, embedded footers, truncating alignment and overflow-safe bounds
with bounded reads and complete AST coverage. Runtime/platform work serializes
file and token handles against close/free, guards SID pointers, contains
allocation failures, orders key rotation before revocation, rejects zero
nonces/session identifiers, requires absolute isolation roots and rejects
namespaces, bounds launch-root lists and environment-read races, and prevents
duplicate concurrent supervisor restarts. Audit keeps local tamper evidence
only (not independently anchored integrity) and remains evidence, not
enforcement. Qualification: Windows x64 `RelWithDebInfo` only; Linux/macOS
source mirrors are unqualified. See
`docs/nve/SECURITY_ASSURANCE_ARCHITECTURE.md` and
`reports/nve-1.289-beta.md`.
