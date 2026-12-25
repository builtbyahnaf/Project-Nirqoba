# NVE Semantics (`1.159-beta`)

This document defines the syntax, typing, proof states, abstract evaluation
rules and diagnostic contract of strict static verification in NVE
`1.159-beta`.

## 1. Surface syntax

`verify` is a statement and a contextual keyword. Only the strict static block
form is accepted:

```
verify-statement ::= "verify" "{" verify-clause+ "}"
verify-clause    ::= ("require" | "assert") expression ";"
```

Rules:

- At least one clause is required; an empty block is `NRQ2021`.
- Only `require` and `assert` are accepted.
- Every clause condition must end with `;` (`NRQ2021`).
- `verify runtime { ... }` and `verify hybrid { ... }` are explicitly rejected
  with `NRQ2022` (single diagnostic, no cascading parser errors).
- Other clause keywords (`assume`, `ensure`, `invariant`, `reject`, ...) are
  rejected with `NRQ2022`.
- `verify` may be used as an ordinary identifier elsewhere in a program.
- A `verify` block is not permitted in an `async` function (top-level or nested)
  or in a `comptime` function (`NRQ3049`).

`require` and `assert` both express mandatory obligations. In `1.159-beta`
neither is an assumption and neither triggers runtime behaviour; both must be
proven. The distinction is preserved in obligation records and diagnostics.

## 2. Typing rules

- Each clause condition must have type `bool`; otherwise `NRQ3049` reports the
  offending keyword and condition type.
- Clauses are type-checked as part of the enclosing function before verification.
- `verify` blocks are checked in runtime function bodies only.
- Conditions are never evaluated at runtime, so expression side effects inside a
  condition (calls, writes) are not permitted to become proof facts: impure or
  unverified calls are classified `unsupported`.

## 3. Proof states

Exactly four states exist:

| State | Meaning | Diagnostic |
|---|---|---|
| `Proven` | Static analysis establishes the condition is true on every reachable path at this program point | None; compilation continues |
| `Contradicted` | Static analysis establishes the condition is false on every reachable path at this program point | `NRQ3051` |
| `Unproven` | The condition may be true or false given the available facts | `NRQ3050` |
| `Unsupported` | The condition contains an expression, call or statement outside the supported verification subset, or comes from such a value | `NRQ3052` |

There is no `Assumed`, `Runtime`, `Unknown`, `Timeout` or `Warning` state.

**Strictness law:** compilation succeeds only when every `require` and `assert`
in every function is `Proven`. An `Unproven` or `Unsupported` obligation never
degrades into `Proven`; an `Unsupported` value is never treated as satisfying a
predicate, even under negation.

Obligations on statically unreachable paths (for example after a proven false
branch guard, or after a function summary establishes an unreachable call) are
recorded with `reachable = false` and `state = Proven` (vacuously), preserving a
durable record of the clause.

## 4. Abstract values

The verifier tracks per-local-variable abstract state:

- **Integer range:** `Bottom` (no value), `Range([lo, hi])` or `Top` (any value
  of the declared integer type), parameterised by signedness and bit width
  (`int`, `int8`..`int64`, `uint8`..`uint64`, `uint`, etc.). Values are raw
  two's-complement bit patterns normalised to the width.
- **Boolean truth:** `True`, `False`, `Unknown`.
- **Nullability:** non-null, null, or unknown (conservative; `@Nullable`
  refinement is limited).
- **Fixed string literal length:** exact length for string literals; variable
  string or owned-array `.length` is unknown.
- **Unsupported marker:** a variable may carry an unsupported category and
  reason (for example `unverified_call` for an external call result or
  `unsupported_expression` for pointer/index reads). Unsupported state flows
  through copies, assignments and merges.
- **Address-taken / aliasing invalidation:** taking an address of a local or
  calling an unverified function invalidates affected scalar facts conservatively.
- **Reachability:** a path is reachable or unreachable (`Bottom` facts mean
  unreachable).

Global variables and function parameters start as unknown (`Top` integer, unknown
bool/nullability) unless constrained by a proven branch guard or earlier
obligation.

## 5. Expression evaluation rules

Integer arithmetic is exact only when no input value can wrap or divide by zero:

- `a + b`, `a - b`, `a * b`: if any representable input pair wraps/underflows
  the result type, the result range is `Top`, `wrapped = true`, and reason
  "integer arithmetic may wrap (overflow or underflow)". Otherwise the exact
  interval is returned.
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
  refine variables (including negated conditions).
- String literal `.length` yields the exact literal length. Variable `.length`
  for dynamic/owned arrays and strings yields unknown with explanation that
  `.length` is not a statically fixed array/string length.
- Indexing (`p[0]`, `arr[i]`), pointer dereference, memory access and aggregate
  field reads in obligations are `unsupported` (`unsupported_expression`).
- Builtins and external calls are `unsupported` (`unverified_call`) unless they
  are not calls; `length(arr)` is unverified. `nullptr` is a null pointer value;
  pointer equality is analysed only with known null/non-null facts.
- Comptime function calls are rejected by Sema before verification (`NRQ3015`).

A condition evaluates to `Proven` when the expression truth is `True` under the
incoming state, `Contradicted` when it is `False`, and `Unproven` when it is
`Unknown`. If evaluation encounters an unsupported expression or a value marked
unsupported, the obligation is `Unsupported` with the preserved category.

## 6. Statement and control-flow rules

- **Assignments and declarations:** evaluate the initializer/right-hand side;
  update or invalidate the variable's state. Mutation is reflected in later
  obligations; earlier proofs are not reused after a mutation.
- **Branches:** analyse the condition in the current state; refine facts on the
  then-edge and the negated facts on the else-edge; analyse both branches and
  join states at the merge point. Integer ranges join by convex hull (widening to
  `Top` when bounds extend); unsupported state propagates through merges
  (identical category/reason kept, differing categories become generic
  `unsupported_expression` with a generic reason).
- **Loops:** the body is analysed conservatively. A loop with exact constant
  bounds and increments can converge to exact exit facts; otherwise mutation
  inside the loop widens values to unknown, and obligations relying on
  loop-computed equalities or unstated invariants are `Unproven`. The loop guard
  refines facts inside the body (`while (i < n)` gives `i < n` in the body) and
  `break` refines facts after the loop where the domain supports it. There is no
  user-written loop-invariant clause in `1.159-beta`.
- **Early returns:** a path that returns is excluded from the fall-through state,
  so facts after `if (n < 0) { return ...; }` include `n >= 0`.
- **Unreachable code:** once a branch condition is proven false, the branch body
  is unreachable; obligations inside are recorded vacuously as described above.
- **Unsupported statements:** statements outside the supported subset (I/O,
  panics, unsupported control constructs, etc.) invalidate affected facts with
  category `unsupported_statement`; obligations depending on them become
  `Unsupported`.
- **Function calls:** a call to a pure scalar user function with a body is
  evaluated through a summary. Summaries are only formed for functions without
  pointers/aggregates, external or missing bodies, comptime, print/I/O, panic or
  unsupported statements. Summary results carry the callee's return range and
  failure reasons (for example `overflow`, `division_by_zero`); an internal
  overflow or division-by-zero in the callee propagates as an unproven proof with
  rule `function_summary`. Recursive calls are not summarised. An unverified
  call makes the result `Unsupported/unverified_call`.
- **Dependencies and summary cache:** obligations track earlier obligations that
  contributed facts; function summary caches are keyed by symbol and argument
  ranges and validated by definition/dependency fingerprints.

## 7. Failure categories

Stable failure categories used in obligations and diagnostics include:

| Category | Meaning |
|---|---|
| `contradicted` | Valid analysis establishes the condition is false |
| `insufficient_information` | Available facts leave the condition unknown |
| `overflow` | Arithmetic may wrap/overflow/underflow for some input |
| `division_by_zero` | Divisor may be zero |
| `unverified_call` | Call to external/builtin/impure/unverifiable function |
| `unsupported_expression` | Expression outside the supported verification subset |
| `unsupported_statement` | Statement outside the supported verification subset |

The `rule` field names the reasoning path that produced the state (for example
`range_analysis`, `abstract_interpretation`, `function_summary`,
`unsupported_expression`, `unreachable_path`).

## 8. Diagnostics contract

Every failed obligation produces a structured diagnostic with:

- **Stable code:** `NRQ3050` unproven, `NRQ3051` contradicted, `NRQ3052`
  unsupported. Syntax/sema/integrity codes are `NRQ2021` (malformed verify
  syntax), `NRQ2022` (unsupported mode/clause), `NRQ3049` (invalid context or
  non-bool condition) and `NRQ3053` (pipeline integrity failure).
- **Source location:** the clause keyword (`require`/`assert`) location and the
  original source expression text.
- **Proof status and failure category** in the headline.
- **Help line:** proof status, failure category, rule, inferred values,
  explanation.
- **Suggestion:** actionable guidance (fix the specification/program for a
  contradiction, add a guard/earlier proven requirement for insufficient
  information, rewrite using supported expressions for unsupported cases).

No diagnostic is emitted for proven obligations. Compilation exits with a
non-zero status when any diagnostic error exists.

## 9. Non-evaluation and durability semantics

- TIR `VerifyObligation` is a bookkeeping operation only; it emits no runtime
  instructions. Verification conditions have no runtime evaluation semantics.
- Each obligation is recorded in the function's durable verification table, in
  TIR markers, MLIR `nirqoba.nve_obligations`/`nirqoba.nve_manifest` attributes
  and in LLVM named metadata `nirqoba.nve`.
- The canonical manifest (`NVE-MANIFEST-V1`) is compared at six pipeline points;
  any mismatch is `NRQ3053`. Thus an obligation cannot be silently dropped or
  weakened by TIR lowering, MLIR passes, LLVM optimization, LTO or build mode.
- Programs without obligations carry the canonical empty manifest and compile
  normally.
