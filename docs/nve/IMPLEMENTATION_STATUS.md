# NVE Implementation Status (`1.175-beta`)

Milestone: **NVE Milestone 1.171-beta** (Phases 0-5; Phase 5 rejection engine),
with compiler-correctness maintenance in **`1.175-beta`**.
Branch: `main`. Target: Windows x64 (`x86_64-pc-windows-msvc`).
Version label: `1.155-beta` -> `1.159-beta` (Phases 0-3) -> `1.163-beta` (Phase 4)
-> `1.171-beta` (Phase 5) -> `1.175-beta` (unreachable-clause marker
preservation and non-root-module closure link-symbol fixes).

## Phase summary

| Phase | Scope | Status |
|---|---|---|
| 0 | Codebase recon and audit of existing integer/verification/compiler strata | Complete; findings recorded in `reports/nve-1.159-beta.md` and `docs/nve/ARCHITECTURE.md` |
| 1 | Formal semantics, strict `verify { require ...; assert ...; }` syntax and sema | Complete for strict static subset; later-phase syntax rejected |
| 2 | Verification IR preserved through AST -> TIR -> MLIR -> LLVM with integrity checks | Complete; manifest is `NVE-MANIFEST-V3` with contract metadata and the `reject` obligation kind |
| 3 | Conservative static verification engine and structured diagnostics | Complete for supported subset; documented limitations remain |
| 4 | Contracts, `old()`, scoped/loop/object-state invariants, mutation-aware postconditions, call-site precondition discharge, compositional summaries | Complete for the supported static subset; unsupported forms fail closed |
| 5 | Rejection engine: `verify { reject P; }`, standalone `reject { forbid P; }`, fail-closed negative proofs, `forbidden_state` diagnostics, trust/summary/refinement integration | Complete for the strict static subset; runtime/hybrid/conditional/operation-form rejection rejected with `NRQ2022`; unsupported forms fail closed |
| Maintenance | `1.175-beta` compiler-correctness fixes: keep `VerifyObligation` markers for verify clauses after terminators; preserve generated link symbols for closures in non-root modules | Complete; TIR no longer drops vacuous obligations or double-qualifies closure symbols, covered by `nve_verify_unreachable_clauses`/`_o2` and closure fixtures |
| Later | Runtime verification, hybrid mode, `assume`, provenance/taint (Phase 6), policies/effects, proof certificates | Not implemented; deliberately absent |

## What is implemented

### Frontend and semantics

- `VerifyStmt`/`VerifyClause` AST nodes (kinds `require`, `assert`, `ensure`,
  `invariant`, `reject`, with standalone-reject flag for
  `reject { forbid ...; }`) plus `OldExpr`/`ResultExpr`; parser `parse_verify`
  accepts the five verify clause kinds with `;` and `parse_reject` accepts a
  standalone `reject { forbid ...; }` block, rejecting empty/malformed forms
  (`NRQ2021`).
- Single-diagnostic rejection of `verify runtime`, `verify hybrid`, unknown
  clauses such as `assume`, `reject runtime/hybrid`, `forbid runtime/hybrid`,
  conditional `reject/forbid ... if|when`, operation-form `reject` and `forbid`
  inside `verify` (`NRQ2022`), with balanced block skipping.
- Contextual `verify` and `reject` keywords (usable as identifiers).
- `check_verify`: `bool` condition check including reject/forbid, rejects
  comptime and async contexts (`NRQ3049`), rejects nested/loop `ensure`,
  classifies `invariant` as object-state (`self` method body), loop (direct
  loop body) or scoped (nested block), rejects function-scope `invariant`
  without `self`, enforces reject/forbid placement like local
  `require`/`assert`, and enforces `old()`/`result` placement and operand
  restrictions (`NRQ3049`) including their invalidity in reject clauses.
- `AstPrinter` and comptime/generic-instantiation paths handle `VerifyStmt` and
  the new contract expressions.

### Verification IR and pipeline

- `compiler/include/nirqoba/NVE/VerificationIR.h` and
  `compiler/lib/NVE/VerificationIR.cpp`: obligation/function records, four proof
  states, five obligation kinds (including `Reject`), three trust
  classifications, summary counting, FNV-1a 64-bit digest, percent-encoded
  canonical manifest (`NVE-MANIFEST-V3`, same 24 fields including
  `contract_id`, `contract_scope`, trust), decoder and manifest comparison.
- TIR: `OpKind::VerifyObligation`, function verification table,
  `tir::Builder` emission with contract metadata, `tir::Printing` inspection
  comments, `tir::Verifier` table/marker/source/contract consistency checks
  (`NRQ3053`), including metadata-only markers for verification statements
  skipped after terminators in `1.175-beta`. Non-root-module closure/thunk
  declarations keep their generated module-prefixed link symbol so lowering
  does not qualify them twice and break obligation pairing.
- `TirToMlir`: per-function `nirqoba.nve_obligations`, always-present module
  `nirqoba.nve_manifest`, no runtime code for obligations.
- `LLVMEmitter`: LLVM named metadata `nirqoba.nve`.
- `CompilationPipeline`: expected manifest derived from Sema/verification
  results and checked at TIR lowering, MLIR translation, MLIR optimization,
  MLIR lowering, LLVM translation and LLVM optimization/LTO; verbose `nve:`
  summary.

### Static engine

- `compiler/include/nirqoba/NVE/IntegerDomain.h` /
  `compiler/lib/NVE/IntegerDomain.cpp`: portable interval domain for signed and
  unsigned integers (8-64 bits and type bounds), exact arithmetic with
  overflow/underflow/division-by-zero detection, bitwise/shift handling, casts,
  comparisons, three-valued booleans.
- `compiler/include/nirqoba/NVE/StaticVerifier.h` /
  `compiler/lib/NVE/StaticVerifier.cpp`: abstract interpreter over typed AST;
  per-variable ranges/truth/nullability/literal lengths plus path-indexed state
  for struct/`self` fields and fixed-array constant indices; unsupported state;
  assignments/mutation; branches/else refinement/merge; loops with conservative
  widening; early returns; unreachable paths; structured diagnostics
  `NRQ3050`-`NRQ3052`.
- **Preconditions:** function-scope `require` is checked at its declaration
  point; a contradicted requirement fails (`NRQ3051`). An unproven entry
  precondition is recorded as `Unproven` with trust `Assumed`
  (`assumed_precondition`, rule `precondition_assumed`) and becomes a body fact.
  Direct non-method call sites discharge callee function-scope preconditions and
  record `call-site` obligations sharing the callee `contract_id`; repeated
  obligations are deduplicated. Preconditions over callee-local bindings are
  internal and are not call-site contracts. Preconditions are cached per
  declaration. Method/receiver and indirect calls are not discharged at call
  sites; their callee clauses stay recorded as `Assumed`.
- **Postconditions and return guarantees:** `ensure` is deferred and checked at
  every applicable successful return path with `result` bound to that path's
  returned expression. Early/multiple returns, branches (merged states) and
  mutations are all reflected; a postcondition is proven only when every
  applicable return path proves it. Non-returning/failure paths are not
  postcondition return points.
- **`old()`:** a shallow snapshot of the abstract entry state backs
  `old(variable)`, `old(field)` and `old(fixed_array[constant])` without copying
  runtime objects; entry preconditions/object invariants refine the snapshot.
  Nested `old()`, `result` inside `old()`, and non-trackable operands are
  rejected.
- **Invariants:** loop invariants are proven at base, preservation
  (including `continue`), `break` and exit; scoped invariants at declaration,
  normal exit and abrupt exits; object-state invariants (methods with `self`)
  are assumed at entry and proven at every successful return. Unproven
  invariants fail (`NRQ3050`).
- **Mutation, aliasing, external calls:** writes update tracked paths; writes
  through pointers invalidate address-taken facts (`mutation_invalidated`);
  pointer/mutable-reference field access in contracts is unsupported; mutable
  references left untouched are not invalidated; external/impure calls in
  contract paths are unsupported. Overflow in contract expressions is reported
  as `overflow`.
- **Compositional summaries:** pure scalar user-function summaries are keyed by
  symbol and argument ranges, validated by definition/dependency fingerprints,
  and invalidated (with dependents) when an implementation or contract changes.
  A summary is unusable when any contract/invariant is not proven on every
  path, and a summary containing reject clauses is usable only when every
  reject clause is `Proven`; call sites do not rely on an unusable summary.
  Summary results carry return ranges, established contract facts and failure
  reasons.
- **Rejection engine (Phase 5):** `verify { reject P; }` and
  `reject { forbid P; }` require `P` (type `bool`) to be **provably false** at
  the clause point. Predicate false -> `Proven`, state refined with `P=false`,
  zero runtime code; predicate true -> `Contradicted` category
  `forbidden_state` and `NRQ3051`; unknown -> `Unproven` (`NRQ3050`);
  unmodelable/impure/external -> `Unsupported` (`NRQ3052`) preserving the
  underlying category. Reject clauses use the existing abstract interpreter,
  ranges, branch refinement, early returns, loops, mutation/alias
  invalidation, contracts and summaries; unreachable reject clauses are
  vacuous `Proven` (`reachable=false`); accepted proofs depending on assumed
  preconditions inherit trust `Assumed`; reject clauses never receive the
  top-level `require` assumption exemption. Diagnostics use
  `reject obligation '...'` wording and guidance.
- **Overhead controls:** functions without clauses skip contract collection,
  scope frames, deferred contract state and entry snapshots; precondition
  results are cached; summaries are reused across call sites; `old()` uses an
  abstract snapshot rather than an object copy.
- `Diagnostics/Diagnostic.h`: codes `NRQ2021`, `NRQ2022`, `NRQ3049`-`NRQ3053`
  (including `NRQ3051` category `forbidden_state` for rejected forbidden states).

### Tests

- Unit suite `tests/unit/nve_test.cpp`: 91 tests in `NveIntegerDomain`,
  `NveVerificationIR`, `NveStaticVerifier`, `NveContractVerification`,
  `NveTirIntegrity` and `NveRejection` suites, wired into
  `tests/CMakeLists.txt`, including contract identities, trust, `old()`/`result`,
  invariants, call-site discharge, summary cache reuse/invalidation,
  dependency cascade, manifest V3 roundtrip/tamper, rejection outcome
  inversion, branch refinement, standalone forbid blocks, mutation/aliasing,
  loops, contracts/trust, summaries, unsupported/conditional forms and
  async/comptime/type/context validation.
- Integration fixtures: 51 positive and 92 negative `nve_*` fixtures (143
  total) under `tests/integration/{positive,negative}` (including 8 positive and
  21 negative `nve_reject_*` fixtures and the two `1.175-beta`
  `nve_verify_unreachable_clauses`/`_o2` fixtures) covering rejection
  proven/unproven/contradicted/unsupported outcomes, standalone reject blocks,
  control flow/early returns/unreachable paths, loops, mutation/aliasing
  invalidation, contracts/trust, summaries, unsupported/conditional modes,
  malformed syntax, type/context/`old()`/`result`, async/comptime, TIR
  markers and `NVE-MANIFEST-V3` consistency at debug/release/`-O0`/`-O2`,
  plus all earlier `nve_verify_*` and `nve_contract_*` coverage. The
  `1.175-beta` qualification run passes 91/91 `Nve` unit tests and 143/143
  `nve_*` integration fixtures on Windows x64.

### Benchmarks and documentation

- `benchmarks/nve/` compile-time and peak-memory harness comparing the
  `1.155-beta` baseline compiler (`1a86180b`) and the previous `1.163-beta`
  record with this milestone on ordinary, verified, contract-heavy and
  call-heavy corpora (median of seven runs and peak working set), with
  historical measurements in `results.json`, milestone measurements in
  `results-1.171-beta.json`, and methodology in its README.
- Required documentation: `docs/nve/ARCHITECTURE.md`, `THREAT_MODEL.md`,
  `SEMANTICS.md`, `IMPLEMENTATION_STATUS.md`, `VERIFICATION_MATRIX.md`;
  roadmap implementation status; `docs/TODO.md`, `TODO_FOR_LINUX.md`,
  `docs/VERSION_LOG_v2.md`; phase report `reports/nve-1.171-beta.md` and
  the `1.175-beta` dependency-closure report
  `reports/dependency-closure-1.175-beta.md`. No new NVE benchmark numbers
  were produced for `1.175-beta`; the recorded `1.171-beta` measurements
  remain historical.

## Known limitations (not defects against `1.175-beta` scope)

The verifier is deliberately conservative. The following are **not** proven in
this milestone and fail compilation with `NRQ3050`/`NRQ3052`, or are documented
trust assumptions:

- Values derived from function parameters or globals without a proven guard,
  earlier proven requirement, entry precondition or object invariant.
- Dynamic-bound loops and loop-derived equalities beyond exact constant-bound
  loops; loop invariants that cannot be proven fail at base/preservation/break.
- Narrowing casts where truncation is possible; `@Nullable` refinement after
  `p != nullptr` guards; fixed-array `.length` (type error `NRQ3015`);
  `length(arr)` builtin; variable string/owned-array `.length`.
- Dynamic indexing, pointer dereferences, mutable-reference field access and
  pointer/aggregate expressions that are not tracked state paths in contracts;
  mutation through pointers invalidates facts instead of being modelled.
- External/FFI/body-less calls, impure function summaries, builtins not modeled
  by the domain, and calls in contract conditions that cannot be evaluated
  statically.
- Division/overflow in callees or contract expressions that may fail for some
  input range.
- Method/receiver and indirect calls are not discharged at call sites; their
  callee preconditions remain recorded as `Assumed`.
- `old()` only accepts trackable state paths at function entry; nested `old()`,
  `result` inside `old()`, and arbitrary expression copies are rejected.
- Recursive calls are not summarised; summaries are per compilation unit.
- Unreachable paths — including unreachable reject clauses — are vacuous
  (recorded, not an error) by design. Since `1.175-beta`, their metadata-only
  markers are emitted before block terminators after `return`/`break`/
  `continue`, so this remains an internal integrity obligation rather than an
  `NRQ3053` failure.
- Rejection is strictly static and supports only `verify { reject P; }` and
  standalone `reject { forbid P; }`. Runtime/hybrid/conditional/operation-form
  rejection is rejected (`NRQ2022`), not modeled; there is no runtime policy
  engine, counterexample witness or proof certificate.

## Explicitly absent (future NVE phases)

`verify runtime`, `verify hybrid`, `assume`, runtime/hybrid/conditional
rejection policies, runtime enforcement, provenance and taint tracking
(Phase 6), security policies/capabilities/effects, machine-checkable proof
certificates, verified lowering, advanced concurrency/termination/liveness
reasoning, SMT/theorem proving, cross-module summary persistence beyond
link-symbol declaration maps, and native Linux validation. Native Linux
validation for `1.175-beta` is deferred in `TODO_FOR_LINUX.md`; macOS remains
out of scope, and Windows x64 is the only validated target.
