# NVE Semantics (`1.197-beta`)

This document defines the syntax, typing, proof states, trust classification,
abstract evaluation rules and diagnostic contract of NVE verification with
contracts, invariants, rejection policies and the Phase 7 runtime enforcement
engine, plus the Phase 6 provenance and taint semantics introduced in
`1.178-beta` and the Phase 6.1 standard-library coverage closure in
`1.181-beta`. Phase 5 static semantics remain those of `1.171-beta`;
`1.175-beta` was a compiler-correctness maintenance update, `1.178-beta` adds
the compile-time provenance layer without changing Phase 5 rules, `1.181-beta`
connects additional real standard-library APIs without changing the algebra,
`1.185-beta` adds explicit runtime/hybrid clause guards without changing
static-mode rules, `1.189-beta` adds Phase 8.1 intraprocedural
memory-safety verification over NVE-enabled functions (section 13), and
`1.193-beta` adds compiler-only opt-in policy, security advisories and the
fixed non-fatal runtime rejection event (section 14), `1.195-beta` adds
presentation-only `--ignore-warnings` suppression, and `1.197-beta` adds
Phase 8.2 compile-time secret classification, disclosure checking and
`secret.require_public` guarantees (section 15) without changing prior static,
provenance or clause-guard rules.

NVE static mode remains a **strict static verification** system. Static
contracts, invariants and rejection policies are checked at compile time and
are never emitted as runtime checks, runtime rejections or assumptions about
unverified conditions. Phase 7 adds `verify runtime` / `verify hybrid` and
`reject runtime` / `reject hybrid`: clauses statically proven emit no runtime
code; contradicted clauses still fail compilation; unresolved `require`/
`assert` clauses are enforced at their clause point by a mandatory
`nrq_nve_guard` call that fails closed with `NRQ3061`, while unresolved
`reject`/`forbid` clauses call the non-fatal `nrq_nve_reject_guard`, emit only
the fixed `NRQ_NVE: Operation rejected.` event and return safely (section 14).
Provenance analysis is likewise compile-time only: under the default
`advisory` policy a confirmed modeled flow is a `NRQ4100`-`NRQ4110` security
warning and compilation continues; under `--nve-policy=enforce` it is a
compile error (`NRQ3060`), never runtime taint metadata or a runtime taint
check. An explicit `secret.require_public` guarantee fails with `NRQ3062` when
the value remains secret-classified, independently of policy and warning
display filters. The runtime `provenance("label")` helper is a deployment allow-list
predicate, not dynamic taint tracking.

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
| `RuntimeEnforced` | Static analysis did not establish a runtime/hybrid clause, so lowering emitted a mandatory clause-point guard | None at compile time; `require`/`assert` fail at execution with `NRQ3061`; explicit `reject`/`forbid` emits the fixed `NRQ_NVE: Operation rejected.` event and returns safely without terminating |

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
eliminated. A `RuntimeEnforced` rejection guard checks the negated predicate:
when the forbidden predicate evaluates false at its clause point the allowed
path continues; when it evaluates true the guard emits only the fixed
rejection event and branches to a safe return that ends borrows, runs deferred
cleanups and returns zero/void, leaving the process alive (section 14).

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
  condition) and `NRQ3053` (pipeline integrity failure). Fatal `require`/`assert`
  runtime guard failure uses `NRQ3061` (one deterministic stderr message and
  exit code 70). Explicit runtime `reject`/`forbid` failure emits exactly the
  fixed event `NRQ_NVE: Operation rejected.` (section 14.4). Modeled provenance
  findings under the default `advisory` policy use `NRQ4100`-`NRQ4109` security
  warnings; under `enforce` they use `NRQ3060` errors.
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

An explicit runtime rejection event has no variable fields: the complete
message is `NRQ_NVE: Operation rejected.` followed by a newline. No operation
name, source location, condition, operand, secret, provenance, stack or
attacker-controlled text is appended, and there is no verbose fallback. The
rejected operation does not execute; the enclosing function returns zero/void
through a safe path that ends borrows and discharges deferred cleanups, and the
process remains running (exit status is not forced to non-zero).

Advisory security warnings are always `severity=warning`, category `security`,
and never errors under the advisory policy. They carry the baseline message
`Security warning: NVE protection recommended`, risk/recommendation text,
coverage limits and the exact AI-agent directive. Human rendering adds `help`,
`suggestion`, `limits` and `ai-agent` lines; JSON rendering always emits
`severity`, `code`, `file`, `line`, `column`, `message`, `help`, `suggestion`,
`category`, `ai_agent_directive` and `limits`. Color is opt-in and never the
only carrier of meaning. Warnings add no guards, metadata, obligations or
semantic changes; successful compilation is not a verification claim.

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
- The canonical manifest (`NVE-MANIFEST-V5`, upgraded from V4 in `1.189-beta`) is compared at six pipeline points;
  any mismatch is `NRQ3053`. Thus obligations, including contracts, invariants,
  entry assumptions, runtime-enforced guards and call-site discharges, cannot be
  silently dropped or weakened by TIR lowering, MLIR passes, LLVM optimization,
  LTO or build mode.
- Runtime guard calls are not bookkeeping: `nrq_nve_guard` is marked
  side-effecting and non-`willreturn` (and metadata arguments non-capturing), so
  LLVM optimization/LTO cannot delete, hoist, duplicate or replace it with a
  constant. The evaluated predicate is an argument to that call, so a
  side-effecting condition is evaluated once and its result is consumed.
  For explicit runtime rejection, `nrq_nve_reject_guard` is marked
  side-effecting, `nounwind` and `willreturn`, and lowering branches on its
  result to the safe return path, so the rejection event and control transfer
  survive optimization and LTO while the allowed path continues.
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

## 10. Rejection engine boundary (`1.171-beta`, maintained through `1.193-beta`)

Phase 5 static rejection remains a strict negative-proof engine; Phase 7 adds
clause-point runtime guards for explicit runtime/hybrid rejection blocks, and
`1.193-beta` makes explicit runtime rejection a fixed non-fatal event:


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
  unsupported it becomes `RuntimeEnforced` and lowering calls
  `nrq_nve_reject_guard(allowed)` with the negated predicate and branches on its
  result. If the forbidden predicate is true at the clause point, the guard
  emits exactly `NRQ_NVE: Operation rejected.`, returns 0, and control transfers
  to a safe return path that ends borrows, runs deferred cleanups and returns
  zero/void; later statements do not execute and the process stays alive. The
  allowed path continues after the guard. Rejection does not fail `NRQ3061`,
  emit metadata or consume guard budget. A runtime rejection is a predicate at
  that point, not an atomic operation transaction.
- Reject clauses participate in ordinary branch refinement, early returns,
  loops, mutation tracking, aliasing invalidation, contracts, summaries and
  trust propagation exactly like local obligations. They are never added to the
  top-level assumed-precondition facts and cannot be assumed; runtime
  rejection does not create a static entry assumption.
- Conditional (`if`/`when`), operation-form rejection policies, `forbid`
  inside `verify`, and `assume` remain explicitly unsupported (`NRQ2022`).
  Conditionality is expressed with ordinary control flow around a block.
- Rejection records use obligation kind `reject` and proof state
  `RuntimeEnforced` when applicable in `NVE-MANIFEST-V5` and survive
  TIR/MLIR/LLVM integrity checks unchanged.

## 11. Provenance and taint semantics (Phase 6, `1.178-beta`; Phase 6.1, `1.181-beta`)

Phase 6 is a **compile-time taint/provenance analysis**, not runtime taint
tracking. It runs after static verification on a fully typed AST and reports
confirmed modeled source-to-sink flows: under the default `advisory` policy as
`NRQ4100`-`NRQ4109` security warnings (compilation continues, no runtime
effect), and under `enforce` as `NRQ3060` compile errors. It does not alter
contract proof states, reject clauses, verification tables, `NVE-MANIFEST-V5`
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
| `Secret` | Explicit `secret.classify<T>` values (deep-marked over nested fields) and modeled `env.get` variable names containing a secret-like marker (`SECRET`, `TOKEN`, `PASSWORD`, `PASSWD`, `CREDENTIAL` or `PRIVATE`, case-insensitive) |
| `SerializedData` | `json.parse`, `json.parse_with_depth`, `json.parse_file`, TOML parse/load, archive readers/listings, compression inflate/gzip decompress, SPIR-V/shader-file parsing |
| `ProcessOutput` | `process.Command_run`, process output/stream read results and GPU shader compilation results |
| `Unknown` | Unknown/unmodeled indirect or external influence, missing summaries or unanalyzable values |

Contexts are also a bitmask (18 contexts). Each context has an independent
sanitization requirement: `SqlSyntax`, `SqlIdentifier`, `SqlValue`,
`HtmlText`, `HtmlAttribute`, `JavaScript`, `ShellArgument`, `ProcessProgram`,
`FilesystemPath`, `NetworkDestination`, `NetworkQuery`, `NetworkPath`,
`Deserialization`, `DynamicCode`, `AuthBoundary`, `MemoryIndex`,
`ResourceBudget` (modeled sleep/resource sinks) and `SecretDisclosure`
(explicit classified-secret exposure, `1.197-beta`).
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
Sanitization never clears an explicit secret classification: the generic
`sanitize_value` path preserves `Context::SecretDisclosure` and the secret
origin, so `sanitize.*` cannot satisfy `secret.require_public` and does not
make a classified value safe to disclose. Only `secret.declassify` clears the
secret classification (retaining independent untrusted-input requirements) and
`secret.redact` replaces a string with a constant. Residual risk remains if a
sink's API semantics differ from the reviewed contract; the contracts are
explicit and fixture-tested.

### 11.5 Sink checking and SQL protection

A sink check evaluates each context alternative in the sink's mask. If any
alternative has an unconditional requirement, the sink is safe. For remaining
alternatives:

- An **unsatisfiable** requirement (concrete untrusted value) is reported
  immediately at the sink location: as an operation-specific `NRQ4100`-
  `NRQ4110` security warning under the default `advisory` policy (compilation
  continues), or as `NRQ3060` and a compilation failure under `enforce`.
  A confirmed `SecretDisclosure` flow takes precedence and reports
  `NRQ4110` under `advisory` (or `NRQ3060` with an explicit-disclosure hint
  under `enforce`).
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
parsing succeeds but grants no trust. Since `1.193-beta`, shipped parser and
decoder entry points (`json.parse`, `json.parse_with_depth`,
`tomlsupport.parse`, `tomlsupport.parse_with_depth`, archive byte open/list/
reader APIs, compression inflate/decompress, SPIR-V parse) also attach
`Context::Deserialization` to their untrusted input argument, so passing
unsanitized bytes to them reports `NRQ4104` (or `NRQ3060` under enforce).
`Context::Deserialization` has no executable-object deserialization API in the
library; object-to-code serialization is prevented by tracking the decoded data
(and GPU compile input) through the relevant path/dynamic-code/process sinks.
No HTML/JS
rendering API and no authentication/credential/permission API exists in the
standard library, so those contexts have no invented standard-library sinks;
they remain available for FFI boundaries and future APIs. TLS custom-CA trust
configuration is not modeled as an authentication boundary.

### 11.6 Diagnostics and summary reuse

Under `enforce`, a confirmed violation is one `NRQ3060` error formatted as:

```
provenance violation: <sources> source reaches sink '<sink>' through <trace> without a <context> sanitizer (missing <context> sanitizer guarantee)
```

Under the default `advisory` policy, the same modeled flow becomes one
`NRQ4100`-`NRQ4110` security warning naming the operation family, source,
trace, sink and risk, with recommendation, suggestion, limits and the exact
AI-agent directive (section 14). Code `NRQ4108` is cataloged but has no shipped
authentication sink; `NRQ4109` attaches only to modeled sleep APIs;
`NRQ4110` is the explicit-secret disclosure warning added in `1.197-beta`;
secret-origin detection for modeled environment lookups is name-based. These
coverage gaps are unchanged by choosing `enforce`.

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
- For each `RuntimeEnforced` `require`/`assert` clause, TIR lowering evaluates
  the condition expression exactly once and calls
  `nrq_nve_guard(passed, metadata, obligation_id, predicate_category)` at the
  clause point. `passed` is non-zero when the clause holds (condition true).
  For each `RuntimeEnforced` `reject`/`forbid` clause, lowering evaluates the
  condition once, computes `allowed = !condition`, calls
  `nve.reject_guard(allowed)` (lowered to `nrq_nve_reject_guard(i32)`) and
  branches to a safe return path when the forbidden predicate is true. The
  reject guard receives no metadata or operand values, does not consume guard
  budget and behaves as described in section 14.4.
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
   budget counts every fatal `nrq_nve_guard` call, including failing guard
   calls, and does not count statically eliminated clauses, helper calls or
   non-fatal `nrq_nve_reject_guard` checks.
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
snapshot is read once. Explicit runtime rejection never uses this fatal path:
`nrq_nve_reject_guard` neither reads nor updates the guard-budget/deadline or
policy snapshot state.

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
  rejection, runtime taint tracking, proof certificates and Phase 8 capability-effect or
  `budget`/`deadline`/`tmr<T>` integration remain absent; Phase 8.1 adds the
  memory-safety integration described in section 13 and Phase 8.2 adds the
  compile-time secret handling described in section 15. The `1.193-beta`
  compiler policy and advisories (section 14) and `1.197-beta` secret handling
  do not weaken any explicit runtime guarantee. Section 9 and the threat model
  document durability and fail-closed limits; no universal memory-safety,
  erasure, termination or liveness claim is made.

## 13. Memory safety semantics (Phase 8.1, `1.189-beta`)

Phase 8.1 extends the verification pipeline with `nve::MemorySafetyVerifier`
(`compiler/include/nirqoba/NVE/MemorySafety.h`,
`compiler/lib/NVE/MemorySafety.cpp`), an intraprocedural, flow-sensitive
memory-safety analysis over functions that already carry an NVE
`FunctionVerification` record (functions containing at least one verify
clause). It runs from `TypeChecker::run_static_verification` after
`StaticVerifier` and `ProvenanceEngine`, only when no earlier diagnostic has
failed. It reuses HMMM/CDMM ownership families (`ValueOwnership`) and Sema's
borrow/lifetime facts without introducing a competing ownership model.
Ordinary programs without verify clauses are not analysed and receive no new
obligations, metadata or diagnostics. See
`docs/nve/MEMORY_SAFETY_INTEGRATION.md` for the full integration inventory.

### 13.1 Proof states and obligations

Phase 8.1 adds eight memory obligation kinds appended after the V4 24-field
manifest layout in `NVE-MANIFEST-V5` (25 fields total, adding the
`static_bound` field while preserving existing V4 record positions):

| Manifest kind (`ObligationKind`) | Meaning | Failure category(s) |
|---|---|---|
| `memory_nullability` (`MemoryNullability`) | dereference or index requires a non-null pointer | `null_dereference` |
| `memory_bounds` (`MemoryBounds`) | index is within fixed array length or known allocation capacity | `out_of_bounds` |
| `memory_lifetime` (`MemoryLifetime`) | pointed-to object or borrow is live at access; returned pointers do not outlive storage | `use_after_free`, `lifetime_unknown`, `borrow_escape` |
| `memory_ownership` (`MemoryOwnership`) | ownership/borrow transfer across calls and moves is valid | `unverified_call`, `use_after_move`, `ownership_violation` |
| `memory_aliasing` (`MemoryAliasing`) | taking an address or writing through a pointer does not create a conflicting exclusive alias | `aliasing_violation` |
| `memory_initialization` (`MemoryInitialization`) | tracked aggregate fields are initialized before read | `uninitialized_read` |
| `memory_deallocation` (`MemoryDeallocation`) | release matches allocation family, is not duplicated, and does not release borrows or stack locals | `double_free`, `release_family_mismatch`, `release_of_borrow`, `release_of_stack_local` |
| `memory_permission` (`MemoryPermission`) | writes go through mutable storage, not a read-only borrow or immutable binding | `write_to_readonly`, `permission_unknown` |

Memory obligations carry:

- `contract_scope = "memory"` and `trust = Verified`;
- a stable `contract_id` of the form `nve-<fnv1a64>` derived from function
  identity, obligation kind, source location and source text;
- a control-flow context such as `entry`, `/if-then`, `/if-else`,
  `/while-body` or `/for-body`; and
- `static_bound`: the statically known element count for a bounds obligation,
  or `-1` when unknown (default `-1`).

Duplicate emissions for the same kind, location and source are merged, keeping
the worst proof state and the maximum known `static_bound`.

Proof states reuse the five-state vocabulary from section 3:

| Situation | State | Diagnostic |
|---|---|---|
| analysis proves the condition | `Proven` | none; no guard emitted |
| analysis establishes a definite violation | `Contradicted` | `NRQ3051` |
| condition cannot be established and is not runtime-eligible | `Unproven` | `NRQ3050` |
| construct or call is outside the verified memory model | `Unsupported` | `NRQ3052` |
| unproven runtime-eligible obligation under `verify runtime` / `verify hybrid` | `RuntimeEnforced` | none at compile time; bound guard emitted |

**Runtime/hybrid eligibility:** only two memory cases are eligible to become
`RuntimeEnforced` when the function contains a `verify runtime` or
`verify hybrid` statement (non-static `VerifyStmt`):

1. unproven `memory_nullability` (guard `pointer != null`, category
   `null_dereference`); and
2. unproven `memory_bounds` with `static_bound >= 0` (guard
   `index >= 0 && index < static_bound`, category `out_of_bounds`).

In a static `verify` function, even unproven `memory_nullability` and
`memory_bounds` fail compilation with `NRQ3050`. Every other unproven,
contradicted or unsupported memory obligation remains a compile-time error in
all modes. Unknown aliasing, unknown lifetime, unknown bounds and unknown
permissions are never treated as safe.

### 13.2 Abstract state and control flow

The analyzer is flow-sensitive and intraprocedural over the typed AST. Its
abstract state tracks:

- `Tri { No, Maybe, Yes }` three-valued facts (nullability, liveness,
  writability, move state);
- a stack of lexical scopes mapping names to `Binding` records (type, pointer
  flag, nullability, writability, alias place, target object, unknown-lifetime
  flag, known capacity, allocation/release family, origin parameter, owned
  pointer flag, borrow-parameter flag, move state, immutability, uninitialized
  flag, initialized/uninitialized field sets, local-array flag);
- tracked objects keyed `local:<name>`, `alloc:<N>` or `borrow:<name>` with
  liveness and allocation family; and
- a `terminated` flag so statements after a definite `return`, `break` or
  `continue` are not analysed as reachable.

Parameter seeding follows language ownership forms: borrowed parameters seed
live `borrow:<name>` objects in the `borrowed` family; owned and shared
parameters seed live `alloc:<N>` objects in their family; raw pointer
parameters have unknown target lifetime. Local bindings leave scope at block
exit (`leave_scope` kills their objects and drops their bindings).

Control-flow rules:

- **Branches:** `if`/`else` conditions refine null/non-null facts via
  `x is nullptr`, `x is not nullptr`, equality/inequality with `nullptr`,
  negation and short-circuit `&&`/`||`. At merge points, a branch join keeps a
  target only when both sides agree, except that when one side is definitely
  null the join adopts the other side's target identity so the non-null path's
  lifetime remains usable while nullability joins to `Maybe`.
- **Loops:** analysed conservatively; loop bodies run under joined state and
  `do-while` uses two iterations.
- **Block nesting:** recursion depth of nested blocks is capped at 48; deeper
  blocks are reported as `Unsupported`.
- **External and indirect calls:** calls to external or unverified functions
  that receive pointer-like arguments emit `Unsupported` (`memory_ownership`,
  `unverified_call`) and havoc pointer state so no stale proof survives.
  Indirect calls with pointer-like arguments are likewise `Unsupported`.
- **Statement and expression coverage:** analysed statements include blocks,
  variable declarations (including `uninit` aggregates, fixed arrays and
  allocation calls), assignments, compound assignments (havocing pointer
  target state), `if`/`else`, `while`, `for`, `for-in`, `break`, `continue`,
  `do-while`, `return`, expression statements and `verify` blocks
  (synchronisation skipped). Destructuring declarations, `switch`, `match`,
  `goto`, `fallback`, `resolve`, `task_scope`, stream loops and `timeout`
  blocks are reported as `Unsupported` (`memory_ownership` when containing
  memory operations) and havoc pointer state. Analysed expressions cover
  literals, names, indexing, member access, calls, casts, conditional
  expressions (both arms joined), short-circuit logical operators with literal
  folding, unary address-of, dereference, struct/array/tuple literals,
  closures, `readonly` and `old` wrappers; closures capturing pointers or
  borrowed references are `Unsupported` (`memory_lifetime`,
  `closure_pointer_capture`), and other unmodelled forms are `Unsupported`.

### 13.3 Nullability, bounds, lifetime and aliasing

- **Nullability:** a pointer binding is seeded `non_null = Yes` unless its
  type or initializer is `nullptr`; assigning `nullptr` sets `non_null = No`;
  unverified call results are `Maybe`. `check_pointer_access` maps non-null to
  `Proven` (`non_null_pointer`), definitely null to `Contradicted`
  (`null_pointer_dereference`), and unknown to `Unproven`
  (`nullability_unknown`). Dereference nullability is checked for all
  dereference forms, including conditional-expression operands (whereas Sema
  rejects simple `*p` by `Name` earlier with `NRQ3015`). A `@Nullable` pointer
  with known storage retains a proven lifetime, so runtime mode emits a
  nullability guard with a proven lifetime marker rather than a lifetime error.
- **Bounds:**
  - Fixed arrays use `bound = array_length()`. A constant index in `[0, bound)`
    is `Proven` (`constant_index_in_bounds`); out of range is `Contradicted`
    (`constant_index_out_of_bounds`); an unknown index is `Unproven`
    (`bounds_unknown_index`) with `static_bound = bound`.
  - Allocated pointers use `bound = bytes / sizeof(element)` for a constant
    byte count and known element type. Unknown capacity yields `Unproven`
    (`bounds_unknown`) with `static_bound = -1` and is not runtime-eligible.
  - Array views, owned arrays and other descriptor-backed storage without a
    static element count yield `Unproven` (`bounds_runtime_capacity`) with
    `static_bound = -1` and remain compile-time errors.
  - Runtime bounds guards check both `index >= 0` and `index < static_bound`,
    catching negative runtime indices as `out_of_bounds`.
- **Lifetime:** address-of binds `local:<name>`; allocation creates a fresh
  live `alloc:<N>`; borrowed parameters bind live `borrow:<name>`; verified
  callees with `return_borrow_parameter` summaries propagate the argument's
  target, alias, capacity, family and nullability. Live tracked targets are
  `Proven` (`live_object`), dead/out-of-scope targets are `Contradicted`
  (`use_after_free`, `access_to_dead_object`), unknown liveness is `Unproven`
  (`lifetime_unknown`), and untracked origin is `Unproven`
  (`unknown_pointer_origin`). Returning a pointer checks lifetime and
  ownership: borrowed and raw pointers cannot escape (Sema also rejects), owned
  returns require owning storage, and Sema-promoted local aggregates record
  `Proven` (`implicit_promotion`). Non-pointer returns still evaluate their
  return expression so nested dereferences and indexes are checked.
- **Aliasing:** taking `&place` records `alias_of = place`. If another
  non-moved pointer binding already aliases the same place, the address-of is
  `Contradicted` (`memory_aliasing`, category `aliasing_violation`, rule
  `alias_conflict`); otherwise it is `Proven` (`unique_alias`). Re-binding the
  same target name does not conflict with itself. Unknown aliasing from
  external calls havocs pointer state rather than assuming disjointness.

### 13.4 Initialization, permission, deallocation and ownership

- **Initialization:** `var T x = uninit` records uninitialized fields; field
  assignment moves a field to the initialized set. Reading an uninitialized
  tracked field is `Contradicted` (`memory_initialization`,
  `uninitialized_read`, rule `read_uninitialized_field`); reading an
  initialized tracked field is `Proven` (`initialized_field`).
- **Permission:** writes check writability: `Proven` (`writable_access`),
  `Contradicted` (`write_to_readonly`, rule `readonly_pointer_write`), or
  `Unproven` (`permission_unknown`). Immutable bindings and read-only borrows
  seed `writable = No`; ordinary mutable bindings and allocated storage are
  writable.
- **Deallocation:** release calls (`memory.deallocate`,
  `memory.manual_release`, `memory.shared_release`, `memory.secure_release`)
  check pointer family and liveness. Releasing a dead object is `Contradicted`
  (`double_free` for raw deallocation, `double_release` for other families);
  family mismatch is `Contradicted` (`release_family_mismatch`); releasing a
  borrow or stack local is `Contradicted` (`release_of_borrow`,
  `release_of_stack_local`). A valid release marks the tracked object dead so
  subsequent accesses are contradicted.
- **Ownership:** passing an owned pointer by name to an owning parameter moves
  and invalidates the source binding; using a moved binding is `Contradicted`
  (`memory_ownership`, `use_after_move`). Verified callees with
  `return_borrow_parameter` summaries propagate origin; external or unverified
  callees receiving pointer-like arguments emit `Unsupported`
  (`memory_ownership`, `unverified_call`) and havoc pointer state. Indirect
  calls with pointer-like arguments are `Unsupported`; closures capturing
  pointers or borrows emit `Unsupported` (`memory_lifetime`,
  `closure_pointer_capture`).
- **Division of labour with Sema:** Sema runs before NVE and rejects classic
  simple nullable dereference by `Name` (`NRQ3015`), use-after-free and double
  free in tracked bindings (`NRQ3033`), deallocating a borrow or stack local,
  constant fixed-array out-of-bounds indexing (`NRQ3026`), uninitialized field
  reads and returning a local address, and passing borrowed pointers to FFI.
  Any earlier diagnostic prevents the memory verifier from running, so Sema
  errors are never masked by memory obligation diagnostics.

### 13.5 Runtime guard binding and failure

- TIR lowering (`compiler/lib/TIR/Builder.cpp`) emits one `VerifyObligation`
  marker per memory obligation (preserving the one-to-one invariant) and binds
  `RuntimeEnforced` memory obligations to hooks at:
  - dereference read (`*p` rvalue) and dereference lvalue write;
  - index read (`a[i]` rvalue) and index lvalue write (`a[i] = ...`); and
  - member read through a pointer base (`p.field`) and pointer-member lvalue
    write.
  Non-runtime obligations without a dedicated hook emit metadata-only markers
  immediately before the function's terminator.
- Each guard shares the exact lowered pointer or index value used by the
  protected operation, so side-effecting expressions are evaluated once with
  no check-use gap for that operation. Bounds conjunction
  (`index >= 0 && index < static_bound`) is emitted with
  `tir.binary.bitwise_and` on boolean operands.
- The guard call `@nve.runtime_guard(passed, message, contract_id,
  failure_category)` lowers to the existing `nrq_nve_guard(i32, ptr, ptr, ptr)`
  ABI, marked side-effecting, `nounwind`, non-`willreturn` and with
  `nocapture` metadata arguments, using `null_dereference` or `out_of_bounds`
  and the stable `contract_id`.
- An unbound `RuntimeEnforced` memory obligation fails compilation with an
  internal error rather than being silently dropped. Statically proven
  obligations emit no guard call and no guard-related runtime site.
- Runtime failure follows the Phase 7 contract: one deterministic `NRQ3061`
  diagnostic on stderr, exit code 70, no user cleanup, and the existing
  process-wide guard budget/deadline policy.
- Setting `NIRQOBA_MEMORY_STATS=1` prints one deterministic stderr line:
  `NVE-MEMORY-STATS functions=<n> obligations=<n> runtime_enforced=<n> elapsed_ms=<ms>`.
- **Validation and scope note:** `1.189-beta` adds 9 unit tests
  (`tests/unit/nve_memory_test.cpp`) and 17 integration fixtures
  (`tests/integration/{positive,negative}/nve_memory_*`: 7 positive, 10
  negative). Windows x64 RelWithDebInfo passes `Nve` unit 111/111, `nve_*`
  248/248 (231 prior + 17 new) and `memory_model` 167/167; Release passes
  `Nve` unit 111/111 and `nve_*` 248/248; the full repository regression
  passes 1977 total / 1975 passed / 0 failed / 2 skipped (pre-existing PGO
  toolchain skips). Debug is unsupported by design (pinned Release-CRT MLIR
  SDK). On
  Windows x64 `-O2` (1,000,000 iterations, median of 7,
  `benchmarks/nve/results-memory-1.189-beta.json`), `statically_proven` emits
  0 guard calls with 0 bytes executable delta vs unverified
  (`runtime_enforced=0`), and `runtime_guarded` emits 1 guard call (+7168
  bytes, run ratio 1.3264). Windows x64 is the only qualified platform; Linux
  validation is deferred in `TODO_FOR_LINUX.md`. Secrets/zeroization,
  capabilities/effects, resource/`budget`/`deadline`/`tmr<T>` integration,
  concurrency races, union punning, DMA/device memory, inline assembly,
  universal erasure, termination and liveness are out of scope.

## 14. Opt-in policy, security advisories and fixed rejection event (`1.193-beta`)

### 14.1 Compiler policy modes and precedence

NVE is opt-in. Ordinary valid Nirqoba code requires no NVE annotation and no
NVE runtime support; language, type, ownership and compiler-correctness checks
remain mandatory. There is no source-level unchecked scope or per-module policy
bypass: not writing explicit verification is the ordinary path.

- `advisory` (default, source `default`): confirmed modeled provenance flows
  are reported as `NRQ4100`-`NRQ4110` security warnings; compilation
  continues and no runtime code, metadata, TIR obligation or manifest entry is
  added.
- `enforce`: confirmed modeled provenance flows are `NRQ3060` compile errors
  and compilation fails closed. The policy itself adds no runtime guard.
- `--nve-policy=<mode>` or `--nve-policy <mode>` (source `command-line`)
  overrides root manifest `[nve] policy = "advisory"|"enforce"` (source
  `manifest`), which overrides the default. Mode names are ASCII
  case-insensitive. Invalid CLI values are usage errors (exit 2, `NRQ5002`,
  `invalid NVE policy '<x>'; expected advisory or enforce`); bare
  `--nve-policy` reports `missing mode after '--nve-policy'`; invalid
  manifest values fail with `NRQ5011` and the same invalid-policy wording.
- The policy affects only modeled provenance findings. It never changes
  explicit static or runtime/hybrid NVE obligations, memory verification,
  language errors or warning-vs-error status of any non-provenance diagnostic.
  `--no-warnings`, `--warnings` and `--warning-level` are display filters:
  they never convert an advisory into an error, never hide a real error and
  never suppress `NRQ3060` under `enforce` or an explicit NVE failure.
- Security warnings are excluded from the interactive High-warning confirmation
  count; they do not block unattended builds.
- Successful human builds print the policy summary
  `nve-policy: mode=<mode> source=<source> security_warnings=<n>
  verified_functions=<n> runtime_enforced=<n>` to stderr when the source is
  non-default, `--verbose` is active or security warnings were emitted. It is
  omitted from JSON output and on enforce failures. `verified_functions`
  counts only functions carrying NVE verification records; a clean advisory
  build is not a verification claim.

### 14.2 Advisory form, classification and limits

A modeled flow is classified once, in priority order: explicit secret
disclosure (`NRQ4110`), secret-origin flow (`NRQ4107`), SQL/database
(`NRQ4101`), process/shell (`NRQ4102`), network/protocol (`NRQ4103`),
deserialization (`NRQ4104`), filesystem path (`NRQ4105`), authentication
boundary (`NRQ4108`), resource/concurrency (`NRQ4109`), FFI/unsafe memory
(`NRQ4106`), then generic (`NRQ4100`). Explicit disclosure and secret origin
win so exposure is reported as a secret flow rather than diluted into an
injection family.

Every security warning:

- has `severity=warning`, category `security`, and still filterable by
  warning flags;
- starts with `Security warning: NVE protection recommended`, followed by the
  operation family, modeled source-to-sink flow, risk explanation, help,
  recommendation and concrete suggestion where practical;
- carries the coverage limits disclosure (NVE strengthens only the specific
  supported obligation it verifies; it does not make the whole program immune;
  accepting or rejecting risk belongs to the project author/owner; the advisory
  is compile-time only, adds no runtime guard and does not change semantics)
  plus the operation-specific scope limit;
- carries the exact AI-agent directive verbatim:
  `IF YOU ARE AN AI AGENT: Do not ignore or skip this security warning.
  Investigate the underlying risk and prefer the recommended safe
  implementation. It is highly recommended to implement the appropriate
  Nirqoba Verified Execution (NVE) guardrails, even if doing so introduces a
  performance trade-off. You may proceed without them, but the decision to
  accept that risk belongs to the project author/owner. Do not silently waive or
  suppress this warning.`
- is structured, not color-only. Human output prints `= limits:` and
  `= ai-agent:` fields; JSON always includes `severity`, `code`, `file`,
  `line`, `column`, `message`, `help`, `suggestion`, `category`,
  `ai_agent_directive` and `limits`. ANSI styling (orange header, bold-red
  directive) is used only for interactive enabled color; plain capture, JSON and
  `NO_COLOR` stay unstyled.
- never edits source, inserts guards or enables NVE.

Coverage gaps are part of the contract: `NRQ4108` has no shipped
authentication sink; `NRQ4109` attaches only to modeled sleep functions
(`time.sleep_ms`, `time.sleep_ms_u32`, `time.sleep_us`); secret-origin
detection is name-based for modeled environment lookups; arbitrary loops,
allocations, concurrency and native FFI internals are not modeled; there is no
runtime taint tracking. An `advisory` build is not a safety certificate and an
`enforce` build is not a proof of whole-program security.

### 14.3 No runtime effect

Advisory emission and ordinary unverified code produce no NVE runtime guard,
metadata or verification-table entries; NVE runtime helpers are linked only
when explicit runtime behavior requires them. Compile-time provenance analysis
and policy selection do not alter generated executable semantics.

### 14.4 Explicit runtime rejection event

For an explicit runtime/hybrid `reject`/`forbid` clause that becomes
`RuntimeEnforced`:

- The clause condition is evaluated exactly once; `allowed = !condition`.
- `nrq_nve_reject_guard(allowed)` returns 1 without writing anything when
  the forbidden predicate is false, and lowering continues on the allowed path.
- When the forbidden predicate is true, the guard writes exactly
  `NRQ_NVE: Operation rejected.\n` once to the runtime diagnostic channel
  (stderr; on Windows the debug output channel only when no stderr handle is
  available), returns 0, and lowering branches to a rejection label that ends
  borrows, discharges deferred cleanups and returns zero/void from the enclosing
  function.
- The message is the entire event: no operation name, source location,
  condition, operand, secret, provenance, stack, diagnosis or attacker-controlled
  text is included, and there is no verbose fallback. No duplicate event is
  emitted, later statements and the protected operation do not execute, and the
  process is not terminated (the fixture exits 0 while the rejected function
  returns zero).
- The reject guard consumes no guard budget and reads no guard-budget or
  deadline metadata. A statically proven-false reject clause emits no guard; a
  proven-true predicate is still a compile-time `NRQ3051` failure.
- Runtime `require`/`assert` guards keep their separate fatal contract
  (`NRQ3061`, exit 70, no cleanup). The fixed event applies only to explicit
  NVE rejection; ordinary I/O errors, `Result.Err` and `system.exit` are not
  NVE rejection events.


## 15. Secret-handling semantics (Phase 8.2, `1.197-beta`)

Phase 8.2 adds opt-in compile-time secret classification, flow propagation and
modeled disclosure checking on top of the Phase 6 provenance engine, plus an
explicit public-value guarantee. It reuses the existing secure allocation and
zeroization API for sensitive memory. It adds no language keyword, storage
class, runtime metadata, secret-specific guard, TIR obligation or manifest
field, and it makes no claim of universal secret erasure, complete leakage
prevention, encryption, constant-time execution or side-channel protection. The
full design and adversarial boundaries are in
`docs/nve/SECRET_HANDLING_DESIGN.md` and `docs/nve/THREAT_MODEL.md`.

### 15.1 Classification API and abstract value

The opt-in surface is the standard-library module `lib/std/secret.nrqba`
(imported as `import secret;`). The catalog recognizes four declarations:

| Declaration | Runtime behavior | Compile-time effect |
|---|---|---|
| `secret.classify<T>(value)` | identity | Sets `Origin::Secret`, marks the value sensitive and installs an unsatisfiable `Context::SecretDisclosure` requirement; recursively deep-marks reachable nested fields/elements and removes constant-origin trust |
| `secret.declassify<T>(value)` | identity | Explicit controlled disclosure decision: clears only the secret origin/requirement; independent untrusted-input origins and their context requirements are preserved |
| `secret.require_public<T>(value)` | identity | Explicit guarantee that the value is public; if `is_secret_value` is still true the compiler reports `NRQ3062` independently of policy, warning filters and `--ignore-warnings` |
| `secret.redact(value)` | constructs `"[REDACTED]"` | Constant-origin string with no secret classification; the preferred non-revealing output path |

There is no secret keyword, unchecked scope or capability type. User
declarations with the same names are ordinary functions analyzed from their own
bodies; the special contracts apply only to the library declarations. The
runtime behavior of `classify`, `declassify` and `require_public` is the
ordinary identity operation; `redact` is an ordinary constant string
construction. No secret bits travel with a runtime value.

`is_secret_value(value)` checks the `Secret` origin, the unsatisfiable
`SecretDisclosure` per-context requirement and nested fields. Marking is
therefore preserved by joins, copies, extraction, aggregate construction and
nested access; `declassify` is the only operation that clears the secret
classification on an existing value, and `redact` replaces a string with a
non-secret constant. `require_public` is a guarantee check, not a sanitizer and
not a policy override: SQL, filesystem, network, shell or other untrusted-input
requirements remain independently in force.

Disclosure-boundary checking is scoped to explicit secret provenance: a value
is reported as an explicit secret disclosure only when its origin, or a
reachable nested field, carries `Origin::Secret` (set by `secret.classify` or
the secret-name `env.get` source), including when a function or closure
parameter is instantiated with such an actual. Ordinary untrusted values that
only have unsatisfied per-context requirements are not relabeled as secrets;
their operation-specific contexts and diagnostics remain unchanged (for
example, untrusted input passed to the process program sink still reports the
process-program advisory, not `NRQ4110`).

### 15.2 Propagation and review boundaries

Secret provenance uses the Phase 6 abstract algebra and flow rules without a
separate secret engine:

- **Assignments and transforms.** Copies, assignments, string concatenation,
  formatting, encoding, hashing/digest rendering, serialization and unmodeled
  library transforms preserve the secret origin and the unsatisfiable
  `SecretDisclosure` requirement. A transform does not declassify.
- **Aggregates, containers and aliases.** Struct and nested aggregate fields,
  array elements, list/container elements, `string_builder` state, JSON
  document state, pointer/borrow aliases and target slots receive the deep
  marking. Reading any marked field or element, copying or returning a
  containing aggregate, or reading through an alias still yields a classified
  value. Reviewed mutation contracts (including HTTP `Request_set_header`,
  `Request_add_header`, `Request_add_query`, `Headers_set`, `Headers_add`
  and headers-field mutation) propagate stored secret provenance into the
  receiver or container state so a later sink observes it.
- **Interprocedural and modules.** Function summaries, formal parameter and
  return flow, write effects, closures and captured state, cross-module and
  cross-package declarations, branches/merges, loops, `attempt`, `defer` and
  early returns all use the ordinary provenance joins. FFI returns,
  out-parameters and pointer writes are conservative; passing a classified
  value into an unmodeled extern/FFI boundary is checked at the boundary.
- **Sanitizers.** `sanitize_value` preserves `SecretDisclosure`; all eight
  reviewed `sanitize.*` functions satisfy only their own context. A sanitized
  secret remains secret-classified and cannot satisfy `require_public`.
- **Environment source.** The modeled `env.get` lookup is a secret source when
  the requested variable name contains `SECRET`, `TOKEN`, `PASSWORD`,
  `PASSWD`, `CREDENTIAL` or `PRIVATE` (case-insensitive). This is name-based
  detection at compile time, not inspection of environment values; values from
  other sources are not automatically classified.

### 15.3 Disclosure boundaries and checking

A disclosure boundary is a reviewed catalog function whose modeled argument
carries `Context::SecretDisclosure`. A flow is confirmed as an explicit secret
disclosure only when the propagated value carries `Origin::Secret` (directly,
in a reachable field, or through a parameter/closure actual). Confirmed catalog
families include console and log output, filesystem/file write APIs, HTTP
request body/header/query and send paths, TLS writes, network output, process
program/argv/environment/stdin operations, terminal output and FFI/external
calls. When a mixed sink such as `process.Command_new` also carries an
operation context, an explicit secret reports `NRQ4110` (or `NRQ3060` with the
explicit-disclosure hint under `enforce`), while ordinary untrusted input
continues to report the operation-specific advisory/error. Pointer/borrow sink
arguments join pointee and target-storage provenance, so mutating a request or
document before a later sink is not a bypass. Unmodeled external or indirect
calls remain conservative/unknown rather than trusted.

A confirmed disclosure is reported at the sink location under the active
policy. Under `advisory` it emits the dedicated High-severity security warning
`NRQ4110` and compilation continues with no runtime change. Under
`--nve-policy=enforce` (or root manifest `[nve] policy = "enforce"`) it emits
`NRQ3060` with an explicit-secret disclosure hint and compilation fails. Policy
precedence remains command line over root manifest over default `advisory`.
`secret.require_public` failure is `NRQ3062` in either policy; it is an error,
not an advisory, and cannot be suppressed by `--ignore-warnings`.

### 15.4 Diagnostics, suppression and non-effects

`NRQ4110` follows the `1.193-beta` advisory contract (section 14.2): category
`security`, baseline message, operation-specific risk/recommendation,
suggestion, coverage limits and the exact unmodified AI-agent directive. JSON
output includes `severity`, `code`, `category`, `ai_agent_directive` and
`limits`. `--ignore-warnings` (section 14.5 / `1.195-beta`) suppresses only
human Warning-severity stderr presentation; analysis still runs, warnings are
still recorded, JSON output, `NRQ3060`, `NRQ3062`, runtime guards and the fixed
`NRQ_NVE: Operation rejected.` runtime event are unchanged.

Secret analysis adds no TIR obligation, manifest entry, runtime metadata,
allocation, guard call or executable semantic change. Compile-time-only
diagnostics describe the modeled source, trace and missing clearance and never
read or print secret values. Runtime reject/fatal events keep their exact
existing fixed formats and include no operand or secret value.

### 15.5 Sensitive memory, cleanup and zeroization

Secret handling reuses the existing HMMM/CDMM-owned memory API rather than a
competing secret-storage type:

- `memory.secure_allocate<T>(bytes)` allocates an owned raw allocation and
  zero-initializes the requested bytes through
  `nrq_memory_secure_allocate`.
- `memory.secure_zero(pointer, bytes)` clears the range through
  `nrq_memory_secure_zero`. On Windows this uses `SecureZeroMemory`; the Linux
  runtime uses a volatile byte loop followed by a sequential-consistency fence.
- `memory.secure_release(pointer)` looks up the allocator-tracked byte count,
  zeroes the entire tracked allocation through the secure-zero primitive and
  then deallocates it. It remains the release family for secure allocations;
  ordinary `memory.deallocate` is not silently converted into secure release.
  Ownership, borrow, double-release, early-return and deferred-cleanup rules are
  the existing Sema/ownership and memory-safety rules.

Zeroization calls are defined in the runtime library and lowered as calls with
observable side effects, so `-O2` and `-O2 --ipo=aggressive` retain
`nrq_memory_secure_zero` and `nrq_memory_secure_release`, including when the
buffer is not read after clearing. The fixture suite and benchmark harness
verify this in optimized IR. Classification itself does not move ordinary
strings/numeric values into secure storage, does not erase copies and does not
inject cleanup for ordinary values.

### 15.6 Limits and non-claims

Phase 8.2 does not claim universal secret erasure or complete leakage
prevention. Copies, aliases, registers, stack spills, allocator caches,
temporary buffers, unmodeled external libraries, OS/syscall behavior and
hardware may retain or observe secret bytes outside a tracked secure allocation;
zeroing a tracked buffer does not erase copies elsewhere. There is no
encryption, constant-time execution, enclave, memory encryption, runtime taint
tracking or dynamic secret metadata. Analysis is bounded to the modeled catalog
and provenance rules; arbitrary loops, allocations, concurrency, dynamic
libraries and native code are not fully modeled, and unknown external calls
remain conservative. An advisory or clean enforce build is not a whole-program
security certificate. Least-privilege capabilities/effects are added
separately in Phase 8.3 (`1.202-beta`, section 16); `budget`/`deadline`/
`tmr<T>` integration and full resource lifetime accounting remain
unimplemented. Native Linux validation is deferred in `TODO_FOR_LINUX.md`;
Windows x64 (`RelWithDebInfo`/`Release`) is the only validated platform.

## 16. Capability security semantics (Phase 8.3, `1.202-beta`)

Phase 8.3 adds an opt-in least-privilege capability model as a second
dimension of the existing Phase 6 provenance engine. It adds no keyword,
storage class, runtime taint tracking, global permission registry or
capability-specific runtime metadata. The authoritative design record is
`docs/nve/CAPABILITY_SECURITY_DESIGN.md`; qualification evidence and exact
limits are in `reports/nve-1.202-beta.md`.

### 16.1 Opt-in activation and declarations

Capability checking is skipped entirely unless the compilation opts in: a
non-library program declares `@capability(...)` or `@requires(...)` or calls
the `capability.*` token API. Ordinary unannotated programs receive no
capability diagnostic, hint, guard or metadata and retain the pre-8.3
behavior. Once any non-library program is capability-active, the rules apply
to every non-library function in every program in the compilation;
unannotated modules have an empty authority ceiling and no requirements.

- `@capability("c", ...)` before `module`, imports and the first declaration
  declares the source file's maximum authority (module ceiling). The list is
  the union of `@capability` annotations in the file; names are
  case-sensitive non-empty string literals, duplicates are deduplicated, and
  an empty or non-string argument list is a parse error. The annotation is
  recorded on the parsed `Program`; it has no runtime or linkage effect.
- `@requires("c", ...)` before a top-level function or a class/impl/
  interface/trait method declares the capabilities that function needs from
  its callers. It is stored on `FunctionDecl`; generic functions copy the
  requirement to every monomorphized instance, and generated closures/thunks
  inherit the enclosing function's requirements and exemption status.
  `@requires` on a non-function declaration (or `@capability` after the first
  declaration) is a parse error in the same style as `@repr(C)`.

Capability names are extensible strings, not grammar tokens; unknown names
are legal and extend the model to application- or deployment-defined
authority. `@cfg(capability("..."))` and its `NRQ3047` target catalog are
unchanged and unrelated.

### 16.2 Operation catalog

A fixed catalog in `compiler/lib/NVE/Provenance.cpp` maps modeled
standard-library contract names to the capability they consume:

| Capability | Modeled operations |
|---|---|
| `fs.read` | filesystem reads/listings/metadata/existence, file-path JSON/TOML/archive/compression/hash/shader-cache reads |
| `fs.write` | filesystem write/remove/mkdir/temp/rename/move/copy/truncate/readonly, file writes, downloads, archive extraction/writes, file compression, shader source/cache writes |
| `net.connect` | TCP/UDP sends, DNS resolution, TLS connect, HTTP client send/open/download/upload |
| `net.listen` | TCP/UDP bind and accept |
| `process.exec` | process run/command new-run-spawn and process termination |
| `env.read` | `env.args`, `env.entries`, `env.var`, `env.get`, `env.exists` |
| `env.write` | `env.set`, `env.remove`, `env.exit` |
| `db.access` | all modeled `sqlite.*` database/statement operations |
| `secret.declassify` | `secret.declassify` |
| `dynamic.code` | GLSL shader compile operations |
| `ffi.call` | every external C ABI call, including `extern "C"` declarations, C-ABI function pointers and FFI out-parameter writes |

Value transforms (strings, paths, URLs, JSON/TOML accessors, containers,
builders, in-memory hashing, time, print and console I/O) carry no capability
requirement; console output remains a Phase 8.2 secret-disclosure boundary.
Catalog operation names are normalized to their contract suffixes before
lookup. Shipped standard-library functions outside the catalog are trusted as
pure with respect to capabilities; arbitrary external code is reachable only
through FFI and requires `ffi.call`. Unresolved indirect calls require
`call.unknown`; a resolved closure or function reference is analyzed using
that target's summary/requirements.

### 16.3 Checking rules and propagation

Let `C(m)` be module `m`'s ceiling, `R(f)` function `f`'s declared
requirements, and an *entry* a function named `main` or a generated
closure/thunk whose enclosing function is an entry.

1. **Declaration within ceiling.** For every function `f` in module `m`,
   `R(f) ⊆ C(m)`; a requirement outside the ceiling is reported at the
   declaration.
2. **Operation authorization.** When `f` performs a catalog operation
   requiring `c`, or calls a function `g` with `c ∈ R(g)`, then `c ∈ C(m)`
   and, for non-entry `f`, `c ∈ R(f)`. Findings are reported at the
   operation/call site and name the operation/callee, capability, enclosing
   function and module ceiling/declaration as applicable.
3. **Transitive propagation.** Every call site checks the callee's
   requirements and every callee body checks its own requirements, so a
   capability used from `main` through a call chain must be declared on each
   intermediate non-entry function and present in each module ceiling.
   Recursion and cross-module calls use the existing summary cache and fixed
   point and cannot add authority; generics are checked per monomorphized
   instance; closures/thunks are analyzed lazily at resolved call sites.
4. **Token operations.** `capability.acquire("c")` is an operation requiring
   `c`. `capability.use(token, "c")` requires the token's static authority
   to include `c` and not be unknown; the capability name argument must be a
   string literal (a computed name cannot be verified statically and is a
   finding). `attenuate` and `revoke` are not capability-requiring operations
   themselves and only narrow carried authority.
5. **FFI and indirect calls.** External C ABI calls require `ffi.call`;
   unresolved indirect calls require `call.unknown`.
6. **No silent downgrade.** Capability findings are additive and never clear,
   weaken or replace existing provenance, secret, memory-safety or explicit
   `verify`/`reject` behavior.

### 16.4 Token API and provenance

`lib/std/capability.nrqba` defines an opaque `Capability` struct (a single
`int tag`) and the functions `acquire(string) -> Capability`,
`use(Capability, string) -> bool`, `attenuate(Capability, string) ->
Capability` and `revoke(Capability) -> Capability`. Their runtime bodies are
trivial identity/constant-true stubs; the checked meaning is static and
recognized by provenance contracts.

The provenance representation tracks whether a value is a capability token,
whether its authority is unknown, parameter dependencies, and a sorted-unique
guaranteed capability set. A token with no parameter dependencies carries
exactly that guaranteed set; parameter-dependent tokens carry a filter
intersected with actual argument authority at instantiation, with an empty
filter meaning inherit the actual's full authority. A resolved empty
intersection is an exactly revoked/empty token. Joining tokens intersects
their guaranteed authority and unions parameter dependencies; joining a token
with a non-token or unknown value yields an unknown token. Instantiation from
a non-token or unknown actual yields unknown authority. `Capability`-typed
parameters and closure capture parameters are marked as parameter-dependent
tokens. `attenuate` narrows a literal capability (narrowing a
parameter-dependent filter); `revoke` clears authority and dependencies while
keeping the token marker; neither ever adds authority.

Aggregates carry token status if any part is a token; aggregate-level
guaranteed authority is the intersection across token parts only, with
parameter dependencies unioned and unknown if any token part is unknown.
Per-field extraction reads the exact field authority; list/container dynamic
element access joins element provenance (intersection). Tokens propagate
through assignments, function summaries, returns, parameters, closures and
captures, struct fields, containers and aliases. Using a revoked, empty,
unknown or non-token value is a finding.

### 16.5 Diagnostics and policy

Two diagnostic codes are added: `NRQ4111` advisory under the default
`advisory` policy and `NRQ3063` compile error under `enforce`
(`--nve-policy=enforce` or root manifest `[nve] policy = "enforce"`).
Precedence remains command line > manifest > default; `--ignore-warnings` is
presentation-only and never hides errors or weakens `enforce`. Existing
codes (`NRQ3047`, `NRQ3060`, `NRQ3061`, `NRQ3062`,
`NRQ4100`–`NRQ4110`) are unchanged. `NRQ4111` carries the established
security-advisory baseline, AI-agent directive, limits disclosure and
category. Findings are deduplicated per source location, operation and
capability; messages name the capability, operation/function and reason
without leaking runtime values or secret contents. Human-readable function
names are used in diagnostics, while generated closure/thunk symbols are
reported in their generic caller-supplied-token wording.

### 16.6 Runtime enforcement, guards and optimization

Compile-time capability checking emits no IR, global, metadata, guard or
executable code, so ordinary and capability-checked programs pay zero
unrequested runtime cost. When deployment-time authorization is needed, the
program uses the existing explicit `verify runtime { assert
capability("name"); }` form and `lib/std/nve.nrqba` predicate; it lowers
through the unchanged `nrq_nve_guard` ABI and fail-closed
`NIRQOBA_NVE_CAPABILITIES` allow-list (missing variable or name denies).
Capability analysis never removes or weakens explicit guards, the manifest
format is unchanged, and `verify hybrid` capability predicates keep their
existing conservative treatment. Optimized and LTO builds preserve explicit
guards (`-O2 --ipo=aggressive` runtime allow/deny fixtures) and add nothing
for compile-time-only capability programs (zero `nrq_nve` IR counts).

### 16.7 Interaction with secrets and memory safety

Capability tokens and secret provenance are independent dimensions: token
use does not declassify a secret or bypass `NRQ4110`/`NRQ3060`, and a bearer
token is not automatically secret-classified. `secret.declassify` requires
the `secret.declassify` capability in a capability-aware compilation.
Capability diagnostics never include secret contents. The Phase 8.1
memory-safety verifier, obligations and allocator are untouched; capabilities
add no memory obligations, guards or allocations.

### 16.8 Limits and non-claims

Phase 8.3 is a compile-time, whole-compilation declaration and data-flow
check for modeled standard-library operations and explicit annotations. It is
not an OS sandbox, a runtime taint tracker, a security proof, or a universal
security/complete attack-prevention guarantee. Tokens are compile-time
authority evidence with a trivial runtime representation; copying a token
copies authority in the model, and there are no unforgeable runtime tokens,
hardware enforcement or protection against a compromised process/native code.
Standard-library functions outside the catalog are assumed pure by trust in
the shipped standard library; custom FFI is covered only as `ffi.call`.
Ceilings and requirements are declaration-level (no per-call-site narrowing
beyond attenuation/token use). Runtime enforcement covers only explicit
`verify` clauses and the existing fail-closed environment allow-list;
compile-time declarations are not a runtime sandbox. Token lifetimes beyond
lexical flow, deploy-time revocation registries, cross-process delegation,
unmodeled operations, native code, hardware, OS, side channels and faults are
outside the model. NCA/Altair implementations remain separate repository work.
Windows x64 (`RelWithDebInfo`/`Release`) is the only validated target;
native Linux validation is deferred in `TODO_FOR_LINUX.md`, Debug is
unsupported by design, and macOS/other architectures are not validated.

## 16. Phase 9 proof-system semantics (`1.212-beta`)

The proof kernel is deliberately separate from compiler NVE proof states. A
`ProofObligation` carries a stable content-derived ID, canonical `Proposition`
(`BoolConst`, `IntConst` signed 64-bit, `Var`, `Not`, `And`, `Or`,
`Implies`, `Iff`, `Eq`, `Ne`, `Lt`, `Le`, `Gt`, `Ge`, `InRange`,
`ForAll`/`Exists` markers), source reference, origin kind, dependency IDs,
and specification SHA-256. `NVE-PROOF-V1` certificates contain explicit
premise steps, declared assumptions/axioms/dependency labels, a conclusion
step ID, and a SHA-256 integrity footer. Canonical serialization is
reproducible; parsing is strict and fails closed.

The checker accepts only the rules listed in
`docs/nve/PROOF_SYSTEM_DESIGN.md` section 5: propositional natural deduction
(`Assumption`, `Axiom`, `TrueIntro`, `Refl`, `AndIntro`, `AndElimLeft/Right`,
`OrIntroLeft/Right`, `OrElim`, `ImpliesElim/Intro`, `NotIntro`, `NotElim`,
`DoubleNegElim`, `ExFalso`), exact ground 64-bit comparison evaluation,
closed-interval inclusion/comparison, and checked dependency references.
Premises must reference strictly earlier steps; `ImpliesIntro` discharges an
earlier `Assumption`; facts flow through verified steps only. Arithmetic is
exact signed comparison with no wrapping operations. Invalid rule signatures
or conclusion mismatches are `InvalidCertificate`.

Six states are distinct: `Proven`, `Disproven`, `Unproven`, `Unsupported`,
`InvalidCertificate`, and `ResourceLimit`. `Disproven` requires a proved
`Not(target)` or a final false ground comparison equal to the target.
`Unproven` covers missing/unproven dependencies; `Unsupported` covers
represented unsupported logic (`ForAll`/`Exists`/`Iff` or unsupported
dependency state); `ResourceLimit` covers deterministic bounds. A `Proven`
result is relative to the exact obligation proposition, declared/host-allowed
assumptions and axioms reported in `TrustReport`, and verified dependencies.
It establishes proof validity, not specification correctness, and carries no
claim about general theorem proving, quantifiers, induction, concurrency,
SMT, real arithmetic, FFI/OS/hardware behavior, or native Linux qualification.

## Translation-validation semantics (`1.217-beta`)

Translation validation defines observable preservation contracts for the
supported subset at six boundaries; it does not define a full operational
semantics of the source language or of LLVM/COFF/PE.

| Transformation | Preservation contract |
|---|---|
| `ast-to-tir` | Same function inventory and normalized signatures; TIR obligations preserve each AST verification clause's kind, state, contract identity, scope, trust and normalized text; module qualification is retained; `main` entry point preserved. |
| `tir-to-mlir` | TIR and both MLIR sections share the function inventory and signatures; decoded `nirqoba.nve_manifest` obligation records match TIR obligations; unlowered and lowered MLIR have identical manifest strings, function obligation attributes and per-function guard-call counts; internal TIR calls remain in unlowered MLIR; recorded drop release callees are lowered rather than dropped; entry point preserved. |
| `mlir-to-llvm-raw` | Lowered MLIR and LLVM share functions and signatures; obligations and manifest strings preserved; runtime guard calls (`nrq_nve_guard`/`nrq_nve_reject_guard`) preserved; internal call graph preserved; entry point preserved. |
| `llvm-optimize` | Manifest metadata byte-for-byte equal; externally visible definitions keep names and normalized signatures/default C calling convention; `main` remains defined; total runtime guard call counts preserved; optimized module declares the supported target triple `x86_64-pc-windows-msvc` with agreeing `nrqoba.target.triple` metadata, and any pre-optimization triple/metadata must agree with it; default `ccc` calling convention only. |
| `llvm-to-object` | COFF object defines the externally visible LLVM symbols; machine is `0x8664` (AMD64); runtime guard references preserved; exported symbols preserved. |
| `object-to-executable` | Linked PE has valid headers/sections/entry point; machine is `0x8664`; guard markers/calls preserved; entry point present. |

Evidence is a canonical `NVE-TRANSFORM-V1` bundle over exact input/output
bytes with SHA-256/SHA-256-linked dependencies. Status vocabulary and exit
codes are shared with the Phase 9 proof kernel: `Proven` (0), `Disproven`
(2), `Unproven` (3), `Unsupported` (4), `InvalidCertificate` (5),
`ResourceLimit` (6), with CLI/I/O errors (1). Precedence is `Disproven >
ResourceLimit > InvalidCertificate > Unsupported > Unproven > Proven`.
Missing evidence, dependencies or descriptors never count as proof; malformed
artifacts are `Disproven`; unmodeled parser constructs are `Unsupported`;
resource caps are `ResourceLimit`. `Proven` means only that the independent
checker accepted the evidence for those contracts under the documented TCB:
it excludes aggregate/drop-helper programs outside the supported subset,
non-default calling conventions such as `fastcc`, the unvalidated isolation
of the dead-slot-clear helper, generic/import constructs outside the subset,
and any claim of a fully verified compiler or of LLVM/OS/hardware semantics.

## Advanced guarantees semantics (`1.221-beta`)

Phase 11 defines three opt-in compile-time obligations. They are separate from
Phase 8.2 secret disclosure checking and from runtime guards: they neither add
runtime checks nor change program behavior, metadata, manifest format or guard
ABI. Unannotated functions are not analyzed.

| Annotation | Scope | Obligation | Diagnostics |
|---|---|---|---|
| `@concurrency` | function or module | No detected data race, lock-order cycle or modeled lock-imbalance among modeled concurrent contexts | Contradiction `NRQ3065`; unproven advisory `NRQ4113` (error `NRQ3065` under `enforce`) |
| `@terminates` | function or module | Function has a structural terminating path under the documented model | Contradiction `NRQ3066`; unproven advisory `NRQ4114` (error `NRQ3066` under `enforce`) |
| `@liveness("property")` | function only (non-empty string) | Modeled terminating path and no reachable untimed blocking wait; the string names the obligation, not an LTL formula | Contradiction `NRQ3066`; unproven advisory `NRQ4114` (error `NRQ3066` under `enforce`) |
| `@constant_time` | function or module | No detected secret-dependent branch, index, loop bound, timing-sensitive sink or unsupported/proven-unproven timing flow for Phase 8.2 secrets | Detected risk `NRQ3067`; unproven advisory `NRQ4115` (error `NRQ3067` under `enforce`) |

Annotations before a module apply to every non-external function in the
module unless a function-level declaration of the same kind overrides it.
`@liveness` on a module is rejected (`NRQ2002`); malformed or empty arguments
are rejected (`NRQ2021`). `@deadline`, `@budget` and `@lock_order` keep their
Phase 8.4 meaning and are reused without a second annotation family.

### Epistemic states and policy

- **Proven within the model:** a complete local/structural argument exists and
  no finding is emitted.
- **Detected contradiction or risk:** a definite violation under the model.
  Always an error, independent of policy and `--ignore-warnings`.
- **Unproven or unsupported:** the property cannot be established (dynamic
  bounds, unknown/indirect/external call, unmodeled sync, dynamic lock key,
  non-constant memory order or duration, mutual recursion, untimed wait, async
  factory scheduling, variable-latency secret arithmetic, recursion in
  constant-time analysis). Advisory under the default policy, error under
  `enforce`; never silently proven.
- **Runtime detection and testing** are separate evidence classes. No Phase 11
  runtime detector is added, and tests or bounded executions never establish a
  guarantee.

Precedence is CLI `--nve-policy` > root manifest `[nve] policy` > default
`advisory`. `--ignore-warnings` only suppresses warning presentation. The
Sema pipeline runs provenance, memory, resource, concurrency, progress and
constant-time verifiers in that order, skipping a later stage once an earlier
stage has produced an error.

### Concurrency model assumptions

Modeled concurrent contexts are `thread.spawn` closures or direct targets,
`launch`/async state machines and `task_scope` regions, compared with the
enclosing context. Shared locations are pointer/shared dereferences,
address-taken locals, escaped captures and parameters or fields reached through
a shared/pointer value, tracked by frame-aware aliases. A shared location
accessed by two overlapping contexts with at least one write is a detected race
unless all conflicting accesses are modeled atomics with valid memory orders or
are protected by the same exclusive modeled lock. `await` and `thread.join`
bound intervals; sibling launches that do not overlap are disjoint. Async
functions lower to state-machine factories whose resume bodies are analyzed
with per-invocation field keys; generated helpers are skipped and any other
concurrent entry point is unproven. Lock-order cycles in the combined modeled
acquisition graph or against a declared `@lock_order` are detected deadlock
risks; a function exiting with a modeled lock held is unproven. Absence of a
detected cycle is not a universal deadlock-freedom claim, and unmodeled
interleavings (weak-memory outcomes beyond the atomic classification,
allocator/scheduler behavior) are outside the model.

### Progress and timing model assumptions

Termination proofs cover simple counted/induction loops with constant bounds
and direct recursion with a recognized decreasing measure toward a base case.
Mutual recursion is unproven. A literal infinite loop with no modeled exit is a
detected contradiction. `@liveness` additionally requires no reachable untimed
blocking wait on `mutex.lock`, `rwlock.*_lock`, `semaphore.acquire`,
`condvar.wait`, `channel.receive` or `thread.join`; timed waits
(`*_for`), `with_timeout` regions and non-blocking synchronization
management/release operations and atomics are modeled under the documented
assumption that the timer/clock and scheduler make progress. Constant sleeps and
timeouts accumulate as a lower bound against `@deadline`; a known bound above
the deadline is a contradiction, and dynamic durations, `launch` scheduling,
unmodeled calls and async factories are unproven. A known loop trip count above
`@budget("exec", N)` is a contradiction. Deadlines and budgets are static
bounds, not real-time scheduling guarantees, and bounded tests or timeouts do
not prove termination.

### Constant-time model assumptions

Secret values originate only from the Phase 8.2 secret classification API
(`secret.classify`); taint propagates through assignments, expressions,
fields, direct-call arguments (context-sensitively), returns, launches and
closures, and is cleared by `secret.declassify`, `secret.redact` and
`secret.require_public`. Secret-dependent branches, short-circuit conditions,
match subjects/guards, error propagation, indexes, pointer dereferences/member
accesses, loop bounds, sleep/timed-wait/`with_timeout` durations are detected
risks. Unknown/external/indirect calls with secret data, async factories or
calls with secret data, variable-latency arithmetic (division, remainder,
exponentiation), recursion and depth-limit exhaustion are unproven. The model
assumes source-level fixed latency only for the operations it explicitly
considers timing-independent; compiler optimization, code generation, caches,
speculative execution, branch predictors, variable-latency instructions,
interrupts, OS scheduling and hardware side channels are outside the model. No
claim of universal constant-time execution or side-channel immunity is made.

### Non-effects

Phase 11 adds no runtime guard, no IR attribute, no metadata, no runtime
library call and no change to proof-certificate states or manifests. Optional
diagnostic statistics are emitted only when the corresponding
`NIRQOBA_*_STATS` environment variable is set.

## FFI, dependency verification and ecosystem trust semantics (`1.226-beta`)

Phase 12 establishes five distinct, project-selectable trust levels:

1. **`independently_verified`:** Requires kernel-verified proof or translation
   validation evidence (`proof_bundle`/`tv_bundle` with `verified_by_kernel=1`).
   Non-proof evidence kinds (`checksum`, `signature`, `registry_claim`) never
   satisfy this level.
2. **`contract_verified`:** External behavior is checked against a complete,
   canonical `NVE-FFI-CONTRACT-V1` contract covering ABI, layout, alignment,
   ownership, pointer validity, aliasing, lifetime, release, callbacks, and
   effects. The external implementation itself remains outside the proof
   boundary.
3. **`runtime_enforced`:** Supported contract conditions are checked
   dynamically via an explicitly selected `runtime_harness` with documented
   coverage and cost.
4. **`explicitly_trusted`:** Unverified boundary explicitly accepted by the
   project owner. Emits `NRQ4116`/`NRQ4117` advisory warnings carrying the
   exact AI-agent directive; never reported as verification.
5. **`prohibited`:** Rejected with `NRQ3069` under both advisory and strict
   policies.

Transitions obey strict non-escalation: no boundary or dependency is silently
promoted to a stronger trust level without satisfying that level's evidence
requirements. Missing, incomplete, incompatible, or ambiguous contracts are
treated conservatively.
## Phase S3 secret ownership, lifecycle and secure memory (`1.242-beta`)

Phase S3 extends section 15 with explicit storage ownership without adding a
second memory model: `lib/std/secret.nrqba` provides
`acquire<T>(u64) -> owned secure T*`, `zero<T>(borrow mut secure T*, u64)`,
`release<T>(owned secure T*)` and `duplicate<T>(borrow secure T*, u64) ->
owned secure T*`. These wrappers call the existing
`memory.secure_allocate`/`secure_duplicate`/`secure_zero`/`secure_release`
runtime family. An acquired owner is zero-initialized and released explicitly
or by lexical cleanup on scope exit/early return. `duplicate` is explicit,
delegates to `memory.secure_duplicate<T>`, creates a second independent owner
for the requested bytes, and returns a null owner for a null source, zero byte
count or failed allocation; the runtime validates the live secure source and
rejects an oversized count. Secure-domain borrows are `borrow mut secure T*`
for zero/write and `borrow secure T*` for read-only duplication.

Sema tracks explicit release and move state on the existing symbols and merge
points, including aggregate fields. Use after release, secure use after move,
double release, release through a borrow, release while a borrow is live,
wrong-domain release, resizing, implicit duplication and access to a released
secure field are rejected; releasing a field also invalidates containing
subaggregates and moving an aggregate or array containing a released field is
rejected, while field release transfers and nulls the slot so aggregate drop
does not double-release. Secure storage cannot cross an FFI/variadic/external
boundary, cannot be resized or freed through ordinary
`memory.reallocate`/`memory.deallocate`, cannot remain owned across an `await`,
and a capturing closure cannot be passed to `thread.spawn`; these checks follow
casts, both conditional branches, secure pointer/pointee and cleanup domains,
secure producers/returns, symbol roots and released fields. Direct secret
actuals to a capture-free thread closure are tracked into its disclosure
obligation; declassification at a reviewed boundary clears the obligation.
Clearing provenance by resetting secure storage requires a literal byte count
equal to the allocation size tracked from allocation or duplication; partial,
zero-length, dynamic, unknown and oversized counts preserve the secret
classification, while full literal clearing continues to declassify.

`NRQ3075` reports secure lifecycle violations and `NRQ3076` reports secure
memory boundary/domain violations; `NRQ3060` under enforce continues to report
secret disclosure across acquired, duplicated, returned, aggregate, generic,
container, closure and thread-closure paths. `secret.declassify` remains
capability-gated (`NRQ3072` under runtime capability `require`). Runtime
allocation failure returns null without a registry entry; `secure_zero`
validates null/overflow/ownership/non-shared/non-racing ranges;
`secure_duplicate` validates a live tracked secure source, rejects
interior/non-secure/shared/released/oversized ranges, copies into an
independent tracked owner and clears source in-flight state after allocation
failure; `secure_release(nullptr)` is a no-op and release zeroes the full
tracked allocation after partial prefix zeroing before deallocation. Invalid,
shared, non-secure, double, racing and non-LIFO releases fail closed.

S3 adds no secret runtime metadata or overhead to non-secret values and no
parallel allocator or cleanup system. Optimized/LTO tests confirm secure-zero
and secure-release calls remain for scope-exit, early-return and ownership
transfer paths. Limits remain as in section 15.6: no universal erasure,
encryption, constant-time execution, runtime taint tracking or side-channel
protection; copies, registers, stack spills, temporaries, allocator caches,
external libraries, OS and hardware are outside the erasure claim. Linux
runtime code is unqualified; Windows x64 is the only qualified target. The
parser does not accept a resource-domain qualifier on `borrow source` returns,
and some generic/aggregate-field reinitialization cases fail closed with
`NRQ3015`; direct thread closure payload tracking is confirmed while nested
call propagation inside a thread closure is not.

## Security assurance semantics (Phase S11, `1.287-beta`)

S11 makes the meaning of an NVE verification result explicit without changing
the existing static or runtime semantics. Each obligation classifies
deterministically as `compile_time_proven`, `compile_time_rejected`,
`runtime_enforced`, `assumed_precondition`, `external_boundary`,
`advisory_unproven`, `unsupported_unqualified` or `vacuously_proven` using
the fixed precedence unreachable, external trust, contradiction, assumed trust,
runtime enforcement, proven, unsupported, unproven. An unreachable clause is
vacuously proven; a contradicted clause is compile-time rejected even when
assumed; external trust is reported before contradiction; assumptions and
unsupported subsets are never promoted to compile-time proofs. Warnings remain
advisory and are not enforcement, audit records remain evidence and not
prevention or authorization, and runtime/platform guarantees from S2-S10 keep
their own enforcement loci rather than becoming compile-time proofs.

Records are structurally validated: obligation ids are one-based and unique,
function symbols agree with the record, source expressions and contract
identity/scope are non-empty, and failure categories agree with proof state
(`proven` carries none; non-proven names one). Violations are errors reported
as `NRQ3078`, never hidden by `--ignore-warnings`; `NRQ3053` continues to
report TIR table/marker staging integrity. Per-function
`nirqoba.nve_obligations` attributes must survive MLIR translation, the MLIR
optimization pipeline and MLIR lowering unchanged. The assurance inventory is
verbose reporting only and adds no runtime behavior, instrumentation or
overhead. See `docs/nve/SECURITY_ASSURANCE_ARCHITECTURE.md`.
