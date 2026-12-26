# NVE Semantics (`1.175-beta`)

This document defines the syntax, typing, proof states, trust classification,
abstract evaluation rules and diagnostic contract of strict static verification
with contracts, invariants and static rejection policies in NVE. The supported
language semantics are those of the NVE Phase 5 milestone (`1.171-beta`);
`1.175-beta` is a compiler-correctness maintenance release that preserves
existing semantics while fixing marker emission for unreachable clauses.

NVE remains a **strict static verification** system. Contracts, invariants and
rejection policies are checked at compile time and are never emitted as runtime
checks, runtime rejections or assumptions about unverified conditions.

## 1. Surface syntax and placement

`verify` and `reject` are statements and contextual keywords. The strict
static forms accepted in `1.175-beta` (unchanged from `1.171-beta`) are:

```
verify-statement ::= "verify" "{" verify-clause+ "}"
verify-clause    ::= ("require" | "assert" | "ensure" | "invariant" | "reject")
                     expression ";"
reject-statement ::= "reject" "{" forbid-clause+ "}"
forbid-clause    ::= "forbid" expression ";"
```

Rules common to all clauses:

- At least one clause is required; an empty block is `NRQ2021`.
- Only `require`, `assert`, `ensure`, `invariant` and `reject` are accepted
  inside `verify`; a standalone `reject` block accepts only `forbid` clauses.
- Every clause condition must end with `;` (`NRQ2021`).
- `verify runtime { ... }` and `verify hybrid { ... }` are explicitly rejected
  with `NRQ2022` (single diagnostic, no cascading parser errors).
- `reject runtime`, `reject hybrid`, `forbid runtime/hybrid`, conditional
  `reject P if C` / `forbid P when C`, operation-form `reject x += 1 ...`, and
  `forbid` used as a verify clause are rejected with `NRQ2022`. Static
  conditional rejection uses ordinary `if`/loop control flow around the clause.
- `assume` and any other clause keyword are rejected with `NRQ2022`; they are not
  accepted merely to parse them.
- `verify` and `reject` remain contextual keywords usable as ordinary
  identifiers elsewhere in a program.
- A `verify` or standalone `reject` block is not permitted in an `async`
  function (top-level or nested) or in a `comptime` function (`NRQ3049`).

Placement depends on the clause kind and on the block role:

- A `verify` block written directly in a function body has role
  *function body*. `require` and `assert` there are function-scope clauses.
- `ensure` is only valid in a function-body `verify` block. In a nested block
  or loop body it reports `NRQ3049` rather than being silently checked at the
  wrong point.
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
- Conditions are never evaluated at runtime, so expression side effects inside a
  condition (calls, writes) are not permitted to become proof facts: impure or
  unverified calls are classified `unsupported`.

## 3. Proof states and trust classification

Exactly four proof states exist:

| State | Meaning | Diagnostic |
|---|---|---|
| `Proven` | Static analysis establishes the condition is true on every reachable path at this program point | None; compilation continues |
| `Contradicted` | Static analysis establishes the condition is false on every reachable path at this program point | `NRQ3051` |
| `Unproven` | The condition may be true or false given the available facts | `NRQ3050` |
| `Unsupported` | The condition contains an expression, call or statement outside the supported verification subset, or comes from such a value | `NRQ3052` |

There is no `Runtime`, `Unknown`, `Timeout` or `Warning` state. Trust is stored
separately from proof state so an assumption can never look like a proof:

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

**Strictness law:** compilation succeeds only when every reachable obligation
that is not an assumed function-entry precondition is `Proven`, and every call
site discharges the callee's signalable preconditions. A `Reject` obligation
has no assumed-entry exemption: its forbidden predicate must be provably false.
An `Unproven` or `Unsupported` obligation never degrades into `Proven`; an
`Unsupported` value is never treated as satisfying a predicate, even under
negation.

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

The `rule` field names the reasoning path that produced the state (for example
`range_analysis`, `abstract_interpretation`, `function_summary`,
`precondition_assumed`, `contract_call_site`, `unsupported_expression`,
`unreachable_path`).

## 8. Diagnostics contract

Every failed obligation produces a structured diagnostic with:

- **Stable code:** `NRQ3050` unproven, `NRQ3051` contradicted, `NRQ3052`
  unsupported. Syntax/sema/integrity codes are `NRQ2021` (malformed verify
  syntax), `NRQ2022` (unsupported mode/clause), `NRQ3049` (invalid context,
  placement, `old()`/`result` use, or non-bool condition) and `NRQ3053`
  (pipeline integrity failure).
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

No diagnostic is emitted for proven obligations or for an assumed entry
precondition considered on its own (callers are still responsible for
discharging it). Compilation exits with a non-zero status when any diagnostic
error exists.

## 9. Non-evaluation and durability semantics

- TIR `VerifyObligation` is a bookkeeping operation only; it emits no runtime
  instructions. Verification conditions, `old()` snapshots, contract checks and
  rejection policies have no runtime evaluation semantics. Accepted reject
  clauses add no runtime code.
- Each obligation records its `contract_id` (stable clause identity) and
  `contract_scope` (`function`, `scoped`, `loop`, `object`, `call-site`) and
  trust classification (`Verified`, `Assumed`, `External`) in the function's
  durable verification table, in TIR markers, MLIR
  `nirqoba.nve_obligations`/`nirqoba.nve_manifest` attributes and LLVM named
  metadata `nirqoba.nve`. Call-site obligations share the callee clause's
  `contract_id` so both sides of a contract remain traceable through every
  compiler stage.
- The canonical manifest (`NVE-MANIFEST-V3`) is compared at six pipeline points;
  any mismatch is `NRQ3053`. Thus obligations, including contracts, invariants,
  entry assumptions and call-site discharges, cannot be silently dropped or
  weakened by TIR lowering, MLIR passes, LLVM optimization, LTO or build mode.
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

## 10. Rejection engine boundary (`1.171-beta`, maintained in `1.175-beta`)

Phase 5 is a strict static rejection engine, not a runtime policy system:

- Accepted forms are `verify { reject <bool-expr>; }` and standalone
  `reject { forbid <bool-expr>; ... }`. Conditions must be `bool`.
- Semantics are negative proofs: `P` must be provably false. A true forbidden
  predicate is a compile-time contradiction (`NRQ3051`, category
  `forbidden_state`); unknown or unsupported predicates fail closed with
  `NRQ3050`/`NRQ3052`. There is no warning-only rejection.
- Reject clauses participate in ordinary branch refinement, early returns,
  loops, mutation tracking, aliasing invalidation, contracts, summaries and
  trust propagation exactly like local obligations. They are never added to the
  top-level assumed-precondition facts and cannot be assumed.
- Runtime, hybrid, conditional (`if`/`when`) and operation-form rejection
  policies are explicitly unsupported (`NRQ2022`); static conditionality is
  expressed with ordinary control flow. `assume` remains absent.
- Rejection records use obligation kind `reject` in `NVE-MANIFEST-V3` and
  survive TIR/MLIR/LLVM integrity checks unchanged.
