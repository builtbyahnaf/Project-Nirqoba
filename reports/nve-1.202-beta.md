# Nirqoba 1.202-beta — NVE Phase 8.3: Capability Security & Effect Verification

## 1. Phase Overview, Commits and Changed Files

- **Milestone:** NVE Phase 8.3 — Capability Security & Effect Verification.
- **Starting baseline:** `5c3c2294` (`1.197-beta`).
- **Branch:** `main`.
- **Phase 0 design:** committed at `9c826826` (`docs(nve): add 1.202-beta capability security design`), file `docs/nve/CAPABILITY_SECURITY_DESIGN.md`; authoritative for implementation.
- **Version bump commit:** `cd42f866` (`chore: bump version label to 1.202-beta`), performed only after implementation and Windows x64 qualification passed.
- **Version log commit:** `eefee5c3` (`docs(release): add 1.202-beta version log entry`).
- **Ending commit:** this report commit, the 55th commit after `5c3c2294` (parent `eefee5c3`).
- **Exact commit count since `5c3c2294`:** 55 conventional commits with no AI attribution or `Co-authored-by` trailers: 1 design, 7 implementation/unit-test commits, 37 fixture commits, 7 NVE documentation commits, 1 version bump, 1 version log entry and this report.
- **Changed files since `5c3c2294`:** 102 files (including this report): 24 non-fixture files and 78 fixture files in 37 `nve_capability_*` directories (11 positive, 26 negative).

Non-fixture changed files (24):

- `CMakeLists.txt` (version label `1.197-beta` -> `1.202-beta`; numeric project version remains `0.431.0`)
- `lib/std/capability.nrqba` (new compile-time capability token API)
- `compiler/include/nirqoba/Diagnostics/Diagnostic.h`
- `compiler/lib/Diagnostics/DiagnosticEngine.cpp`
- `compiler/include/nirqoba/Frontend/Ast.h`
- `compiler/include/nirqoba/Frontend/Parser.h`
- `compiler/lib/Frontend/Parser.cpp`
- `compiler/include/nirqoba/NVE/Provenance.h`
- `compiler/lib/NVE/Provenance.cpp`
- `compiler/include/nirqoba/Sema/TypeChecker.h`
- `compiler/lib/Sema/TypeChecker.cpp`
- `compiler/lib/Sema/GenericInstantiation.cpp`
- `tests/CMakeLists.txt`
- `tests/unit/nve_capability_test.cpp` (new)
- `docs/nve/CAPABILITY_SECURITY_DESIGN.md` (new Phase 0 design record)
- `docs/nve/SEMANTICS.md`
- `docs/nve/ARCHITECTURE.md`
- `docs/nve/THREAT_MODEL.md`
- `docs/nve/MEMORY_SAFETY_INTEGRATION.md`
- `docs/nve/IMPLEMENTATION_STATUS.md`
- `docs/nve/VERIFICATION_MATRIX.md`
- `project_context/NVE_ROADMAP_REVISED.md`
- `docs/releases/VERSION_LOG_v2.md`
- `reports/nve-1.202-beta.md` (this report)

Fixture files (78): each of the 37 directories contains `expect.json` and its Nirqoba source (`main.nrqba`, or `src/main.nrqba` for the three project-based manifest policy fixtures); `positive/nve_capability_cross_module` also contains `helper.nrqba`, and the three project-based fixtures contain `Nirqoba.toml` (37 `expect.json` + 37 `main.nrqba` + 3 `Nirqoba.toml` + 1 `helper.nrqba` = 78).

- Positive (11): `nve_capability_authorized_catalog`, `nve_capability_cross_module`, `nve_capability_delegation_chain`, `nve_capability_generic_propagation`, `nve_capability_main_exemption`, `nve_capability_manifest_cli_advisory`, `nve_capability_manifest_enforce`, `nve_capability_no_runtime_guard`, `nve_capability_ordinary_zero_tax`, `nve_capability_runtime_allow`, `nve_capability_token_flow`.
- Negative (26): `nve_capability_advisory`, `nve_capability_attenuation_escalation`, `nve_capability_closure_requiring_body`, `nve_capability_computed_name`, `nve_capability_conditional_join`, `nve_capability_declassify_denied`, `nve_capability_ffi_missing`, `nve_capability_generic_missing_requires`, `nve_capability_ignore_warnings_enforce`, `nve_capability_indirect_unresolved`, `nve_capability_manifest_cli_enforce`, `nve_capability_missing_ceiling`, `nve_capability_missing_requires`, `nve_capability_no_ceiling`, `nve_capability_non_token_use`, `nve_capability_requires_outside_ceiling`, `nve_capability_revoked_use`, `nve_capability_runtime_deny_optimized`, `nve_capability_smuggle_capture`, `nve_capability_smuggle_container`, `nve_capability_smuggle_overwrite`, `nve_capability_smuggle_return`, `nve_capability_smuggle_struct`, `nve_capability_transitive_missing`, `nve_capability_unannotated_caller`, `nve_capability_unknown_token`.

## 2. Capability Model, Syntax and Provenance Semantics

Capabilities are a second dimension of the existing Phase 6 provenance engine, not a parallel analysis and not a new language keyword. Ordinary code compiles without annotations, capability-specific IR, metadata, guards or runtime overhead.

**Opt-in activation.** The pass is skipped entirely unless at least one non-library program has a `@capability(...)` module ceiling, a `@requires(...)` annotation, or calls the `capability.*` token API. When active, the rules apply to every non-library function in every program; an unannotated module has an empty ceiling and an unannotated function has empty requirements. `main` and generated closure/thunk entries whose enclosing function is exempt are entry points.

**Declaration syntax.** `@capability("name", ...)` placed before `module`, the imports or the first declaration sets the module authority ceiling; `@requires("name", ...)` placed before a top-level function or class/`impl`/interface/trait method sets that function's requirement. Arguments must be string literals; names are deduplicated; malformed, empty or non-string arguments are diagnosed, and `@requires` on a non-function is a parse error. `@cfg(capability(...))` / `NRQ3047` are unchanged.

**Authorization rules.** For a non-entry function `f` in module `m`, `R(f) ⊆ C(m)`: every declared requirement must be within the module ceiling. A catalog operation or a call to a function `g` whose summary requires capability `c` requires `c ∈ C(m)` and, for non-entry functions, `c ∈ R(f)`. `capability.acquire("c")` requires `c`; `capability.use(token, "c")` requires the token's static authority to include `c` and not be unknown. Attenuation and revocation never add authority. External C ABI calls require `ffi.call`; unresolved indirect calls require `call.unknown`; resolved closure/function-reference indirect calls use the target summary, and resolved library indirect targets are checked against their contract capabilities.

**Reviewed catalog.** The C++ catalog table maps normalized operation/contract names to capabilities: `fs.read`, `fs.write`, `net.connect`, `net.listen`, `process.exec`, `env.read`, `env.write`, `db.access`, `secret.declassify`, `dynamic.code` and `ffi.call`.

**Token API (`lib/std/capability.nrqba`).** `Capability` is an opaque struct with an `int tag`; `capability.acquire(string) -> Capability`, `capability.use(Capability, string) -> bool` (returns constant true), `capability.attenuate(Capability, string) -> Capability` and `capability.revoke(Capability) -> Capability` (identity bodies) are compile-time-modeled operations with trivial runtime representations. No hidden capability runtime or sandbox is added.

**Provenance representation and propagation.** `Provenance` gains `bool capability_token`, `bool capability_unknown`, `uint64_t capability_param_deps` and `vector<string> capabilities`. With `capability_param_deps == 0`, `capabilities` is the exact sorted-unique guaranteed set; with parameter dependencies, a non-empty `capabilities` set is a filter intersected with actuals, an empty set inherits the actual's full authority, and an empty intersection yields exact revocation (no dependencies, no capabilities). `join_provenance` intersects token capability sets, unions parameter dependencies, and marks a token-plus-non-token or unknown join as token+unknown. `instantiate_provenance` resolves parameter-dependent token authority from actuals (non-token or unknown actual -> unknown). `Capability`-typed parameters and closure capture parameters are marked as parameter-dependent tokens. Attenuating a parameter token narrows its filter; revoking clears authority and dependencies while keeping token status.

Authority propagates through assignments, function parameters and returns, fields, aggregates, containers/elements, aliases, closures and captures, generic instantiation, summaries and cross-module calls. Aggregates mark token status if any part is a token; aggregate-level guaranteed capabilities are the intersection across token parts only (non-token parts are ignored); parameter dependencies are unioned and any unknown token part makes the aggregate unknown. Per-field extraction reads the exact field authority, while dynamic `elem:*` joins use `join_provenance` intersection. Confirmations are additive and never weaken existing provenance, secret, memory or `verify` behavior. Catalog operation names are normalized via `normalize_symbol_suffix`; diagnostic function names strip generic mangling and module prefixes while preserving `__nrq_*`; findings are deduplicated by ceiling, requirement, declaration, use, parameter-token, acquire, use and attenuate keys.

**Explicit runtime verification.** `verify runtime { assert capability(...); }` is unchanged: it lowers through the existing `nrq_nve_guard` ABI and the fail-closed `NIRQOBA_NVE_CAPABILITIES` environment allow-list. Compile-time capability checks emit no guard, IR or metadata. The guard ABI, environment allow-list and manifest V5 format are unchanged, and `-O2 --ipo=aggressive` allow/deny fixtures confirm explicit runtime guards survive optimization.

## 3. Policy, Diagnostics and Trust Boundaries

- **Precedence:** CLI `--nve-policy` > root manifest `[nve] policy` > default `advisory`, unchanged from Phase 6/8.1/8.2.
- **Advisory (default):** a confirmed capability finding emits High-severity `NRQ4111` in category `security`, with the existing risk/recommendation/suggestion/limits fields and AI-agent directive; compilation continues with no runtime guard, metadata or instrumentation.
- **Enforce:** the same flow fails compilation with `error[NRQ3063]`. `--ignore-warnings` remains per-invocation presentation-only: it hides human Warning-severity stderr text, while NVE analysis, warning recording/counts, JSON diagnostics, `NRQ3063` under enforce and runtime behavior are unchanged.
- **Diagnostics content:** findings identify the operation/function, capability and source location; they do not leak runtime values or secrets. Existing diagnostic codes and non-capability flow behavior are unchanged.
- **Conservative unknown authority:** external C ABI calls require `ffi.call`; unresolved indirect calls require `call.unknown`; a token whose authority depends on unknown or non-token actuals becomes unknown and cannot be used as authority. Shipped standard-library functions outside the reviewed catalog are assumed pure; custom/unmodeled external code is not inspected.
- **Threat boundary:** the model covers compile-time declaration and data-flow checking of modeled operations and annotations. A malicious compiler, runtime, toolchain, OS or hardware, or code that bypasses modeled APIs, is out of scope. NCA and Altair receive documented integration contracts only; their implementations are separate repositories and are not claimed complete.

## 4. Tests and Qualification

All qualification ran on Windows x64 (`x86_64-pc-windows-msvc`), single host. Implementation qualification ran before the string-only version-label bump; after the bump both compilers were rebuilt and rechecked.

### 4.1 Unit tests

```text
build/msvc-dev/tests/nirqoba_unit_tests.exe        (RelWithDebInfo, pre-bump)
[==========] 1290 tests ran.
[  PASSED  ] 1290 tests.

build/msvc-release/tests/nirqoba_unit_tests.exe    (Release, pre-bump)
[==========] 1290 tests ran.
[  PASSED  ] 1290 tests.
```

The 1290 total includes 6 new `NveCapability` unit tests covering annotation parsing and diagnostics, token/authority propagation, attenuation/revocation, and advisory/enforce behavior.

### 4.2 Integration and memory-model suites (pre-bump compiler implementation)

```text
python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --configuration RelWithDebInfo --skip-memory-model
Total: 1922 | Passed: 1920 | Failed: 0 | Skipped: 2

python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --configuration RelWithDebInfo --skip-memory-model --filter nve_
Total: 353 | Passed: 353 | Failed: 0 | Skipped: 0

python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --configuration RelWithDebInfo --filter memory_model
Total: 167 | Passed: 167 | Failed: 0 | Skipped: 0

python tests/run_tests.py --compiler build/msvc-release/bin/nirqoba.exe --configuration Release
Total: 2089 | Passed: 2087 | Failed: 0 | Skipped: 2

python tests/run_tests.py --compiler build/msvc-release/bin/nirqoba.exe --configuration Release --skip-memory-model --filter nve_
Total: 353 | Passed: 353 | Failed: 0 | Skipped: 0
```

The two skips in each full run are the pre-existing PGO toolchain skips (`pgo/profile_consumption_branch` and `pgo/profile_consumption_loop`; the pinned toolchain has no PGO profile runtime). The Release full run includes the 167 `memory_model/` fixtures (2089 total = 1922 + 167), all passing.

### 4.3 Post-version-bump rechecks

```text
build/msvc-dev/bin/nirqoba.exe --version
Nirqoba version 1.202-beta

build/msvc-release/bin/nirqoba.exe --version
Nirqoba version 1.202-beta

python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --configuration RelWithDebInfo --skip-memory-model --filter nve_capability_
Total: 37 | Passed: 37 | Failed: 0 | Skipped: 0

python tests/run_tests.py --compiler build/msvc-release/bin/nirqoba.exe --configuration Release --skip-memory-model --filter nve_capability_
Total: 37 | Passed: 37 | Failed: 0 | Skipped: 0
```

Both rebuilt compilers passed the configure-time runtime-parity check (466 invariant checks present in both configurations).

### 4.4 Required test-area coverage

| Required area | Evidence |
|---|---|
| Authorized catalog use | `positive/nve_capability_authorized_catalog` |
| Missing module ceiling / requirement | `negative/nve_capability_missing_ceiling`, `negative/nve_capability_missing_requires`, `negative/nve_capability_no_ceiling`, `negative/nve_capability_requires_outside_ceiling`, `negative/nve_capability_unannotated_caller`, `negative/nve_capability_transitive_missing` |
| Function delegation and cross-module calls | `positive/nve_capability_delegation_chain`, `positive/nve_capability_cross_module` (with `helper.nrqba`) |
| Token flow, parameters, returns and aliases | `positive/nve_capability_token_flow`, `negative/nve_capability_non_token_use`, `negative/nve_capability_unknown_token` |
| Aggregates, containers, fields and overwrites | `negative/nve_capability_smuggle_struct`, `negative/nve_capability_smuggle_container`, `negative/nve_capability_smuggle_overwrite` |
| Return-value smuggling | `negative/nve_capability_smuggle_return` |
| Closures and captures | `positive/nve_capability_generic_propagation`, `negative/nve_capability_closure_requiring_body`, `negative/nve_capability_smuggle_capture` |
| Generics | `positive/nve_capability_generic_propagation`, `negative/nve_capability_generic_missing_requires` |
| Conditional joins | `negative/nve_capability_conditional_join` |
| Attenuation and revocation never add authority | `negative/nve_capability_attenuation_escalation`, `negative/nve_capability_revoked_use` |
| Dynamic/computed names rejected | `negative/nve_capability_computed_name` |
| Unknown external authority (FFI, unresolved indirect) | `negative/nve_capability_ffi_missing`, `negative/nve_capability_indirect_unresolved` |
| Secret integration (no duplicate system) | `negative/nve_capability_declassify_denied` |
| Entry exemption | `positive/nve_capability_main_exemption` |
| Advisory vs enforce and policy precedence | `negative/nve_capability_advisory`, `positive/nve_capability_manifest_enforce`, `positive/nve_capability_manifest_cli_advisory`, `negative/nve_capability_manifest_cli_enforce` |
| `--ignore-warnings` presentation-only | `negative/nve_capability_ignore_warnings_enforce` |
| Explicit runtime enforcement surviving optimization/LTO | `positive/nve_capability_runtime_allow`, `negative/nve_capability_runtime_deny_optimized` |
| Zero runtime tax on ordinary/compile-time-only code | `positive/nve_capability_ordinary_zero_tax`, `positive/nve_capability_no_runtime_guard` |
| Existing regressions | Full integration 1920/1922 (0 failed, 2 PGO skips) on RelWithDebInfo and 2087/2089 (0 failed, 2 PGO skips) on Release; `nve_` 353/353 on both; `memory_model/` 167/167 |

## 5. Performance Evidence and Zero-Unrequested-Tax Design

No capability-specific benchmark was added. The pass is compile-time-only and opt-in, with no code generation, IR, metadata or runtime guard for compile-time capability checks; therefore there is no runtime path to benchmark and no observed material runtime cost change. Zero-`nrq_nve`-IR and zero-capability-diagnostic behavior for ordinary code is fixture-verified by `positive/nve_capability_ordinary_zero_tax` and `positive/nve_capability_no_runtime_guard`, including under optimization. Existing Phase 8.1/8.2 benchmark results are unchanged by this milestone and are not rerun or reinterpreted here; no single-host compile-time delta or cross-platform performance claim is made.

## 6. Limitations and Non-Claims

- Capability security is a compile-time declaration and data-flow model for modeled standard-library operations and explicit annotations. It is not an OS sandbox, runtime taint tracker, unforgeable-token or capability-at-hardware system, or a security proof; it does not claim universal security or complete attack prevention.
- `Capability` tokens have a trivial runtime representation (`int tag`) and identity/constant bodies; copying a token copies authority in the model. Attenuation and revocation are static model operations, not runtime token revocation, and no unforgeable or non-copyable runtime token is provided.
- Shipped standard-library functions outside the reviewed catalog are assumed pure by trust in the shipped standard library. Custom FFI is covered only as `ffi.call`; unresolved indirect calls require `call.unknown`, and unmodeled external/native internals cannot be inspected.
- Ceilings and requirements are declaration-level: there is no per-call-site narrowing beyond token attenuation/revocation, no global permission registry, no deploy-time revocation registry and no cross-process delegation.
- Runtime enforcement remains limited to explicit `verify` clauses and the existing fail-closed environment allow-list; `verify hybrid` capability predicates keep the existing conservative dynamic treatment. A clean advisory build is not a safety certificate, and enforce-mode success is not proof of whole-program security.
- Unknown or non-token authorities are handled conservatively (unknown authority cannot authorize a use), but code that bypasses the modeled APIs or the compiler/toolchain/runtime/OS/hardware is outside the threat model documented in `docs/nve/THREAT_MODEL.md` and `docs/nve/CAPABILITY_SECURITY_DESIGN.md`.
- Resource guarantees (Phase 8.4: `budget`/`deadline`/`tmr<T>`, full resource lifetime accounting) remain future opt-in work. NCA and Altair integration remains contract-only and external implementations are not claimed complete.
- Debug is unsupported by design due to the pinned Release-CRT MLIR SDK. Native Linux qualification is deferred in `TODO_FOR_LINUX.md`; only Windows x64 is validated for `1.202-beta`.

## 7. Platform Validation

- Windows x64 MSVC (`x86_64-pc-windows-msvc`) is the only qualified platform; RelWithDebInfo and Release compilers were built and tested as recorded above. Both rebuilt compilers report `Nirqoba version 1.202-beta`.
- Native Linux validation is deferred in `TODO_FOR_LINUX.md` (no Linux host or WSL distribution available); no Linux result is claimed.
- Debug configuration is unsupported by design; `scripts/build.ps1` accepts only `Release` and `RelWithDebInfo`. macOS and other architectures are out of scope and not validated.
- The full suites' only two skips are pre-existing PGO toolchain skips in both configurations (missing `clang_rt.profile-x86_64.lib`).

## 8. Repository Hygiene and Final Status

- No push, tag, publish or release action was performed.
- The pre-existing `stash@{0}` (`WIP on main: 2eae453 chore: release 0.633-beta at the end of Phase Chi`) was preserved untouched.
- Pre-existing dirty and untracked user files were preserved and not staged or committed. They include `README.md`, `tests/integration/positive/struct_locals/main.nrqba`, `tests/readiness/programs/sorting.nrqba`, `docs/TODO.md`, `docs/compiler/cli.md`, moved/deleted root documentation and untracked documentation under `docs/` and `project_context/`.
- `NIRQOBA_VERSION_LABEL` in `CMakeLists.txt` is `1.202-beta`; numeric project version remains `0.431.0`. Both `build/msvc-dev/bin/nirqoba.exe` and `build/msvc-release/bin/nirqoba.exe` report `Nirqoba version 1.202-beta`.
- After this report commit, the working tree contains only the preserved pre-existing user changes; no milestone changes remain unstaged or untracked.

## 9. Acceptance Criteria and Verdict

- Complete capability model with explicit representation/declaration/acquisition/use, least-privilege ceilings/requirements, token API, propagation through functions, parameters, returns, aggregates, containers, aliases, closures, generics, summaries and cross-module calls, reviewed catalog, FFI/indirect-call conservatism, and additive diagnostics is implemented and documented. **Pass.**
- Static verification is correct for the modeled rules: unauthorized modeled operations fail closed under explicit enforce and warn under default advisory; unknown external authority is conservative; attenuation/revocation never add authority. **Pass.**
- Static compile-time proofs emit no guard/IR/metadata; explicit runtime `verify runtime { assert capability(...); }` guarantees survive optimization/LTO through the unchanged guard ABI and allow-list; no capability-specific runtime tax is imposed on ordinary code. **Pass.**
- Existing secret, memory-model, provenance, policy, ABI and diagnostic behavior is preserved, including CLI > manifest > default precedence and presentation-only `--ignore-warnings`. **Pass.**
- Qualification evidence on Windows x64: 1290/1290 unit tests on both configurations; full integration 1920/1922 RelWithDebInfo and 2087/2089 Release with 0 failures and 2 pre-existing PGO skips; `nve_` 353/353 on both; `memory_model/` 167/167; 37/37 capability fixtures post-bump on both rebuilt compilers. **Pass.**
- Documentation and roadmap accurately record implemented guarantees, non-claims and deferred work; no universal-security, sandbox or complete-attack-prevention claim is made. **Pass.**
- Version label is `1.202-beta` only after implementation and qualification; repository hygiene preserves pre-existing user changes and `stash@{0}`, with no push/tag/publish/release. **Pass.**

**Final verdict:** NVE Phase 8.3 capability security and effect verification qualification is complete for the documented Windows x64 scope, with the stated compile-time-model, trust-catalog, token-representation and platform limitations preserved explicitly.
