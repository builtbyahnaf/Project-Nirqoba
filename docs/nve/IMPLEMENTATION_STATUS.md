# NVE Implementation Status (`1.178-beta`)

Milestone: **NVE Milestone 1.178-beta** (Phases 0-6; Phase 6 provenance and
taint engine), with Phase 5 rejection and static verification maintained.
Branch: `main`. Target: Windows x64 (`x86_64-pc-windows-msvc`).
Version label: `1.155-beta` -> `1.159-beta` (Phases 0-3) -> `1.163-beta` (Phase 4)
-> `1.171-beta` (Phase 5) -> `1.175-beta` (maintenance) -> `1.178-beta`
(Phase 6 provenance and taint engine).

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
| 6 | Provenance and taint engine: origins, contexts, propagation, context-specific sanitizers, sensitive sinks, interprocedural summaries, FFI/external handling, SQL protection | Implemented for the reviewed catalog and standard-library APIs; `NRQ3060`; compile-time only and manifest/TIR-integrity preserving. Partial for sink families without standard-library bindings; runtime taint tracking deferred to Phase 7 |
| Later | Runtime verification/enforcement, hybrid mode, `assume`, runtime provenance checks (Phase 7), policies/effects, proof certificates | Not implemented; deliberately absent |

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

### Provenance and taint engine (Phase 6, `1.178-beta`)

- **Public model** (`compiler/include/nirqoba/NVE/Provenance.h`): origin
  masks (constant, user/network/filesystem/database/environment/external
  library/FFI/secret/serialized/process-output/unknown), 15 sink/render
  contexts, `TrustFormula`, per-context `Requirement`,
  `ClosureBinding`/`ClosureInfo`, `Provenance`, `SinkObligation`,
  `FunctionSummary`, pimpl `ProvenanceEngine` and measurement counters
  (`functions_analyzed`, `summaries_computed`, `summary_cache_hits`,
  `violations_reported`, `diagnostics_checked`, `memory_entries`,
  `elapsed_milliseconds`).
- **Analysis** (`compiler/lib/NVE/Provenance.cpp`): requirement/trust
  algebra, provenance join, reviewed standard-library/DB/FFI catalog,
  flow-sensitive state with deterministic slots and pointees, assignments,
  expressions, strings/arithmetic/conversions, fields, containers/builders,
  pointer/reference aliasing, closure captures and escaping closures,
  branches/joins, loops (muted fixed point capped at 24 then final pass),
  early returns/goto conservative join, `attempt` inline/grouped handlers,
  `defer` execution at scope exit in reverse order, memory-index checks,
  cross-module/package calls, summaries with per-declaration cache and
  recursion guard (uncached conservative summary), library/external/generic
  template/no-body conservative handling, FFI return/out-parameter/pointer
  writes, and closure shape summary refresh.
- **Sanitizers** (`lib/std/sanitize.nrqba`): real implementations of
  `html_text`, `html_attribute`, `js_string`, `sql_identifier`,
  `path_segment` and `shell_argument`, each registered for exactly one
  context. Arbitrary user functions, transforms, validation and normalization
  never grant sanitizer guarantees; transforms invalidate earlier guarantees
  unless the input was trusted.
- **SQL protection**: existing SQLite APIs only. `Database_exec` and
  `Database_prepare` are `SqlSyntax | SqlIdentifier` sinks;
  `Statement_bind_*` is constant/safe so legitimate bound values pass;
  `Statement_col_*` produces `DatabaseResult`; `sanitize.sql_identifier`
  satisfies only identifier context; concatenated/query-text SQL fails with
  `NRQ3060`. No new database driver or runtime was added.
- **Diagnostics** (`Diagnostic.h`, `DiagnosticRenderer.cpp`, `NRQ3060`
  `kProvenanceViolation`): confirmed violations fail compilation with
  source, transformation trace, sink and missing context sanitizer guarantee,
  deduplicated by location/sink/context. `NIRQOBA_PROVENANCE_STATS=1` emits
  one compile-time stderr stats line.
- **Integration** (`TypeChecker.cpp`, `compiler/CMakeLists.txt`): runs
  after `nve::StaticVerifier` inside `run_static_verification`; adds no
  traits, TIR obligations, manifest entries or runtime passes. Existing
  `NRQ3053`/`NVE-MANIFEST-V3` integrity checks and Phase 5 proofs/rejections
  are unchanged.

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
  `nve_*` integration fixtures on Windows x64; those numbers are historical
  for `1.175-beta`.
- Phase 6 (`1.178-beta`): 26 permanent `nve_prov_*` integration fixtures
  under `tests/integration/{negative,positive}` — 20 negative and 6 positive
  — covering direct/indirect flows, branch joins, loop fixed point, pointer
  alias writes, list containers, closure capture mutation and escaping
  closures, sanitizer context confusion, unreviewed sanitizers, transform
  invalidation, SQL concatenation/unsafe identifier/prepared binding, FFI
  return/out-parameter, unknown indirect calls, `attempt` fallback, deferred
  cleanup, cross-module flows, memory index, and `-O2` NVE
  manifest/verification integrity. All 26 pass
  (`python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe
  --filter 'nve_prov_' --skip-memory-model` -> 26/26 PASS). A targeted
  legacy regression batch matching
  `sqlite_persistence|std_process_altair|std_process_run|stdin_input_line|closure_|attempt_|collections_list|file_read|http_|fs_`
  passes 66/66. No dedicated Phase 6 unit-test file was added; the engine is
  covered by the integration fixture matrix and manual probes recorded in
  `reports/nve-1.178-beta.md`. The full suite and Linux validation were not
  rerun for this phase.

### Benchmarks and documentation

- `benchmarks/nve/` compile-time and peak-memory harness comparing the
  `1.155-beta` baseline compiler (`1a86180b`) and the previous `1.163-beta`
  record with this milestone on ordinary, verified, contract-heavy and
  call-heavy corpora (median of seven runs and peak working set), with
  historical measurements in `results.json`, milestone measurements in
  `results-1.171-beta.json`, and methodology in its README.
- Required documentation: `docs/nve/ARCHITECTURE.md`, `THREAT_MODEL.md`,
  `SEMANTICS.md`, `IMPLEMENTATION_STATUS.md`, `VERIFICATION_MATRIX.md`;
  `TODO_FOR_LINUX.md`, `docs/VERSION_LOG_v2.md`; phase report
  `reports/nve-1.178-beta.md` (with earlier `reports/nve-1.171-beta.md` and
  `reports/dependency-closure-1.175-beta.md` historical). `docs/TODO.md`
  was already locally modified before Phase 6 work began and is intentionally
  left untouched to preserve those user edits; Phase 6 status/TODO is
  recorded here and in the `1.178-beta` report.
- Phase 6 compile-time measurements (`NIRQOBA_PROVENANCE_STATS=1`, Windows
  x64 RelWithDebInfo, single `nirqoba check` per file; engine elapsed and
  sampled peak working set via 2 ms polling):
  empty `main` 0.04 ms / ~6.7 MB; direct source-sink fixture 0.33 ms;
  `nve_prov_validated_flows` (12 functions, 7 cache hits) 0.70 ms / ~32.7 MB;
  `sqlite_persistence` project (3 functions, 2 cache hits) 0.91 ms /
  ~24.8 MB; `std_process_altair_orchestration` 4.08 ms / ~42.1 MB;
  synthetic 301-function scaling probe (300 cached calls) 2.7-3.8 ms /
  ~47.1 MB. Whole process wall time for single-file checks was ~60-155 ms,
  dominated by frontend/LLVM/process startup rather than the engine. These
  are compile-time-only costs; emitted programs carry no provenance data.
  Methodology and caveats are in `reports/nve-1.178-beta.md`.

## Known limitations (Phase 5 scope; not defects against `1.175-beta`)

Phase 6 provenance limitations are listed after the Phase 5 list.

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

### Phase 6 provenance limitations (`1.178-beta`)

- **Catalog-based coverage.** Provenance facts are precise for the reviewed
  standard-library/DB/process/filesystem/network/environment/JSON/list/builder
  APIs and the six `sanitize.*` functions. Unmodeled library calls are
  conservative transforms; unmodeled indirect calls and externals/FFI are
  conservative `Unknown`/`Ffi` producers. User-wrapped sinks are enforced
  through the wrapper's analyzed body or caller obligations, not through a
  declarative annotation syntax.
- **Context model vs wired sinks.** All 15 contexts exist and are named in
  diagnostics/sanitizers, but standard-library sinks are currently wired for
  SQL syntax/identifier, shell argument, process program, filesystem path,
  network destination and memory index. HTML/JavaScript rendering sinks,
  SQL value as a separate raw-text sink (values are protected via prepared
  `Statement_bind_*`), network-query, deserialization, dynamic-code and
  authentication-boundary sinks are **not** attached to standard-library APIs
  in this milestone. `sanitize.*` support for HTML/JS exists as reviewed
  context sanitizers but has no dedicated rendering sink to consume it yet.
  This is classified **partial/deferred**, not implemented end-to-end.
- **Sanitizer coverage.** Only `sanitize.html_text`, `html_attribute`,
  `js_string`, `sql_identifier`, `path_segment` and `shell_argument`
  have reviewed contracts. No numeric/encoding/URL/HTML-fragment sanitizer or
  declarative custom-sanitizer contract exists; validation and normalization
  are deliberately not treated as sanitization.
- **Conservatism and precision.** Pointer/aggregate aliasing tracks concrete
  slots and otherwise degrades conservatively; closures called indirectly
  without known capture shapes use unknown captures; loops are unrolled to a
  muted fixed point capped at 24 rounds, after which facts are conservative;
  `goto` conservatively joins reachable state; recursive functions use an
  uncached conservative summary; generic templates, library/generated
  functions and declarations without bodies are not analyzed as roots.
  Root functions with unresolved parameter obligations report `"untrusted
  input"`.
- **SQL scope.** Protection covers existing SQLite `Database_exec`/
  `Database_prepare` query text, `Statement_bind_*` safe binding and
  `sanitize.sql_identifier` for identifiers. It does not add a new SQL
  parser/driver, validate database schema contracts, or model other DB APIs
  not in the catalog.
- **No runtime taint enforcement.** Like Phase 5, Phase 6 is compile-time
  only; dynamic enforcement, runtime provenance checks/capabilities and
  policies are Phase 7+ and absent.
- **Diagnostics precision.** Violations name origins, transformation trace,
  sink and missing context guarantee, but do not yet include a source-line
  path chain across function boundaries or an independent proof certificate.

## Explicitly absent (future NVE phases)

`verify runtime`, `verify hybrid`, `assume`, runtime/hybrid/conditional
rejection policies, runtime enforcement, runtime provenance/taint checking
(Phase 7), security policies/capabilities/effects, machine-checkable proof
certificates, verified lowering, advanced concurrency/termination/liveness
reasoning, SMT/theorem proving, general SMT taint solving, cross-module
summary persistence beyond link-symbol/declaration maps, and native Linux
validation. Native Linux validation for `1.178-beta` is deferred in
`TODO_FOR_LINUX.md`; macOS remains out of scope, and Windows x64 is the only
validated target.
