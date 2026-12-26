# NVE Architecture (`1.175-beta`)

This document describes how Nirqoba Verified Execution (NVE) is integrated
into the compiler. It covers the NVE Phase 5 milestone (`1.171-beta`) and the
`1.175-beta` compiler-correctness maintenance update, including the static
engine, contracts and invariants, the rejection engine, the verification IR,
the lowering pipeline and the integrity checks that keep verification
obligations visible from source to LLVM IR.

NVE Phase 5 (introduced in `1.171-beta` and maintained in `1.175-beta`) implements **strict static verification** including function
contracts, `old()`, loop/scoped/object-state invariants, mutation-aware
postconditions, compositional summaries and the **Phase 5 rejection engine**
(`verify { reject P; }` and standalone `reject { forbid P; }`). Verification
conditions and rejection policies are checked at compile time and are never
emitted as runtime code. There is no runtime checker, hybrid mode, assumption
clause, provenance/taint system, runtime policy engine or proof-certificate
system in this milestone.

## Pipeline position

```
source (.nrqba)
  |
Lexer / Parser  -> VerifyStmt, VerifyClause, OldExpr, ResultExpr
  |               Reject clause / standalone reject { forbid ...; }
  |               NRQ2021 malformed block, NRQ2022 unsupported mode/clause
Sema / TypeChecker -> check_verify
  |               NRQ3049 placement, condition type, old()/result restrictions
  |               run_static_verification -> nve::StaticVerifier
Program::verifications() -> durable nve::FunctionVerification / Obligation
  |                          contract_id, contract_scope, trust classification
  |                          NRQ3050 / NRQ3051 / NRQ3052 diagnostics
  |                          compilation stops unless obligations are discharged
TIR Builder -> VerifyObligation bookkeeping + Function::verification()
  |             TIR Verifier cross-checks markers against the table (NRQ3053)
TIR -> MLIR (TirToMlir)
  |             per-function `nirqoba.nve_obligations`
  |             module `nirqoba.nve_manifest` (NVE-MANIFEST-V3)
  |             VerifyObligation emits no runtime code
MLIR passes -> manifest attribute checked after translation, optimization, lowering
LLVM IR (LLVMEmitter)
  |             module named metadata `nirqoba.nve` carrying the manifest string
  |             checked after translation and after LLVM optimization/LTO
object / executable -> contains no verification evaluation code
```

## Components

### Parser (`compiler/lib/Frontend/Parser.cpp`, `Ast.h`)

`parse_verify` parses the strict contract form:

- `verify { require <bool-expr>; assert <bool-expr>; ensure <bool-expr>;
  invariant <bool-expr>; reject <bool-expr>; }`
- `reject { forbid <bool-expr>; ... }` is a standalone static rejection block.
- At least one clause is required (`NRQ2021`).
- Every verify clause must be one of `require`, `assert`, `ensure`, `invariant`
  or `reject`, terminated by `;` (`NRQ2021`); a standalone reject block accepts
  only `forbid <bool-expr>;` clauses.
- `verify runtime { ... }` and `verify hybrid { ... }` are recognised and
  rejected with a single `NRQ2022`; the balanced block is skipped so no
  cascading syntax errors follow.
- `reject runtime`, `reject hybrid`, `forbid runtime/hybrid`, conditional
  `reject/forbid ... if|when`, operation-form `reject <expr> ...` and
  `forbid` inside `verify` are rejected explicitly with `NRQ2022`.
  `assume` and other future-phase clause keywords remain rejected with
  `NRQ2022`; they are not accepted merely to parse.
- `old(expression)` and `result` are parsed as dedicated AST expressions,
  including inside `reject` clauses, so Sema can enforce where they are valid
  and report precise `NRQ3049` context errors.
- `verify` is a contextual keyword: an identifier named `verify` remains valid
  (`nve_verify_identifier_keyword`).
- Blocks written inside an `async` function are rejected before the coroutine
  transform rewrites locals (`NRQ3049`), including nested blocks and standalone
  reject blocks.
- `reject` remains a contextual keyword; ordinary identifier uses such as
  `reject = 1;` are not swallowed unless followed by `{`, a mode word or another
  identifier forming an unsupported reject statement.

### Type checker (`compiler/lib/Sema/TypeChecker.cpp`)

`check_verify` validates every clause condition and its placement:

- Conditions must have type `bool` (`NRQ3049` otherwise), including `reject`
  and `forbid` conditions.
- `verify` and standalone `reject` blocks are rejected in compile-time and async
  functions (`NRQ3049`).
- `ensure` must be written directly in a function-body `verify` block; it is
  rejected in nested blocks and loop bodies (`NRQ3049`).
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
all modules and runs it over every program that contains a `verify` clause.
The verifier stores `nve::FunctionVerification` records on `Program`; for each
obligation that cannot be discharged it emits a structured diagnostic and
compilation fails.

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

- Four proof states only: `Proven`, `Contradicted`, `Unproven`, `Unsupported`,
  plus separate `TrustClassification` (`Verified`, `Assumed`, `External`).
  An unsupported or unknown value never turns into proof, and an assumption is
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
  compilation pays no contract-processing cost.

### Verification IR (`compiler/include/nirqoba/NVE/VerificationIR.h`, `lib/NVE/VerificationIR.cpp`)

Stage-independent records and a canonical manifest:

- Obligation kinds: `Require`, `Assert`, `Ensure`, `Invariant`, `Reject`.
  Trust: `Verified`, `Assumed`, `External`.
- Manifest header `NVE-MANIFEST-V3|<fnv1a64 digest>|<record count>`. The bump
  records the addition of the `reject` obligation kind; the 24-field record
  layout is unchanged.
- Records are sorted canonically by obligation `function_symbol` then `id`.
- Each record has 24 `;`-separated fields (including location, proof state,
  dependencies, explanation/guidance, reachable flag, `contract_id`,
  `contract_scope` and trust); every field byte outside `[A-Za-z0-9_.-]` is
  percent-encoded so separators and newlines cannot appear inside a field.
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

### MLIR and LLVM integration

- `TirToMlir` attaches `nirqoba.nve_obligations` (per function with obligations)
  and `nirqoba.nve_manifest` (module attribute, always present, including the
  canonical empty manifest for programs without obligations) and translates
  `VerifyObligation` to no runtime code.
- `LLVMEmitter` copies the MLIR manifest string into LLVM named metadata
  `nirqoba.nve` as an `MDString`. LLVM passes preserve named metadata, so the
  manifest survives optimization at `-O0`, `-O2` and with debug info.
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
- `--verbose` reports `nve: obligations=N proven=N contradicted=N unproven=N unsupported=N verified_functions=N`.
- `Reject` marker comments render as `// nve #1 reject state=proven` and carry
  the same kind/source/contract/trust metadata as other markers.

## Guarantees and design constraints

- **Compile-time only.** `VerifyObligation` produces no instructions;
  verification conditions, `old()` snapshots and call-site checks are never
  evaluated at runtime and side-effecting expressions are never evaluated by
  the verifier. No runtime check is inserted for an unproven contract.
- **Strictness.** Any obligation that is not `Proven` and is not an assumed
  entry precondition fails compilation with a specific diagnostic code
  (`NRQ3050` unproven, `NRQ3051` contradicted, `NRQ3052` unsupported).
  Unsupported/unknown never becomes an assumption, and assumed preconditions
  are tracked as trust `Assumed` and must be discharged at call sites. Reject
  obligations have no assumed-precondition exemption: an unproven or
  unsupported forbidden predicate fails closed, and a true forbidden predicate
  fails with category `forbidden_state`.
- **Mandatory obligations cannot disappear.** Canonical manifest comparison at
  every stage and TIR table/marker pairing make dropping or changing an
  obligation an internal integrity error (`NRQ3053`); contract identity, scope
  and trust survive TIR -> MLIR -> LLVM unchanged.
- **Every return path.** Postconditions are deferred and checked on every
  applicable successful return path; early returns, merged branches and
  mutations are part of the checked state. `old()` uses a shallow abstract
  entry snapshot, not an object copy.
- **Stage and build-mode agreement.** Verification runs before lowering, so
  `check`, `build`, `run`, debug/release and optimization levels share one
  result; integrity checks confirm nothing changes downstream.
- **Compositional reuse.** Summaries are fingerprinted by definition and
  dependencies, invalidated when those change, and marked unusable when a
  contract or invariant is not proven on every return; no stale summary is
  trusted across a change.
- **Preserved architecture.** HMMM + CDMM, deterministic ownership, the existing
  compiler/runtime architecture and the Windows x64 target are unchanged. No
  external-language workaround is used.

## Not present in `1.175-beta`

`verify runtime`, `verify hybrid`, `assume`, runtime/hybrid/conditional rejection
policies, runtime enforcement, provenance/taint tracking (Phase 6),
security policies/capabilities/effects, machine-checkable proof certificates,
verified lowering, advanced concurrency/termination/liveness reasoning,
SMT/theorem proving and cross-module summary persistence beyond the compilation
unit remain future NVE phases. They are not silently approximated. Native Linux
validation for `1.175-beta` is deferred in `TODO_FOR_LINUX.md`; macOS remains
out of scope, and Windows x64 is the only validated target.
