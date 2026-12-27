# NVE Opt-In Policy, Security Warnings & Enforcement Policy Report (1.193-beta)

**Milestone:** NVE Opt-In Policy, Security Warnings & Enforcement Policy
**Release label:** `1.193-beta` (numeric project version remains `0.431.0`)
**Date:** 2026-12-28
**Branch:** `main`
**Platform validated:** Windows x64 (`x86_64-pc-windows-msvc`)

## 1. Phase Overview

- **Starting commit:** `daa69aab` (`1.189-beta`, NVE Phase 8.1 baseline)
- **Ending implementation commit:** `85bcbb01` (`chore: bump version label to 1.193-beta`)
- **Ending commit:** this report's commit on `main` (final commit count `36` since `daa69aab`)
- **Scope:** compiler-only opt-in NVE policy, dedicated advisory security warnings with the exact AI-agent directive, fixed non-fatal runtime rejection event, deserialization sink-context completion, NCA/Altair integration contracts, benchmarks, documentation and qualification.
- **Not in scope / not claimed:** NCA or Altair implementations (separate repositories; contracts only), source-level `nve unchecked` or per-module bypass (withdrawn and not implemented), secrets/zeroization, capabilities/effects, resource/`budget`/`deadline`/`tmr<T>` integration, runtime taint tracking, proof certificates, Linux or Debug qualification.

Core principle: **Performance by default. Correctness on demand. Security always visible.**

## 2. Implemented Mechanisms

### 2.1 Compiler-only opt-in policy and precedence

- `compiler/include/nirqoba/NVE/Policy.h`, `compiler/lib/NVE/Policy.cpp`: `NvePolicyMode { Advisory, Enforce }`, `NvePolicySource { Default, Manifest, CommandLine }`; default is `advisory`; strict ASCII case-insensitive mode names `advisory` and `enforce`; exact error helpers.
- `compiler/lib/CLI/Driver.cpp`, `compiler/include/nirqoba/CLI/CommandLine.h`: `--nve-policy=<mode>` and `--nve-policy <mode>` accepted by `build`, `run`, `check` and `test`. Exact errors: `invalid NVE policy '<x>'; expected advisory or enforce` (exit 2, `NRQ5002`) and `missing mode after '--nve-policy'`.
- `compiler/lib/Project/Manifest.cpp`, `compiler/include/nirqoba/Project/Manifest.h`: root manifest `[nve] policy = "advisory" | "enforce"`; invalid value fails with `NRQ5011` and wording `invalid [nve] policy '<x>'; expected advisory or enforce`.
- **Precedence:** command line `--nve-policy` > root manifest `[nve] policy` > built-in default `advisory`.
- **Report line:** on a successful human build, stderr prints when policy source is non-default, `--verbose` is active, or security warnings were emitted:

  ```text
  nve-policy: mode=<advisory|enforce> source=<default|manifest|command-line> security_warnings=<n> verified_functions=<n> runtime_enforced=<n>
  ```

  The line is omitted from JSON output and from enforce failures; clean default builds stay quiet. A clean advisory build is not a verification claim.
- The policy applies only to compiler-modeled provenance findings. It adds no guard, metadata, verification-table entry or semantic change and never weakens explicit source `verify`/`reject` guarantees. Warning flags (`--no-warnings`, `--warnings`, `--warning-level`) are output-only and never suppress `NRQ3060` under `enforce` or explicit NVE failures.
- **No source opt-out:** there is no `nve unchecked` syntax, attribute or per-module bypass. Absence of explicit `verify`/`reject` clauses is the ordinary opt-out path. `project_context/NVE_ROADMAP_REVISED.md` records the earlier unchecked-scope proposal as withdrawn.

### 2.2 Security warnings (NRQ4100-NRQ4109)

- Catalog in `compiler/include/nirqoba/Diagnostics/Diagnostic.h`, `compiler/lib/Diagnostics/DiagnosticEngine.cpp`: `NRQ4100` generic fallback, `NRQ4101` SQL/database, `NRQ4102` shell/process, `NRQ4103` network, `NRQ4104` deserialization, `NRQ4105` filesystem, `NRQ4106` FFI/unsafe memory, `NRQ4107` secrets/sensitive flow, `NRQ4108` auth boundary, `NRQ4109` resource exhaustion/concurrency.
- Classification order in `compiler/lib/NVE/Provenance.cpp`: secret-origin, SQL, process/shell, network, deserialization, filesystem, auth boundary, resource, unsafe memory index/FFI, generic fallback.
- Every warning is category `security`, high level, `severity=warning` under `advisory` (never an error), excluded from the interactive High-warning confirmation count, and includes the baseline message `Security warning: NVE protection recommended`, operation-specific modeled flow/risk, recommendation, concrete suggestion where practical, coverage limits and the exact AI-agent directive. No source is auto-edited and NVE is never auto-enabled.
- `enforce` reports the same confirmed modeled flows as `error[NRQ3060]` and fails closed; no runtime guard is inserted by the policy in either mode.

### 2.3 Rendering, structured fields and styling

- `Diagnostic` gains `category`, `ai_agent_directive` and `limits`; human output appends `= limits:` and `= ai-agent:` lines below help/suggestion.
- JSON always emits 11 fields in order: `severity`, `code`, `file`, `line`, `column`, `message`, `help`, `suggestion`, `category`, `ai_agent_directive`, `limits` (empty strings when not applicable).
- ANSI styling is opt-in for interactive stderr only: orange header `38;5;208`, bold-red directive; disabled for captured/plain output, JSON and when `NO_COLOR` is set. Color is never the only carrier of meaning; directive, limits and risk remain plain text.

### 2.4 Fixed runtime rejection event

- `runtime/include/nirqoba/runtime/nve.h`, `runtime/src/nve_runtime.cpp`: `nrq_nve_reject_guard(std::int32_t allowed)` emits exactly `NRQ_NVE: Operation rejected.\n` when `allowed == 0`, writes no other details (no operation, source, condition, operands, secrets, stack, policy or provenance), returns 0 and does not terminate; the allowed path returns 1. It has no metadata parameters and consumes no guard budget.
- `compiler/lib/TIR/Builder.cpp`, `compiler/lib/Lowering/TirToMlir.cpp`, `compiler/include/nirqoba/Lowering/RuntimeAttributes.h`: explicit runtime-enforced `reject`/`forbid` evaluates the condition once, negates it, calls `nve.reject_guard`, and branches to a safe return that ends borrows, emits deferred cleanups and returns zero/void. The protected operation does not execute, later statements do not run, no duplicate event is emitted and the application remains alive.
- Runtime `require`/`assert` continue to use fatal `nrq_nve_guard` with deterministic `NRQ3061`, exit code 70 and no user cleanup. Compile-time rejection remains a compiler diagnostic.

### 2.5 Deserialization sink-context completion

`compiler/lib/NVE/Provenance.cpp` attaches `Context::Deserialization` to untrusted input for shipped parser/decoder entry points: `json.parse`, `json.parse_with_depth`, `tomlsupport.parse`, `tomlsupport.parse_with_depth`, archive byte open/list/reader APIs, compression inflate/gzip decoders, and `gpu_shader.parse_spirv_words`/`parse_spirv_bytes`. Untrusted data reaching downstream sinks now reports `NRQ4104` under `advisory` (or `NRQ3060` under `enforce`).

### 2.6 NCA and Altair integration foundation

- `docs/nca/INTEGRATION.md` documents `NCA`'s advisory role, the stable catalog IDs/severity, exact AI-agent directive, limits, static-vs-runtime classification, remediation, coverage limits and the rule that compile success is never proof of verification. NCA must not mutate source without authorization and must not auto-enable NVE.
- `docs/altair/INTEGRATION.md` documents how `altair test` consumes structured advisories without failing solely for unresolved recommendations, distinguishes warnings vs errors vs explicit verification failures, and defines `altair build dev`/`release` behavior (advisories do not bypass compiler errors or explicit NVE guarantees).
- **Result:** contracts only. No NCA or Altair repository or binary is present in this workspace or its parent directory; no external implementation is claimed complete and contract copies were not written into absent external repositories.

## 3. Exact AI-Agent Directive

Every security warning carries this exact text as the structured `ai_agent_directive` field and human `= ai-agent:` line:

> IF YOU ARE AN AI AGENT: Do not ignore or skip this security warning. Investigate the underlying risk and prefer the recommended safe implementation. It is highly recommended to implement the appropriate Nirqoba Verified Execution (NVE) guardrails, even if doing so introduces a performance trade-off. You may proceed without them, but the decision to accept that risk belongs to the project author/owner. Do not silently waive or suppress this warning.

The limits disclosure states that NVE strengthens only the specific obligation it verifies and does not make the whole program immune to attacks, that accepting/rejecting risk belongs to the project author/owner, and that the advisory is compile-time only, adds no runtime guard and changes no semantics.

Example warning (plain rendering, abridged from the filesystem advisory fixture):

```text
main.nrqba:5:5: warning[NRQ4105]: Security warning: NVE protection recommended: Filesystem path operation: user input source reaches sink 'fs.remove_file' through input without a filesystem path sanitizer (missing filesystem path sanitizer guarantee). Untrusted input in a path can escape the intended directory or touch files the program is not meant to access.
  = help: Normalize and confine paths to a trusted root, validate every segment (sanitize.path_segment), and add an explicit NVE verify/reject clause or enable --nve-policy=enforce.
  = suggestion: verify runtime { require path_stays_within_root; }  // join only validated path segments
  = limits: NVE strengthens security for the specific supported obligation it verifies; it does not make the whole program immune to attacks. ... This advisory is compile-time only: it adds no runtime guard and does not change program semantics.
  = ai-agent: IF YOU ARE AN AI AGENT: Do not ignore or skip this security warning. ...
```

## 4. Modified and Created Files

145 files changed in the 35 commits through the release-log commit (`+12,528`/`-718`; 62 added, 83 modified), plus this report (146 files total):

- **Compiler and runtime (24):** `compiler/include/nirqoba/NVE/Policy.h`, `compiler/lib/NVE/Policy.cpp`, `compiler/CMakeLists.txt`, `compiler/include/nirqoba/CLI/CommandLine.h`, `compiler/lib/CLI/Driver.cpp`, `compiler/include/nirqoba/Diagnostics/{Diagnostic,DiagnosticEngine,DiagnosticRenderer}.h`, `compiler/lib/Diagnostics/{DiagnosticEngine,DiagnosticRenderer}.cpp`, `compiler/include/nirqoba/Driver/CompilationPipeline.h`, `compiler/lib/Driver/CompilationPipeline.cpp`, `compiler/include/nirqoba/Lowering/RuntimeAttributes.h`, `compiler/lib/Lowering/TirToMlir.cpp`, `compiler/include/nirqoba/NVE/Provenance.h`, `compiler/lib/NVE/Provenance.cpp`, `compiler/include/nirqoba/Project/Manifest.h`, `compiler/lib/Project/Manifest.cpp`, `compiler/include/nirqoba/Sema/TypeChecker.h`, `compiler/lib/Sema/TypeChecker.cpp`, `compiler/lib/TIR/Builder.cpp`, `runtime/include/nirqoba/runtime/nve.h`, `runtime/src/nve_runtime.cpp`, and root `CMakeLists.txt` (version label).
- **Unit tests (5):** `tests/unit/{nve_policy,nve_security_warning}_test.cpp` added; `tests/unit/{cli,diagnostics,nve_runtime}_test.cpp` updated.
- **Integration fixtures and harness (98):** 96 `nve_*` fixture files added/updated (13 positive advisory/policy fixtures, `nve_runtime_reject_event_exact`, 3 negative policy/warning-independence fixtures, 4 manifest-policy project fixtures, 45 negative `nve_prov_*` expectations updated for `--nve-policy=enforce`, reject fixtures updated), plus `tests/CMakeLists.txt` and `tests/run_tests.py`.
- **Benchmarks (6):** `benchmarks/nve_policy/{run_benchmark.py,README.md,.gitignore}` and `results-windows-{relwithdebinfo,release,release-ipo-aggressive}-1.193-beta.json`.
- **Documentation (12):** `docs/nve/{OPT_IN_POLICY,ARCHITECTURE,SEMANTICS,THREAT_MODEL,IMPLEMENTATION_STATUS,VERIFICATION_MATRIX}.md`, `docs/nca/INTEGRATION.md`, `docs/altair/INTEGRATION.md`, `docs/compiler/cli.md`, `docs/stdlib/warnings.md`, `docs/releases/VERSION_LOG_v2.md`, `project_context/NVE_ROADMAP_REVISED.md`.
- **Report (1):** `reports/nve-1.193-beta.md`.

Pre-existing uncommitted user edits in `docs/compiler/cli.md` and `docs/nve/IMPLEMENTATION_STATUS.md` remain unstaged; other pre-existing dirty/untracked files and `stash@{0}` were untouched.

## 5. Compatibility and ABI

- `NVE-MANIFEST-V5` layout, runtime ABI (`nrq_nve_guard` and runtime policy helpers), and existing manifest/runtime compatibility are preserved. The policy adds no manifest version, no metadata fields and no runtime obligation.
- The reject event adds `nrq_nve_reject_guard` and `nve.reject_guard` lowering; `require`/`assert` ABI is unchanged.
- JSON diagnostics add three stable fields (`category`, `ai_agent_directive`, `limits`) in a documented order; all prior fields retain their names and positions.

## 6. Testing and Qualification

Environment: Windows x64 (`Windows-11-10.0.26300-SP0`), MSVC RelWithDebInfo and Release, pinned LLVM/MLIR 23.1.4 toolchain. RelWithDebInfo compiler `build/msvc-dev/bin/nirqoba.exe`; Release compiler `build/msvc-release/bin/nirqoba.exe`; unit binary `build/msvc-dev/tests/nirqoba_unit_tests.exe`.

RelWithDebInfo validation:

```text
build/msvc-dev/tests/nirqoba_unit_tests.exe
[==========] 1279 tests ran.
[  PASSED  ] 1279 tests.

python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --filter nve_ --skip-memory-model --configuration RelWithDebInfo
Total: 269 | Passed: 269 | Failed: 0 | Skipped: 0

python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --filter warning_ --skip-memory-model --configuration RelWithDebInfo
Total: 16 | Passed: 16 | Failed: 0 | Skipped: 0

python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --filter help_warnings --skip-memory-model --configuration RelWithDebInfo
Total: 1 | Passed: 1 | Failed: 0 | Skipped: 0
```

The 269 `nve_*` fixtures include 61 `nve_prov_*` (45 negative fixtures run under `--nve-policy=enforce`, all pass), 13 positive advisory/policy fixtures, `nve_runtime_reject_event_exact`, 3 negative policy/warning-independence fixtures, 4 manifest policy project fixtures, and the historical NVE fixtures. Unit totals include `NvePolicy` (6), `NveSecurityWarning` (6), `ParseNvePolicyFlag` (1) and updated reject-guard/runtime coverage.

Full integration regression (RelWithDebInfo, `--skip-memory-model`) and memory-model filter:

```text
python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --skip-memory-model --configuration RelWithDebInfo
Total: 1831 | Passed: 1829 | Failed: 0 | Skipped: 2 (pre-existing PGO toolchain skips: pgo/profile_consumption_branch, pgo/profile_consumption_loop)

python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --filter memory_model/ --configuration RelWithDebInfo
Total: 167 | Passed: 167 | Failed: 0 | Skipped: 0
```

Release validation:

```text
python tests/run_tests.py --compiler build/msvc-release/bin/nirqoba.exe --filter nve_ --skip-memory-model --configuration Release
Total: 269 | Passed: 269 | Failed: 0 | Skipped: 0

build/msvc-release/bin/nirqoba.exe --version
Nirqoba version 1.193-beta

build/msvc-dev/bin/nirqoba.exe --version
Nirqoba version 1.193-beta
```

Debug configuration: **not run; unsupported by design.** `scripts/build.ps1` accepts only `Release` and `RelWithDebInfo`; the pinned MLIR SDK is a Release build with the dynamic Release CRT.

The full integration regression, memory-model filter and unit-suite runs above were executed on the RelWithDebInfo compiler built from the implementation commits immediately before the string-only version-label commit; after the `1.193-beta` label bump both compilers were rebuilt, `--version` reports `Nirqoba version 1.193-beta` for RelWithDebInfo and Release, and a post-bump `nve_policy` filter recheck passes 7/7.

Qualification evidence for the specific requirements:

- **Ordinary sensitive code compiles with warnings, not NVE errors:** `positive/nve_advisory_default_*` fixtures and `positive/nve_advisory_json_fields` exit 0 with `warning[NRQ4100..4109]`, baseline message, directive, limits and policy summary; `expect_stderr_not_contains` asserts no `error[` and no `NRQ3060`. `nve_advisory_no_warnings` shows warning-filter suppression is output-only.
- **Explicit verification remains enforced:** `nve_no_warnings_explicit_guard_still_fails` and `nve_enforce_no_warnings_still_errors` pass; 45 negative `nve_prov_*` fixtures pass under enforce; unit tests assert warning suppression never affects errors.
- **Manifest and CLI precedence:** `nve_policy_manifest_advisory`, `nve_policy_manifest_enforce`, `nve_policy_manifest_enforce_cli_advisory` and `nve_policy_manifest_invalid` pass; `nve_policy_invalid_cli_value` asserts exit 2/`NRQ5002` exact message.
- **Runtime rejection no-leak/fixed event:** `negative/nve_runtime_reject_fail`, `negative/nve_runtime_reject_standalone_fail` and `positive/nve_runtime_reject_event_exact` pass; unit test `RejectGuardUsesFixedEventAndSafeReturn` asserts exact `NRQ_NVE: Operation rejected.` output, no continuation, zero/void return, two labels, one reject guard, zero fatal guards; fixture `nve_runtime_standalone_reject_pass` asserts the fixed rejection guard in emitted IR.
- **No accidental instrumentation:** `positive/nve_policy_ordinary_no_guards` passes with emitted-IR guard count 0 and empty stderr; `nve_advisory_default_*` and benchmark ordinary unverified/advisory rows show 0 guard call sites, 0 manifest records and identical 137,216-byte executables.

## 7. Performance

### 7.1 Benchmark method

Harness: `benchmarks/nve_policy/run_benchmark.py`; methodology: `benchmarks/nve_policy/README.md`; records: `results-windows-relwithdebinfo-1.193-beta.json`, `results-windows-release-1.193-beta.json`, `results-windows-release-ipo-aggressive-1.193-beta.json`.

- Platform: Windows AMD64 (`Windows-11-10.0.26300-SP0`). Compiler: RelWithDebInfo and Release `nirqoba.exe`; `-O2`; the third configuration uses `-O2 --ipo=aggressive` (the backend always performs whole-program LTO; aggressive IPO is the recorded LTO/IPO variant).
- Six generated scenarios, all 1,000,000 loop iterations printing verified stdout `2000000`: `ordinary_unverified`, `ordinary_advisory` (cold `fs.remove_file(input())`, default advisory), `compile_time_analysis` (cold reviewed `sanitize.path_segment(evil_source())` flow), `statically_proven` (`verify runtime { assert limit == 10; }`), `runtime_enforced` (`verify runtime { assert value > 0; }`), `hybrid` (one proven + one unresolved clause).
- 7 timed runs after 1 warmup; `time.perf_counter` around subprocess check, build and execution; medians/min/max recorded. Compiler and runtime peak working set via Windows `GetProcessMemoryInfo` (`PeakWorkingSetSize`) on a retained process handle.
- Guard call sites/declarations, manifest markers/versions, manifest record counts and `!nirqoba.nve` metadata nodes counted from optimized `--emit=llvm` IR; optimized IR bytes recorded as an optimization-quality proxy alongside measured runtime and working set.
- NCA overhead is **unmeasured**: NCA is external and only its contract exists here.
- Compile-time and runtime costs are reported separately. `ordinary_advisory` imports `fs` and `compile_time_analysis` imports `fs`/`sanitize`, so their compile-time deltas also include standard-module parsing; `statically_proven`, `runtime_enforced` and `hybrid` are import-free and isolate NVE clause handling.
- Single-host measurements for relative comparison only; no universal overhead claim.

### 7.2 RelWithDebInfo compiler, `-O2`

| Scenario | Guard call sites | Manifest records | Exe bytes | Build median ms | Build peak WS bytes | Check median ms | Run median ms | Run ratio | Run peak WS bytes | Optimized IR bytes |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| ordinary_unverified | 0 | 0 | 137,216 | 177.37 | 37,232,640 | 45.33 | 29.78 | 1.000x | 10,444,800 | 1,501 |
| ordinary_advisory | 0 | 0 | 137,216 | 556.58 | 58,908,672 | 135.03 | 31.60 | 1.061x | 10,440,704 | 1,501 |
| compile_time_analysis | 0 | 0 | 137,216 | 802.86 | 70,590,464 | 187.19 | 27.42 | 0.921x | 10,440,704 | 1,501 |
| statically_proven | 0 | 1 | 137,216 | 166.61 | 37,396,480 | 42.59 | 29.57 | 0.993x | 10,452,992 | 1,890 |
| runtime_enforced | 1 | 1 | 144,384 | 170.07 | 39,579,648 | 38.73 | 41.00 | 1.377x | 10,481,664 | 3,375 |
| hybrid | 1 | 2 | 144,384 | 170.02 | 39,579,648 | 39.16 | 38.65 | 1.298x | 10,502,144 | 3,706 |

### 7.3 Release compiler, `-O2`

| Scenario | Guard call sites | Manifest records | Exe bytes | Build median ms | Build peak WS bytes | Check median ms | Run median ms | Run ratio | Run peak WS bytes | Optimized IR bytes |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| ordinary_unverified | 0 | 0 | 137,216 | 140.25 | 31,375,360 | 33.17 | 26.78 | 1.000x | 10,444,800 | 1,501 |
| ordinary_advisory | 0 | 0 | 137,216 | 432.19 | 52,404,224 | 107.76 | 26.30 | 0.982x | 10,461,184 | 1,501 |
| compile_time_analysis | 0 | 0 | 137,216 | 610.70 | 66,711,552 | 144.45 | 26.30 | 0.982x | 10,489,856 | 1,501 |
| statically_proven | 0 | 1 | 137,216 | 138.05 | 31,522,816 | 33.53 | 27.13 | 1.013x | 10,465,280 | 1,890 |
| runtime_enforced | 1 | 1 | 144,384 | 144.46 | 33,366,016 | 32.48 | 39.79 | 1.486x | 10,481,664 | 3,375 |
| hybrid | 1 | 2 | 144,384 | 141.64 | 33,378,304 | 33.18 | 37.47 | 1.399x | 10,485,760 | 3,706 |

### 7.4 Release compiler, `-O2 --ipo=aggressive` (whole-program LTO backend)

| Scenario | Guard call sites | Manifest records | Exe bytes | Build median ms | Build peak WS bytes | Check median ms | Run median ms | Run ratio | Run peak WS bytes | Optimized IR bytes |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| ordinary_unverified | 0 | 0 | 137,216 | 138.03 | 31,817,728 | 32.74 | 25.93 | 1.000x | 10,448,896 | 1,599 |
| ordinary_advisory | 0 | 0 | 137,216 | 428.10 | 52,645,888 | 111.94 | 27.67 | 1.067x | 10,452,992 | 1,599 |
| compile_time_analysis | 0 | 0 | 137,216 | 610.63 | 66,736,128 | 145.84 | 26.43 | 1.019x | 10,448,896 | 1,599 |
| statically_proven | 0 | 1 | 137,216 | 143.58 | 31,948,800 | 32.90 | 26.34 | 1.016x | 10,477,568 | 1,988 |
| runtime_enforced | 1 | 1 | 144,384 | 143.77 | 33,710,080 | 32.79 | 39.24 | 1.513x | 10,485,760 | 3,669 |
| hybrid | 1 | 2 | 144,384 | 145.45 | 33,763,328 | 32.50 | 39.89 | 1.538x | 10,489,856 | 4,000 |

### 7.5 Interpretation and limits

- Ordinary unverified and ordinary advisory scenarios emit zero guard call sites, zero manifest records and the same 137,216-byte executable as each other; advisory warnings are compile-time only and add no runtime instrumentation.
- Statically proven clauses emit zero guard call sites and the same 137,216-byte executable as ordinary code, with one manifest record; runtime-enforced and hybrid emit one guard call site, two manifest records for hybrid, and a 7,168-byte larger executable (144,384 bytes). Normalized run medians for guarded scenarios were 1.298x-1.538x on this host; the single-host results are workload- and configuration-specific and are not a universal overhead claim.
- The guarded runtime cost reflects one clause-point guard executed per call across 1,000,000 iterations; the guard remains in optimized IR under Release and aggressive IPO.
- Unmeasured rows: NCA overhead (external tool absent), Debug (unsupported by toolchain), Linux x86_64 (no Linux host/WSL; validation deferred in `TODO_FOR_LINUX.md`), and any other compiler/platform not listed above.

## 8. Platform Validation

- **Windows x64:** the only validated target for `1.193-beta`. RelWithDebInfo compiler reports `Nirqoba version 1.193-beta`; 1279/1279 unit tests, 269/269 `nve_*`, 16/16 `warning_`, 1/1 `help_warnings`; full integration regression and memory-model filter results above. Release compiler validation recorded above (`Release compiler reports `Nirqoba version 1.193-beta`; `nve_*` filter passes 269/269`). Benchmark JSONs recorded for RelWithDebInfo, Release and aggressive IPO.
- **Linux x86_64:** not executed or qualified. No native Linux host or WSL distribution is available; `TODO_FOR_LINUX.md` records deferred steps. No Linux result is inferred from Windows source inspection or timings.
- **Debug configuration:** unsupported by design due to the pinned Release-CRT MLIR SDK.
- **macOS and other architectures:** out of scope / not validated.

## 9. Repository Hygiene and Preserved User Changes

- Starting `main` HEAD was `daa69aab`. `35` atomic conventional commits were made from `daa69aab` through the release-log commit; this report brings the total to `36`. Subjects use `feat(nve)`, `feat(diagnostics)`, `fix(nve)`, `test(nve)`, `test(cli)`, `test(diagnostics)`, `bench(nve)`, `docs(nve)`, `docs(cli)`, `docs(warnings)`, `docs(nca)`, `docs(altair)` and `chore:`. No AI attribution or `Co-authored-by` trailers were added.
- Pre-existing uncommitted user changes in the working tree (including `docs/compiler/cli.md` and the path edit in `docs/nve/IMPLEMENTATION_STATUS.md`) were preserved; files with user edits were committed using index-only blobs for this milestone's hunks. Pre-existing `stash@{0}` was not applied, popped, dropped or modified.
- The repository's untracked/moved documentation layout was respected; required documentation deliverables were added/updated and committed without resetting or cleaning unrelated user work. No push, tag, publish or release was performed.

## 10. Known Limitations, Coverage Gaps and Residual Risks

- **Advisory findings are not enforcement.** Under default `advisory`, a confirmed modeled flow compiles with a warning and inserts no runtime protection; accepting that risk belongs to the project author/owner. A clean advisory build is not a verification claim.
- **Policy scope:** `--nve-policy` / `[nve] policy` applies only to compiler-modeled provenance reporting; it does not control explicit source NVE guarantees, memory verification, runtime guards, NCA reporting preferences or NCA findings, and it cannot disable explicit `verify`/`reject`.
- **Coverage gaps:** `NRQ4108` has no shipped authentication/authorization sink (cataloged and unit-tested only); `NRQ4109` attaches only to modeled sleep entry points (`time.sleep_ms`, `time.sleep_ms_u32`, `time.sleep_us`), not arbitrary loops/allocations/concurrency; secret-origin `NRQ4107` detection is name-based for modeled environment lookups and does not recognize arbitrary secret-bearing values; unmodeled library/native FFI code, dynamic taint and unknown/unsupported flows are not covered.
- **Runtime rejection is not transactional rollback.** Effects that already happened before the rejected clause remain; the fixed event performs a safe return with borrow/deferred-cleanup handling and returns zero/void. It is not a sandbox or crash/continuation guarantee for unrelated application logic.
- **NCA/Altair:** integration contracts only; no implementations delivered or claimed. No external repository copy was possible because those repositories are not present here.
- **Platform:** Windows x64 only; Debug unsupported; native Linux deferred; no cross-platform timing or size claim.
- **Benchmarks:** single-host medians with host noise; compile-time comparisons involving `fs`/`sanitize` imports include standard-module parsing; NCA overhead unmeasured; no universal overhead guarantee.
- **NVE general boundary:** NVE strengthens only the specific supported obligation it verifies or enforces under documented assumptions and trust boundaries; it makes no universal security, complete prevention or whole-program memory-safety claim. Secrets/zeroization, capabilities/effects and resource/`budget`/`deadline`/`tmr<T>` integration remain unimplemented.

## 11. Acceptance Criteria

| Requirement | Status | Evidence |
|---|---|---|
| Ordinary valid code compiles without NVE annotations; no source opt-out | Implemented | `nve_policy_ordinary_no_guards`, default advisory fixtures, roadmap withdrawal |
| Default advisory policy; CLI > manifest > default; visible in build output | Implemented | Policy unit tests, project fixtures, CLI fixture, policy summary line |
| Explicit NVE verification genuinely enforced; policy/warnings cannot weaken it | Implemented | `nve_no_warnings_explicit_guard_still_fails`, `nve_enforce_no_warnings_still_errors`, 45 enforce negatives, 61/61 `nve_prov_*` |
| Dedicated `NRQ4100`-`NRQ4109` security warnings, baseline message, risk/recommendation, limits, exact directive; never errors | Implemented | `DiagnosticEngine.cpp`, `Provenance.cpp`, `NveSecurityWarning.*`, 9 operation advisory fixtures, JSON fixture |
| Structured diagnostics/reports (not color-only), JSON fields stable, no auto-edit/enable | Implemented | `DiagnosticRenderer.cpp`, `nve_advisory_json_fields`, unit rendering/JSON tests |
| Fixed runtime rejection `NRQ_NVE: Operation rejected.` with no leak/continuation, app alive, no budget/metadata | Implemented | `nve_runtime_reject_fail`, `nve_runtime_reject_standalone_fail`, `nve_runtime_reject_event_exact`, `nve_runtime_standalone_reject_pass`, unit test |
| Runtime guards only explicitly requested; static proof zero-cost; ordinary code no NVE runtime tax | Implemented/measured | Benchmark three configs, `nve_policy_ordinary_no_guards`, `nve_advisory_no_warnings` |
| NCA/Altair advisory integration foundation/contracts; no false verification claims | Documented contract | `docs/nca/INTEGRATION.md`, `docs/altair/INTEGRATION.md` |
| Benchmarks compile-time/runtime separated; honest unmeasured rows | Complete | Harness, README, three result JSONs, this report |
| Docs updated and version bumped only after qualification | Implemented | NVE docs, `cli.md`, `warnings.md`, roadmap, release log, `CMakeLists.txt`, this report |
| Validation on Windows x64 RelWithDebInfo and Release; limitations disclosed | Complete | Section 6/8 results, limitations section |

## 12. Final Verdict

`1.193-beta` implements the opt-in NVE policy, advisory security warning system with the exact AI-agent directive, fixed no-leak runtime rejection event, deserialization sink-context completion, NCA/Altair integration contracts, benchmark harness/measurements and required documentation on the `daa69aab` baseline. Windows x64 RelWithDebInfo and Release qualification succeeded; unmeasured platforms/rows (Linux, Debug, NCA overhead) and coverage gaps are explicitly disclosed and are not claimed complete.
