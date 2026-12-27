# NVE Semantics (`1.189-beta`)

This document defines the syntax, typing, proof states, trust classification,
abstract evaluation rules and diagnostic contract of NVE verification with
contracts, invariants, rejection policies and the Phase 7 runtime enforcement
engine, plus the Phase 6 provenance and taint semantics introduced in
`1.178-beta` and the Phase 6.1 standard-library coverage closure in
`1.181-beta`. Phase 5 static semantics remain those of `1.171-beta`;
`1.175-beta` was a compiler-correctness maintenance update, `1.178-beta` adds
the compile-time provenance layer without changing Phase 5 rules, `1.181-beta`
connects additional real standard-library APIs without changing the algebra,
and `1.185-beta` adds explicit runtime/hybrid clause guards without changing
static-mode rules.

NVE static mode remains a **strict static verification** system. Static
contracts, invariants and rejection policies are checked at compile time and
are never emitted as runtime checks, runtime rejections or assumptions about
unverified conditions. Phase 7 adds `verify runtime` / `verify hybrid` and
`reject runtime` / `reject hybrid`: clauses statically proven emit no runtime
code; contradicted clauses still fail compilation; unresolved clauses are
enforced at their clause point by a mandatory `nrq_nve_guard` call that fails
closed with `NRQ3061`. Provenance analysis is likewise compile-time only: a
confirmed violation is a compile error (`NRQ3060`), never runtime taint
metadata or a runtime taint check. The runtime `provenance("label")` helper is
a deployment allow-list predicate, not dynamic taint tracking.

## 1. Surface syntax and placement

`verify` and `reject` are statements and contextual keywords. The forms
accepted in `1.185-beta` are:

```
verify-statement ::= "verify" ["runtime" | "hybrid"] "{" verify-clause+ "}"
verify-clause    ::= ("require" | "assert" | "ensure" | "invariant" | "reject")
                     expression ";"
reject-statement ::= "reject" ["runtime" | "hybrid"] "{" forbid-clause+ "}"
forbid-clause    ::= "forbid" expression ";"
```

Rules common to all clauses:

- At least one clause is required; an empty block is `NRQ2021`.
- Only `require`, `assert`, `ensure`, `invariant` and `reject` are accepted
  inside `verify`; a standalone `reject` block accepts only `forbid` clauses.
- Every clause condition must end with `;` (`NRQ2021`).
- `verify runtime { ... }` and `verify hybrid { ... }` accept `require`,
  `assert` and `reject` as clause-point guards. `ensure` and `invariant` in
  runtime/hybrid mode are rejected with `NRQ2022` (single diagnostic, no
  cascading parser errors).
- `reject runtime { forbid ...; }` and `reject hybrid { forbid ...; }` are
  standalone runtime-guard rejection blocks. Conditional `reject P if C` /
  `forbid P when C`, operation-form `reject x += 1 ...`, `reject runtime` or
  `reject hybrid` without a block, and `forbid` used as a verify clause are
  rejected with `NRQ2022`. Static conditionality is expressed with ordinary
  `if`/loop control flow around the clause.
- `assume` and any other clause keyword are rejected with `NRQ2022`; they are not
  accepted merely to parse them.
- `verify` and `reject` remain contextual keywords usable as ordinary
  identifiers elsewhere in a program.
- A `verify` or standalone `reject` block (static or runtime/hybrid) is not
  permitted in an `async` function (top-level or nested) or in a `comptime`
  function (`NRQ3049`).

Placement depends on the clause kind and on the block role:

- A `verify` block written directly in a function body has role
  *function body*. `require` and `assert` there are function-scope clauses.
  In runtime/hybrid mode they are clause-point guards, not entry assumptions or
  call-site contracts.
- `ensure` is only valid in a function-body static `verify` block. In a nested
  block, loop body, or runtime/hybrid block it reports `NRQ3049`/`NRQ2022`
  rather than being silently checked at the wrong point.
- `invariant` uses the block role to select its scope:
  - directly in a method body with a `self` receiver: an **object-state
    invariant**;
  - directly in a loop body: a **loop invariant**;
  - in a nested block: a **scoped invariant**.
  A function-body `invariant` in a function without `self` is rejected with
  `NRQ3049` (use a nested block for a scoped invariant).
- `require`/`assert` and `reject` clauses in a loop body or nested block are
  checked in that local scope; they are not function entry preconditions or
  exit postconditions. Standalone `reject { forbid ...; }` follows the same
  placement rules as local `require`/`assert`.

`old(...)` and `result` are restricted to the clauses where their meaning is
well defined:

- `old(expression)` is only valid in an `ensure` postcondition or an
  object-state `invariant`; elsewhere, including `reject`/`forbid`, it reports
  `NRQ3049`.
- `result` is likewise invalid in `reject`/`forbid` (`NRQ3049`).
- The operand of `old(...)` must be a trackable state path: a variable, a
  field access, or a fixed-array constant index rooted at a variable. Nested
  `old(old(...))` and `result` inside `old(...)` are rejected (`NRQ3049`).
- `result` is only valid in an `ensure` postcondition and only in a non-void
  function (`NRQ3049`).

Omitting `assume` is deliberate: no source construct can introduce a proof
fact. Preconditions are the only entry assumptions, and they are recorded with
trust classification `Assumed`, never as `Proven`.

## 2. Typing rules

- Each clause condition must have type `bool`; otherwise `NRQ3049` reports the
  offending keyword and condition type.
- Clauses are type-checked as part of the enclosing function before verification.
- `verify` blocks are checked in runtime function bodies only.
- `old(...)` preserves the type of its operand and `result` has the enclosing
  function's return type; conditions still have to be `bool`.
- In static mode, conditions are never evaluated at runtime, so expression
  side effects inside a condition (calls, writes) are not permitted to become
  proof facts: impure or unverified calls are classified `unsupported`.
- In runtime/hybrid mode, a runtime-enforced clause condition is evaluated
  exactly once at its clause point and passed to `nrq_nve_guard`; condition
  side effects are runtime effects, not static proof facts. Static analysis
  still classifies such clauses as `Unproven`/`Unsupported` unless the clause is
  independently proven, in which case the guard is eliminated and the
  condition is not evaluated at runtime.

## 3. Proof states and trust classification

Five proof states exist:

| State | Meaning | Diagnostic |
|---|---|---|
| `Proven` | Static analysis establishes the condition is true on every reachable path at this program point | None; compilation continues; no runtime guard |
| `Contradicted` | Static analysis establishes the condition is false on every reachable path at this program point | `NRQ3051` at compile time |
| `Unproven` | The condition may be true or false given the available facts | `NRQ3050` in static mode; becomes `RuntimeEnforced` in runtime/hybrid mode |
| `Unsupported` | The condition contains an expression, call or statement outside the supported verification subset, or comes from such a value | `NRQ3052` in static mode; becomes `RuntimeEnforced` in runtime/hybrid mode |
| `RuntimeEnforced` | Static analysis did not establish a runtime/hybrid clause, so lowering emitted a mandatory clause-point guard | None at compile time; `NRQ3061` at execution if the guard fails |

There is no `Unknown`, `Timeout` or `Warning` state. `RuntimeEnforced` is not a
static proof; only the original four states occur in static mode. Trust is
stored separately from proof state so an assumption can never look like a proof:

- `Verified`: established by the static engine, or depending only on verified
  obligations.
- `Assumed`: a function-entry precondition that the analysis cannot establish
  from the function's own body, or a proof that depends on such an assumption.
  Every non-method call site of that function must still discharge the
  precondition (see section 6); a caller that fails to do so is rejected.
- `External`: reserved for an external/unverified boundary; external calls are
  rejected in contract expressions rather than trusted.

A `require` that is `Contradicted` at its declaration point always fails with
`NRQ3051`. A top-level function precondition that is `Unproven` at entry is
recorded as `Unproven` with trust `Assumed` (rule `precondition_assumed`) and
the clause becomes an entry fact for the function body; it is not reported as a
proof and does not exempt callers. In particular, an uncalled function still
records the assumption in its verification table and manifest.

**Strictness law (static mode):** compilation succeeds only when every
reachable obligation that is not an assumed function-entry precondition is
`Proven`, and every call site discharges the callee's signalable preconditions.
A static `Reject` obligation has no assumed-entry exemption: its forbidden
predicate must be provably false. An `Unproven` or `Unsupported` obligation
never degrades into `Proven`; an `Unsupported` value is never treated as
satisfying a predicate, even under negation.

**Runtime/hybrid law:** a clause independent of static facts is still checked
by the static engine. `Proven` stays `Proven` and emits no guard; `Contradicted`
still fails compilation with `NRQ3051`; `Unproven` or `Unsupported` becomes
`RuntimeEnforced` and emits a mandatory guard. `RuntimeEnforced` is not a
proof of the condition; it records that execution will decide. A runtime
`require` at function scope is not recorded as an assumed entry precondition,
and runtime/hybrid clauses do not create call-site contracts or deferred
postconditions. After an accepted or guarded clause, the condition is treated
as a fact for subsequent static checks, allowing later clauses to be proven and
eliminated. A `RuntimeEnforced` rejection guard passes only when the forbidden
predicate evaluates false at its clause point.

Obligations on statically unreachable paths (for example after a proven false
branch guard, or after a function summary establishes an unreachable call) are
recorded with `reachable = false` and `state = Proven` (vacuously), preserving a
durable record of the clause. An assumed precondition on an unreachable path is
not silently turned into a verified proof.

## 4. Abstract values and contract state

The verifier tracks per-local-variable abstract state plus path-indexed state
for aggregate and object paths:

- **Integer range:** `Bottom` (no value), `Range([lo, hi])` or `Top` (any value
  of the declared integer type), parameterised by signedness and bit width
  (`int`, `int8`..`int64`, `uint8`..`uint64`, `uint`, etc.). Values are raw
  two's-complement bit patterns normalised to the width.
- **Boolean truth:** `True`, `False`, `Unknown`.
- **Nullability:** non-null, null, or unknown (conservative; `@Nullable`
  refinement is limited).
- **Fixed string literal length:** exact length for string literals; variable
  string or owned-array `.length` is unknown.
- **Unsupported marker:** a variable or path may carry an unsupported category
  and reason (`mutation_invalidated`, `unverified_call`,
  `unsupported_expression`, ...). Unsupported state flows through copies,
  assignments and merges.
- **State paths:** struct fields (`p.a`), `self` fields (`self.count`) and
  fixed-array constant indices (`arr[0]`) are tracked as paths under their root
  variable. Dynamic indices, pointer dereferences and mutable-reference aliases
  are not modelled as paths; contract expressions using them are `unsupported`.
- **Address-taken / aliasing invalidation:** taking an address of a local or a
  write through a pointer invalidates affected facts conservatively with
  category `mutation_invalidated`. A mutable reference that is not mutated is
  left untouched; field access or mutation through a mutable reference in a
  contract condition is `unsupported`.
- **Entry snapshot for `old(...)`:** at function entry the engine borrows the
  abstract `State` (a shallow snapshot of abstract ranges/truth values/state
  paths), not a copy of any runtime object. `old(expression)` reads that
  snapshot. This keeps `old()` cheap for large aggregates while still
  reflecting entry precondition assumptions. The snapshot is never written back
  to runtime state.
- **Reachability:** a path is reachable or unreachable (`Bottom` facts mean
  unreachable).

Global variables and function parameters start as unknown (`Top` integer, unknown
bool/nullability) unless constrained by a proven branch guard, earlier
obligation or an entry precondition/object invariant. Method `self` is tracked
through its state paths.

## 5. Expression evaluation rules

Integer arithmetic is exact only when no input value can wrap or divide by zero:

- `a + b`, `a - b`, `a * b`: if any representable input pair wraps/underflows
  the result type, the result range is `Top`, `wrapped = true`, and reason
  "integer arithmetic may wrap (overflow or underflow)". Otherwise the exact
  interval is returned. This applies to contract expressions as well as
  ordinary obligations; overflow in a contract fails with category `overflow`.
- `a / b`, `a % b`: if the divisor range contains zero, the result is unknown
  with `division_by_zero = true` and reason "divisor may be zero". Division of
  the signed minimum by `-1` is treated as wrapping/overflow.
- Unary `-x`: signed minimum negation is overflow; otherwise the negated range
  is exact. Unary `!` negates three-valued truth.
- Bitwise `&`, `|`, `^`, `~`: modelled when operands are exact constants;
  otherwise `Top`.
- Shifts `<<`, `>>`: exact only when the shift count is a constant strictly less
  than the operand bit width and the result does not overflow the modelled
  range; otherwise unsupported (`shift count is not less than the operand bit
  width`) or unknown.
- Casts `x as T`: widening (by source signedness) is exact; narrowing records
  whether truncation is possible. A narrowing cast of a non-singleton or
  out-of-range value yields an unknown/truncated result, so comparisons relying
  on the truncated value are typically `Unproven` (`insufficient_information`).
  Widening or exact constant casts are proven when the relation is exact.
- Comparisons (`==`, `!=`, `<`, `<=`, `>`, `>=`) compare interval bounds under the
  operand type's signedness and return `True`, `False` or `Unknown`. Type-mismatched
  comparisons are rejected earlier by Sema (`NRQ3015`).
- Boolean `&&`, `||`, `!`: three-valued; the verifier also uses boolean guards to
  refine variables (including negated conditions) and contract conditions.
- String literal `.length` yields the exact literal length. Variable `.length`
  for dynamic/owned arrays and strings yields unknown with explanation that
  `.length` is not a statically fixed array/string length.
- Struct field access (`p.a`, `self.count`) and fixed-array constant indexing
  (`arr[0]`) are evaluated over tracked state paths. Dynamic indexing, pointer
  dereference, memory access and mutable-reference field access in obligations
  are `unsupported` (`unsupported_expression`).
- Builtins and external calls are `unsupported` (`unverified_call`);
  `length(arr)` is unverified. `nullptr` is a null pointer value; pointer
  equality is analysed only with known null/non-null facts.
- Comptime function calls are rejected by Sema before verification (`NRQ3015`).
- `old(path)` evaluates `path` in the entry snapshot; `result` evaluates the
  returned expression of the current `return` path. `old()` does not duplicate
  side effects: side-effecting operands are not evaluated dynamically and are
  reported as unsupported when they cannot be modelled.

A condition evaluates to `Proven` when the expression truth is `True` under the
incoming state, `Contradicted` when it is `False`, and `Unproven` when it is
`Unknown`. If evaluation encounters an unsupported expression or a value marked
unsupported, the obligation is `Unsupported` with the preserved category.

## 6. Statement, contract and control-flow rules

- **Assignments and declarations:** evaluate the initializer/right-hand side;
  update or invalidate the variable/path state. Mutation is reflected in later
  obligations, postconditions and invariants; earlier proofs are not reused
  after a mutation. Mutating through a pointer invalidates address-taken locals
  (`mutation_invalidated`).
- **Branches:** analyse the condition in the current state; refine facts on the
  then-edge and the negated facts on the else-edge; analyse both branches and
  join states at the merge point. Integer ranges join by convex hull (widening to
  `Top` when bounds extend); unsupported state propagates through merges
  (identical category/reason kept, differing categories become generic
  `unsupported_expression` with a generic reason). A postcondition is checked
  over the merged state at the return point.
- **Loops:** the body is analysed conservatively. A loop with exact constant
  bounds and increments can converge to exact exit facts; otherwise mutation
  inside the loop widens values to unknown. The loop guard refines facts inside
  the body (`while (i < n)` gives `i < n` in the body) and `break` refines facts
  after the loop where the domain supports it.
- **Loop invariants:** an `invariant` directly in a loop body is assumed on
  entry to the body and must be proven at the declaration point, at the end of
  every body iteration (including `continue`), on every `break` path, and at
  loop exit. Failing base, preservation or break obligations report the
  invariant as not proven. An unproven loop invariant also makes the function's
  compositional summary unusable.
- **Scoped invariants:** an `invariant` in a nested block must be proven at its
  declaration point, at normal block exit, and on every abrupt exit (`break`,
  `return`, ...) that leaves an enclosing frame. A failure reports the invariant
  as not proven at block exit or on the abrupt exit.
- **Object-state invariants:** an `invariant` at method function scope requires
  a `self` receiver. It is assumed as the method's entry condition and must be
  proven at every successful return path of the method (including the implicit
  void fall-through). `old(...)` inside it denotes the method's entry state;
  bare state accesses denote the return state. A failure reports the invariant
  as not proven at a return path.
- **Rejection (`reject`/`forbid`):** `verify { reject P; }` and
  `reject { forbid P; }` assert that predicate `P` is **provably false** at the
  clause point. The proof state describes the rejection outcome, not truth of
  `P`: predicate proven false -> `Proven` (compilation continues, state is
  refined with `P=false`, zero runtime code); predicate proven true ->
  `Contradicted` with failure category `forbidden_state` (`NRQ3051`,
  compilation fails); unknown -> `Unproven` (`NRQ3050`); analyzer cannot model
  `P` (external/impure call, unsupported expression) -> `Unsupported`
  (`NRQ3052`) preserving the underlying category. Multi-clause reject blocks
  check every clause in order. A reject clause on an unreachable path is
  vacuously `Proven` with `reachable=false`. Accepted reject proofs that depend
  on assumed preconditions inherit trust `Assumed`. A callee summary containing
  reject clauses is usable only when every reject clause is `Proven`.
- **Preconditions (`require`):** at function scope a requirement is checked at
  its declaration point. `Contradicted` fails with `NRQ3051`. If it is
  `Unproven` at entry it becomes an assumed entry precondition (trust
  `Assumed`, category `assumed_precondition`, rule `precondition_assumed`),
  refines the function state and entry snapshot, and is not counted as a proof.
  It is an obligation for every call site. A requirement in a nested block or
  loop body is an ordinary local obligation and does not create a call
  contract.
- **Postconditions (`ensure`):** an `ensure` is deferred to the function driver
  and checked at the end of every applicable successful return path, with
  `result` bound to that path's returned expression and the current state
  reflecting all mutations on that path. Early and multiple returns are each
  checked; the aggregate obligation is proven only when every applicable
  return path proves it. A postcondition contradicted or unproven on any
  reachable return fails compilation. Failure/abort paths that do not return
  successfully are not postcondition return points. `old(...)` always reads the
  entry snapshot, so postconditions can compare entry and exit state.
- **Early returns:** a path that returns is excluded from the fall-through state,
  so facts after `if (n < 0) { return ...; }` include `n >= 0`.
- **Unreachable code:** once a branch condition is proven false, the branch body
  is unreachable; obligations inside are recorded vacuously as described above.
- **Unsupported statements:** statements outside the supported subset (I/O,
  panics, unsupported control constructs, etc.) invalidate affected facts with
  category `unsupported_statement`; obligations depending on them become
  `Unsupported`. If unsupported control flow prevents proving a contract
  condition, the contract fails closed; it is never treated as proven.
- **Function calls and compositional summaries:** a call to a pure scalar user
  function with a body is evaluated through a summary keyed by symbol and
  argument ranges. Summaries reject pointers/aggregates, external or missing
  bodies, comptime, print/I/O, panic, unsupported statements, and any contract
  or invariant that is not proven on every return path
  (`summary_unusable`). Summary results carry the callee's return range,
  established postconditions and entry facts, and failure reasons (for example
  `overflow`, `division_by_zero`); an internal failure in the callee propagates
  as an unproven proof with rule `function_summary`. Recursive calls are not
  summarised. An unverified call makes the result `Unsupported/unverified_call`.
- **Call-site precondition discharge:** for a direct call to a known user
  function, each function-scope `require` of the callee is evaluated at the call
  site with the callee parameter bindings (including aggregate by-value copies)
  and the caller's facts. A proven precondition produces a `call-site`
  obligation carrying the callee clause's `contract_id` and source location at
  the call expression. A contradicted/unproven preconditions fails in the
  caller (`NRQ3051`/`NRQ3050`). If the caller relies on its own assumed
  precondition, the call-site obligation is trust `Assumed`. A precondition
  that references a callee-local binding is an internal obligation at its
  declaration point and is not a call-site contract; it is never silently
  treated as an argument constraint.
- **Limits of call-site discharge:** method/receiver calls and indirect calls
  are not discharged at the call site; their callee preconditions remain
  recorded as `Assumed` in the callee. Callers cannot claim them as proofs.
  Repeated identical call-site obligations are deduplicated in a loop, and
  preconditions are cached per declaration while argument evaluation remains
  per call site.
- **Dependencies and summary cache:** obligations track earlier obligations that
  contributed facts; a proof depending on an assumed precondition is trust
  `Assumed`. Function summary caches are keyed by symbol and argument ranges,
  validated by definition/dependency fingerprints, invalidated when an
  implementation or contract changes, and recursively invalidated for dependent
  summaries. A stale or incomplete summary is never trusted.

## 7. Failure categories

Stable failure categories used in obligations and diagnostics include:

| Category | Meaning |
|---|---|
| `contradicted` | Valid analysis establishes the condition is false |
| `forbidden_state` | A `reject`/`forbid` predicate is proven true at the clause point (rejection contradicted) |
| `insufficient_information` | Available facts leave the condition unknown |
| `overflow` | Arithmetic may wrap/overflow/underflow for some input |
| `division_by_zero` | Divisor may be zero |
| `unverified_call` | Call to external/builtin/impure/unverifiable function |
| `unsupported_expression` | Expression outside the supported verification subset |
| `unsupported_statement` | Statement outside the supported verification subset |
| `mutation_invalidated` | A mutation or alias invalidated tracked state |
| `assumed_precondition` | Entry precondition recorded as unproven trust `Assumed` (not a failure diagnostic on its own) |
| `capability` | Runtime/hybrid clause condition calls `capability(...)` and fails |
| `policy` | Runtime/hybrid clause condition calls `policy(...)` and fails |
| `trust_boundary` | Runtime/hybrid clause condition calls `trust_boundary(...)` and fails |
| `provenance` | Runtime/hybrid clause condition calls `provenance(...)` and fails |
| `resource_limit` | Runtime guard budget or deadline exceeded (or clause uses a resource helper and fails) |
| `enforcement_error` | Runtime policy configuration is malformed; fail-closed guard failure |
| `runtime_guard` | Generic runtime/hybrid predicate failure (for example `assert`/`require`/`reject`) |

The `rule` field names the reasoning path that produced the state (for example
`range_analysis`, `abstract_interpretation`, `function_summary`,
`precondition_assumed`, `contract_call_site`, `unsupported_expression`,
`unreachable_path`, `runtime_guard`).

## 8. Diagnostics contract

Every failed obligation produces a structured diagnostic with:

- **Stable code:** `NRQ3050` unproven, `NRQ3051` contradicted, `NRQ3052`
  unsupported. Syntax/sema/integrity codes are `NRQ2021` (malformed verify
  syntax), `NRQ2022` (unsupported clause/mode combination such as runtime
  `ensure`/`invariant`, conditional or operation-form rejection, or `assume`),
  `NRQ3049` (invalid context, placement, `old()`/`result` use, or non-bool
  condition) and `NRQ3053` (pipeline integrity failure). Runtime guard failure
  uses `NRQ3061` (one deterministic stderr message and exit code 70).
- **Source location:** the condition expression location when available
  (falling back to the clause keyword location `require`/`assert`/`ensure`/
  `invariant`/`reject`/`forbid`), or the call expression location for call-site
  obligations, plus the original source expression text. Reject diagnostics
  name the obligation as `reject obligation '...'` and guidance directs the
  author to make the forbidden state impossible or adjust the policy.
- **Proof status and failure category** in the headline.
- **Help line:** proof status, failure category, rule, inferred values,
  explanation.
- **Suggestion:** actionable guidance (fix the specification/program for a
  contradiction, add a guard/earlier proven requirement for insufficient
  information, rewrite using supported expressions for unsupported cases).

A runtime guard failure prints one line of the form
`NVE runtime violation: code=NRQ3061 kind=<kind> condition="<text>"
location=<file>:<line>:<column> function=<name> context="<context>"
category=<category> obligation=<nve-id>` (with `detail="..."` for
configuration/resource failures). It includes the violated condition, source
location, obligation identity, failure category, function and control-flow
context, and includes no runtime operand values or secrets. The process exits
with code 70 and performs no user cleanup.

No diagnostic is emitted for proven obligations or for an assumed entry
precondition considered on its own (callers are still responsible for
discharging it). `RuntimeEnforced` obligations also emit no compile-time
diagnostic; they are enforced at execution. Compilation exits with a non-zero
status when any diagnostic error exists.

## 9. Non-evaluation and durability semantics

- TIR `VerifyObligation` is a bookkeeping operation only; it emits no runtime
  instructions. In static mode, verification conditions, `old()` snapshots,
  contract checks and rejection policies have no runtime evaluation semantics;
  accepted static reject clauses add no runtime code. In runtime/hybrid mode,
  only `RuntimeEnforced` clauses emit executable code: the clause condition is
  evaluated once and passed to `nrq_nve_guard` at the clause point. Statically
  proven runtime/hybrid clauses still emit no executable code.
- Each obligation records its `proof_state` (including `runtime_enforced`),
  `contract_id` (stable clause identity), `contract_scope` (`function`,
  `scoped`, `loop`, `object`, `call-site`) and trust classification
  (`Verified`, `Assumed`, `External`) in the function's durable verification
  table, in TIR markers, MLIR
  `nirqoba.nve_obligations`/`nirqoba.nve_manifest` attributes and LLVM named
  metadata `nirqoba.nve`. Call-site obligations share the callee clause's
  `contract_id` so both sides of a contract remain traceable through every
  compiler stage.
- The canonical manifest (`NVE-MANIFEST-V4`) is compared at six pipeline points;
  any mismatch is `NRQ3053`. Thus obligations, including contracts, invariants,
  entry assumptions, runtime-enforced guards and call-site discharges, cannot be
  silently dropped or weakened by TIR lowering, MLIR passes, LLVM optimization,
  LTO or build mode.
- Runtime guard calls are not bookkeeping: `nrq_nve_guard` is marked
  side-effecting and non-`willreturn` (and metadata arguments non-capturing), so
  LLVM optimization/LTO cannot delete, hoist, duplicate or replace it with a
  constant. The evaluated predicate is an argument to that call, so a
  side-effecting condition is evaluated once and its result is consumed.
- Unreachable verify clauses are still recorded as vacuous `Proven`
  obligations (`reachable=false`). Lowering emits their metadata-only
  `VerifyObligation` markers before the block terminator even when the source
  statements follow `return`, `break` or `continue`; no runtime instructions
  are emitted and the obligation remains visible to the TIR table/marker check
  (`1.175-beta`, covered by `nve_verify_unreachable_clauses` at default and
  `-O2`). A marker disappearing in this situation is an internal `NRQ3053`
  integrity error, never a semantic "unproven" result.
- Programs without obligations carry the canonical empty manifest and compile
  normally; contract processing is skipped when a function has no clauses.

## 10. Rejection engine boundary (`1.171-beta`, maintained through `1.185-beta`)

Phase 5 static rejection remains a strict negative-proof engine; Phase 7 adds
clause-point runtime guards for explicit runtime/hybrid rejection blocks:

- Static accepted forms are `verify { reject <bool-expr>; }` and standalone
  `reject { forbid <bool-expr>; ... }`. Runtime/hybrid forms are
  `verify runtime|hybrid { reject <bool-expr>; }` and
  `reject runtime|hybrid { forbid <bool-expr>; ... }`. Conditions must be
  `bool`.
- Static semantics are negative proofs: `P` must be provably false. A true
  forbidden predicate is a compile-time contradiction (`NRQ3051`, category
  `forbidden_state`); unknown or unsupported predicates fail closed with
  `NRQ3050`/`NRQ3052`. There is no warning-only static rejection.
- Runtime/hybrid rejection uses the same static proof attempt. If proven false
  no guard is emitted; if proven true compilation fails `NRQ3051`; if unknown or
  unsupported it becomes `RuntimeEnforced` and lowering passes the negated
  predicate to `nrq_nve_guard`, so execution fails closed with `NRQ3061`
  (category `runtime_guard` unless a runtime helper category applies) when the
  forbidden predicate is true at the clause point. A runtime rejection is a
  predicate at that point, not an atomic operation transaction.
- Reject clauses participate in ordinary branch refinement, early returns,
  loops, mutation tracking, aliasing invalidation, contracts, summaries and
  trust propagation exactly like local obligations. They are never added to the
  top-level assumed-precondition facts and cannot be assumed; runtime
  rejection does not create a static entry assumption.
- Conditional (`if`/`when`), operation-form rejection policies, `forbid`
  inside `verify`, and `assume` remain explicitly unsupported (`NRQ2022`).
  Conditionality is expressed with ordinary control flow around a block.
- Rejection records use obligation kind `reject` and proof state
  `RuntimeEnforced` when applicable in `NVE-MANIFEST-V4` and survive
  TIR/MLIR/LLVM integrity checks unchanged.

## 11. Provenance and taint semantics (Phase 6, `1.178-beta`; Phase 6.1, `1.181-beta`)

Phase 6 is a **compile-time taint/provenance analysis**, not runtime taint
tracking. It runs after static verification on a fully typed AST and reports
confirmed unsafe source-to-sink flows as `NRQ3060`. It does not alter
contract proof states, reject clauses, verification tables, `NVE-MANIFEST-V4`
or lowering; no value carries runtime provenance metadata and no taint
propagation, check or allocation is inserted. Phase 7's runtime
`provenance("label")` helper is a separate deployment allow-list predicate
checked against `NIRQOBA_NVE_PROVENANCE`; it does not track data flow and must
not be confused with this compile-time analysis.

### 11.1 Origins and contexts

Origins are a bitmask (not mutually exclusive; joins union them):

| Origin | Meaning in the reviewed catalog |
|---|---|
| `Constant` | Compile-time constants, literals and trusted reviewed platform results |
| `UserInput` | `input` |
| `NetworkInput` | HTTP response/stream/download results and network read/receive/peer/address results |
| `FilesystemInput` | `fs.read_text`, `fs.read_bytes`, `fs.list_dir`, `fs.walk`, `fs.read_dir`, `fs.File_read_chunk` |
| `DatabaseResult` | `sqlite.Statement_col_*` query results |
| `Environment` | `env.args`, `env.entries`, `env.var` |
| `ExternalLibrary` | Reserved/diagnostic origin for unmodeled external-library influence |
| `Ffi` | Returns, out-parameters and pointer writes of extern/FFI calls |
| `Secret` | Environment variable names recognized as secret-like (`*secret*`, `*token*`, `*password*`, `*key*`, etc.) |
| `SerializedData` | `json.parse`, `json.parse_with_depth`, `json.parse_file`, TOML parse/load, archive readers/listings, compression inflate/gzip decompress, SPIR-V/shader-file parsing |
| `ProcessOutput` | `process.Command_run`, process output/stream read results and GPU shader compilation results |
| `Unknown` | Unknown/unmodeled indirect or external influence, missing summaries or unanalyzable values |

Contexts are also a bitmask (16 contexts). Each context has an independent
sanitization requirement: `SqlSyntax`, `SqlIdentifier`, `SqlValue`,
`HtmlText`, `HtmlAttribute`, `JavaScript`, `ShellArgument`, `ProcessProgram`,
`FilesystemPath`, `NetworkDestination`, `NetworkQuery`, `NetworkPath`,
`Deserialization`, `DynamicCode`, `AuthBoundary` and `MemoryIndex`.
`NetworkDestination` covers a complete URL, host, scheme or port;
`NetworkPath` covers one path component; `NetworkQuery` covers one query
name/value. Safety is never shared between contexts: escaping for HTML text
does not make a value safe for a filesystem path, shell argument, SQL syntax,
network path, network query or memory index.

### 11.2 Value semantics and joins

The abstract value is a `Provenance` record:

- A **constant** is safe (unconditional requirement) in every context and has
  trust `Always`.
- A **source** has its origin bits set, no parameter dependency, trust
  `Impossible`, and an unsatisfiable requirement in every context. A value is
  `sensitive` when it comes from secret, database, user or network input.
- A **parameter** at position `i` has origin dependency bit `i`, trust
  `Params`, and requirement `safe_from(i)` in every context. For an
  aggregate/pointer parameter the pointee slot is bound to the corresponding
  pointee parameter mask, so writes through a formal pointer affect the
  caller's argument.
- **Concatenation** (string concatenation, `string.join`, `path.join`,
  variants, containers) unions origins and parameter dependencies and
  conjoins trust and requirements, preserving all input facts and adding no
  extra trust requirement.
- **Transforms** (string/path/URL helpers, conversions, indexing commits,
  unmodeled library calls) preserve origins, dependencies and trust, but
  require the input to be trusted for the target context: each per-context
  requirement becomes `trust_to_req(input.trust)` and field/target detail is
  cleared for the result. A transform therefore invalidates earlier sanitizer
  guarantees unless the input was already trusted; applying
  `string.replace` after `sanitize.path_segment` loses the filesystem-path
  guarantee.
- **Sanitization** sets the target context's requirement to unconditional,
  carries `trust_to_req(input.trust)` for every other context, and preserves
  origins, dependencies and trust. Thus `sanitize.path_segment(x)` is safe
  for `FilesystemPath` on every path, remains unsafe in every other context
  unless `x` was trusted, and does not turn `x` into a trusted value.
- **Join** (branch/merge, `attempt` fallback, loop fixed point, call
  alternatives) unions origins, parameter dependencies and alias targets;
  conjoins requirements and trust; and merges traces and field maps. A value
  is safe in a context only when every reaching path is safe. A closure /
  function-reference mismatch across a join degrades to `Unknown` with an
  unsatisfiable requirement.

### 11.3 Propagation and control flow

- **Variables, fields, containers and builders:** slots are deterministic per
  declaration. Assignments replace facts; field paths and aggregate fields are
  tracked where the AST exposes them. List `push/insert/extend/set` and string
  builder append/push operations add provenance to the container; reads and
  `at/get/pop` return the joined element provenance. `list_clear` resets.
- **References and aliases:** address-of and pointer assignment record
  concrete target slots; writes through pointers update every possible target
  and pointer-derived reads join target facts. Unknown targets conservatively
  affect reachable facts without erasing earlier origins.
- **Closures and captured state:** closures retain capture bindings; by-cell
  captures read/write the original slot, by-value captures read their snapshot.
  Calling a closure joins capture field values with the current environment,
  closure summaries computed before shape registration are refreshed, and a
  closure value escaping in a return/container keeps its captured provenance.
- **Interprocedural calls, modules and packages:** user functions are analyzed
  and summarized per declaration; summaries include return provenance,
  formal parameter write effects and formal sink obligations. Call sites
  instantiate requirements with actual argument provenance and apply write
  effects to actual lvalue/target slots. Cross-module/cross-package calls use
  the same resolved symbols and summaries. Catalog entries apply only to
  library declarations; a user function with the same name wins and is
  analyzed from its body.
- **Missing/unsupported summaries:** externals, body-less declarations,
  generic templates and library/generated functions receive conservative
  summaries; unmodeled indirect calls return `Unknown` and require all inputs
  to be safe; FFI calls return `Ffi | Unknown` and write `Ffi | Unknown`
  into out-parameters and pointer arguments. Missing knowledge never erases
  origins.
- **Recursion:** recursive calls use a conservative summary that is not
  cached, so a recursive caller cannot rely on a stale in-progress summary.
- **Branches, loops, early returns, goto:** branches and `attempt` fallback
  join all reachable outcomes; early returns merge into function exit.
  Loops iterate a muted fixed point (cap 24 rounds) so facts grow to a stable
  conservative state, then a final unmuted pass reports sink obligations
  once. `goto` leaves the enclosing flow in a conservative join.
  `defer` expressions execute at scope exit in reverse declaration order, and
  all reachable `attempt` handler arms (inline or grouped) join with the
  success/fallback states; the implicit error binding is available in inline
  arms.
- **Memory indexing:** indexing a string/array with an untrusted index checks
  the `MemoryIndex` context at the index expression, while the element value
  itself keeps the container's provenance.

### 11.4 Sanitization and non-sanitizers

Reviewed sanitizers are the eight functions in `lib/std/sanitize.nrqba`, each
mapped to exactly one context:

| Function | Context | Contract (summary) |
|---|---|---|
| `sanitize.html_text` | `HtmlText` | Escapes `& < > " ' NUL` to named/numeric HTML references; other bytes copied |
| `sanitize.html_attribute` | `HtmlAttribute` | HTML text escaping plus backtick/equal and whitespace escaping for quoted attributes |
| `sanitize.js_string` | `JavaScript` | Emits only unreserved ASCII `[A-Za-z0-9_.-]`; every other byte as `\xHH` (also escapes `< > &`) |
| `sanitize.sql_identifier` | `SqlIdentifier` | Double-quotes a complete SQL identifier token, doubles embedded quotes, drops NUL |
| `sanitize.path_segment` | `FilesystemPath` | Percent-encodes every byte except `[A-Za-z0-9_-]`; single relative segment with no separator/traversal |
| `sanitize.shell_argument` | `ShellArgument` | Single-quotes a POSIX shell word, replacing embedded `'` with `'\''`, dropping NUL |
| `sanitize.url_query_value` | `NetworkQuery` | Percent-encodes every byte except ASCII alphanumerics and `- _ . ~`; one query name/value, encoding `& = ? # % +` and whitespace |
| `sanitize.url_path_segment` | `NetworkPath` | Percent-encodes every byte except ASCII alphanumerics and `_ -`; one path segment, encoding separators, `%`, `.` and whitespace |

Only these reviewed names convey sanitization guarantees. Validation,
normalization, escaping for a different context, encoding, general string
transforms (`string.replace`, `to_upper`, `path.normalize`, URL helpers)
and arbitrary user-written functions are **not** sanitizers. A user function
that merely returns its argument is a pass-through transform and preserves
the input's untrusted requirements, never its caller's expectation of safety.
Sanitization requirements are context-specific: using an HTML sanitizer
before a filesystem sink is rejected as missing the filesystem-path guarantee.
Residual risk remains if a sink's API semantics differ from the reviewed
contract; the contracts are explicit and fixture-tested.

### 11.5 Sink checking and SQL protection

A sink check evaluates each context alternative in the sink's mask. If any
alternative has an unconditional requirement, the sink is safe. For remaining
alternatives:

- An **unsatisfiable** requirement (concrete untrusted value) is reported
  immediately at the sink location and fails compilation with `NRQ3060`.
- A **formal** (parameter-dependent) requirement is recorded as a
  `SinkObligation` in the current function summary; at call sites it is
  instantiated with actual arguments, reported when it becomes concrete and
  otherwise propagated. A root function with no callers that still has an
  unresolved parameter obligation reports the input as `"untrusted input"`.
  Functions marked as library/generated, externals, generic templates and
  declarations without bodies are not analyzed as roots.

SQL protection uses existing SQLite APIs only:

- `sqlite.Database_exec` and `sqlite.Database_prepare` take a SQL text
  argument that is a sink for `SqlSyntax | SqlIdentifier`. A value is safe if
  it is a constant, an unrelated trusted value, or an expression that has the
  exact required guarantee; any externally influenced executable SQL syntax
  (including concatenation of input with query fragments) fails.
- Prepared parameter binding (`sqlite.Statement_bind_text`,
  `bind_int`, `bind_int32`, `bind_int64`, `bind_double`, `bind_blob`,
  `bind_null`, `bind_text_copy`, `bind_bool`) is a constant/safe API and
  does not treat the bound value as SQL. Legitimate external data passed as a
  bound value is accepted.
- `sanitize.sql_identifier` satisfies `SqlIdentifier` for reviewed
  identifier positions (for example after a trusted prefix in
  `CREATE TABLE`/`SELECT ... FROM`), while it does not make a value safe as
  arbitrary SQL syntax (`SqlSyntax`) or in other contexts.
- No new database driver or runtime engine is introduced; the protection is
  the existing API catalog plus static provenance checks.

Other catalog sink families include: filesystem paths for `fs.*` file
operations, archive/compression/hash/GPU file APIs, `sqlite.Database_open`,
`http.download_to_file`, `http.upload_file` and JSON/TOML file parsers;
process program for `process.Command_new` only (argv arguments are ordinary
data passed directly without a shell); network destinations (host and port)
for HTTP `get`/`post_text`/`request_create`/`send`/`open`/`upload_file`,
TLS `connect*`, TCP/UDP connect/bind/send-to and `net.resolve*`; network path
and query components separately for `url.from_parts`; dynamic code for
`gpu_shader.compile_glsl_file` and `compile_glsl_to_module`; memory indices for
string/array indexing; and SQL contexts above. Pointer/borrow sink arguments
join the pointee and target-storage provenance, so mutating `request.target`
before `http.send(&request)` is rejected. `http.Request.add_query` is an
explicit safe encoding boundary because it percent-encodes both name and
value; `url.percent_encode*`, `url.parse*`/`format` and
`text_codec.sanitize_utf8`/`valid_utf8` remain transforms, not sanitizers.

JSON/TOML/archive/compression decoders are untrusted `SerializedData` sources:
parsing succeeds but grants no trust. `Context::Deserialization` has no
executable-object deserialization API in the library; object-to-code
serialization is prevented by tracking the decoded data (and GPU compile
input) through the relevant path/dynamic-code/process sinks. No HTML/JS
rendering API and no authentication/credential/permission API exists in the
standard library, so those contexts have no invented standard-library sinks;
they remain available for FFI boundaries and future APIs. TLS custom-CA trust
configuration is not modeled as an authentication boundary.

### 11.6 Diagnostics and summary reuse

A confirmed violation is one `NRQ3060` error formatted as:

```
provenance violation: <sources> source reaches sink '<sink>' through <trace> without a <context> sanitizer (missing <context> sanitizer guarantee)
```

`<sources>` names the origin(s); `<trace>` is the transformation chain from
source to sink (for example `input + sanitize.path_segment + call 'string.replace'`);
multiple failing contexts are joined with `" or "` in the missing-guarantee
clause. Diagnostics are deduplicated by file, offset, line, column, sink and
context so loop fixed-point and repeated branches do not duplicate reports.

Summaries are reused across call sites within a compilation unit through a
per-declaration cache with hit accounting; a summary is only instantiated at
its call sites and never silently converted into unconditional safety for a
different argument. Violations reported during muted loop iterations are
deferred to the final pass, while summaries carry the same formal obligations
as non-loop code.

## 12. Runtime enforcement semantics (Phase 7, `1.185-beta`)

### 12.1 Modes, lowering and static elimination

- `verify runtime` / `verify hybrid` accept `require`, `assert` and `reject`;
  `reject runtime` / `reject hybrid` accept `forbid`. `ensure` and `invariant`
  remain static-only (`NRQ2022`). Runtime/hybrid clauses are clause-point
  predicates, not call-site contracts, deferred postconditions or assumed entry
  preconditions.
- The static engine still evaluates each runtime/hybrid clause. `Proven` emits
  no guard in both modes (static elimination); `Contradicted` fails compilation
  with `NRQ3051`; `Unproven`/`Unsupported` becomes `RuntimeEnforced` and gets a
  mandatory guard. A guard condition is treated as a fact after its clause, so
  later clauses may be proven and eliminated.
- For each `RuntimeEnforced` clause, TIR lowering evaluates the condition
  expression exactly once, negates it for `reject`/`forbid`, and calls
  `nrq_nve_guard(passed, metadata, obligation_id, predicate_category)` at the
  clause point. `passed` is non-zero when the clause holds (`require`/`assert`:
  condition true; `reject`/`forbid`: forbidden predicate false).
- `metadata` contains static fields `kind`, `condition` (original source text),
  `location`, `function` and control-flow `context`; `obligation_id` is the
  stable `nve-...` identity from the verification table and manifest. The guard
  runtime appends `category`, `obligation` and, for configuration/resource
  failures, `detail`. No runtime operand values or secrets are included; long
  or unsafe metadata characters are sanitized/bounded at lowering.
- A guard call is a side-effecting call with `OtherReadWriteArgRead` memory
  effects, `nounwind`, no `willreturn`, and `nocapture` on metadata/id/category
  arguments. Optimization and LTO cannot delete, duplicate, hoist or reorder it
  across observable effects, or replace the dynamic guard with a constant even
  when the predicate folds. A side-effecting condition is evaluated once because
  its result is consumed by the guard.

### 12.2 Runtime policy snapshot and named checks

The runtime reads configuration once on the first NVE runtime call under
`std::call_once` and treats it as immutable for the process lifetime; later
environment mutation cannot loosen or bypass the snapshot.

| Variable | Meaning | Missing/invalid behavior |
|---|---|---|
| `NIRQOBA_NVE_CAPABILITIES` | Comma-separated allowed capability names | Missing list is empty; named checks deny |
| `NIRQOBA_NVE_POLICIES` | Comma-separated enabled policy names | Missing list is empty; named checks deny |
| `NIRQOBA_NVE_TRUST_BOUNDARIES` | Comma-separated permitted crossed boundaries | Missing list is empty; named checks deny |
| `NIRQOBA_NVE_PROVENANCE` | Comma-separated accepted provenance labels | Missing list is empty; named checks deny; allow-list only, not taint tracking |
| `NIRQOBA_NVE_MAX_GUARDS` | Non-negative integer guard-call budget | Missing means no budget; malformed/empty latches `enforcement_error` |
| `NIRQOBA_NVE_DEADLINE_MS` | Non-negative integer deadline from first NVE call | Missing means no deadline; malformed/empty latches `enforcement_error` |

List entries are trimmed and matched exactly (no prefix, suffix or substring
matching); empty names and missing entries deny. The standard-library module
`lib/std/nve.nrqba` exposes `capability(name)`, `policy(name)`,
`trust_boundary(name)`, `provenance(name)`, `deadline_ok()`, `guard_budget_ok()`,
`remaining_guards()` and `remaining_ms()` over the same runtime ABI. With no
limit, `deadline_ok()`/`guard_budget_ok()` return true and the remaining
helpers return `-1`; when exhausted or configuration is invalid they return
false/`0`. Runtime policy calls are side-effecting from static analysis's view,
so guards over them remain dynamic unless the compiler proves the full clause.

### 12.3 Guard evaluation order, resources and failure

1. Load/initialize the immutable snapshot; any latched configuration error
   fails the guard with category `enforcement_error`.
2. Increment the process-wide atomic guard counter and check
   `NIRQOBA_NVE_MAX_GUARDS`; exceeding it fails with `resource_limit`. The
   budget counts every guard call, including failing guard calls, and does not
   count statically eliminated clauses or helper calls.
3. Check the monotonic deadline started at the first NVE runtime call; elapsed
   time greater than or equal to `NIRQOBA_NVE_DEADLINE_MS` fails with
   `resource_limit`. `DEADLINE_MS=0` therefore fails every guard as expired.
4. If `passed == 0`, fail with `predicate_category` (for example `capability`,
   `policy`, `trust_boundary`, `provenance`, `resource_limit` or
   `runtime_guard`).

Configuration and resource failures override the predicate's failure category
while preserving the clause kind, condition, source location, function and
context. Failure writes the deterministic `NRQ3061` diagnostic described in
section 8 and terminates through `nrq_runtime_fatal` with exit code 70. No
user cleanup or `Drop` runs; deterministic process termination leaves reclamation
to the operating system. Guard state and the immutable policy snapshot do not
race under concurrent guard calls because the counter is atomic and the
snapshot is read once.

### 12.4 Boundary and limitations

- A runtime guard checks a predicate at its clause point; it is not an atomic
  operation transaction. A value checked by a guard may change before a later
  operation uses it (a check-use race between threads or an interrupt/reentrant
  effect). Operation-form rejection remains rejected rather than approximated.
- Runtime `provenance("label")` is a deployment allow-list predicate configured
  by `NIRQOBA_NVE_PROVENANCE`; it is not dynamic taint tracking and does not
  replace Phase 6 compile-time provenance. Runtime guards do not add provenance
  metadata to values.
- Runtime/hybrid `ensure`/`invariant`, `assume`, conditional/operation-form
  rejection, runtime taint tracking, proof certificates and Phase 8 secret,
  capability-effect or `budget`/`deadline`/`tmr<T>` integration remain
  absent; Phase 8.1 adds only the memory-safety integration described in
  section 13. Section 9 and the threat model document durability and
  fail-closed limits; no universal memory-safety, erasure, termination or
  liveness claim is made.

## 13. Memory safety semantics (Phase 8.1, `1.189-beta`)

Phase 8.1 extends the verification pipeline with an intraprocedural,
flow-sensitive memory-safety analysis over functions that already carry an NVE
verification record. It reuses HMMM/CDMM ownership families and Sema's
borrow/lifetime facts; it does not add a competing ownership model. The full
rule tables, abstract state and integration points are in
`docs/nve/MEMORY_SAFETY_INTEGRATION.md`.

### 13.1 Obligations

| Kind | Proven when | Contradicted when | Unproven when | Unsupported when |
|---|---|---|---|---|
| `MemoryNullability` | pointer is non-null on this path | pointer is definitely null | pointer may be null; runtime-eligible in runtime/hybrid mode | not applicable |
| `MemoryBounds` | constant index within known bound | constant index outside known bound | unknown index or unknown capacity; runtime-eligible only with known `static_bound >= 0` | not applicable |
| `MemoryLifetime` | target object is live at the access; returned pointer outlives frame or is promoted | target is dead/out of scope; escaping borrow/raw pointer | no tracked origin or unknown liveness | pointer-capturing closure |
| `MemoryOwnership` | move/borrow transfer is valid | use after move or invalid ownership transfer | unverified ownership source | pointer argument to external/unverified or indirect call; unsupported memory statement |
| `MemoryAliasing` | new address has no other live pointer alias | another live non-moved pointer aliases the same place | unknown aliasing from havoced external calls stays unproven/rejected | not applicable |
| `MemoryInitialization` | tracked field is initialized before read | tracked field read while uninitialized | not tracked -> no claim | not applicable |
| `MemoryDeallocation` | release matches family and live object | double release, family mismatch, release of borrow/stack local | unknown pointer origin/family | not applicable |
| `MemoryPermission` | write goes to mutable storage | write to read-only borrow or immutable binding | write permission unknown | not applicable |

Memory obligations have `contract_scope = "memory"`, `trust = Verified`, stable
`contract_id` `nve-<fnv1a64>`, and optional `static_bound` (`-1` = unknown).
Failure categories are `null_dereference`, `out_of_bounds`,
`use_after_free`, `lifetime_unknown`, `unverified_call`,
`aliasing_violation`, `uninitialized_read`, `double_free`,
`release_family_mismatch`, `release_of_borrow`, `release_of_stack_local`,
`write_to_readonly` and `permission_unknown` (plus related ownership
categories). Diagnostics are `NRQ3051` (contradicted), `NRQ3050` (unproven)
and `NRQ3052` (unsupported).

### 13.2 Proof-state and runtime rule

Unknown aliasing, unknown lifetime, unknown bounds and unknown permissions are
never treated as safe. `Unsupported` is a rejection. Only two cases become
`RuntimeEnforced`, and only when the function has a `verify runtime` or
`verify hybrid` block (or a non-static `VerifyStmt`): unproven
`MemoryNullability`, and unproven `MemoryBounds` with `static_bound >= 0`.
All other unproven/contradicted/unsupported memory obligations fail
compilation. A runtime-enforced obligation carries rule `runtime_guard` and
failure category `null_dereference` or `out_of_bounds`; it is not a proof.

At each protected dereference, index or pointer-member operation, TIR lowering
emits the obligation markers and, for `RuntimeEnforced`, a
`nve.runtime_guard` call bound to the same lowered operands:
`pointer != null` for nullability, or `index >= 0 && index < static_bound` for
bounds. The condition is evaluated once with the operation's own values; no
side-effecting expression is evaluated twice. Failure uses the Phase 7
`nrq_nve_guard` ABI, deterministic `NRQ3061` diagnostic, exit code 70 and no
cleanup. A function is never silently compiled with an unbound runtime-enforced
memory obligation. Static `verify` mode rejects even these cases with
`NRQ3050`.

### 13.3 Scope and interaction with earlier checks

- Sema's tracked-binding, borrow-flow and lifetime checks run before NVE and
  reject simple nullable dereference, use-after-move, use-after-free, double
  free, uninitialized field reads, local-address returns and constant
  fixed-array out-of-range indices. The memory verifier is an additional
  obligation layer for the NVE-enabled subset; when Sema reports an error the
  memory verifier does not run, so diagnostics are never masked.
- External or unverified calls with pointer-like arguments are `Unsupported`
  (`unverified_call`); verified-call return-borrow summaries propagate origin,
  alias, capacity and nullability. Unknown indirect calls with pointer
  arguments are `Unsupported`.
- Unsupported constructs for memory analysis (destructuring, `switch`,
  `match`, `goto`, `fallback`, `resolve`, `task_scope`, stream loops,
  `timeout`, pointer-capturing closures) are rejected as `Unsupported` when
  they carry memory operations; they are never approximated as safe.
- `NIRQOBA_MEMORY_STATS=1` prints `NVE-MEMORY-STATS functions=... obligations=...
  runtime_enforced=... elapsed_ms=...` to stderr for diagnostics and
  benchmarks.
- No claim is made for concurrency races, type punning, DMA/device memory,
  inline assembly, universal erasure, termination or liveness. Secrets,
  capabilities and full resource lifetimes remain outside Phase 8.1.

