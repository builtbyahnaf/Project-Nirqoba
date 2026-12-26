# NVE Milestone 1.163-beta: Contracts, Invariants, and State Verification

Release label `1.159-beta` -> `1.163-beta`. Branch `main`, starting commit
`8833efb8 docs(nve): record NVE limitations in deferral TODO`. Target: Windows
x64 (`x86_64-pc-windows-msvc`). Numeric project version remains `0.431.0`.

## Summary

This milestone implements **NVE Phase 4** on top of the strict static
verification foundation from `1.159-beta`, without starting Phase 5:

- `verify { ... }` accepts `require`, `assert`, `ensure` and `invariant`
  clauses with `old(...)` and `result` expressions.
- Function preconditions are checked at their declaration point; an unproven
  entry precondition is recorded as trust `Assumed` and must be discharged by
  callers. Direct non-method call sites discharge callee function-scope
  preconditions and record traceable call-site obligations.
- Postconditions are proven on every applicable successful return path,
  including early/multiple returns, branch merges and mutations.
- Loop invariants (base, preservation, `break`, exit), scoped invariants
  (declaration, normal exit, abrupt exits) and object-state invariants on
  `self` methods are checked.
- `old()` reads a shallow abstract snapshot of the entry state for trackable
  state paths; it never copies runtime objects.
- Pointer writes invalidate address-taken facts; pointer/mutable-reference field
  access and external/impure calls in contracts fail closed.
- Compositional summaries are fingerprinted, invalidated with dependents, and
  unusable as proof sources when a contract/invariant is not proven on every
  path.
- Verification metadata is extended to `NVE-MANIFEST-V2` (contract identity,
  scope and trust) and checked across TIR, MLIR and LLVM.
- Overhead controls keep clause-free functions on the ordinary path and reuse
  summaries/preconditions; benchmarks cover four corpora.

Deliberately **not** implemented (Phase 5+): `verify runtime`, `verify hybrid`,
`assume`, `reject` and the rejection engine, runtime enforcement, provenance/
taint tracking, security policies/capabilities/effects, proof certificates,
verified lowering, advanced concurrency/termination/liveness reasoning,
SMT/theorem proving, and cross-module summary persistence. HMMM + CDMM,
deterministic ownership and the existing compiler/runtime architecture are
unchanged.

## Environment and starting point

- Starting commit: `8833efb8` (`docs(nve): record NVE limitations in deferral
  TODO`) on `main`.
- Baseline compiler for benchmarks: `1.155-beta`, built from `1a86180b` in a
  separate worktree (`..\nirqoba-baseline-1155`).
- Candidate compiler: `Nirqoba version 1.163-beta`, built on Windows 11
  (`Windows-11-10.0.26300-SP0`) with MSVC and LLVM/MLIR `23.1.4`.
- Only the release label in the root `CMakeLists.txt` changed
  (`1.159-beta` -> `1.163-beta`); numeric project version remains `0.431.0`.
- Pre-existing unrelated worktree changes (`compiler/lib/CLI/Driver.cpp`,
  `docs/compiler/cli.md`, `tests/unit/cli_test.cpp`, and the existing Altair
  entries in `docs/TODO.md`) were preserved untouched and are not part of this
  milestone's commits.

## Phase 0: Reconnaissance findings

The Phase 4 start audited the `1.159-beta` verification stack before changing
code:

- **Where contracts belong.** `TypeChecker::check_verify` is the single place
  that validates `verify` block placement, condition type, async/comptime
  contexts, and `old()`/`result` usage. It was extended in place rather than
  introducing a parallel semantic pass.
- **How obligations flow.** Sema produces verification sites; TIR stores an
  obligation table/markers; `TirToMlir` attaches per-function and module
  attributes; `LLVMEmitter` emits named metadata `nirqoba.nve`; the
  `CompilationPipeline` compares an expected canonical manifest at every stage.
  Phase 4 extends these existing records rather than adding a second channel.
- **What the static verifier could express.** The Phase 3 `StaticVerifier`
  tracked scalar ranges/truth/nullability/literal lengths and path-indexed
  fields with branch refinement and conservative loop widening. Phase 4 adds
  contract state paths, deferred return checks, entry snapshots, invariant
  checking and summaries on top of that abstract state.
- **Key gaps found and resolved:**
  - contract clauses beyond `require`/`assert` were rejected;
  - no entry-state snapshot or deferred per-return checking existed;
  - call sites did not discharge callee preconditions;
  - summaries had no contract completeness signal;
  - obligation records had no contract identity/scope/trust fields.
- **Boundaries kept:** no runtime verification code, no rejection engine, no
  changes to HMMM/CDMM or ownership semantics, and no new dependencies.

## Implemented architecture and semantics

### Frontend, AST and Sema

- Files: `compiler/include/nirqoba/Frontend/Ast.h`,
  `compiler/lib/Frontend/Parser.cpp`, `compiler/lib/Frontend/AstPrinter.cpp`,
  `compiler/lib/Sema/TypeChecker.cpp`, `compiler/lib/Frontend/Comptime.cpp`
  (comptime/generic instantiation paths).
- `VerifyClause` kinds: `require`, `assert`, `ensure`, `invariant`. `OldExpr`
  and `ResultExpr` AST nodes carry `old(x)` and `result` in contract clauses.
- Strict parsing keeps malformed blocks as `NRQ2021` and later-phase modes/
  clauses (`verify runtime`, `verify hybrid`, `assume`, `reject`) as a single
  `NRQ2022` with balanced block skipping.
- `check_verify` enforces bool conditions, rejects comptime/async contexts,
  classifies `invariant` as object-state (`self` method body), loop (loop body)
  or scoped (nested block), rejects function-scope `invariant` without `self`,
  rejects nested/loop `ensure`, and validates `old()`/`result` placement and
  operands (`NRQ3049`).

### Verification IR and pipeline

- Files: `compiler/include/nirqoba/NVE/VerificationIR.h`,
  `compiler/lib/NVE/VerificationIR.cpp`, `compiler/lib/TIR/Builder.cpp`,
  `compiler/lib/TIR/Verifier.cpp`, `compiler/lib/TIR/Printing.cpp`,
  `compiler/lib/MLIR/TirToMlir.cpp`, `compiler/lib/LLVM/LLVMEmitter.cpp`,
  `compiler/lib/Driver/CompilationPipeline.cpp`.
- Obligation records carry `contract_id`, `contract_scope` and trust in
  addition to the Phase 2/3 fields. `contract_id` is `nve-<fnv1a64>` derived
  from the function symbol, clause kind, scope, location and source.
- Canonical `NVE-MANIFEST-V2` has 24 fields per record, sorted by
  `function_symbol` then `id`, percent-encoded and digest-checked; the decoder
  rejects malformed input and the comparator reports missing/extra/changed.
- Contract metadata is preserved through TIR tables/markers, MLIR per-function
  and module attributes and LLVM named metadata `nirqoba.nve`; stage integrity
  checks report `NRQ3053` on mismatch.

### Contract and invariant engine

- Files: `compiler/include/nirqoba/NVE/StaticVerifier.h`,
  `compiler/lib/NVE/StaticVerifier.cpp`,
  `compiler/include/nirqoba/NVE/IntegerDomain.h`,
  `compiler/lib/NVE/IntegerDomain.cpp`.
- **Preconditions (`require`).** Function-scope `require` is checked at its
  declaration point; a contradicted requirement fails `NRQ3051`. An unproven
  entry precondition is recorded as `Unproven` with trust `Assumed`, category
  `assumed_precondition`, rule `precondition_assumed`, and becomes a body fact.
  Proofs that depend on it inherit trust `Assumed`. Direct non-method call sites
  discharge callee function-scope preconditions and record call-site obligations
  sharing the callee clause `contract_id` (deduplicated, cached per
  declaration). Preconditions referencing callee-local bindings are internal
  obligations and are not call-site contracts. Method/receiver and indirect
  calls are not discharged at call sites; their callee clauses remain `Assumed`.
- **Postconditions and return guarantees (`ensure`).** Deferred over every
  applicable successful return path with `result` bound to that path's returned
  expression. Early/multiple returns, branch merges and mutations are reflected;
  one failing or unproven return path fails the postcondition. Non-returning
  and failure paths are not postcondition return points.
- **`old()`.** Backed by an immutable shallow abstract entry-state snapshot
  (no runtime object copies). Supports trackable state paths: variables,
  `field` paths and fixed-array constant indices; entry preconditions and
  object invariants refine the snapshot. Nested `old()`, `result` inside
  `old()` and non-trackable operands are rejected.
- **Invariants.** Loop invariants are proven at base, preservation (including
  `continue`), `break` and exit. Scoped invariants at declaration, normal exit
  and abrupt exits. Object-state invariants (methods with `self`) are assumed at
  entry and proven at every successful return. Unproven invariants fail
  `NRQ3050`.
- **Mutation, aliasing, externals.** Writes update tracked paths; writes through
  pointers invalidate address-taken facts with category `mutation_invalidated`.
  Pointer/mutable-reference field access in contracts is unsupported; mutable
  references left untouched are not invalidated; external/impure calls in
  contract paths are unsupported; overflow in contract expressions is reported
  as `overflow`.
- **Compositional summaries.** Pure scalar user-function summaries are keyed by
  symbol and argument ranges, validated by definition/dependency fingerprints,
  and invalidated with dependents when an implementation or contract changes.
  A summary is unusable when any contract/invariant is not proven on every
  path; call sites do not rely on unusable summaries. Summary results carry
  return ranges, established contract facts and failure reasons.
- **Overhead controls.** Functions without clauses skip contract collection,
  scope frames, deferred contract state and entry snapshots; preconditions are
  cached; summaries are reused across call sites; `old()` uses an abstract
  snapshot rather than an object copy.
- **Diagnostics.** `NRQ3050` (unproven), `NRQ3051` (contradicted), `NRQ3052`
  (unsupported), `NRQ3053` (pipeline integrity), `NRQ3049` (placement/typing),
  `NRQ2021`/`NRQ2022` (syntax/unsupported clauses).

## Tests and validation

### Unit tests

`tests/unit/nve_test.cpp` (wired into `tests/CMakeLists.txt`) has 75 tests in
the `NveIntegerDomain`, `NveVerificationIR`, `NveStaticVerifier`,
`NveContractVerification` and `NveTirIntegrity` suites. Phase 4 coverage
includes:

- precondition assumption and trust propagation to dependent proofs;
- call-site discharge, contradiction, unproven callers, aggregate arguments,
  loop deduplication and skipping callee-local preconditions;
- postconditions proven on every return path, contradicted on one path,
  unsupported control flow, deferred clause ids in source order;
- `old()` with `result`, struct parameter fields, unsupported locals, invalid
  nested/`result` uses;
- object-state invariants on every return, scoped invariants, loop invariant
  base/preservation/break, ordinary clause-free functions recording no contract
  obligations;
- summary cache reuse, invalidation, dependency cascade and unusable summaries
  when contracts are not proven;
- call-site obligations surviving lowering, tampered TIR record/marker
  detection (`NRQ3053`).

Command run: `build/msvc-dev/tests/nirqoba_unit_tests.exe Nve` -> **75/75
passed**.

### Integration fixtures

Under `tests/integration/{positive,negative}/`:

- 39 positive and 71 negative `nve_*` fixtures in total;
- 19 positive and 32 negative `nve_contract_*` fixtures covering preconditions
  (assumed, contradicted local, call site proven/guarded/aggregate/dedup/local
  precondition/contradicted/unproven), postconditions (`old()`/`result`,
  multiple returns, branch merge, mutation, contradicted return, unsupported
  flow, loop/nested `ensure`), invariants (loop base/preservation/continue/break, scoped
  exit/break, object-state return), aliasing/pointer writes, mutable references,
  external/impure calls, overflow, `old()` validity, summary unusable cases,
  placement/malformed clauses, and release/debug/`-O0`/`-O2` consistency.

Command run: `python tests/run_tests.py --compiler
build/msvc-dev/bin/nirqoba.exe --skip-memory-model --filter nve` -> **115/115
passed** before the added loop-invariant `continue` fixture (all then-existing
109 `nve_*` fixtures including all 50 `nve_contract_*` fixtures, plus unrelated
fixtures matched because their names contain the substring `nve`, e.g.
`*conversion*`). The added `nve_contract_loop_invariant_continue_fail` fixture
was then run with the other loop-invariant fixtures: 5/5 passed. The full unrelated suite was not re-run for this
report.

### Version and tooling checks

- `build/msvc-dev/bin/nirqoba.exe --version` prints
  `Nirqoba version 1.163-beta` (LLVM/MLIR `23.1.4`, target
  `x86_64-pc-windows-msvc`).
- Release/debug/`-O0`/`-O2` consistency is covered by the
  `nve_contract_consistency_*` fixtures.
- No full-suite or complete-test-suite runs were repeated during this
  milestone's finalization; focused Nve suites were run after the last code and
  fixture changes.

## Benchmarks

Harness: `benchmarks/nve/run_benchmark.py`, methodology in
`benchmarks/nve/README.md`, recorded results in `benchmarks/nve/results.json`.
Environment: Windows 11 (`Windows-11-10.0.26300-SP0`), Python 3.12.7, baseline
`Nirqoba version 1.155-beta`, candidate `Nirqoba version 1.163-beta`. Each
measurement uses 1 warmup and 7 runs; wall time is the median and memory is the
peak working set.

Corpora: ordinary 120-function program; verified program with 361 obligations;
contract-heavy program with 630 obligations; call-heavy program with 540
obligations (60 leaf + 60 mid functions, main calls each mid twice plus 60 leaf
calls).

| Workload | Baseline median | Candidate median | Peak working set | Delta |
|---|---:|---:|---:|---:|
| Ordinary program `check` | 50.334 ms | 63.648 ms | 26.336 MB -> 28.32 MB | +26.45% time |
| Ordinary program `build --emit=llvm-raw -O2` | 117.522 ms | 126.398 ms | 41.586 MB -> 43.578 MB | +7.55% time |
| Verified program `check` | ? | 72.886 ms | 31.219 MB | +14.51% vs ordinary candidate |
| Verified program `build -O2` | ? | 152.765 ms | 46.488 MB | +20.86% vs ordinary candidate |
| Contract-heavy `check` | ? | 99.561 ms | 33.203 MB | ? |
| Contract-heavy `build -O2` | ? | 169.105 ms | 48.27 MB | ? |
| Call-heavy `check` | ? | 62.122 ms | 27.527 MB | ? |
| Call-heavy `build -O2` | ? | 134.176 ms | 37.582 MB | ? |

Interpretation: the ordinary-program overhead is nonzero and recorded as
observed (contract-pass scaffolding, extra metadata and manifest work); it is
concentrated in `check` (which is dominated by front-end and verifier
processing), while the `-O2` build path grows less because LLVM work dominates.
Contract-heavy and call-heavy corpora stay well within linear scaling with
obligation/call counts, and peak memory growth is small (about 2 MB on the
ordinary program, up to ~6.7 MB for 630 obligations).

## Platform status

| Platform | Status |
|---|---|
| Windows x64 MSVC (`x86_64-pc-windows-msvc`), LLVM/MLIR 23.1.4 | Validated: build, unit tests, focused integration fixtures, benchmarks |
| Linux x64 | Source-compatible C++ implementation exists (no Windows-specific verification code), but native build/test/benchmark validation was not performed and is deferred in `TODO_FOR_LINUX.md`; benchmark harness memory counters are Windows-specific |
| macOS / other targets | Unsupported and out of scope for this milestone |

## Remaining limitations and deliberate non-goals

These are intentional scope boundaries for `1.163-beta`, not regressions:

- **Later-phase NVE features are absent:** `verify runtime`, `verify hybrid`,
  `assume`, `reject` and the Phase 5 rejection engine, runtime enforcement,
  provenance/taint tracking, security policies/capabilities/effects, proof
  certificates, verified lowering, advanced concurrency/termination/liveness
  reasoning, SMT/theorem proving, and cross-module summary persistence.
- **Conservative static precision:** unproven parameters/globals without a
  proven guard or entry assumption, dynamic-bound loops and loop-derived
  equalities beyond constant-bound loops, narrowing casts that may truncate,
  `@Nullable` refinement after null checks, fixed-array `.length` (also type
  error `NRQ3015`), `length(arr)`, variable string/owned-array `.length`,
  dynamic indexing, pointer dereference/mutable-reference field access in
  contracts, external/FFI/body-less calls, impure calls/summaries, builtins
  outside the modeled domain, and division/overflow that may fail for some
  input range.
- **Call-site limits:** method/receiver and indirect calls do not discharge
  preconditions; their callee clauses remain recorded as `Assumed`.
  Preconditions over callee-local bindings are internal obligations.
- **`old()` limits:** only trackable state paths at entry; shallow abstract
  snapshot; nested `old()`, `result` inside `old()`, and arbitrary expression
  copies are rejected.
- **Summaries:** recursive calls are not summarised; summaries are per
  compilation unit; unproven contracts make a summary unusable rather than
  trusted.
- **Unreachable paths** are vacuous (`Proven`, recorded as unreachable) by
  design and are not treated as errors.
- **Platform:** native Linux validation deferred; macOS and non-Windows-x64
  targets unvalidated.
- **Residual risk:** defects in the verifier's expression modeling, contract
  scoping/caching, snapshot handling or pipeline integrity checks are
  correctness bugs to be fixed with regression tests, not designed bypasses.

## Impact on future work

- Phase 5 can build on the existing `VerifyClause`/obligation/trust model and
  `NVE-MANIFEST-V2` metadata; no Phase 5 parser, runtime rejection or
  provenance/taint code was added here.
- The per-compilation-unit summary cache and contract metadata model leave
  cross-module summary persistence and method/indirect call discharge as the
  main compositional gaps for later work.
- `docs/TODO.md` records the conservative limits and deferred work;
  `TODO_FOR_LINUX.md` records the deferred Linux validation; the roadmap marks
  Phase 4 complete for the supported subset.

## Commit history

- Starting commit: `8833efb8 docs(nve): record NVE limitations in deferral TODO`.
- Ending commit: the final commit of this milestone series on `main` (the last
  commit touching the NVE implementation, tests, documentation, benchmarks and
  report; this report is updated in the final documentation commit).
- The milestone consists of 40+ atomic commits on `main` covering
  implementation, regression tests/fixtures, benchmarks, release label,
  documentation updates, report and deferrals. Nothing was pushed, published or
  released.
