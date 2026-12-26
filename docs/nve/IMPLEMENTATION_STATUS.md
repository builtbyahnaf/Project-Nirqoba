# NVE Implementation Status (`1.163-beta`)

Milestone: **NVE Milestone 1.163-beta** (Phase 0-4).
Branch: `main`. Target: Windows x64 (`x86_64-pc-windows-msvc`).
Version label: `1.155-beta` -> `1.159-beta` (Phases 0-3) -> `1.163-beta` (Phase 4).

## Phase summary

| Phase | Scope | Status |
|---|---|---|
| 0 | Codebase recon and audit of existing integer/verification/compiler strata | Complete; findings recorded in `reports/nve-1.159-beta.md` and `docs/nve/ARCHITECTURE.md` |
| 1 | Formal semantics, strict `verify { require ...; assert ...; }` syntax and sema | Complete for strict static subset; later-phase syntax rejected |
| 2 | Verification IR preserved through AST -> TIR -> MLIR -> LLVM with integrity checks | Complete; manifest extended to `NVE-MANIFEST-V2` with contract metadata |
| 3 | Conservative static verification engine and structured diagnostics | Complete for supported subset; documented limitations remain |
| 4 | Contracts, `old()`, scoped/loop/object-state invariants, mutation-aware postconditions, call-site precondition discharge, compositional summaries | Complete for the supported static subset; unsupported forms fail closed |
| Later | Runtime verification, hybrid mode, `assume`, `reject`/rejection engine, provenance/taint, policies/effects, proof certificates | Not implemented; deliberately absent |

## What is implemented

### Frontend and semantics

- `VerifyStmt`/`VerifyClause` AST nodes (kinds `require`, `assert`, `ensure`,
  `invariant`) plus `OldExpr`/`ResultExpr`; parser `parse_verify` accepts the
  four clause kinds with `;`, rejecting empty/malformed forms (`NRQ2021`).
- Single-diagnostic rejection of `verify runtime`, `verify hybrid` and unknown
  clauses such as `assume`/`reject` (`NRQ2022`), with balanced block skipping.
- Contextual `verify` keyword (usable as identifier).
- `check_verify`: `bool` condition check, rejects comptime and async contexts
  (`NRQ3049`), rejects nested/loop `ensure`, classifies `invariant` as
  object-state (`self` method body), loop (direct loop body) or scoped (nested
  block), rejects function-scope `invariant` without `self`, and enforces
  `old()`/`result` placement and operand restrictions (`NRQ3049`).
- `AstPrinter` and comptime/generic-instantiation paths handle `VerifyStmt` and
  the new contract expressions.

### Verification IR and pipeline

- `compiler/include/nirqoba/NVE/VerificationIR.h` and
  `compiler/lib/NVE/VerificationIR.cpp`: obligation/function records, four proof
  states, four obligation kinds, three trust classifications, summary counting,
  FNV-1a 64-bit digest, percent-encoded canonical manifest
  (`NVE-MANIFEST-V2`, 24 fields including `contract_id`, `contract_scope`,
  trust), decoder and manifest comparison.
- TIR: `OpKind::VerifyObligation`, function verification table,
  `tir::Builder` emission with contract metadata, `tir::Printing` inspection
  comments, `tir::Verifier` table/marker/source/contract consistency checks
  (`NRQ3053`).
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
  path; call sites do not rely on an unusable summary. Summary results carry
  return ranges, established contract facts and failure reasons.
- **Overhead controls:** functions without clauses skip contract collection,
  scope frames, deferred contract state and entry snapshots; precondition
  results are cached; summaries are reused across call sites; `old()` uses an
  abstract snapshot rather than an object copy.
- `Diagnostics/Diagnostic.h`: codes `NRQ2021`, `NRQ2022`, `NRQ3049`-`NRQ3053`.

### Tests

- Unit suite `tests/unit/nve_test.cpp`: 75 tests in `NveIntegerDomain`,
  `NveVerificationIR`, `NveStaticVerifier`, `NveContractVerification`,
  `NveTirIntegrity` suites, wired into `tests/CMakeLists.txt`, including
  contract identities, trust, `old()`/`result`, invariants, call-site
  discharge, summary cache reuse/invalidation and dependency cascade.
- Integration fixtures: 39 positive and 71 negative `nve_*` fixtures under
  `tests/integration/{positive,negative}` (including 19 positive and 32
  negative `nve_contract_*` fixtures) covering preconditions (valid,
  contradicted, assumed, deduplicated), postconditions (valid, contradicted,
  multiple/early returns, branch merge, mutation, `old()` scalar/aggregate),
  scoped/loop/object-state invariants (positive and base/preservation/continue/break/exit
  failures), aliasing/mutable refs, external/impure calls, overflow,
  placement/malformed/`old()` validation, call-site propagation, summary
  unusable cases, release/debug/`-O0`/`-O2` consistency, plus all earlier
  `nve_verify_*` syntax, sema, range, summary, IR metadata and runtime
  non-evaluation coverage.

### Benchmarks and documentation

- `benchmarks/nve/` compile-time and peak-memory harness comparing the
  `1.155-beta` baseline compiler (`1a86180b`) with this milestone on ordinary,
  verified, contract-heavy and call-heavy corpora (median of seven runs and
  peak working set), with measurements in `results.json` and methodology in
  its README.
- Required documentation: `docs/nve/ARCHITECTURE.md`, `THREAT_MODEL.md`,
  `SEMANTICS.md`, `IMPLEMENTATION_STATUS.md`, `VERIFICATION_MATRIX.md`;
  roadmap implementation status; `docs/TODO.md`, `TODO_FOR_LINUX.md`,
  `docs/VERSION_LOG_v2.md`; phase report `reports/nve-1.163-beta.md`.

## Known limitations (not defects against `1.163-beta` scope)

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
- Unreachable paths are vacuous (recorded, not an error) by design.

## Explicitly absent (future NVE phases)

`verify runtime`, `verify hybrid`, `assume`, `reject` and the Phase 5 rejection
engine/runtime enforcement, provenance and taint tracking, security
policies/capabilities/effects, machine-checkable proof certificates, verified
lowering, advanced concurrency/termination/liveness reasoning, SMT/theorem
proving, cross-module summary persistence beyond link-symbol declaration maps,
and native Linux validation.
