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
  per-variable ranges/truth/nullability/literal lengths plus unsupported
  state; assignments/mutation; branches/else refinement/merge; loops with
  conservative widening; early returns; unreachable paths; pure scalar function
  summaries with fingerprint-validated cache and dependent invalidation;
  obligations with stable ids, dependencies, control-flow context, inferred
  values, rule, explanation and guidance; structured diagnostics `NRQ3050`-
  `NRQ3052`.
- `Diagnostics/Diagnostic.h`: codes `NRQ2021`, `NRQ2022`, `NRQ3049`-`NRQ3053`.

### Tests

- Unit suite `tests/unit/nve_test.cpp` (50 tests in `NveIntegerDomain`,
  `NveVerificationIR`, `NveStaticVerifier`, `NveTirIntegrity` suites), wired
  into `tests/CMakeLists.txt`.
- Integration fixtures: 18 positive and 41 negative `nve_verify_*` fixtures
  under `tests/integration/positive` and `negative` covering syntax, sema,
  constants/ranges, signed/unsigned boundaries, overflow/underflow/division by
  zero, contradictions, unproven/unsupported, branches, mutation, state
  merging, loops, early returns, definite initialization interactions, bounds
  and index rejected as unsupported, pointer/ownership/borrow reads rejected,
  function summaries, optimization/build-mode consistency, diagnostics,
  adversarial cases, runtime non-evaluation, IR metadata and the empty manifest.

### Benchmarks and documentation

- `benchmarks/nve/` compile-time and peak-memory harness comparing the
  `1.155-beta` baseline compiler (`1a86180b`) with this milestone, plus
  measurements recorded in `results.json` and documented in its README.
- Required documentation: `docs/nve/ARCHITECTURE.md`, `THREAT_MODEL.md`,
  `SEMANTICS.md`, `IMPLEMENTATION_STATUS.md`, `VERIFICATION_MATRIX.md`;
  roadmap implementation status; `docs/TODO.md`, `TODO_FOR_LINUX.md`,
  `docs/VERSION_LOG_v2.md`; phase report
  `reports/nve-1.159-beta.md`.

## Known limitations (not defects against `1.159-beta` scope)

The verifier is deliberately conservative. The following are **not** proven in
this milestone and fail compilation with `NRQ3050`/`NRQ3052`:

- Values derived from function parameters or globals without a proven guard or
  earlier proven requirement.
- Dynamic-bound loops and loop invariants; loop-derived equalities without exact
  constant bounds.
- Narrowing casts where truncation is possible (even `(300 as uint8) == (44 as
  uint8)`).
- `@Nullable` refinement after `p != nullptr` guards.
- Fixed-array `.length` (type error `NRQ3015`), `length(arr)` builtin
  (`unverified_call`), variable string/owned-array `.length`
  (`insufficient_information`).
- Any pointer/index/memory/aggregate expression in obligations.
- Any external/FFI/body-less function call, impure function summary, or calls
  to builtins not modeled by the domain.
- Division/overflow in callees that may fail for some input range.
- Unreachable paths are vacuous (recorded, not an error) by design.

## Explicitly absent (future NVE phases)

`verify runtime`, `verify hybrid`, contracts, `assume`, `ensure`, `invariant`,
`reject`, runtime rejection, provenance, taint tracking, security policies,
machine-checkable proof certificates, cross-module summaries beyond link-symbol
declaration maps, and native Linux validation.
