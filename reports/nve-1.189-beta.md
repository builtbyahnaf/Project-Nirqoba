# NVE Phase 8.1 Report — Memory Safety Integration (1.189-beta)

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

## 1. Phase Overview

- **Phase identifier:** NVE Phase 8.1
- **Phase title:** Memory safety integration
- **Implementation date:** 2026-12-27
- **Release label:** `1.185-beta` -> `1.189-beta` (numeric project version remains `0.431.0`)
- **Branch:** `main`
- **Starting commit:** `9f419ccd` (`docs(nve): add 1.185-beta qualification report`)
- **Ending implementation commit:** `8abf6807` (`chore: bump version label to 1.189-beta`)
- **Ending commit:** this report's commit on `main` (44th Phase 8.1 commit: 42 commits from `9f419ccd` through `8abf6807`, plus the final qualification-results docs commit, plus this report)
- **Status:** PASS on Windows x64 (RelWithDebInfo and Release); full repository regression 1977 total / 1975 passed / 0 failed / 2 skipped (pre-existing PGO toolchain skips, exit 0); Debug configuration unsupported by design (pinned Release-CRT MLIR SDK, documented as a limitation); native Linux validation blocked at environment level (no Linux host or WSL distribution) and deferred in `TODO_FOR_LINUX.md`; macOS out of scope; nothing pushed, tagged, published or released
- **Objective:** Integrate NVE with Nirqoba's existing HMMM/CDMM ownership, borrowing, lifetime and memory-access verification in one unified subsystem, with deterministic proof states, fail-closed handling of unknown aliasing/lifetime/bounds/permission, runtime guards only where static reasoning cannot conclude and only bound to the protected operation, tests, reproducible benchmarks, documentation, and explicit integration points for later Phase 8 milestones.

## 2. Implemented Mechanisms

| Mechanism | Implementation | Guarantee / behavior |
|---|---|---|
| Baseline audit and integration point | `docs/nve/MEMORY_SAFETY_INTEGRATION.md`; `compiler/lib/Sema/TypeChecker.cpp` | Audits the existing HMMM/CDMM ownership, borrow, lifetime, allocation-family and provenance machinery before adding anything; reuses it with no competing ownership model, allocator, or per-object runtime metadata |
| Unified memory-safety verifier | `compiler/include/nirqoba/NVE/MemorySafety.h`, `compiler/lib/NVE/MemorySafety.cpp`, `compiler/lib/Sema/TypeChecker.cpp` | Adds `nve::MemorySafetyVerifier`, run from `TypeChecker::run_static_verification` after `StaticVerifier` and `ProvenanceEngine` only when no earlier diagnostic failed and only for functions with an existing `FunctionVerification` record. `NIRQOBA_MEMORY_STATS=1` prints one deterministic stderr line `NVE-MEMORY-STATS functions=<n> obligations=<n> runtime_enforced=<n> elapsed_ms=<ms>` |
| Obligation kinds and manifest V5 | `compiler/include/nirqoba/NVE/VerificationIR.h`, `compiler/lib/NVE/VerificationIR.cpp` | Adds `MemoryNullability`, `MemoryBounds`, `MemoryLifetime`, `MemoryOwnership`, `MemoryAliasing`, `MemoryInitialization`, `MemoryDeallocation` and `MemoryPermission` with `contract_scope="memory"`, `trust=Verified`, stable `nve-<fnv1a64>` `contract_id`, control-flow context, and `static_bound` (`-1` when unknown). Manifest header is `NVE-MANIFEST-V5`; the new kinds and field are appended after the V4 24-field record (25 fields total, previous positions preserved); all pipeline integrity checks remain active |
| Proof states and diagnostics | `compiler/include/nirqoba/Diagnostics/Diagnostic.h`, `compiler/lib/Diagnostics/DiagnosticRenderer.cpp`, `compiler/lib/NVE/MemorySafety.cpp` | `Proven` emits no guard; `Contradicted` fails `NRQ3051`; `Unproven` fails `NRQ3050`; `Unsupported` fails `NRQ3052`; `RuntimeEnforced` is used only for eligible unproven obligations in `verify runtime`/`verify hybrid` functions. Failure categories include `out_of_bounds`, `null_dereference`, `aliasing_violation`, `unverified_call`, `closure_pointer_capture`, `bounds_unknown`, `nullability_unknown` and others. Unknown aliasing, lifetime, bounds and permissions are never treated as safe |
| Flow-sensitive abstract domain | `compiler/lib/NVE/MemorySafety.cpp` | Intraprocedural, flow-sensitive typed-AST analysis with three-valued facts, lexical scopes, tracked `local:<name>`/`alloc:<N>`/`borrow:<name>` objects and a `terminated` flag so statements after a definite return/break/continue are not analysed as reachable. Parameters are seeded from their ownership form; locals leave scope at block exit; external/unverified pointer-argument calls havoc pointer state; branches join conservatively with null-fact refinement; loops are analysed conservatively; nesting depth beyond 48 becomes `Unsupported` |
| Nullability and bounds | `compiler/lib/NVE/MemorySafety.cpp`, `compiler/lib/TIR/Builder.cpp` | Checks dereference and index non-nullability, fixed-array length and known allocation capacity; constant out-of-range indices fail `NRQ3051` with `static_bound`; unknown bound fails `NRQ3050` even in runtime mode. Only unproven `MemoryNullability` (guard `pointer != null`) and unproven `MemoryBounds` with `static_bound >= 0` (guard `index >= 0 && index < static_bound`) are runtime-eligible, and only in `verify runtime`/`verify hybrid` functions; static `verify` rejects both with `NRQ3050` |
| Lifetime, ownership, aliasing, initialization, deallocation, permission | `compiler/lib/NVE/MemorySafety.cpp` | Models live/dead targets, borrow-parameter and verified-call return-borrow summaries, moves, uninitialized `uninit` aggregate fields and direct field assignments, read-only and immutable writes, allocation/release family matching, duplicate release, release of borrows/stack locals, and conflicting exclusive address aliases. Pointer arguments to extern/unverified/indirect calls are `Unsupported` `MemoryOwnership`; pointer-capturing closures are `Unsupported` `MemoryLifetime` |
| Runtime guard binding to protected operation | `compiler/include/nirqoba/TIR/Builder.h`, `compiler/lib/TIR/Builder.cpp` | Emits one `VerifyObligation` marker per memory obligation and binds each `RuntimeEnforced` obligation to a guard at dereference read/write, index read/write, and pointer-base member read/write. The guard reuses the same lowered pointer or index value as the protected operation (single evaluation, no duplicate side effects, no check-use gap). Bounds are conjoined with `tir.binary.bitwise_and` (the TIR/MLIR binary lowering has no separate non-short-circuit logical-and op) and lowered through the existing `nve.runtime_guard` to `nrq_nve_guard(i32, ptr, ptr, ptr)` |
| Unbound guard fail-closed | `compiler/lib/TIR/Builder.cpp` | A `RuntimeEnforced` memory obligation not bound to a guarded operation fails compilation with `internal: runtime-enforced memory obligation <id> (<kind>) in function '<name>' was not bound to a guarded operation` rather than being silently dropped. Non-runtime obligations without a dedicated hook emit metadata-only markers immediately before the function terminator |
| Runtime failure path | existing Phase 7 `runtime/src/nve_runtime.cpp`, `runtime/include/nirqoba/runtime/nve.h` | Reuses `nrq_nve_guard` (4-argument side-effecting, non-`willreturn` ABI): deterministic `NRQ3061` with `kind=memory_*`, category, obligation id, function and static context, fatal exit code 70 via `nrq_runtime_fatal`, no cleanup or Drop, existing process-wide guard budget/deadline policy unchanged. Guard ABI unchanged; manifest V4 -> V5 only |
| Tests and fixtures | `tests/unit/nve_memory_test.cpp`, `tests/CMakeLists.txt`, `tests/integration/{positive,negative}/nve_memory_*` | 9 `NveMemory*` unit tests and 17 `nve_memory_*` fixtures (7 positive, 10 negative) covering manifest V5, proven zero-guard paths, allocation bounds, stats, runtime bounds/nullability pass and fail, static-mode rejection, unknown bounds, alias conflict, extern pointer arguments, closure pointer capture and early returns |
| Benchmarks | `benchmarks/nve/run_memory_benchmark.py`, `benchmarks/nve/results-memory-1.189-beta.json`, `benchmarks/nve/README.md` | Reproducible Windows AMD64 `-O2` comparison of unverified, statically proven and runtime-guarded programs; counts actual optimized-IR guard call sites, executable size, compile and run medians and peak working set |

Important semantic boundaries:

- The memory verifier is a second, flow-sensitive check over the NVE-enabled subset, not a replacement for Sema's tracked-binding rules. Sema runs earlier and can reject some memory errors (simple nullable dereference, tracked double free/use-after-free, stack/borrow deallocation, constant fixed-array out-of-bounds, uninitialized field reads, return of local address) before NVE memory obligations are emitted.
- Deterministic ownership stays primary. The analyzer consumes the existing ownership/borrow/lifetime/allocation-family model; no garbage-collected or reference-counted runtime metadata is introduced for statically reasoned operations, and the benchmark confirms the statically proven path has zero executable-size delta and zero guard call sites.
- Runtime enforcement is intentionally narrow: only nullability and bounded indexing with a known `static_bound >= 0`, only in runtime/hybrid functions, with the guard bound to the exact protected operation and using the same lowered operand. It is not a sandbox and does not make unknown bounds/lifetimes/aliasing/permissions safe.
- `Unsupported` is a rejection, not an assumption of safety. Methods, destructuring, `switch`, `match`, `goto`, `fallback`, `resolve`, `task_scope`, stream loops and `timeout` blocks are not silently analysed; when they carry memory operations they fail as unsupported.
- Runtime guard failure terminates the process with exit 70 and no cleanup, as in Phase 7. Memory guards share the existing process-wide budget/deadline policy and are not separately budgeted.

## 3. Not Implemented / Explicitly Rejected

- Secrets: no secret type, secret-storage ownership category, propagation/restricted-access analysis, zeroization, erasure proof, or `memory.secure_release` / new secret release operation. Phase 8.1 only models the generic secure-allocation release family.
- Capabilities: no static capability type, unforgeable origin, delegation, revocation, attenuation, or cross-function/FFI capability-provenance analysis; existing runtime allow-list categories are Phase 7 predicates.
- Resources: no resource handles, acquire/release pairing, double-close, use-after-close or early-exit cleanup obligations; no first-class `budget`, `deadline` or `tmr<T>` constructs or runtime semantics. Arena/pool region lifetimes remain with existing HMMM checks.
- Interprocedural heap/borrow contracts beyond existing verified-call summaries; unverified/extern/indirect pointer-argument calls are `Unsupported`, and pointer-capturing closures are `Unsupported`.
- Destructuring declarations, `switch`, `match`, `goto`, `fallback`, `resolve`, `task_scope`, stream loops and `timeout` blocks with memory operations are `Unsupported`.
- Unknown bounds, unknown permission/lifetime/aliasing, unknown allocation sizes and descriptor-backed capacities are compile-time errors (`NRQ3050`/`NRQ3051`/`NRQ3052`); they never become runtime guards.
- General aggregate definite-assignment dataflow beyond the `uninit` form and direct field assignments; Sema's ordinary initialization rules remain authoritative there.
- Concurrency races, union/type-punning aliasing, DMA/device memory, inline assembly, external code violating its declared contract, universal erasure, termination and liveness are out of scope and not claimed.
- The `Debug` build configuration is unsupported by design (the pinned MLIR SDK is a Release build with the dynamic Release CRT, so a debug-CRT compiler would fail to link; `scripts/build.ps1` accepts only `Release` and `RelWithDebInfo`, and no Debug CMake preset exists). This is a toolchain/build-system limitation, not a skipped validation of a supported configuration.

## 4. Modified and Created Files

`git diff --shortstat 9f419ccd 8abf6807` before the final qualification-results docs commit and this report: **71 files changed, 5860 insertions(+), 139 deletions(-)**; no files deleted. The final docs commit and this report add the remaining documentation updates.

Created:

- `reports/nve-1.189-beta.md` - this report.
- `compiler/include/nirqoba/NVE/MemorySafety.h`, `compiler/lib/NVE/MemorySafety.cpp` - `nve::MemorySafetyVerifier`, abstract domain, obligation construction and diagnostics.
- `docs/nve/MEMORY_SAFETY_INTEGRATION.md` - baseline audit, mechanisms, semantics, threat model, limitations, and exact Phase 8 prerequisites/boundary.
- `tests/unit/nve_memory_test.cpp` - 9 `NveMemory*` unit tests (`NveMemoryManifest.V5EncodesMemoryKindsAndStaticBound`, `NveMemoryAnalyzer.ProvenAllocationPathEmitsNoGuards`, `ContradictedAllocationBoundsReportsNRQ3051`, `RuntimeIndexBoundsBindsGuardAtProtectedOperation`, `StaticModeRejectsUnprovenNullabilityAtDeref`, `RuntimeNullabilityGuardAndStaticProvenElimination`, `AliasConflictContradictsExclusiveAddress`, `ExternalPointerArgumentIsUnsupportedOwnership`, `ClosurePointerCaptureIsUnsupportedLifetime`).
- `benchmarks/nve/run_memory_benchmark.py`, `benchmarks/nve/results-memory-1.189-beta.json` - memory-safety benchmark harness and measured record.
- 17 `nve_memory_*` integration fixtures (7 positive, 10 negative):
  - Positive: `nve_memory_alloc_runtime_bounds_pass`, `nve_memory_alloc_static_proven`, `nve_memory_early_return_proven`, `nve_memory_proven_path_zero_guards`, `nve_memory_runtime_bounds_pass`, `nve_memory_runtime_nullability_pass`, `nve_memory_stats_proven`.
  - Negative: `nve_memory_alias_conflict`, `nve_memory_alloc_runtime_bounds_fail`, `nve_memory_closure_pointer_capture`, `nve_memory_external_pointer_argument`, `nve_memory_pointer_bounds_contradicted`, `nve_memory_runtime_bounds_fail`, `nve_memory_runtime_bounds_lower_fail`, `nve_memory_runtime_nullability_fail`, `nve_memory_static_nullability_unproven`, `nve_memory_unknown_pointer_bound_unproven`.

Modified:

- `CMakeLists.txt` - `NIRQOBA_VERSION_LABEL` `1.185-beta` -> `1.189-beta`; numeric project version unchanged.
- `compiler/CMakeLists.txt` - compiles `NVE/MemorySafety.cpp`.
- `compiler/include/nirqoba/NVE/VerificationIR.h`, `compiler/lib/NVE/VerificationIR.cpp` - eight memory obligation kinds, `static_bound`, manifest V5 encode/decode and validation.
- `compiler/lib/Sema/TypeChecker.cpp` - invokes `MemorySafetyVerifier` after `StaticVerifier` and `ProvenanceEngine` and handles `NIRQOBA_MEMORY_STATS`.
- `compiler/include/nirqoba/TIR/Builder.h`, `compiler/lib/TIR/Builder.cpp` - memory obligation markers, guard hook binding to dereference/index/member read-write, `bitwise_and` conjunction, internal error for unbound runtime obligations.
- `tests/CMakeLists.txt`, `tests/unit/nve_test.cpp`, `tests/unit/nve_runtime_test.cpp` - memory unit-test wiring and manifest V5 expectations.
- Existing NVE fixtures updated for manifest V5/expectations (10 `expect.json` files): `nve_prov_manifest_integrity_o2`, `nve_reject_clause_proven`, `nve_reject_debug_ir`, `nve_reject_optimized_ir_o2`, `nve_runtime_guard_pass`, `nve_runtime_guard_static_elimination`, `nve_verify_debug_ir`, `nve_verify_no_obligations`, `nve_verify_optimized_ir_o2`, `nve_verify_runtime_nonevaluation`.
- Documentation: `docs/nve/ARCHITECTURE.md`, `docs/nve/SEMANTICS.md`, `docs/nve/THREAT_MODEL.md`, `docs/nve/IMPLEMENTATION_STATUS.md`, `docs/nve/VERIFICATION_MATRIX.md`, `docs/memory-model/ownership.md`, `docs/memory-model/overview.md`, `docs/memory-model/hmmm-performance.md`, `TODO_FOR_LINUX.md`, `docs/VERSION_LOG_v2.md`, `benchmarks/nve/README.md`.

Generated build output under `build/` is not committed. `docs/TODO.md` and `docs/compiler/cli.md` were intentionally left untouched.

## 5. Language and API Changes

- **Surface language:** no new source syntax. Memory-safety analysis applies to NVE-enabled functions; the only user-visible controls are existing `verify`/`verify runtime`/`verify hybrid` modes and pointer/ownership forms already in the language.
- **Verification IR:** adds `ObligationKind` values `MemoryNullability`, `MemoryBounds`, `MemoryLifetime`, `MemoryOwnership`, `MemoryAliasing`, `MemoryInitialization`, `MemoryDeallocation`, `MemoryPermission`; adds `static_bound` (`int`, default `-1`). Manifest header `NVE-MANIFEST-V5`; record fields are 25 total (`static_bound` appended after the V4 24-field record, positions preserved). Memory obligations carry `contract_scope="memory"`, `trust=Verified`, and `contract_id` `nve-<fnv1a64 hex>`.
- **Diagnostics:** `NRQ3051` contradicted memory obligation, `NRQ3050` unproven memory obligation, `NRQ3052` unsupported memory construct/call; runtime guard failure remains `NRQ3061` with `kind=memory_nullability` or `kind=memory_bounds` and process exit code 70 via `nrq_runtime_fatal`.
- **Environment variable:** `NIRQOBA_MEMORY_STATS=1` prints one deterministic stderr line `NVE-MEMORY-STATS functions=<n> obligations=<n> runtime_enforced=<n> elapsed_ms=<ms>`.
- **Runtime ABI:** unchanged from Phase 7 (`nrq_nve_guard(i32, ptr, ptr, ptr)` and policy helpers); memory guards reuse it with category `null_dereference` or `out_of_bounds` and the obligation `contract_id` as guard id.
- **TIR internal:** `tir.binary.bitwise_and` is used to conjoin boolean bounds conditions; unbound `RuntimeEnforced` memory obligations produce an internal compile error.
- **Compatibility:** existing static/runtime/hybrid verification modes, Phase 5 rejection records, Phase 6/6.1 provenance behavior, and Phase 7 runtime guard ABI/policy remain valid. `NVE-MANIFEST-V4` encoding is extended as V5; V4 field positions are unchanged. Ordinary programs with no NVE memory obligations emit no guard calls and no extra runtime metadata.

## 6. Testing and Qualification

Environment: Windows x64 (`x86_64-pc-windows-msvc`), MSVC `RelWithDebInfo` and `Release`, LLVM/MLIR 23.1.4 pinned toolchain per repository presets; compiler `build/msvc-dev/bin/nirqoba.exe` (RelWithDebInfo) and `build/msvc-release/bin/nirqoba.exe` (Release); unit binaries `build/msvc-dev/tests/nirqoba_unit_tests.exe` and `build/msvc-release/tests/nirqoba_unit_tests.exe`.

Fresh builds (after the `1.189-beta` version-label commit):

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Configuration RelWithDebInfo -Target nirqoba
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Configuration RelWithDebInfo -Target nirqoba_unit_tests
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Configuration Release -Target nirqoba
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Configuration Release -Target nirqoba_unit_tests
```

Build results:

- RelWithDebInfo compiler reports `Nirqoba version 1.189-beta`.
- Release compiler reports `Nirqoba version 1.189-beta`.
- Both configurations report `check-runtime-parity: 466 invariant checks, present in both configurations`.

RelWithDebInfo validation:

```text
build/msvc-dev/tests/nirqoba_unit_tests.exe Nve
[==========] 111 tests ran.
[  PASSED  ] 111 tests.

python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --filter nve_ --skip-memory-model --configuration RelWithDebInfo
Total: 248 | Passed: 248 | Failed: 0 | Skipped: 0

python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --filter memory_model/ --configuration RelWithDebInfo
Total: 167 | Passed: 167 | Failed: 0 | Skipped: 0
```

The 248 `nve_*` fixtures are 231 historical + 17 `nve_memory_*` (7 positive, 10 negative). The 111 NVE unit tests are 102 historical + 9 new `NveMemory*` tests.

Release validation:

```text
build/msvc-release/tests/nirqoba_unit_tests.exe Nve
[==========] 111 tests ran.
[  PASSED  ] 111 tests.

python tests/run_tests.py --compiler build/msvc-release/bin/nirqoba.exe --filter nve_ --skip-memory-model --configuration Release
Total: 248 | Passed: 248 | Failed: 0 | Skipped: 0
```

Full repository regression (rebuilt RelWithDebInfo compiler, all discovered integration and memory-model cases):

```text
python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --configuration RelWithDebInfo
Discovered 1977 integration and memory-model cases.
Total: 1977 | Passed: 1975 | Failed: 0 | Skipped: 2
FULL_EXIT=0
```

The two skips are the pre-existing `pgo/profile_consumption_branch` and `pgo/profile_consumption_loop` cases; the pinned toolchain has no PGO profile runtime (`clang_rt.profile-x86_64.lib`). Skipped tests are not counted as passes. The full run discovers and executes all 17 new `nve_memory_*` fixtures alongside the existing integration, project, CLI and memory-model cases.

Debug configuration: **not run; unsupported by design.** `scripts/build.ps1` restricts `-Configuration` to `Release` and `RelWithDebInfo` and documents that the pinned MLIR SDK is a Release build with the dynamic Release CRT, so a debug-CRT compiler would fail to link. `CMakePresets.json` likewise provides only Release and dev presets for Windows/Linux. This is a pre-existing toolchain limitation, documented here rather than worked around.

Qualification notes:

- The full regression and the `nve_*`/`memory_model` filters were run against the rebuilt RelWithDebInfo compiler; the Release compiler was separately qualified on the 111-test `Nve` unit suite and the full 248-fixture `nve_*` selection.
- Adversarial coverage includes runtime bounds upper- and lower-bound failure (exit 70, `NRQ3061`, no "after" output), allocation-capacity bounds pass/fail, nullable conditional-expression dereference runtime pass/fail and static `NRQ3050` rejection, unknown pointer bound `NRQ3050` even in runtime mode, constant index past capacity `NRQ3051` with `static_bound=4`, live exclusive pointer alias conflict `NRQ3051`, extern/unverified pointer argument `NRQ3052`, closure pointer capture `NRQ3052`, and statically proven early-return and allocation paths with zero guards.
- Optimized IR expectations assert manifest V5 markers (`|memory_bounds|runtime_enforced|`, `|memory_proven|`), `nrq_nve_guard` call presence for runtime-enforced fixtures and absence for proven paths under `-O2 --ipo=aggressive`; benchmark guard counts are actual `call void @nrq_nve_guard(` call sites in optimized IR.
- Existing manifest/integrity fixtures were updated for `NVE-MANIFEST-V5` and pass; no fixture was deleted or weakened.

## 7. Performance

### Benchmark method

Harness: `benchmarks/nve/run_memory_benchmark.py`; record: `benchmarks/nve/results-memory-1.189-beta.json`; methodology notes: `benchmarks/nve/README.md`.

- Platform: Windows AMD64 (`Windows-11-10.0.26300-SP0`).
- Compiler: `build/msvc-dev/bin/nirqoba.exe` (RelWithDebInfo), `-O2`.
- Programs: three generated sources (unverified, statically proven, runtime guarded), each iterating 1,000,000 times and printing the verified stdout checksum `30000000`. Unverified and statically proven share identical memory-operation bodies; only the verify clause and NVE memory analysis differ.
- Timing: 7 timed runs after 1 warmup; `time.perf_counter` around subprocess compile and run; medians reported. Peak working set sampled with Windows `GetProcessMemoryInfo` after process exit (peak retained on the handle).
- Guard call sites and declarations were counted in the optimized IR; `NIRQOBA_MEMORY_STATS=1` recorded functions/obligations/runtime-enforced counts; source SHA-256 digests are recorded in the JSON.
- Single-host run intended for relative path comparison, not absolute guarantees.

| Program | Guard call sites (IR) | Guard declarations (IR) | Memory obligations (stats) | Runtime enforced | Executable bytes | Compile median ms | Run median ms | Run ratio vs unverified | Peak WS bytes |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Unverified | 0 | 0 | 0 (0 functions) | 0 | 137,216 | 124.5360 | 25.5743 | 1.0000x | 10,416,128 |
| Statically proven | 0 | 0 | 1 (1 function) | 0 | 137,216 | 120.3329 | 22.5637 | 0.8823x | 10,407,936 |
| Runtime guarded | 1 | 1 | 1 (1 function) | 1 | 144,384 | 131.2304 | 33.9227 | 1.3264x | 10,444,800 |

Derived deltas:

- Statically proven vs unverified: run median -3.0106 ms (0.8823x), compile median -4.2031 ms (0.9662x), executable 0 bytes, peak WS -8,192 bytes, 0 guard call sites, 0 runtime-enforced obligations, NVE analysis elapsed 0.069 ms.
- Runtime guarded vs unverified: run median +8.3484 ms (1.3264x), compile median +6.6944 ms (1.0538x), executable +7,168 bytes, peak WS +28,672 bytes, 1 guard call site, 1 runtime-enforced obligation, NVE analysis elapsed 0.051 ms.

Interpretation and caveats:

- The statically proven program emits no guard call sites and has the same executable size as the unverified program; the 0.8823x run ratio is within host measurement noise (run max 62.9804 ms vs 66.4595 ms on unverified), showing no guard overhead on proven paths. Its compile median is also slightly lower (-4.2031 ms), within host noise, and the NVE analysis itself took 0.069 ms.
- The runtime-guarded program executes one guard on every iteration and shows the expected guard cost (+8.3484 ms over 1,000,000 guarded iterations, 1.3264x); its executable grows by 7,168 bytes and peak working set by 28,672 bytes for the guard path. Run maxima were 66.4595 ms (unverified), 62.9804 ms (statically proven) and 70.5901 ms (runtime guarded) from host noise; medians are the reported statistic.
- Results are from one Windows AMD64 host run and are not cross-platform claims.

## 8. Platform Validation

- **Windows x64:** the only validated target for `1.189-beta`. Fresh RelWithDebInfo and Release builds report `Nirqoba version 1.189-beta`; NVE unit 111/111 and `nve_*` 248/248 in both configurations; RelWithDebInfo `memory_model/` 167/167; full repository regression 1977 total / 1975 passed / 0 failed / 2 skipped (exit 0); memory benchmark recorded in `benchmarks/nve/results-memory-1.189-beta.json`.
- **Linux x86_64:** not executed or qualified for `1.189-beta`. Linux qualification is blocked at the environment level: `wsl.exe -l -v` reports WSL is not installed and no native Linux host is available. Deferred steps (fresh Linux build reporting `1.189-beta`, unit/`nve_`/`memory_model` runs, RelWithDebInfo and Release `nve_memory_` runs, optimized-IR guard checks, Linux benchmark with portable peak-RSS sampler, full regression) are recorded in `TODO_FOR_LINUX.md` (1.189-beta deferral commit `ecceaf88`). No Linux result is inferred from source inspection, and Windows timings/sizes are not reused as Linux evidence.
- **Debug configuration:** unsupported by design with the pinned Release-CRT MLIR SDK; documented in Section 6 and in the NVE docs. This mirrors pre-existing repository presets and build scripts.
- **macOS and other architectures:** out of scope / not validated.

## 9. Repository Hygiene and Preserved User Changes

- Starting `main` HEAD was `9f419ccd`. 42 atomic conventional commits were made from `9f419ccd` through `8abf6807`; the final qualification-results docs commit and this report bring the total to 44 Phase 8.1 commits. Commit subjects use `feat(nve)`, `feat(sema)`, `feat(tir)`, `test(nve)`, `bench(nve)`, `docs(nve)`, `docs(memory-model)`, `docs:` and `chore:`. No AI attribution or `Co-authored-by` trailers were added.
- Pre-existing uncommitted user changes in `docs/TODO.md` and `docs/compiler/cli.md` were preserved, remain unstaged and unmodified, and were not included in any Phase 8.1 commit.
- The pre-existing `stash@{0}` (`WIP on main: 2eae453 chore: release 0.633-beta at the end of Phase Chi`) was not applied, popped, dropped or modified.
- Nothing was pushed, tagged, published or released.
- No competing verification, policy, ownership or runtime system was introduced; the verifier uses the existing `FunctionVerification`/`Obligation` table, manifest encoder, TIR marker lowering and `nrq_nve_guard` runtime ABI.

## 10. Known Limitations and Residual Risks

- **Intraprocedural scope:** analysis is intraprocedural except for existing verified-call summaries (pure summaries, return-borrow parameter summaries and the provenance catalog). Interprocedural heap/borrow contracts beyond those are not inferred; unverified/extern/indirect pointer-argument calls fail `NRQ3052`.
- **Sema preemption:** Sema rejects several memory errors before NVE runs (simple nullable Name dereference, tracked use-after-free/double free, stack/borrow deallocate, constant fixed-array out-of-bounds, uninitialized field read/return of local address, borrowed pointer to owning parameter). Their NVE memory obligations are not separately reported in those programs; the NVE verifier is a second flow-sensitive check, not a replacement.
- **Unsupported constructs:** destructuring, `switch`, `match`, `goto`, `fallback`, `resolve`, `task_scope`, stream loops and `timeout` blocks carrying memory operations are rejected as `Unsupported`; closures capturing pointers or borrowed references are `Unsupported`; escaping closures, higher-order pointer passing and concurrency/shared-ownership transfer are not modelled.
- **Narrow runtime eligibility:** only unproven `MemoryNullability` and unproven `MemoryBounds` with known `static_bound >= 0` can be runtime-enforced. Unknown allocation sizes, descriptor-backed capacities, and unknown permission/lifetime/aliasing never become runtime guards and remain compile-time errors. Static `verify` rejects even nullability/bounds unproven states.
- **Guard failure semantics:** memory guards reuse the existing process-wide guard budget/deadline policy (not separately budgeted), report deterministic `NRQ3061` and terminate with exit code 70 and no user cleanup or Drop. A guard failure is not catchable or resumable.
- **Aggregate initialization tracking:** covers `uninit` aggregates and direct field assignments, not general definite-assignment dataflow for every aggregate construction; Sema's ordinary initialization rules remain authoritative there.
- **No sandbox or universal claim:** Phase 8.1 is a safety-checking layer over the verified subset. It does not model concurrency races, union/type-punning aliasing, DMA/device memory, inline assembly, or external code that violates its declared contract, and it does not claim universal memory safety, erasure, termination or liveness.
- **Platform/build gaps:** native Linux validation is deferred at the environment level; the Debug configuration is unsupported by the pinned Release-CRT MLIR SDK; 2 pre-existing PGO fixtures remain skipped because the toolchain lacks the PGO profile runtime. Benchmark numbers are single-host Windows measurements.
- **Residual correctness risk:** a defect in the verifier's modeling of an expression, branch/loop join, allocation/release-family tracking, guard hook matching, or manifest V5 encode/decode would be a correctness bug rather than a designed bypass; unit, integration, adversarial and integrity tests are the current evidence.

## 11. Prerequisites for Later Phase 8 Milestones (Not Implemented)

Phase 8.1 ends at memory-safety verification integrated with HMMM/CDMM ownership. Phase 8 as a whole is **not** complete: secrets/erasure, capabilities and resources are explicitly not implemented and are documented only through their integration points (authoritative detail in `docs/nve/MEMORY_SAFETY_INTEGRATION.md` "Phase 8 boundary and prerequisites for later milestones").

- **Secrets / erasure:** requires a secret type and secret-storage ownership category in `Common/Type.h` and Sema's ownership table; explicit `borrow`/`move` rules for secret handles; a compiler-recognized erasure/secure-release contract on `memory.secure_release` or a new secret release operation; memory obligation kinds (or a new trust scope) for secret non-disclosure and erasure; and a runtime ABI extension beyond `nrq_nve_guard` for zeroization proof. Phase 8.1 models only generic secure-allocation release-family checks. Universal erasure is not claimed.
- **Capabilities:** requires capability values with unforgeable origin in Sema's type/ownership system and a verified-call/catalog contract carrying capability provenance across function and FFI boundaries; NVE provenance contexts and the existing `capability` runtime allow-list predicate are not static capability typing, delegation, revocation or attenuation.
- **Resources:** requires resource handles with deterministic close/lease semantics in HMMM/CDMM and Sema's destruction rules; NVE obligations for acquire/release pairing, double close, use-after-close and cleanup on early exit; and a runtime close-guard contract. Phase 8.1 checks only generic allocation/deallocation families; arena/pool region lifetimes remain with existing HMMM checks. `budget`, `deadline` and `tmr<T>` language/runtime semantics remain absent.
- **Full secrecy / threat guarantees:** constant-time/side-channel guarantees, hardware enclaves, encrypted memory and universal erasure are outside this milestone and not claimed.
- **Common prerequisites for all later work:** native Linux qualification of `1.189-beta`; reuse of the same `FunctionVerification`/`Obligation` table and `NVE-MANIFEST-V5` encoder (with a new explicit manifest version if fields change); preserve the one-marker-per-obligation TIR invariant and guard-binding fail-closed behavior; new obligation kinds must be added to `ObligationKind`, the manifest encoder/parser and TIR marker/guard binding without creating a competing memory model; keep any new runtime state in the existing policy/runtime subsystem and prove unguarded paths pay no metadata or bookkeeping cost.

## 12. Acceptance Criteria

| Requirement | Status | Evidence |
|---|---|---|
| NVE integrated with HMMM/CDMM ownership, borrowing, lifetime and memory-access verification in one unified subsystem, no competing ownership model | Implemented | `MemorySafety.h/.cpp`, `TypeChecker::run_static_verification`, `docs/nve/MEMORY_SAFETY_INTEGRATION.md` baseline audit |
| Deterministic ownership primary; selective GC only where compatible; no per-object runtime metadata where static reasoning suffices | Implemented | Reuses existing ownership/borrow/lifetime/allocation-family model; benchmark statically proven path: 0 guard call sites, 0-byte executable delta vs unverified |
| Distinguish `Proven`/`Contradicted`/`Unproven`/`Unsupported`/`RuntimeEnforced`; unknown aliasing/lifetime/bounds/permission never safe; reject unsupported unsafe cases | Implemented | `NRQ3051`/`NRQ3050`/`NRQ3052`; runtime eligibility limited to unproven nullability and bounds with `static_bound >= 0`; `nve_memory_unknown_pointer_bound_unproven`, `nve_memory_alias_conflict`, `nve_memory_external_pointer_argument`, `nve_memory_closure_pointer_capture` |
| Cover closures, returns, nested scopes, mutable refs, early exits and external calls | Implemented/Conservative | Closure pointer capture `Unsupported`; early-return proven zero-guard fixture; scope leave kills objects; verified-call return-borrow summaries; extern pointer arguments `Unsupported`; other constructs rejected rather than assumed |
| Verify provenance/validity, nullability, bounds, aliasing, initialization, deallocation, permissions and obligations across function/FFI boundaries where contracts support them | Implemented for verified subset | Eight obligation kinds; verified-call summaries; pointer arguments to extern/unverified/indirect calls rejected `NRQ3052`; Sema + NVE division of labour documented |
| Runtime enforcement only where needed; bind checks to protected operation; prevent check-use races and optimization bypass; no duplicate evaluation of side-effecting expressions; failure via existing `nve.runtime_guard` (`NRQ3061`, exit 70) | Implemented | Guard reuses the same lowered pointer/index operand at the hooked dereference/index/member read-write; `bitwise_and` bounds conjunction; optimized-IR retention/absence assertions; runtime fail fixtures exit 70 with `NRQ3061` and no "after" output; existing 4-argument `nrq_nve_guard` ABI unchanged |
| Guard ABI/manifest V4 -> V5 compatibility | Implemented | `NVE-MANIFEST-V5` appends 8 kinds and `static_bound` after V4 24-field record (25 fields); `NveMemoryManifest.V5EncodesMemoryKindsAndStaticBound`; 10 existing fixtures updated for V5 |
| Do not implement full secrets/capabilities/resources; document exact integration points; never claim universal erasure or termination/liveness | Implemented | Section 3 and 11; `docs/nve/MEMORY_SAFETY_INTEGRATION.md` Phase 8 boundary; no such feature or claim present |
| Linux qualification blocked at environment level, documented only, never claimed from source inspection | Documented | `TODO_FOR_LINUX.md` 1.189-beta deferral (`ecceaf88`); Section 8; `wsl.exe -l -v` reports WSL not installed |
| NVE unit/integration tests, memory-model regressions, full regression, Debug/RelWithDebInfo/Release, Windows x64 + native Linux where available | PASS on Windows x64 RelWithDebInfo and Release; Debug unsupported by design; Linux deferred | 111/111 `Nve` unit both configs; 248/248 `nve_*` both configs; 167/167 `memory_model/`; full regression 1977 total / 1975 passed / 0 failed / 2 skipped; Debug toolchain limitation documented; no Linux claim |
| Reproducible benchmarks showing statically proven paths have zero guard cost; adversarial fixtures | Implemented | `benchmarks/nve/results-memory-1.189-beta.json` (proven: 0 guard call sites, 0-byte executable delta, `runtime_enforced=0`); runtime guarded: 1 guard call site, +7,168 B, 1.3264x run median; 17 `nve_memory_*` fixtures (7 positive, 10 negative) and 9 unit tests |
| At least 35 meaningful atomic conventional commits (target 40+); no AI attribution/`Co-authored-by`; never push/tag/publish/release | PASS | 42 commits from `9f419ccd` through `8abf6807`, 44 including final docs + report; no attribution trailers; nothing pushed/tagged/released |
| Docs updated: NVE architecture/semantics/threat model/implementation status/verification matrix/memory-safety integration, memory-model docs, Linux TODO, version log, version label bump; preserved user changes | Implemented | Section 4 file list; `CMakeLists.txt` `1.189-beta`; `docs/TODO.md` and `docs/compiler/cli.md` remain unstaged and untouched; `stash@{0}` untouched |
| Qualification report includes starting/ending commits, commit count, mechanisms/integration points, tests/results/platform coverage, benchmark method, ABI/manifest compatibility, preserved modifications, limitations, Phase 8 prerequisites; does not declare all Phase 8 complete | Implemented | This report |

## 13. Final Verdict

**PASS on Windows x64 for NVE Phase 8.1 (memory safety integration).** NVE is integrated with Nirqoba's existing HMMM/CDMM ownership, borrow, lifetime and memory-access model in one unified verifier with eight memory obligation kinds and `NVE-MANIFEST-V5`, deterministic proof states (`Proven`, `Contradicted` `NRQ3051`, `Unproven` `NRQ3050`, `Unsupported` `NRQ3052`, runtime-only `RuntimeEnforced` for eligible nullability/bounded-index cases), TIR guards bound to the protected operation reusing the same lowered operand, and the existing fail-closed `nrq_nve_guard`/`NRQ3061`/exit-70 runtime path. Qualification passed on Windows x64 in both RelWithDebInfo and Release: 111/111 NVE unit tests and 248/248 `nve_*` fixtures in both configurations, 167/167 `memory_model/` fixtures, and full repository regression 1977 total / 1975 passed / 0 failed / 2 pre-existing PGO toolchain skips (exit 0). The benchmark shows zero guard call sites, zero executable-size delta and `runtime_enforced=0` for the statically proven path, with measured guard cost only on the runtime-guarded path (1 guard call site, +7,168 bytes, 1.3264x run median). Native Linux validation was not performed and is deferred at the environment level in `TODO_FOR_LINUX.md`; the Debug configuration is unsupported by the pinned Release-CRT MLIR SDK; macOS is out of scope. Secrets/erasure, capabilities, resources and the first-class `budget`/`deadline`/`tmr<T>` constructs are **not implemented**; their exact prerequisites are documented in `docs/nve/MEMORY_SAFETY_INTEGRATION.md` and Section 11. Phase 8 as a whole is not complete, and no universal memory-safety, erasure, termination or liveness property is claimed.
