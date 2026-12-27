# Nirqoba 1.197-beta — NVE Phase 8.2: Secret Handling & Sensitive Memory

## 1. Phase Overview, Commits and Changed Files

- **Milestone:** NVE Phase 8.2 — Secret Handling & Sensitive Memory.
- **Starting baseline:** `ce1513f3` (`1.195-beta`).
- **Branch:** `main`.
- **Version bump commit:** `aa1e69c4` (`chore: bump version label to 1.197-beta`), performed only after implementation and Windows x64 qualification passed.
- **Ending commit:** this report commit, the 50th commit after `ce1513f3` (parent `e08a2e67`, the `1.197-beta` version-log commit).
- **Exact commit count since `ce1513f3`:** 50 conventional commits (no AI attribution or `Co-authored-by` trailers).
- **Changed files since `ce1513f3`:** 89 files (including this report): 23 non-fixture files before this report, 65 fixture files in 32 `nve_secret_*` directories, and this report.

Non-fixture changed files:

- `CMakeLists.txt` (version label `1.195-beta` -> `1.197-beta`; numeric project version remains `0.431.0`)
- `lib/std/secret.nrqba` (new opt-in secret API)
- `compiler/include/nirqoba/Diagnostics/Diagnostic.h`
- `compiler/lib/Diagnostics/DiagnosticEngine.cpp`
- `compiler/include/nirqoba/NVE/Provenance.h`
- `compiler/lib/NVE/Provenance.cpp`
- `benchmarks/nve/run_secret_benchmark.py` (new harness)
- `benchmarks/nve/results-secret-1.197-beta.json` (final measured record)
- `benchmarks/nve/README.md`
- `docs/nve/SECRET_HANDLING_DESIGN.md` (new Phase 0 design record)
- `docs/nve/SEMANTICS.md`
- `docs/nve/ARCHITECTURE.md`
- `docs/nve/THREAT_MODEL.md`
- `docs/nve/IMPLEMENTATION_STATUS.md`
- `docs/nve/VERIFICATION_MATRIX.md`
- `docs/nve/OPT_IN_POLICY.md`
- `docs/nve/MEMORY_SAFETY_INTEGRATION.md`
- `docs/nve/WARNING_SUPPRESSION.md`
- `docs/stdlib/warnings.md`
- `docs/nca/INTEGRATION.md`
- `docs/altair/INTEGRATION.md`
- `docs/releases/VERSION_LOG_v2.md`
- `project_context/NVE_ROADMAP_REVISED.md`
- `reports/nve-1.197-beta.md` (this report)

Fixture files: each of the 32 directories contains `main.nrqba` and `expect.json`, and `positive/nve_secret_cross_module_advisory` also contains `helpertoken.nrqba` (65 files total):

- Positive (27): `nve_secret_aggregate_container_advisory`, `nve_secret_alias_advisory`, `nve_secret_branch_loop_advisory`, `nve_secret_classify_advisory`, `nve_secret_closure_advisory`, `nve_secret_cross_module_advisory`, `nve_secret_declassify_redact_safe`, `nve_secret_early_return_cleanup`, `nve_secret_env_get_advisory`, `nve_secret_ffi_advisory`, `nve_secret_file_write_advisory`, `nve_secret_hash_preserves_advisory`, `nve_secret_http_headers_field_advisory`, `nve_secret_http_mutation_advisory`, `nve_secret_ignore_warnings_check`, `nve_secret_ignore_warnings_json`, `nve_secret_lifecycle_zeroize`, `nve_secret_nested_aggregate_advisory`, `nve_secret_network_advisory`, `nve_secret_process_env_advisory`, `nve_secret_process_stdin_timeout_advisory`, `nve_secret_prop_function_advisory`, `nve_secret_runtime_reject_exact`, `nve_secret_sanitize_preserves_advisory`, `nve_secret_serialization_advisory`, `nve_secret_tls_write_advisory`, `nve_secret_zeroize_dce`.
- Negative (5): `nve_secret_enforce_rejects`, `nve_secret_ignore_warnings_enforce`, `nve_secret_nested_require_public_failure`, `nve_secret_require_public_failure`, `nve_secret_require_public_ignore_warnings`.

## 2. Semantics and Opt-In API

The opt-in surface is the standard-library module `lib/std/secret.nrqba`, imported as `import secret;`. There is no secret keyword and no `unchecked` scope. User declarations with the same names remain ordinary functions analyzed from their own bodies.

| API | Runtime behavior | Compile-time effect |
|---|---|---|
| `secret.classify<T>(value)` | identity | Sets `Origin::Secret`, marks the value sensitive, installs an unsatisfiable `Context::SecretDisclosure` requirement, recursively deep-marks reachable fields/elements, and removes constant-origin trust |
| `secret.declassify<T>(value)` | identity | Explicit controlled disclosure decision: clears only the secret origin/requirement; independent untrusted-input origins and context requirements remain |
| `secret.require_public<T>(value)` | identity | Explicit guarantee that the value is public; if still secret-classified, reports `NRQ3062` independently of policy, warning filters and `--ignore-warnings` |
| `secret.redact(value)` | constructs `"[REDACTED]"` | Constant-origin non-secret string; preferred non-revealing output path |

Classification and propagation are implemented in the existing Phase 6 provenance engine rather than a parallel system. Deep marking is preserved through copies, assignments, function parameters/returns, aggregates and nested fields, arrays and lists/containers, aliases/pointer targets, closures, branches and loop fixed points, `string_builder`/JSON mutation, serialization, hashing, cross-module calls, summaries and FFI. Context sanitizers and ordinary transforms do not clear secret classification; only explicit `declassify` clears it. `redact` replaces a value with a constant. `require_public` is a guarantee check, not a sanitizer or policy override; independent SQL, filesystem, shell, network or other untrusted-input obligations remain in force.

**Explicit-secret scope.** `Context::SecretDisclosure` is checked only for values whose origin (including reachable nested fields or instantiated function/closure actuals) carries `Origin::Secret`, set by `secret.classify` or the secret-name `env.get` source. Ordinary untrusted input without `Origin::Secret` is not relabeled as a secret disclosure; it retains its operation-specific contexts and diagnostics (for example, untrusted input to `process.Command_new` remains the process-program advisory `NRQ4102` / `NRQ3060` path). This scoping was fixed and committed in `b2f74138` after an audit found that the new disclosure context could otherwise steal the existing process diagnostic, and the behavior is documented in `SEMANTICS.md`, `SECRET_HANDLING_DESIGN.md` and `ARCHITECTURE.md`.

## 3. Disclosure Boundaries, Policy and Trust Boundaries

Reviewed disclosure sinks carry `Context::SecretDisclosure` and include console/log output, filesystem/file writes, network/HTTP send and HTTP request body/header/query mutations, headers-field mutations into receivers, TLS writes, process program/argv/environment/stdin (including stdin timeout), terminal output and FFI/external calls. `env.get` is a secret source when the variable name contains `SECRET`, `TOKEN`, `PASSWORD`, `PASSWD`, `CREDENTIAL` or `PRIVATE`.

Policy behavior uses the existing strict precedence (CLI > root manifest `[nve] policy` > default):

- `advisory` (default): a confirmed explicit-secret disclosure emits High-severity `warning[NRQ4110]` in category `security`, with risk, recommendation, suggestion, limits disclosure and the exact AI-agent directive; compilation continues with no runtime guard, metadata or instrumentation.
- `enforce`: the same flow fails compilation with `error[NRQ3060]` and an explicit-disclosure hint.
- `secret.require_public` failure emits `NRQ3062` regardless of policy, warning filters and `--ignore-warnings`.

Trust boundaries and non-adversaries are recorded in `docs/nve/SECRET_HANDLING_DESIGN.md` and `docs/nve/THREAT_MODEL.md`: classification is compile-time and modeled, source/catalog behavior is explicit, unknown/unmodeled external code is conservative, and a malicious compiler/runtime/toolchain/OS/hardware or code that bypasses modeled APIs is out of scope. NCA and Altair receive documented integration contracts only; their implementations are separate repositories and are not claimed complete.

## 4. Sensitive Memory Lifecycle and Zeroization

Phase 8.2 reuses the existing HMMM/CDMM ownership model and memory API rather than adding a competing secret-storage type:

- `memory.secure_allocate<T>(bytes)` allocates an owned raw allocation and zero-initializes it through `nrq_memory_secure_allocate` (Windows `SecureZeroMemory`; Linux runtime volatile byte loop plus `seq_cst` fence).
- `memory.secure_zero(pointer, bytes)` clears through `nrq_memory_secure_zero`; release-before-deallocation uses the same primitive.
- `memory.secure_release(pointer)` validates ownership/tracked byte count, zeroes the tracked allocation, then deallocates; ordinary `memory.deallocate` is not converted to secure release.
- Early returns and deferred cleanup follow existing lexical cleanup semantics. `secret.classify` does not change ownership, move a value into secure storage, or automatically add cleanup to ordinary strings/collections. Programs needing erasure must use the secure allocation API and account for their own copies.

**Optimization evidence.** The zeroization runtime entry points are external calls with side effects. The permanent fixtures `nve_secret_lifecycle_zeroize`, `nve_secret_early_return_cleanup` and `nve_secret_zeroize_dce` compile with `-O2` and `-O2 --ipo=aggressive` and assert that optimized IR still contains `call void @nrq_memory_secure_zero` and `call void @nrq_memory_secure_release`, including when the zeroed buffer is not read again (dead-store elimination probe). The benchmark harness independently records call counts for `nrq_memory_secure_allocate`, `nrq_memory_secure_zero` and `nrq_memory_secure_release` and verified `zeroization_survives_ir: true` in both optimization modes. This is evidence for the documented calls and fixtures, not a theorem about every compiler transformation or every possible aliasing pattern.

**Explicit non-claims.** No universal secret erasure or complete leakage-prevention guarantee is made. Copies, aliases, registers, stack spills, allocator caches, temporary buffers, unmodeled external libraries, syscall/OS behavior and hardware can retain or observe secret bytes outside the designated region. Zeroization of a tracked allocation does not erase copies elsewhere. No encryption, constant-time execution, side-channel protection, enclaves or memory encryption is provided.

## 5. Advisory/Enforce, `--ignore-warnings` and Non-Leaking Rejection

- `--ignore-warnings` remains per-invocation presentation-only: it hides human Warning-severity stderr text including `NRQ4110` for that invocation only, while NVE analysis, warning recording/counts, JSON diagnostics (with `category`, `ai_agent_directive`, `limits`), `NRQ3060` under enforce, `NRQ3062` and runtime events remain unchanged. No source change, manifest key, alias, persistent setting or runtime change is added.
- The fixed runtime rejection event remains byte-for-byte `NRQ_NVE: Operation rejected.` followed by newline. Secret analysis adds no runtime metadata or guard path, and the event leaks no secret, address, location, diagnostic, operand or attacker-controlled text. `nve_secret_runtime_reject_exact` verifies this behavior alongside existing reject fixtures.
- Regression evidence for existing flows: the explicit-secret scoping fix preserved existing process advisories, and the full targeted suite includes all 32 `nve_secret_*` fixtures plus existing `nve_*`, `nve_policy_*`, `warning_*`, `ignore_warnings` and help fixtures.

## 6. Tests and Qualification

All qualification ran on Windows x64 (`x86_64-pc-windows-msvc`), single host. The implementation qualification ran before the string-only version label bump; after the bump both compilers were rebuilt and rechecked.

### 6.1 Unit tests

```text
build/msvc-dev/tests/nirqoba_unit_tests.exe
[==========] 1284 tests ran.
[  PASSED  ] 1284 tests.

build/msvc-release/tests/nirqoba_unit_tests.exe
[==========] 1284 tests ran.
[  PASSED  ] 1284 tests.
```

### 6.2 Integration and memory-model suites (RelWithDebInfo, pre-bump compiler implementation)

```text
python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --configuration RelWithDebInfo --skip-memory-model
Total: 1885 | Passed: 1883 | Failed: 0 | Skipped: 2
```

The two skips are the pre-existing PGO toolchain skips (`pgo/profile_consumption_branch` and `pgo/profile_consumption_loop`; no PGO profile runtime in the pinned toolchain).

```text
python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --configuration RelWithDebInfo --filter "memory_model"
Total: 167 | Passed: 167 | Failed: 0 | Skipped: 0
```

Targeted NVE/policy/warning suite on the pre-bump RelWithDebInfo compiler (includes all 32 `nve_secret_*` fixtures):

```text
python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --configuration RelWithDebInfo --skip-memory-model --filter "nve_|warning_|help_warnings"
Total: 338 | Passed: 338 | Failed: 0 | Skipped: 0
```

Release targeted suite before the bump:

```text
python tests/run_tests.py --compiler build/msvc-release/bin/nirqoba.exe --configuration Release --skip-memory-model --filter "nve_|warning_|ignore_warnings|help_warnings"
Total: 340 | Passed: 340 | Failed: 0 | Skipped: 0
```

### 6.3 Post-version-bump rechecks

```text
build/msvc-dev/bin/nirqoba.exe --version
Nirqoba version 1.197-beta

build/msvc-release/bin/nirqoba.exe --version
Nirqoba version 1.197-beta

python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --configuration RelWithDebInfo --skip-memory-model --filter "nve_|warning_|ignore_warnings|help_warnings"
Total: 340 | Passed: 340 | Failed: 0 | Skipped: 0

python tests/run_tests.py --compiler build/msvc-release/bin/nirqoba.exe --configuration Release --skip-memory-model --filter "nve_|warning_|ignore_warnings|help_warnings"
Total: 340 | Passed: 340 | Failed: 0 | Skipped: 0
```

### 6.4 Required test-area coverage

| Required area | Evidence |
|---|---|
| Classification | `nve_secret_classify_advisory`, `nve_secret_declassify_redact_safe`, `nve_secret_env_get_advisory` |
| Propagation | `nve_secret_prop_function_advisory`, `nve_secret_branch_loop_advisory`, `nve_secret_serialization_advisory`, `nve_secret_hash_preserves_advisory`, `nve_secret_sanitize_preserves_advisory`, `nve_secret_nested_aggregate_advisory` |
| Aggregates/containers | `nve_secret_aggregate_container_advisory`, `nve_secret_nested_aggregate_advisory` |
| Aliases | `nve_secret_alias_advisory` |
| Cross-module | `nve_secret_cross_module_advisory` (with `helpertoken.nrqba`) |
| FFI | `nve_secret_ffi_advisory` |
| Declassification | `nve_secret_declassify_redact_safe`, `negative/nve_secret_require_public_failure`, `negative/nve_secret_nested_require_public_failure` |
| Disclosure boundaries | `nve_secret_file_write_advisory`, `nve_secret_network_advisory`, `nve_secret_http_mutation_advisory`, `nve_secret_http_headers_field_advisory`, `nve_secret_tls_write_advisory`, `nve_secret_process_env_advisory`, `nve_secret_process_stdin_timeout_advisory`, `nve_secret_env_get_advisory`, `nve_secret_ffi_advisory` |
| Lifecycle | `nve_secret_lifecycle_zeroize`, `nve_secret_early_return_cleanup`, `nve_secret_zeroize_dce` |
| Zeroization and LTO/aggressive IPO | `nve_secret_zeroize_dce` and optimized IR assertions under `-O2` and `-O2 --ipo=aggressive`; benchmark `zeroization_survives_ir` |
| Cleanup paths | `nve_secret_early_return_cleanup` |
| Advisory vs enforce | `nve_secret_classify_advisory` (advisory), `negative/nve_secret_enforce_rejects`, `negative/nve_secret_ignore_warnings_enforce` |
| Explicit guarantees | `negative/nve_secret_require_public_failure`, `negative/nve_secret_nested_require_public_failure`, `negative/nve_secret_require_public_ignore_warnings` |
| `--ignore-warnings` | `nve_secret_ignore_warnings_check`, `nve_secret_ignore_warnings_json`, `negative/nve_secret_ignore_warnings_enforce`, `negative/nve_secret_require_public_ignore_warnings` |
| Runtime rejection no-leak | `nve_secret_runtime_reject_exact` |
| Existing regressions | Full integration 1883 passed / 0 failed / 2 PGO skips; 167/167 memory-model; 340/340 targeted on both configurations; explicit-secret scope fix `b2f74138` preserved existing process advisory behavior |

## 7. Benchmark Methodology and Results

The reproducible harness is `benchmarks/nve/run_secret_benchmark.py` (Python standard library only; Windows `GetProcessMemoryInfo` for peak working set). It compiles each generated workload deterministically with `-O2` and `-O2 --ipo=aggressive`; source SHA-256 digests, median/min/max, executable size, optimized-IR call counts, warning/error counts, peak working set and zeroization cost are recorded in `benchmarks/nve/results-secret-1.197-beta.json`. Compile workloads use 5 timed runs after 1 warmup; runtime workloads use 7 timed runs after 1 warmup (2,000,000 guard iterations or 200,000 allocation iterations). The saved run is a single-host Windows AMD64 RelWithDebInfo relative measurement, not a portable performance guarantee. NCA overhead is unmeasured because NCA is an external tool.

### 7.1 Compile-time workloads (median ms, `-O2` / `-O2 --ipo=aggressive`)

| Workload | Result |
|---|---|
| `ordinary_unannotated` | 156.7 / 158.4 ms; 137,216 B executable; 0 guards; 0 warnings |
| `advisory_secret_sensitive` | 156.1 / 154.6 ms; 145,408 B; 15 `NRQ4110` warnings, 0 errors; 0 guards; 0 secret runtime metadata bytes |
| `explicit_compile_analysis` | 167.5 / 173.5 ms; 146,432 B; 0 warnings/errors; 0 guards |
| `secret_enforce_rejected` | 38.5 / 37.9 ms; exit 1; `NRQ3060` present, no `NRQ4110` fallback; no executable produced |

Advisory secret-sensitive compilation emitted warnings for the 15 classified flows with zero errors and no runtime instrumentation; the executable-size difference is due to the `secret` module and string/print support in the workload, not secret runtime instrumentation. Enforce rejected the same advisory source fail-closed without producing a binary.

### 7.2 Runtime and zeroization workloads (median ns per iteration, `-O2` / `-O2 --ipo=aggressive`)

| Workload | Result |
|---|---|
| `statically_proven_guard` | 100.3 / 100.5 ns; 0 guard calls; 0 runtime-enforced obligations; includes classified string work in the workload |
| `runtime_enforced_guard` | 25.3 / 25.5 ns; 1 guard call; 1 runtime-enforced obligation (Phase 8.1 control; different payload, not a direct overhead ratio) |
| `ordinary_alloc_release` | 85.9 / 88.1 ns; `memory.allocate`/`deallocate` |
| `sensitive_alloc_cleanup` | 234.2 / 251.5 ns; `secure_allocate` + `secure_release`; 1 secure allocate and 1 secure release call in IR |
| `zeroization` | 277.2 / 242.4 ns; `secure_allocate` + explicit `secure_zero` + `secure_release`; calls retained in IR in both modes |

Zeroization cost deltas versus ordinary allocation/release were +148.3 / +163.5 ns for sensitive allocation/release (automatic zeroization on release), with an additional explicit zeroization pass delta of +43.0 / -9.2 ns; the explicit-pass timing difference is noisy on this single host, so optimized IR retention (`zeroization_survives_ir: true`) and the fixture assertions, not the noisy timing delta, are the evidence that zeroization calls survive optimization. No zero-cost or universal-zeroization claim is made.

## 8. Limitations and Non-Claims

- Secret handling is compile-time modeled provenance plus the existing sensitive-memory API. It is not encryption, constant-time behavior, side-channel protection, hardware protection or a universal erasure/leakage-prevention guarantee.
- Copies, aliases, registers, stack spills, allocator caches, temporaries, unmodeled external libraries, syscall/OS behavior and hardware outside the designated secure region cannot be universally controlled or erased.
- Detection is modeled and name-based where applicable: `env.get` secret detection examines variable names; values from other sources are not automatically recognized; unmodeled native/indirect/external internals cannot be inspected; arbitrary loops, allocations, concurrency and dynamic libraries are not fully modeled.
- Classification does not change ownership or automatically inject cleanup; only explicit secure allocation/zeroization provides tracked clearing, and early-return tests cover the documented ownership paths rather than every copy/allocation strategy.
- Disclosure checks are scoped to explicit `Origin::Secret`; ordinary untrusted flows keep operation-specific advisories and are not relabeled as secret disclosures.
- Capabilities and resource guarantees (Phases 8.3/8.4) remain future opt-in work. NCA and Altair integration is contract-only; external tool implementations are not claimed complete.
- Benchmark results cover only the measured single-host Windows AMD64 RelWithDebInfo configurations and workloads; they are not universal overhead, zeroization-cost or cross-platform claims. The statically proven and runtime-enforced guard workloads have different payloads and are not a direct ratio.
- A clean advisory build is not a safety certificate, and enforce-mode success is not proof of whole-program security.

## 9. Platform Validation

- Windows x64 MSVC (`x86_64-pc-windows-msvc`) is the only qualified platform; RelWithDebInfo and Release compilers were built and tested as recorded above. Both rebuilt compilers report `Nirqoba version 1.197-beta`.
- Native Linux validation is deferred in `TODO_FOR_LINUX.md` (no Linux host or WSL distribution available); the Linux secure-zero implementation is present in the runtime but not executed or qualified here. No Linux result is claimed.
- Debug configuration is unsupported by design because the pinned MLIR SDK is a Release build with the dynamic Release CRT; `scripts/build.ps1` accepts only `Release` and `RelWithDebInfo`. macOS and other architectures are out of scope / not validated.

## 10. Repository Hygiene and Final Status

- No push, tag, publish or release action was performed.
- The pre-existing `stash@{0}` (`WIP on main: 2eae453 chore: release 0.633-beta at the end of Phase Chi`) was preserved untouched.
- Pre-existing dirty and untracked user files were preserved; intended documentation changes in `docs/nve/IMPLEMENTATION_STATUS.md` were staged via a blob that excluded the pre-existing user path edit, leaving that user edit unstaged after the commit. Pre-existing user diffs remain in the working tree (including `docs/compiler/cli.md`, deleted/moved root docs, unrelated benchmark/docs/fixture changes and untracked files).
- `NIRQOBA_VERSION_LABEL` in `CMakeLists.txt` is `1.197-beta`; numeric project version remains `0.431.0`. Both `build/msvc-dev/bin/nirqoba.exe` and `build/msvc-release/bin/nirqoba.exe` report `Nirqoba version 1.197-beta`.
- Final working tree after this report commit contains only the preserved pre-existing user changes; no milestone changes remain unstaged or untracked.

## 11. Acceptance Criteria and Verdict

- Opt-in secret API, classification, propagation, disclosure boundaries, explicit guarantees, policy precedence, presentation-only `--ignore-warnings`, fixed non-leaking runtime rejection, lifecycle cleanup and optimization-resistant zeroization are implemented and documented. **Pass.**
- Required test areas pass on Windows x64: unit 1284/1284 on both configurations; full integration 1883/1885 with 0 failures and 2 pre-existing PGO skips; memory-model 167/167; targeted 340/340 on both configurations post-bump; all 32 `nve_secret_*` fixtures pass. **Pass.**
- Benchmarks separate compile-time, runtime and zeroization workloads under `-O2` and `-O2 --ipo=aggressive`, record IR evidence and limitations, and make no universal performance or erasure claim. **Pass.**
- Required documentation and roadmap updates are committed; only genuinely qualified Windows x64 scope is marked qualified, with Linux deferred, Debug unsupported, and capabilities/resources left future. **Pass.**
- Version label is `1.197-beta` only after implementation and qualification; repository hygiene preserves pre-existing user changes and `stash@{0}`, with no push/tag/publish/release. **Pass.**

**Final verdict:** NVE Phase 8.2 secret handling and sensitive-memory qualification is complete for the documented Windows x64 scope, with the stated modeled-analysis and non-erasure limitations preserved explicitly.
