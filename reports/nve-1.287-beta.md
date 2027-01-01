# NVE S11 Security Verification and Assurance Qualification (`1.287-beta`)

## 1. Release identity and repository integrity

- **Final version:** release label `1.287-beta` (numeric project version remains `0.431.0`); `build/msvc-dev/bin/nirqoba.exe --version` reports `Nirqoba version 1.287-beta`.
- **Baseline:** `ea415a35693d3a0f52f8da9ad3613f3f18761c3b` (`1.283-beta`, S10 complete and verified before S11 changes).
- **Commit range:** `ea415a35693d3a0f52f8da9ad3613f3f18761c3b..HEAD`; **54 conventional atomic commits including this report commit** (53 commits before it; the last metadata commit before this report is `0fcc8e208a1ad4a1bdee46d9a0508668cd475ddc`). All commits are on parent `main`, stage explicit paths only, and contain no AI attribution or `Co-authored-by` trailers. No push, tag, publish or release was performed.
- **Version label:** `1.283-beta` -> `1.287-beta` in root `CMakeLists.txt` only; numeric version remains `0.431.0`.
- **Working tree preservation:** all 38 pre-existing unrelated dirty/untracked porcelain entries were left untouched, including pre-existing modified/deleted files and untracked `.kilo/`, `tools/` and `project_context/SECURITY_ENGINEERING_REVISED.md`. Only explicit S11 paths were staged; `git add -A` was never used.
- **Confidentiality:** no threat model, attack matrix, vulnerability inventory, exploit note, attack-path analysis or equivalent document was created, copied, staged or committed in the Nirqoba repository during S11. Such material remains only in the external private workpaper location outside the project tree and is not part of any commit or release deliverable. This report gives only that external location category and high-level status; pre-existing `docs/nve/THREAT_MODEL.md` was never inspected, modified, staged or committed.

## 2. Starting state and gaps addressed

At the S10 baseline, Nirqoba had the S2-S10 runtime/platform layers and existing NVE proof-state, trust and manifest machinery, but the assurance view over verification records had gaps:

- no explicit guarantee-class vocabulary separating compile-time proven, compile-time rejected, runtime enforced, assumed precondition, external boundary, advisory unproven, unsupported unqualified and vacuously proven results, and no verbose per-class inventory;
- no explicit structural/classification validation over `FunctionVerification` records (one-based unique ids, symbol agreement, source/contract metadata, proof-state/failure-category agreement) and no dedicated diagnostic distinct from `NRQ3053`;
- the static verifier did not validate its produced records and did not accumulate `runtime_enforced` into the returned summary;
- per-function `nirqoba.nve_obligations` MLIR attributes were checked by translation validation, but the compilation pipeline compared only the aggregate module manifest and did not reject malformed, empty, mixed-function or duplicate per-function attributes at its MLIR boundaries;
- no tests or docs explicitly fixed the assurance boundaries (warning vs enforcement, audit vs prevention, assumptions/external trust not promoted to proofs, passing tests not universal proof).

## 3. Guarantee classification and verification architecture

- **Vocabulary:** `compiler/include/nirqoba/NVE/Assurance.h` and `compiler/lib/NVE/Assurance.cpp` add `GuaranteeClass` and stable names: `compile_time_proven`, `compile_time_rejected`, `runtime_enforced`, `assumed_precondition`, `external_boundary`, `advisory_unproven`, `unsupported_unqualified`, `vacuously_proven`.
- **Deterministic precedence:** `classify_obligation` applies unreachable -> external trust -> compile-time contradiction -> assumed trust -> runtime enforcement -> proven -> unsupported -> unproven. An unreachable clause is vacuously proven; external trust is reported before contradiction; a contradicted assumed clause is still compile-time rejected; an assumed runtime-enforced clause is an assumption, not runtime enforcement.
- **Inventory:** `build_assurance_inventory` counts each class over existing records and `format_assurance_inventory` emits one deterministic `assurance:` line. Under `--verbose` it prints after `nve:`; it adds no analysis pass, instrumentation, code-generation change or manifest change.
- **Non-promotion and non-claims:** warnings are not enforcement; audit records are evidence, not prevention or authorization; assumptions and external boundaries are never reported as proofs; unsupported subsets remain unqualified; passing tests are not universal proof; S2-S10 runtime/platform guarantees remain at their own enforcement loci rather than becoming compile-time proofs.
- **Architecture document:** `docs/nve/SECURITY_ASSURANCE_ARCHITECTURE.md` records scope, vocabulary, precedence, inventory usage, invariants, cross-phase checks, S2-S10 integration, diagnostic boundaries, evidence, limits and references.

## 4. Compiler, NVE, runtime and platform changes

- **Verification record invariants (`compiler/include/nirqoba/NVE/VerificationIR.h`, `compiler/lib/NVE/VerificationIR.cpp`):** `VerificationInvariantViolation`, `invariant_field_name`, `validate_verification_record` and `validate_verification_records` check non-empty record symbol for records with obligations, non-zero unique obligation ids, non-empty matching obligation function symbols, non-empty source expression, contract identity and contract scope, and proof-state/failure-category agreement (proven carries none; non-proven names one). `encode_manifest`/`decode_manifest` remain lossless codecs and do not reject unusual records on their own.
- **Diagnostic and verifier wiring:** `Diagnostic.h` defines error `NRQ3078`; `DiagnosticRenderer.cpp` renders it through the NVE help/suggestion path; `StaticVerifier::run` validates produced records and emits `NRQ3078` on violation (fail closed) and accumulates `summary.runtime_enforced`; `TIR/Verifier.cpp` validates records after existing `NRQ3053` table/marker checks and emits `NRQ3078` for structural/classification inconsistency, keeping the two failure classes distinct.
- **Per-function MLIR metadata:** `TirToMlir.h/.cpp` add `collect_mlir_nve_obligations` and `compare_mlir_nve_obligations` over `nirqoba.nve_obligations`. Attributes with malformed/digest-failing content, empty content, mixed functions or duplicates are rejected; comparison reports missing, changed and unexpected functions. `CompilationPipeline.cpp` invokes comparison after MLIR translation, after the MLIR optimization pipeline (`--emit=mlir`) and after the MLIR lowering pipeline, failing with `NRQ3053` naming the stage and difference, in addition to existing module-manifest equality.
- **Runtime/platform:** no runtime code was changed. S11 adds no runtime instrumentation, monitoring subsystem, parallel verifier, new security framework, general fuzzing platform, compiler rewrite or duplicate S10 platform implementation. S2-S10 runtime/platform guarantees are unchanged.

## 5. Compiler/NVE test evidence and exact results

All Windows checks were executed on Windows x86_64 `RelWithDebInfo` after the final source and version changes. `build/msvc-dev/bin/nirqoba.exe --version` reported `Nirqoba version 1.287-beta`.

| Check | Result |
| --- | --- |
| Full unit executable (`build/msvc-dev/tests/nirqoba_unit_tests.exe`) | **1749/1749 passed**, exit 0 |
| Auxiliary CTest targets (`ctest --test-dir build/msvc-dev -E nirqoba_unit_tests`) | **6/6 passed** |
| `NveAssurance` | **15/15 passed** |
| `NveMlirObligations` | **4/4 passed** |
| `NveTirIntegrity` | **4/4 passed** |
| `PlatformSecurity` | **17/17 passed** |
| `nirqoba_capability_runtime_test.exe` (`CapabilityRuntimeTest`) | **31/31 passed** |
| `AuditSchema` | **8/8 passed** |
| `AuditComponents` | **11/11 passed** |
| `IsolationTest` | **19/19 passed** |
| `Resilience` | **64/64 passed** |
| `NveRuntime` / `NvePolicy` / `NveSecurityWarning` | **12/12**, **7/7**, **7/7 passed** |
| Integration `nve_assurance_` | **5/5 passed** (`nve_assurance_verbose`, `nve_assurance_verbose_runtime`, `nve_assurance_verbose_ignore_warnings`, `nve_assurance_o2_metadata`, `nve_assurance_mlir_obligations`) |
| Existing security integration regression `nve_` (`--skip-memory-model`) | **508/509 passed**; sole failure `positive/nve_capability_runtime_process` is an unrelated pre-existing `warning[NRQ4001]` from unmodified `lib/std/process.nrqba:992` (unnecessary `isolation.boundary_info` qualification), not introduced by S11 |

Detailed S11 unit coverage: 15 `NveAssurance` tests cover stable class names, every proof state and trust classification, deterministic precedence, inventory counts/format and zero inventory, well-formed record acceptance, zero/duplicate ids, symbol mismatch/empty symbols, missing source/contract identity/scope, failure-category/state mismatch, validation of every record reporting all violations, lossless manifest round-trip, static verifier runtime-enforced summary, `NRQ3078` help/unsuppressed rendering and TIR verifier `NRQ3078` emission. Four `NveMlirObligations` tests cover collection and matching, missing/extra/changed functions, malformed/empty attributes and mixed/duplicate attributes.

`--ignore-warnings` boundaries: the new `nve_assurance_verbose_ignore_warnings` fixture proves verbose `nve-policy:` reporting still shows `security_warnings=1` while the advisory warning text is hidden and no assurance counts are invented for a program without NVE obligations; unit test `NveAssurance.NRQ3078KeepsHelpAndIsNeverSuppressedAsWarning` proves `NRQ3078` renders as an error with help/suggestion under suppression; existing `nve_ignore_warnings_*` negative fixtures passed in the `nve_` regression run.

## 6. IR and generated-code evidence

- **Verbose inventory:** `nve_assurance_verbose` expects `nve: obligations=1 proven=1 ...` and `assurance: proven=1 rejected=0 runtime_enforced=0 assumed=0 external=0 advisory=0 unsupported=0 vacuous=0`; `nve_assurance_verbose_runtime` expects `runtime_enforced=1` in both `nve-policy:`/`nve:` and `assurance:` with `proven=0`.
- **MLIR attributes:** `nve_assurance_mlir_obligations` compiles a two-function program with `--emit=mlir` and asserts the unlowered and lowered output contain `nirqoba.nve_manifest = "NVE-MANIFEST-V5`, per-function `nirqoba.nve_obligations = "NVE-MANIFEST-V5` attributes, and lowered `llvm.func internal @helper` and `llvm.func @main`, with no `NRQ3053`/`NRQ3078` errors. The attributes are present on both `func.func` and lowered `llvm.func` operations.
- **Optimized metadata:** `nve_assurance_o2_metadata` compiles with `-O2` and asserts the LLVM IR contains `!nirqoba.nve`, `NVE-MANIFEST-V5` and `|main|main|1|assert|proven|` exactly once, with no `NRQ3053`/`NRQ3078` errors.
- **Compiler-stage rejection:** `CompilationPipeline` per-function comparisons are wired at translation, optimization and lowering; unit tests drive missing, extra, changed, malformed, empty, mixed-function and duplicate attributes through the comparison helper. The TIR verifier unit test mutates a proven obligation's failure category and confirms `NRQ3078` naming `failure_category` and `main`.

## 7. Platform and configuration qualification

- **Windows x86_64 `RelWithDebInfo`:** qualified for all S11 compiler/NVE checks above (the only platform built and executed).
- **Debug:** not separately qualified for S11.
- **Release:** not separately re-run in this validation cycle.
- **Linux/macOS:** not compiled or executed for S11 on this Windows host; unqualified. No S11 runtime code was added, so S2-S10 platform qualification statements remain as previously recorded.

## 8. Performance measurements and limits

No new S11 benchmark was added or measured; no latency, throughput, CPU or memory benchmark numbers are claimed. Rationale: S11 adds no runtime code or instrumentation. The assurance inventory is computed only under `--verbose` from records already produced, and per-function MLIR comparison walks existing attributes at the existing compile-time stage boundaries. It does not add a compiler analysis pass, runtime guard or runtime tax. No security property was weakened for performance.

## 9. Known limitations and unsupported guarantees

- **Scope of classification:** classification is only as precise as the underlying NVE verification record; assumptions, external trust and unsupported subsets are reported as such and are not promoted to proofs, runtime enforcement or universal safety.
- **Non-claims:** passing tests, retained manifests and audit events are evidence, not universal proof, prevention or authorization. Warnings remain advisory.
- **Metadata boundaries:** per-function MLIR comparison detects malformed, empty, mixed, duplicate, missing, changed and unexpected attributes at the checked pipeline boundaries; it does not claim detection of arbitrary host memory corruption or tampered artifacts outside those boundaries. `encode_manifest`/`decode_manifest` remain lossless codecs and rely on explicit validation for rejection.
- **Platform scope:** Linux/macOS and Debug are unqualified for S11; no S11 runtime/platform behavior changes were made.
- **Pre-existing fixture issue:** `positive/nve_capability_runtime_process` fails in the `nve_` regression filter due to a pre-existing `NRQ4001` warning from unmodified `lib/std/process.nrqba:992`; this is unrelated to S11 changes and was not modified to keep unrelated work preserved.

## 10. Documentation and version-log updates

S11 documentation was added or updated in `docs/nve/SECURITY_ASSURANCE_ARCHITECTURE.md` (new architecture, vocabulary, invariants, pipeline checks, S2-S10 integration, diagnostics, evidence, limits), `docs/nve/VERIFICATION_MATRIX.md` (S11 rows), `docs/nve/IMPLEMENTATION_STATUS.md` (header/latest milestone and S11 section), `docs/nve/WARNING_SUPPRESSION.md` (assurance reporting and `NRQ3078` boundaries), `docs/nve/SEMANTICS.md` (S11 semantics), `docs/nve/ARCHITECTURE.md` (assurance integration and per-function checks), `docs/nve/COMPILER_CORRECTNESS_DESIGN.md` (pipeline per-function checks), `docs/releases/VERSION_LOG_v2.md` (`Version 1.287-beta`) and this report. Root `CMakeLists.txt` sets the release label to `1.287-beta`; numeric version remains `0.431.0`.

## 11. Unrelated worktree preservation

All 38 pre-existing unrelated dirty/untracked porcelain entries were preserved unchanged throughout S11. No pre-existing modified or deleted file was reset, cleaned, overwritten or reformatted, and no untracked unrelated path (including `.kilo/`, `tools/` and `project_context/SECURITY_ENGINEERING_REVISED.md`) was staged or committed. `docs/nve/THREAT_MODEL.md` was never inspected, modified, staged or committed.

## 12. External private workpaper

The external private workpaper is located outside the Nirqoba repository in the external private workpaper store (not in the project tree and not part of any commit or release deliverable). High-level status: separate private material only; no threat-related document was created, copied, staged or committed inside this repository.
