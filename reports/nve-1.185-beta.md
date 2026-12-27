# NVE Phase 7 Report — Runtime Enforcement Engine (1.185-beta)

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

## 1. Phase Overview

- **Phase identifier:** NVE Phase 7
- **Phase title:** Runtime enforcement engine
- **Implementation date:** 2026-12-27
- **Release label:** `1.181-beta` -> `1.185-beta` (numeric project version remains `0.431.0`)
- **Branch:** `main`
- **Starting commit:** `f1eeaddd` (`docs(test): correct console probe flush and skip notes`)
- **Ending implementation commit:** `9d080b48` (`docs: add 1.185-beta version log entry`)
- **Ending commit:** this report's commit on `main` (56th Phase 7 commit: 55 commits from `f1eeaddd` through `9d080b48`, plus this report)
- **Status:** PASS on Windows x64 (RelWithDebInfo and Release); native Linux validation deferred in `TODO_FOR_LINUX.md`; macOS out of scope; nothing pushed, tagged or released
- **Objective:** Add compiler-integrated runtime guards for NVE clauses that compile-time verification cannot prove, with static elimination of proven clauses, a durable side-effecting guard ABI, fail-closed runtime policy checks, deterministic diagnostics, tests, a benchmark, documentation and a Phase 8 compatibility boundary.

## 2. Implemented Mechanisms

| Mechanism | Implementation | Guarantee / behavior |
|---|---|---|
| Runtime and hybrid clause modes | `compiler/lib/Frontend/Parser.cpp`, `compiler/lib/Sema/TypeChecker.cpp` | `verify runtime`/`verify hybrid` and `reject runtime`/`reject hybrid` accept `require`, `assert`, `reject`/`forbid`. Runtime/hybrid `ensure`/`invariant`, `assume`, conditional/operation-form rejection, `forbid` inside `verify` and async/comptime verify blocks are rejected with `NRQ2022` |
| Proof state and manifest | `compiler/include/nirqoba/NVE/VerificationIR.h`, `compiler/lib/NVE/VerificationIR.cpp` | Adds `RuntimeEnforced`. Manifest header is `NVE-MANIFEST-V4`; 24-field record layout is unchanged; verbose summary adds `runtime_enforced=`; all six pipeline integrity checks stay active |
| Static elimination and state refinement | `compiler/lib/NVE/StaticVerifier.cpp` | In runtime/hybrid mode, `Proven` emits no guard, `Contradicted` fails compilation with `NRQ3051`, and `Unproven`/`Unsupported` becomes `RuntimeEnforced` with one mandatory guard. A guarded `require`/`assert` refines later static checks; runtime `require` is not an assumed entry precondition |
| Guard lowering | `compiler/lib/TIR/Builder.cpp`, `compiler/lib/Lowering/TirToMlir.cpp` | Evaluates each runtime clause condition exactly once at its clause point (side effects once), negates `reject`/`forbid`, and emits `nrq_nve_guard(passed, metadata, obligation_id, predicate_category)` carrying static metadata (kind, source condition text, source location, function, context) |
| Guard ABI durability | `compiler/include/nirqoba/Lowering/RuntimeAttributes.h` | The 4-argument guard is marked side-effecting (`OtherReadWriteArgRead`), `nounwind`, non-`willreturn`, with `nocapture` metadata arguments, so optimization/LTO cannot remove, hoist or weaken it |
| Runtime policy snapshot | `runtime/include/nirqoba/runtime/nve.h`, `runtime/src/nve_runtime.cpp`, `runtime/CMakeLists.txt` | Immutable policy snapshot read once under `std::call_once`. Named allow-list helpers for capability, policy, trust boundary and provenance; missing or unmatched names deny. Malformed or empty `NIRQOBA_NVE_MAX_GUARDS`/`NIRQOBA_NVE_DEADLINE_MS` latch `enforcement_error`; absent limits mean no limit |
| Guard order and resources | `runtime/src/nve_runtime.cpp` | Guard checks (1) configuration error, (2) guard budget, (3) monotonic deadline, then (4) the predicate. Configuration/resource failures override the predicate category while keeping clause condition, location, function and static context. Budget is an atomic process-wide counter that counts every guard call, including failing ones; the deadline clock starts at the first NVE runtime call |
| Failure semantics and diagnostics | `runtime/src/nve_runtime.cpp`, `compiler/include/nirqoba/Diagnostics/Diagnostic.h`, `compiler/lib/Diagnostics/DiagnosticRenderer.cpp`, `compiler/lib/Driver/CompilationPipeline.cpp` | Deterministic `NRQ3061` diagnostics report violated condition, source location, function, static context, failure category and obligation identity; they do not include operand values. Failure calls `nrq_runtime_fatal` with exit code 70 and no user cleanup or Drop; it propagates through nested and cross-module calls |
| Standard-library helpers | `lib/std/nve.nrqba` | `capability`, `policy`, `trust_boundary`, `provenance`, `deadline_ok`, `guard_budget_ok`, `remaining_guards`, `remaining_ms` over the same runtime ABI |

Important semantic boundaries:

- Both `verify runtime` and `verify hybrid` share the same behavior: static elimination when proven, mandatory guard when unresolved, compile-time contradiction failure. They are distinct mode spellings, not distinct algorithms.
- Guards are clause-point predicates, not atomic operation transactions. Check-use races between a predicate evaluation and a later use remain possible and are documented.
- Runtime `provenance("label")` is a deployment allow-list check against `NIRQOBA_NVE_PROVENANCE`; it is not dynamic taint tracking. Phase 6 provenance analysis remains compile-time static analysis.
- The runtime guard metadata is static compiler-emitted data; no user cleanup runs on guard failure.

## 3. Not Implemented / Explicitly Rejected

- Runtime/hybrid `ensure` and `invariant` clauses.
- `assume` in runtime/hybrid verification.
- Conditional rejection and operation-form rejection in runtime/hybrid modes.
- `forbid` inside `verify`; async and `comptime` verify blocks in runtime/hybrid modes.
- Runtime taint tracking, proof certificates and verified lowering.
- All Phase 8 memory/secret/effect/`budget`/`deadline`/`tmr<T>` integration (compatibility points only; see Section 11).

These are rejected with compile-time diagnostics or documented as absent; none is approximated by a weaker check.

## 4. Modified and Created Files

`git diff --shortstat f1eeaddd 9d080b48` before this report: **102 files changed, 3221 insertions(+), 412 deletions(-)** (the report commit adds this file).

Created:

- `reports/nve-1.185-beta.md` - this report.
- `runtime/include/nirqoba/runtime/nve.h`, `runtime/src/nve_runtime.cpp` - runtime guard ABI, policy snapshot, allow-lists, budget/deadline and fatal reporting.
- `lib/std/nve.nrqba` - standard-library runtime policy helpers.
- `tests/unit/nve_runtime_test.cpp` - 11 `NveRuntimeMode` unit tests.
- `benchmarks/nve/run_runtime_benchmark.py` and `benchmarks/nve/results-runtime-1.185-beta.json` - runtime benchmark harness and measured record.
- 27 `nve_runtime_*` integration fixtures (9 positive, 18 negative):
  - Positive: `nve_runtime_capability_policy_allow`, `nve_runtime_guard_budget_exact`, `nve_runtime_guard_concurrent`, `nve_runtime_guard_nested_early_return`, `nve_runtime_guard_pass`, `nve_runtime_guard_side_effect_once`, `nve_runtime_guard_static_elimination`, `nve_runtime_provenance_allow`, `nve_runtime_standalone_reject_pass`.
  - Negative: `nve_runtime_assert_fail`, `nve_runtime_async_rejected`, `nve_runtime_capability_deny`, `nve_runtime_capability_spoof_deny`, `nve_runtime_concurrent_budget`, `nve_runtime_contradicted_static`, `nve_runtime_deadline_exceeded`, `nve_runtime_guard_budget_exceeded`, `nve_runtime_guard_no_cleanup`, `nve_runtime_guard_unsupported_construct`, `nve_runtime_invalid_config_fail_closed`, `nve_runtime_module_boundary_fail` (with imported `modules/guard_checks.nrqba`), `nve_runtime_nested_fail_propagation`, `nve_runtime_policy_deny`, `nve_runtime_provenance_deny`, `nve_runtime_reject_fail`, `nve_runtime_reject_standalone_fail`, `nve_runtime_trust_boundary_deny`.

Modified:

- `CMakeLists.txt` - `NIRQOBA_VERSION_LABEL` `1.181-beta` -> `1.185-beta`.
- `compiler/include/nirqoba/Diagnostics/Diagnostic.h`, `compiler/lib/Diagnostics/DiagnosticRenderer.cpp` - `NRQ3061` runtime enforcement diagnostic.
- `compiler/include/nirqoba/Frontend/Ast.h`, `compiler/lib/Frontend/Parser.cpp`, `compiler/lib/Frontend/AstPrinter.cpp`, `compiler/lib/Sema/GenericInstantiation.cpp` - runtime/hybrid verify and reject syntax and AST printing.
- `compiler/lib/Sema/TypeChecker.cpp` - clause validation and explicit rejection of unsupported runtime/hybrid constructs.
- `compiler/include/nirqoba/NVE/VerificationIR.h`, `compiler/lib/NVE/VerificationIR.cpp` - `RuntimeEnforced` proof state, manifest V4, summary accounting.
- `compiler/lib/NVE/StaticVerifier.cpp` - runtime/hybrid enforcement, guarded state refinement and static elimination.
- `compiler/lib/TIR/Builder.cpp`, `compiler/lib/Lowering/TirToMlir.cpp`, `compiler/include/nirqoba/Lowering/RuntimeAttributes.h` - guard lowering, MLIR preservation, side-effecting LLVM attributes.
- `compiler/lib/Driver/CompilationPipeline.cpp` - `runtime_enforced=` summary count.
- `runtime/CMakeLists.txt` - builds the runtime NVE source.
- `tests/unit/nve_test.cpp`, `tests/CMakeLists.txt` - manifest/mode validation adjustments and runtime unit-test target wiring.
- Existing fixtures updated for guard modes and manifest V4: `nve_verify_mode_hybrid`, `nve_verify_mode_runtime`, `nve_reject_mode_hybrid`, `nve_reject_mode_runtime`, `nve_prov_manifest_integrity_o2`, `nve_reject_clause_proven`, `nve_reject_debug_ir`, `nve_reject_optimized_ir_o2`, `nve_verify_debug_ir`, `nve_verify_no_obligations`, `nve_verify_optimized_ir_o2`, `nve_verify_runtime_nonevaluation`.
- Documentation: `docs/nve/ARCHITECTURE.md`, `docs/nve/SEMANTICS.md`, `docs/nve/THREAT_MODEL.md`, `docs/nve/IMPLEMENTATION_STATUS.md`, `docs/nve/VERIFICATION_MATRIX.md`, `TODO_FOR_LINUX.md`, `docs/VERSION_LOG_v2.md`.

Generated build output under `build/` is not committed. A stray trailing whitespace in `TODO_FOR_LINUX.md` and minor doc stale references (V3 -> V4) were cleaned before committing docs.

## 5. Language and API Changes

- **Syntax:** `verify runtime`/`verify hybrid` and `reject runtime`/`reject hybrid` are accepted for the supported clause forms (`require`, `assert`, `reject`/`forbid` where allowed). Unsupported combinations fail with `NRQ2022`.
- **Verification IR:** `ProofState::RuntimeEnforced` (or equivalent enum value in `VerificationIR.h`), manifest `NVE-MANIFEST-V4`; record layout unchanged at 24 fields.
- **Runtime ABI:** `nrq_nve_guard(int32_t passed, const char* metadata, const char* obligation_id, const char* predicate_category)` (4 arguments), plus `nrq_nve_capability`, `nrq_nve_policy`, `nrq_nve_trust_boundary`, `nrq_nve_provenance`, `nrq_nve_deadline_ok`, `nrq_nve_guard_budget_ok`, `nrq_nve_remaining_guards` and `nrq_nve_remaining_ms` in `runtime/include/nirqoba/runtime/nve.h`.
- **Environment variables:** `NIRQOBA_NVE_CAPABILITIES`, `NIRQOBA_NVE_POLICIES`, `NIRQOBA_NVE_TRUST_BOUNDARIES`, `NIRQOBA_NVE_PROVENANCE` (comma-separated exact whole-name allow-lists; missing list denies), `NIRQOBA_NVE_MAX_GUARDS` (non-negative integer), `NIRQOBA_NVE_DEADLINE_MS` (non-negative integer). Absent limit variables mean no limit; malformed or empty values latch `enforcement_error`.
- **Diagnostic:** `NRQ3061` runtime enforcement failure; process exits 70 via `nrq_runtime_fatal` with no cleanup.
- **Standard library:** `lib/std/nve.nrqba` helper module.
- **Compatibility:** existing static verification modes, `NVE-MANIFEST-V4` checks, Phase 5 rejection records and Phase 6/6.1 provenance behavior are preserved. Ordinary programs with no unresolved runtime clauses emit no guard calls and no extra runtime metadata.

## 6. Testing and Qualification

Environment: Windows x64 (`x86_64-pc-windows-msvc`), MSVC `RelWithDebInfo` and `Release`, LLVM/MLIR toolchain per repository presets; compiler `build/msvc-dev/bin/nirqoba.exe` (RelWithDebInfo) and `build/msvc-release/bin/nirqoba.exe` (Release); unit binary `build/msvc-dev/tests/nirqoba_unit_tests.exe` and `build/msvc-release/tests/nirqoba_unit_tests.exe`.

Fresh builds:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Configuration RelWithDebInfo -Target nirqoba
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Configuration RelWithDebInfo -Target nirqoba_unit_tests
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Configuration Release -Target nirqoba_unit_tests
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Configuration Release -Target nirqoba
```

Build results:

- RelWithDebInfo compiler reports `Nirqoba version 1.185-beta`.
- Release compiler reports `Nirqoba version 1.185-beta` (an initially stale `nirqoba.exe` reported `1.0-stable`; rebuilding `-Target nirqoba` fixed it and the version and tests were re-verified).
- Runtime parity check: `check-runtime-parity: 466 invariant checks, present in both configurations`.

RelWithDebInfo validation:

```text
build/msvc-dev/tests/nirqoba_unit_tests.exe Nve
102 tests ran, 102 passed

python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --configuration RelWithDebInfo --skip-memory-model --filter 'nve_'
231 selected, 231 passed, 0 failed, 0 skipped
```

The 231 `nve_*` fixtures are 143 historical + 61 provenance + 27 runtime (9 positive, 18 negative).

Release validation:

```text
build/msvc-release/tests/nirqoba_unit_tests.exe Nve
102 tests ran, 102 passed

python tests/run_tests.py --compiler build/msvc-release/bin/nirqoba.exe --filter 'nve_runtime_' --skip-memory-model
27 passed, 0 failed, 0 skipped
```

The 102 NVE unit tests are 91 historical + 11 new `NveRuntimeMode` tests (including `ManifestV4RoundTripsRuntimeEnforcedState` and `RuntimeGuardRefinesStateAndEliminatesLaterGuard`).

Full repository regression (RelWithDebInfo compiler, all discovered integration and memory-model cases):

```text
python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe
Discovered 1960 integration and memory-model cases.
Total: 1960 | Passed: 1958 | Failed: 0 | Skipped: 2
FULL_EXIT=0
```

The two skips are the existing `pgo/profile_consumption_branch` and `pgo/profile_consumption_loop` cases; the toolchain lacks the PGO profile runtime (`clang_rt.profile-x86_64.lib`). The full run discovered and executed all 27 new `nve_runtime_*` cases alongside the existing integration, project, CLI and memory-model cases. Skipped tests are not counted as passes.

Qualification notes:

- The full regression was run against the RelWithDebInfo compiler `build/msvc-dev/bin/nirqoba.exe`; the Release compiler was separately qualified on the NVE unit suite and the 27 runtime fixtures.
- Adversarial coverage includes side-effect-once condition evaluation, nested calls and early returns, no cleanup on failure, failure propagation across nested and module boundaries, capability escalation/spoofing, provenance allow/deny, malformed configuration fail-closed, exact/exceeded/concurrent guard budgets, deadline expiry, unsupported-construct and async rejection, and optimized-IR guard durability.
- Optimized IR guard call sites are counted as actual `call void @nrq_nve_guard(` call sites, not textual mentions or declarations: 0 in the unverified and statically-proven benchmark programs, 1 in the dynamically-guarded program.

## 7. Performance

### Benchmark method

Harness: `benchmarks/nve/run_runtime_benchmark.py`; record: `benchmarks/nve/results-runtime-1.185-beta.json`.

- Platform: Windows AMD64 (`Windows-11-10.0.26300-SP0`).
- Compiler: `build/msvc-dev/bin/nirqoba.exe`, `-O2`.
- Programs: three generated sources (unverified, statically proven, dynamically guarded), each iterating 1,000,000 times and printing a verified stdout checksum (`2000000`).
- Timing: 7 timed runs after 1 warmup; `time.perf_counter` around subprocess compile and run; medians reported. Peak working set sampled with Windows `GetProcessMemoryInfo` after process exit (peak is retained on the handle).
- Guard call sites and declarations were counted in the optimized IR. Source SHA-256 digests are recorded in the JSON.
- Single-host run intended for relative path comparison, not absolute guarantees.

| Program | Guard call sites (IR) | Guard declarations (IR) | Executable bytes | Compile median ms | Run median ms | Run ratio vs unverified | Peak WS bytes |
|---|---:|---:|---:|---:|---:|---:|---:|
| Unverified | 0 | 0 | 137,216 | 97.8042 | 19.0202 | 1.0000x | 10,625,024 |
| Statically proven | 0 | 0 | 137,216 | 108.0217 | 18.2983 | 0.9620x | 10,637,312 |
| Dynamically guarded | 1 | 1 | 144,384 | 102.5722 | 26.2635 | 1.3808x | 10,637,312 |

Derived deltas:

- Statically proven vs unverified: run median -0.7219 ms (0.9620x), compile median +10.2175 ms, executable 0 bytes, peak WS +12,288 bytes, 0 guard call sites.
- Dynamically guarded vs unverified: run median +7.2433 ms (1.3808x), compile median +4.7680 ms, executable +7,168 bytes, peak WS +12,288 bytes, 1 guard call site.

Interpretation and caveats:

- The statically proven program emits no guard call sites and has the same executable size as the unverified program; the 0.9620x run ratio is within host measurement noise and shows no guard overhead on proven paths. Its compile median is higher (static verification work), which is compile-time cost, not runtime overhead.
- The dynamically guarded program executes the guard on every iteration and shows the expected guard cost (about +7.24 ms over 1,000,000 guarded iterations, 1.3808x); the executable grows by 7,168 bytes for the guard path.
- Unverified and statically proven runs each had a single high maximum (61.768 ms and 59.862 ms) from host noise; medians are the reported statistic. The results are from one host run and are not cross-platform claims.

## 8. Platform Validation

- **Windows x64:** only validated target for `1.185-beta`. Fresh RelWithDebInfo and Release builds, NVE unit 102/102 in both configurations, `nve_*` 231/231 and runtime fixtures 27/27 (Release), and full repository regression 1958 passed / 0 failed / 2 skipped.
- **Linux x86_64:** not executed for `1.185-beta`. Native validation steps (build, unit, runtime and full integration runs, fail-closed environment probes, optimized-IR guard durability checks, Linux benchmark with a portable peak-RSS sampler, full regression) are deferred in `TODO_FOR_LINUX.md`. No Linux results are claimed, and Windows timing/size/memory numbers are not reused as Linux evidence.
- **macOS and other architectures:** out of scope / not validated.

## 9. Repository Hygiene and Preserved User Changes

- Starting `main` HEAD was `f1eeaddd`. 55 atomic conventional commits were made from `f1eeaddd` through `9d080b48`, and this report is the 56th commit. Commit subjects cover `build:`, `feat(nve|frontend|sema|tir|mlir|llvm|driver|runtime|std):`, `test(nve):`, `bench(nve):` and `docs(nve|):`. No AI attribution or `Co-authored-by` trailers were added.
- Pre-existing uncommitted user changes in `docs/TODO.md` and `docs/compiler/cli.md` were preserved, remain unstaged and unmodified, and were not included in any Phase 7 commit.
- The pre-existing `stash@{0}` was not touched.
- Nothing was pushed, published, tagged or released.
- No competing verification, policy or runtime system was introduced; implementation uses the existing NVE pipeline, TIR/MLIR/LLVM lowering and runtime library.

## 10. Known Limitations and Residual Risks

- **Unsupported runtime/hybrid constructs:** `ensure`, `invariant`, `assume`, conditional/operation-form rejection, `forbid` in `verify`, and async/comptime verify blocks are rejected, not enforced. Runtime/hybrid modes do not approximate them.
- **Clause-point predicates, not atomic transactions:** a guard checks its predicate at the clause point; a check-use race between the predicate and a subsequent operation is not prevented. Concurrency safety of the runtime counter and snapshot is limited to atomic budget accounting and immutable snapshot loading, not atomic check-use.
- **Provenance is an allow-list, not taint tracking:** runtime `provenance("label")` reads `NIRQOBA_NVE_PROVENANCE` and is a deployment policy check. It does not track data flow at runtime; Phase 6/6.1 compile-time analysis remains the provenance mechanism.
- **Process-global resources:** guard budget and deadline are process-wide, not per-function or per-task. The deadline clock starts at the first NVE runtime call; a guard fails with `resource_limit` once elapsed time reaches `NIRQOBA_NVE_DEADLINE_MS` (a zero deadline therefore fails at the first guard). Absent limit variables mean no limit; malformed or empty values latch `enforcement_error` and fail closed at the next guard.
- **Policy snapshot is immutable after first load:** policy environment variables are read once under `std::call_once`; there is no dynamic reload. Missing named allow-lists deny.
- **Failure terminates the process:** a failed guard reports `NRQ3061` and exits 70 through `nrq_runtime_fatal` with no cleanup or Drop execution, so no user cleanup/finally path can catch or resume from a guard failure. This is the documented fail-closed behavior, not a catchable error.
- **No universal claim:** Phase 7 provides runtime checks for the supported clause forms and named allow-list predicates. It does not claim universal erasure, termination, liveness or memory safety, and it does not make untrusted data safe.
- **Platform gap:** native Linux validation is deferred; macOS is out of scope. Benchmark numbers are single-host Windows measurements.
- **Toolchain skip:** 2 PGO fixtures remain skipped on this host because the PGO profile runtime is absent; they are not failures and were skipped before Phase 7.

## 11. Phase 8 Compatibility Integration Points (Not Implemented)

Phase 8 is a compatibility boundary only in `1.185-beta`. No Phase 8 feature or memory/secret/effect/resource lifetime semantics are implemented, and none should be inferred from the Phase 7 allow-list helpers or generic diagnostic categories. The documented integration points are:

- **HMMM/CDMM memory semantics:** ownership, borrowing, lifetimes, provenance, bounds, aliasing, initialization, deallocation and memory-region permissions must be consumed from the Phase 8 memory model. Phase 7 guards do not check pointer validity, lifetimes or region permissions, and their metadata/obligation identity must remain stable when Phase 8 adds memory obligations.
- **Secrets:** secret classification, propagation, restricted access, zeroization and lifecycle are Phase 8 responsibilities. Phase 7 diagnostics deliberately omit operand values and secrets; Phase 8 must preserve this non-disclosure and add secret-aware policy without weakening the fail-closed behavior.
- **Capabilities and effects:** Phase 8 least-privilege capability/effect declarations and enforcement are absent. The existing runtime allow-list names, policy snapshot, failure categories and `NRQ3061` reporting are the compatibility surface; Phase 8 must not create a competing policy/runtime system.
- **`budget`, `deadline` and `tmr<T>`:** these first-class constructs are absent. Phase 7 provides only a process-wide guard-call budget, a monotonic deadline clock and clause-point guards. Phase 8 must define language, typing and runtime semantics for per-scope/task budgets, deadlines and timers before implementing them.
- **Prerequisites before Phase 8 implementation:** native Linux qualification of `1.185-beta`; freeze the guard ABI/manifest V4 record contract or version it explicitly; define failure-category taxonomy and diagnostics without operand leakage; document how Phase 8 memory/secret/effect obligations compose with or refine Phase 7 guards; ensure Phase 8 does not weaken optimization durability or static elimination; keep any new runtime state in one policy/runtime subsystem and prove that unguarded paths pay no metadata or bookkeeping cost.

## 12. Acceptance Criteria

| Requirement | Status | Evidence |
|---|---|---|
| Compiler-integrated runtime guards for unresolved clauses | Implemented | `verify runtime`/`hybrid`, `reject runtime`/`hybrid`; `RuntimeEnforced` proof state; `nrq_nve_guard` lowering |
| Static elimination when proofs establish clauses | Implemented | `nve_runtime_guard_static_elimination`; benchmark proven program emits 0 guard call sites and same executable size as unverified |
| Contradicted clauses fail at compile time | Implemented | `nve_runtime_contradicted_static` (`NRQ3051`) |
| Exact evaluation order; side effects evaluated once | Implemented | `nve_runtime_guard_side_effect_once`; condition evaluated once then guard call |
| No silent unchecked fallback | Implemented | `nve_runtime_guard_unsupported_construct`, `nve_runtime_async_rejected` (`NRQ2022`); guard failure exits 70 |
| Guard cannot be removed/reordered/weakened by optimization/LTO | Implemented | Side-effecting attributes; optimized-IR guard call site retained at `-O2`; `nve_runtime_guard_pass` and related fixtures |
| Deterministic cleanup/failure propagation across nested/module calls | Implemented | `nve_runtime_guard_no_cleanup`, `nve_runtime_nested_fail_propagation`, `nve_runtime_module_boundary_fail` |
| Fail-closed semantics for missing/malformed metadata/config/policies | Implemented | `nve_runtime_invalid_config_fail_closed`; missing allow-lists deny; `NVE-MANIFEST-V4` checks |
| Diagnostics include condition, location, obligation/policy identity, category, context; no secrets/operands | Implemented | `NRQ3061` in runtime and `nve_runtime_assert_fail`, `nve_runtime_reject_fail`, `nve_runtime_capability_deny` |
| Adversarial side effects, nested/early-return, no cleanup, concurrency, spoofing, resources, cross-function/module failures | Implemented | 27 `nve_runtime_*` fixtures and 11 `NveRuntimeMode` unit tests |
| Static evidence for mandatory dynamic guards and elimination | Implemented | Unit + integration + benchmark optimized-IR counts (0/0/1) |
| NVE unit and integration suites pass | PASS | RelWithDebInfo 102/102 unit and 231/231 `nve_*` (27/27 runtime); Release 102/102 unit and 27/27 runtime |
| Full repository regression passes | PASS | 1960 total, 1958 passed, 0 failed, 2 skipped (pre-existing PGO toolchain skips), exit 0 |
| Affected build configurations (RelWithDebInfo and Release) | PASS | Fresh builds; version `1.185-beta` in both; runtime parity 466 invariant checks |
| Benchmark unverified/statically proven/dynamically guarded paths, overhead measured, no unnecessary metadata/bookkeeping | Implemented | Section 7 JSON: 0/0/1 guard call sites, +7,168 bytes executable and +7.2433 ms on guarded path only |
| Documentation updated: architecture, semantics, threat model, implementation status, verification matrix, Linux TODO, version log, report | Implemented | `docs/nve/*`, `TODO_FOR_LINUX.md`, `docs/VERSION_LOG_v2.md`, this report |
| Phase 8 compatibility points only; no Phase 8 implementation; no universal safety claims | Implemented | Section 11; `docs/nve/ARCHITECTURE.md` and `IMPLEMENTATION_STATUS.md`; limitations above |
| Atomic conventional commits >= 35 (target 40+); no AI attribution; no push/tag/release; user changes preserved | PASS | 56 commits; `docs/TODO.md` and `docs/compiler/cli.md` preserved dirty; `stash@{0}` untouched |

## 13. Final Verdict

**PASS on Windows x64.** NVE Phase 7 implements compiler-integrated runtime enforcement for the supported runtime/hybrid clause forms with static elimination of proven clauses, a mandatory side-effecting guard path for unresolved clauses, fail-closed policy/resource checks and deterministic `NRQ3061` diagnostics with process exit 70 and no cleanup. Qualification passed on Windows x64 in both RelWithDebInfo and Release: 102/102 NVE unit tests, 231/231 `nve_*` fixtures (including 27/27 `nve_runtime_*`), Release 102/102 unit and 27/27 runtime fixtures, and full repository regression 1960 total / 1958 passed / 0 failed / 2 pre-existing PGO toolchain skips (exit 0). The benchmark shows 0 guard call sites and no guard runtime overhead on unverified and statically proven paths, with measured guard cost only on the dynamically guarded path (1.3808x run median, +7,168 bytes executable). Native Linux validation was not performed and is deferred in `TODO_FOR_LINUX.md`; macOS is out of scope. Phase 8 is documented as a compatibility boundary only and is not implemented; no universal erasure, termination, liveness or memory-safety property is claimed.
