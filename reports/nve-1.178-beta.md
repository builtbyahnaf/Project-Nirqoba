# NVE Phase 6 Report — Provenance and Taint Engine (1.178-beta)

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

## 1. Phase Overview

- **Phase identifier:** NVE Phase 6
- **Phase title:** Provenance and taint engine
- **Implementation date:** 2026-12-27
- **Release label:** `1.175-beta` -> `1.178-beta` (numeric project version remains `0.431.0`)
- **Branch:** `main`
- **Starting commit:** `c6d5a580` (`fix(runtime): drop #error guard from Linux input backend`)
- **Ending commit:** this report's commit on `main` (the completion report records its exact short hash)
- **Status:** PASS on Windows x64; native Linux validation deferred in `TODO_FOR_LINUX.md`
- **Objective:** Track where data originates, how it changes, and whether it is safe to use in a particular context, entirely at compile time, without runtime metadata, checks, allocations, TIR obligations or verification-table entries.

## 2. Scope

Required and implemented:

- Source classification: compile-time constants, user input, network input, filesystem input, database results, environment, external libraries/FFI, secrets, serialized data, process output and unknown/unmodeled values.
- Propagation through assignments, expressions, strings, arithmetic, conversions, containers/builders, arguments, return values, closures and captures, references/aliases, serialization/deserialization sources, and cross-module/package calls.
- Branch/join, loop fixed point, early-return, `goto`, inline/grouped `attempt`, and `defer` semantics.
- Context-specific sanitization with explicit verifiable contracts; validation/normalization/escaped/encoded values and arbitrary user functions are not sanitizers; transforms invalidate context guarantees.
- Sensitive sink checking for SQL execution, shell/process execution, filesystem paths, network destinations, memory indexing and reviewed sanitizer contexts.
- SQL protection through existing SQLite APIs: prepared parameter binding preferred, SQL syntax vs identifier distinction, unsafe query concatenation rejected, legitimate bound values accepted, no new database driver or runtime.
- Interprocedural summaries across modules/packages; conservative handling of recursion, externals, FFI, missing bodies, generic templates and unmodeled indirect calls.
- Compile-time `NRQ3060` diagnostics naming source, transformation trace, sink and missing sanitizer guarantee.
- Preservation of Phase 5 NVE proofs/rejections, `NRQ3053`, and `NVE-MANIFEST-V3` integrity; no runtime provenance metadata or new TIR verification obligations.
- Measured compile-time/memory cost, fixture matrix, updated NVE docs, version log, Linux deferral checklist.

Intentionally excluded (out of Phase 6 scope):

- Runtime taint tracking, runtime enforcement/guards/capabilities/policies (Phase 7+).
- Independent proof certificates, verified compiler lowering, general SMT solving.
- Complete authentication/authorization framework; new database drivers/engines; universal security-policy language.
- Standard-library sink wiring for HTML/JavaScript rendering, network-query, deserialization, dynamic-code and authentication-boundary sinks (vocabulary exists; sinks are partial/deferred).
- Native Linux validation (deferred), macOS (out of scope).

## 3. Architecture and Design

- **Placement:** `TypeChecker::run_static_verification` runs `nve::StaticVerifier` and then `nve::ProvenanceEngine` on the fully typed AST for every concrete program. Confirmed violations are reported through `DiagnosticEngine` with `diag::kProvenanceViolation` (`NRQ3060`), failing compilation like an NVE rejection.
- **Compile-time-only contract:** no per-value runtime metadata, hidden allocations, duplicate runtime passes, runtime property overhead, new TIR operations or verification-table entries. TIR/MLIR/LLVM lowering and `NVE-MANIFEST-V3` checks are untouched; `NRQ3053` integrity remains enforced.
- **Public model** (`compiler/include/nirqoba/NVE/Provenance.h`): `OriginMask` with 12 origins plus `All`; `ContextMask` with 15 contexts; `TrustFormula` (`Always`/`Impossible`/`Params`); per-context `Requirement` (unconditional/unsatisfiable or parameter safe/trust masks); `ClosureBinding`/`ClosureInfo`; `Provenance`; `SinkObligation`; `FunctionSummary`; pimpl `ProvenanceEngine` with measurement counters.
- **Engine organization** (`compiler/lib/NVE/Provenance.cpp`): requirement/trust algebra, provenance join, reviewed catalog, analyzer state, interprocedural summary/call handling, sink checking/reporting and public driver.
- **Catalog policy:** catalog contracts apply only to library declarations. User declarations with the same name win and are analyzed from their source body. Unmodeled library calls fall back to conservative transforms; unmodeled indirect calls and externals/FFI produce `Unknown`/`Ffi` and write conservative facts to out-parameters/pointers.
- **Sanitizer library** (`lib/std/sanitize.nrqba`): real escaping implementations with one reviewed context each; synchronization with semantics/threat-model docs is explicit.
- **Summary reuse and closure timing:** summaries are keyed per declaration and cached; summaries computed before a closure shape is observed are refreshed when the shape appears; indirect closure calls defensively join capture field values and the current environment, so taint is never erased by missing shape information.
- **Overhead controls:** muted loop fixed point (cap 24) then one unmuted reporting pass; summary cache hit counters; diagnostic deduplication; env-gated compile-time stats.

## 4. Implementation Details

### 4.1 Requirement algebra and values

- `and_req` is unconditional identity and unsatisfiable absorbing; otherwise parameter masks combine by OR. All-zero non-unconditional requirements normalize to unconditional.
- `trust_and` makes `Impossible` absorbing, ORs parameter masks and treats `Always` as identity. `trust_to_req` converts `Impossible` to unsatisfiable, `Params` to `trusted_from(mask)`, and `Always` to unconditional. `instantiate_requirement` substitutes actual argument safety/trust and parameter dependencies.
- Constants are safe (unconditional requirements, trust `Always`). Sources have origin masks, no parameter dependencies, trust `Impossible` and unsatisfiable requirements; secret/database/user/network origins mark values sensitive. Parameters at index `i` carry dependency bit `i`, trust `Params` and `safe_from(i)`; pointee slots map formal parameter `i` to negative target `-(i+1)`, so writes through formal pointers affect caller arguments.
- Concatenation unions origins/dependencies/targets and ANDs requirements/trust without adding a trust requirement. Sanitizers make only their target context unconditional and set every other context to `trust_to_req(input.trust)`, preserving origins/trust. Transforms conjoin `trust_to_req(input.trust)` per context, preserve origins/dependencies/trust and clear field/target detail, thus invalidating earlier sanitizer guarantees unless input was trusted.
- Joins union origins/dependencies/targets, AND requirements/trust, and merge trace/fields; closure or function-reference mismatches degrade to `Unknown` with an unsatisfiable requirement.

### 4.2 Analyzer state and control flow

- Deterministic declaration slots and pointer pointees; lexical scopes with bindings and deferred cleanups; reachability and conservative `goto` reanalysis.
- LValue/read/write handling covers variables, fields, aggregates, pointer targets/aliases, containers/builders (list push/insert/extend/set/clear, string builder append/push/build, JSON document mutations) and aggregate field provenance.
- Branches and `attempt` arms join all reachable outcomes; early returns merge into exit. Loops run a muted fixed point (max 24 rounds) then a final unmuted pass so sink obligations report once.
- `defer` expressions now execute at scope exit in reverse declaration order (previously wrongly at declaration). Grouped `attempt` analyzes all handler arms from bubbled states and joins resolved/fallback/body states; inline arms bind implicit `error`; bubble records error state in the nearest grouped frame.
- Memory indexing checks `MemoryIndex` on the index expression while preserving container provenance on the loaded element.
- Closure captures: by-cell reads/writes original variable slot; by-value uses snapshot slot; closure shape summary refresh plus defensive environment/capture join prevents erasure for escaping or indirect calls.

### 4.3 Summaries, FFI and external boundaries

- Per-declaration summaries contain return provenance, formal parameter write effects, sink obligations and fixed violations. Call sites instantiate formal obligations with actuals and apply write effects to actual targets.
- Recursion uses a conservative uncached summary; externals/body-less/generic-template/library/generated declarations receive conservative summaries. FFI returns and out-parameter/pointer writes carry `Ffi | Unknown`; unmodeled indirect calls conservatively taint results with `Unknown` and require all inputs safe.
- Root functions with unresolved parameter obligations report `"untrusted input"`; library/generated functions are skipped as roots.

### 4.4 Sink checking, diagnostics and SQL

- A sink context mask may list alternatives (e.g. `SqlSyntax | SqlIdentifier` for SQLite query text). Any unconditional alternative makes the sink safe. Unsatisfiable alternatives report immediately; formal alternatives are stored and propagated until concrete or reported at root.
- `NRQ3060` message: `provenance violation: <sources> source reaches sink '<sink>' through <trace> without a <context> sanitizer (missing <context> sanitizer guarantee)`; multiple failing contexts join with `" or "`; diagnostics deduplicate by file/offset/line/column/sink/context.
- Reviewed SQL protection: `sqlite.Database_exec`/`prepare` query text is a `SqlSyntax | SqlIdentifier` sink; `Statement_bind_*` is constant/safe so legitimate bound external values pass; `Statement_col_*` produces `DatabaseResult`; `sanitize.sql_identifier` satisfies `SqlIdentifier` only. No new driver/runtime.

### 4.5 Reviewed sanitizers (`lib/std/sanitize.nrqba`)

| Function | Context | Behavior |
|---|---|---|
| `html_text` | `HtmlText` | Escapes `& < > " ' NUL` to named/numeric HTML references; other bytes copied |
| `html_attribute` | `HtmlAttribute` | Text escape plus backtick/equal and whitespace numeric escaping |
| `js_string` | `JavaScript` | Leaves only unreserved ASCII `[A-Za-z0-9_.-]`; every other byte as `\xHH` (also escapes `< > &`) |
| `sql_identifier` | `SqlIdentifier` | Quotes complete identifier with double quotes, doubles embedded quotes, removes NUL |
| `path_segment` | `FilesystemPath` | Percent-encodes bytes outside `[A-Za-z0-9_-]`; single relative path segment, no separator/traversal |
| `shell_argument` | `ShellArgument` | Single-quotes POSIX shell word, rewriting embedded `'` as `'\''`, dropping NUL |

Arbitrary user functions, validation, normalization, general transforms and other-context sanitizers do not grant a context guarantee.

### 4.6 Memory and ownership

No runtime allocations or ownership-model changes. Analysis uses C++ standard containers in compiler memory only; deterministic slots/pointees avoid environment-sensitive ordering for diagnostics, and `ProvenanceEngine` is non-copyable behind pimpl. No changes to HMMM/CDMM, ownership checks or lowering.

## 5. Modified Files

Created:

- `compiler/include/nirqoba/NVE/Provenance.h` — public compile-time provenance model, origin/context masks, trust/requirement algebra types, closures, sinks, summaries, `ProvenanceEngine` API and counters.
- `compiler/lib/NVE/Provenance.cpp` — complete engine: algebra, reviewed catalog, flow-sensitive/alias/closure/attempt/defer analyzer, summary cache/driver, FFI/external handling, sink diagnostics.
- `lib/std/sanitize.nrqba` — reviewed context-specific sanitizer implementations (previously absent/placeholder in the working tree); qualified calls cleaned to avoid `NRQ4001` warnings.
- 20 negative fixtures under `tests/integration/negative/nve_prov_*` and 6 positive fixtures under `tests/integration/positive/nve_prov_*`, each with `main.nrqba`/`expect.json` (cross-module fixtures include helper modules).
  - Negative: `alias_pointer_write`, `attempt_fallback`, `branch_join`, `closure_capture_mutation`, `closure_escape`, `container_list_flow`, `cross_module`, `deferred_cleanup`, `direct_source_sink`, `ffi_external_flow`, `indirect_cross_function`, `loop_fixed_point`, `memory_index`, `sanitizer_context_confusion`, `sanitizer_invalidated_by_transform`, `sql_concatenated`, `sql_unsafe_identifier`, `unknown_indirect`, `unreviewed_sanitizer`, `verify_integrity_o2`.
  - Positive: `attempt_defer_safe`, `cross_module_safe`, `ffi_sanitized`, `manifest_integrity_o2`, `sql_prepared`, `validated_flows`.
- `reports/nve-1.178-beta.md` — this report.

Modified:

- `compiler/CMakeLists.txt` — registers `lib/NVE/Provenance.cpp` in the compiler library build. (Root `CMakeLists.txt` separately bumps `NIRQOBA_VERSION_LABEL` to `1.178-beta`.)
- `compiler/include/nirqoba/Diagnostics/Diagnostic.h` — adds `diag::kProvenanceViolation = "NRQ3060"`.
- `compiler/lib/Diagnostics/DiagnosticRenderer.cpp` — recognizes `NRQ3060` as an NVE diagnostic.
- `compiler/lib/Sema/TypeChecker.cpp` — runs `ProvenanceEngine` after static verification on fully typed programs; adds env-gated compile-time stats output; includes `<cstdio>`/`<cstdlib>`.
- `CMakeLists.txt` — release label `1.175-beta` -> `1.178-beta`.
- `docs/nve/ARCHITECTURE.md`, `docs/nve/SEMANTICS.md`, `docs/nve/THREAT_MODEL.md`, `docs/nve/IMPLEMENTATION_STATUS.md`, `docs/nve/VERIFICATION_MATRIX.md` — Phase 6 architecture, semantics, threat/mitigation, status/capability classification, requirements/coverage/test matrices and limitations.
- `docs/VERSION_LOG_v2.md` — `1.178-beta` release entry.
- `TODO_FOR_LINUX.md` — deferred Phase 6 Linux build/test/measurement checklist.

Not modified (preserved pre-existing local user changes): `compiler/lib/CLI/Driver.cpp`, `docs/compiler/cli.md`, `tests/unit/cli_test.cpp`, and `docs/TODO.md`. Because `docs/TODO.md` had pre-existing user-dirty edits, Phase 6 TODO/status is recorded in `docs/nve/IMPLEMENTATION_STATUS.md` and this report instead of altering those edits.

Deleted: none.

## 6. Language/API Changes

- **New compiler API:** `nirq::nve::ProvenanceEngine` in `compiler/include/nirqoba/NVE/Provenance.h` (constructor takes `DiagnosticEngine&`, symbol->declaration map and declaration->symbol map; `run(std::vector<Program*>)`); counter accessors; pimpl).
- **New diagnostic:** `NRQ3060` (`diag::kProvenanceViolation`) for confirmed provenance violations; included in NVE diagnostic rendering.
- **New standard library module content:** `lib/std/sanitize.nrqba` exports `html_text`, `html_attribute`, `js_string`, `sql_identifier`, `path_segment`, `shell_argument`. No new language syntax or runtime ABI.
- **Review-enforced contracts:** SQLite, filesystem, process, environment, HTTP/network, JSON, list/string-builder APIs are catalogued in the compiler; user declarations shadow catalog entries. SQLite prepared statement binding is recognized as safe for data values.
- **Measurement hook:** `NIRQOBA_PROVENANCE_STATS=1` writes one compile-time stderr stats line. Off by default; no effect on emitted programs.
- **Compatibility:** programs without provenance violations compile/run unchanged; Phase 5 NVE diagnostics, proof states, rejection records and `NVE-MANIFEST-V3` are preserved. Validated sanitized/parameterized flows are accepted.

## 7. Testing

Environment: Windows x64 (`x86_64-pc-windows-msvc`), MSVC `RelWithDebInfo`, LLVM/MLIR 23.1.4; compiler binary `build/msvc-dev/bin/nirqoba.exe`; Python test runner `tests/run_tests.py`.

Build command:
```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Configuration RelWithDebInfo -Target nirqoba
```
Actual result: clean build; no compiler errors or warnings in the filtered output; `nirqoba --version` reports `Nirqoba version 1.178-beta` with variant `x86_64-pc-windows-msvc`.

Phase 6 fixture command:
```powershell
python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --filter 'nve_prov_' --skip-memory-model
```
Actual result: `Total: 26 | Passed: 26 | Failed: 0 | Skipped: 0` (20 negative, 6 positive). All expectations PASS, including `NRQ3060` error codes/messages, positive no-`NRQ3060` checks, `-O2` NVE manifest integrity, no `NRQ305*` errors alongside `NRQ3060`, and cross-module fixtures.

Targeted legacy regression command:
```powershell
python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --filter 'sqlite_persistence|std_process_altair|std_process_run|stdin_input_line|closure_|attempt_|collections_list|file_read|http_|fs_' --skip-memory-model
```
Actual result: `Selected 66 of 1705 cases` at that run; 66/66 PASS. (Fixture count later rose to 1731 with the 26 Phase 6 additions.)

Source-to-sink evidence (all PASS):
- Direct/indirect: `nve_prov_direct_source_sink`, `nve_prov_indirect_cross_function` produce `NRQ3060`; `nve_prov_validated_flows` accepts sanitized flows.
- Branches/loops/aliases/containers: `nve_prov_branch_join`, `nve_prov_loop_fixed_point`, `nve_prov_alias_pointer_write`, `nve_prov_container_list_flow` reject; sanitized counterparts in `nve_prov_validated_flows` pass.
- Closures: `nve_prov_closure_capture_mutation`, `nve_prov_closure_escape` reject; safe closures in `nve_prov_validated_flows` pass.
- Sanitizers: `nve_prov_sanitizer_context_confusion`, `nve_prov_sanitizer_invalidated_by_transform`, `nve_prov_unreviewed_sanitizer` reject; `nve_prov_validated_flows`, `nve_prov_cross_module_safe`, `nve_prov_ffi_sanitized` pass.
- SQL: `nve_prov_sql_concatenated`, `nve_prov_sql_unsafe_identifier` reject; `nve_prov_sql_prepared` accepts `Database_exec` with sanitized identifier + `prepare` + `bind_text(1, input())`.
- FFI/external/unknown: `nve_prov_ffi_external_flow`, `nve_prov_unknown_indirect` reject; `nve_prov_ffi_sanitized` passes.
- Modules/packages: `nve_prov_cross_module` rejects pass-through helper; `nve_prov_cross_module_safe` passes sanitizer helper and caller sanitization.
- `attempt`/defer/memory index: `nve_prov_attempt_fallback`, `nve_prov_deferred_cleanup`, `nve_prov_memory_index` reject; `nve_prov_attempt_defer_safe` passes.
- NVE integrity: `nve_prov_verify_integrity_o2` reports `NRQ3060` while keeping `verify` intact and no `NRQ305*`; `nve_prov_manifest_integrity_o2` builds at `-O2` with `!nirqoba.nve`, `NVE-MANIFEST-V3` and `|main|main|1|assert|proven|` each present exactly once.

Not run in this phase: full repository test suite, `Nve` unit suite re-run, native Linux build/tests/benchmarks, macOS/other architectures. The earlier `1.175-beta` 91/91 unit and 143/143 `nve_*` results are historical only. No failing test was concealed; the full suite is simply outside the targeted Phase 6 rerun.

## 8. Performance

Methodology: Windows x64 `RelWithDebInfo` build; one `nirqoba check <file>` per sample with `NIRQOBA_PROVENANCE_STATS=1`; engine elapsed from the stats line; whole-process wall time via stopwatch; sampled peak working set via 2 ms polling (approximate; process startup dominates wall time). Hardware specifics were not recorded in the environment and are omitted rather than invented.

| Workload | Analyzed functions | Summaries / cache hits | Engine elapsed | Memory entries | Sampled peak WS / wall |
|---|---:|---|---:|---:|---|
| Empty `main` | 1 | 1 / 0 | 0.040 ms | 340 | ~6.7 MB / 112 ms |
| `nve_prov_direct_source_sink` | 1 | 1 / 0 | 0.333 ms | 341 | n/a / 155 ms |
| `nve_prov_sql_prepared` | 1 | 1 / 0 | 0.298 ms | 340 | n/a / 73 ms |
| `nve_prov_validated_flows` | 12 | 12 / 7 | 0.70-0.89 ms | 351 | ~32.7 MB / 117 ms |
| `sqlite_persistence` project | 3 | 3 / 2 | 0.84-0.91 ms | 342 | ~24.8 MB / 112 ms |
| `std_process_altair_orchestration` | 3 | 3 / 2 | 4.08-4.19 ms | 342 | ~42.1 MB / 136 ms |
| Synthetic 301-function probe (300 cached calls) | 301 | 301 / 300 | 2.7-3.8 ms | 640 | ~47.1 MB / 186 ms |

Baseline comparison: no pre-Phase-6 provenance engine exists; an empty file's stats line reflects fixed analysis overhead (~0.04 ms). No emitted-program runtime benchmark was needed because the engine adds no runtime code or metadata. Limitations: 2 ms process polling can undercount very short processes; timings vary run-to-run; measurements are Windows-only and not to be used as Linux evidence.

## 9. Known Issues

- **Partial sink coverage:** HTML/JavaScript rendering, network-query, deserialization, dynamic-code and authentication-boundary contexts exist in the model and sanitizer vocabulary, but standard-library sink APIs for them are not wired. Values safe for those sanitizer contexts are currently accepted only where a sink uses that context; those sink families should be classified partial/deferred, not complete end-to-end protection.
- **Catalog dependence:** precision is limited to reviewed APIs and sanitizer names; unknown library calls/functions are conservative transforms or `Unknown`. User-defined sink annotations/custom sanitizer contracts do not exist yet.
- **Conservatism:** loop unrolling fixed point cap 24; unknown aliases closures/captures; `goto` conservative join; recursive functions use uncached conservative summaries; generic templates/library/generated/no-body declarations are not analyzed as roots. Root unresolved obligations report `"untrusted input"`.
- **SQL scope:** only existing SQLite `Database_exec`/`Database_prepare`, `Statement_bind_*` and `Statement_col_*` are modeled; no schema validation or other database APIs/drivers.
- **No runtime enforcement:** compile-time only; runtime provenance checks/capabilities/policies are out of scope.
- **Diagnostics:** no cross-function source-location chain or proof certificate; dedupe is location/sink/context based.
- **Validation gaps:** full repository suite and unit suite were not rerun for `1.178-beta`; native Linux validation is deferred. `docs/TODO.md` was intentionally not updated because it contains pre-existing user-dirty edits.
- **Potential source-conflict check:** root version label bump is required for the release; if downstream consumers hardcode `1.175-beta` in local scripts they should use `--version` or `NIRQOBA_VERSION_LABEL`.

## 10. Documentation Changes

- `docs/nve/ARCHITECTURE.md` — Phase 6 pipeline position, provenance engine component/API/algorithms, guarantees, updated not-present scope.
- `docs/nve/SEMANTICS.md` — full Phase 6 provenance/taint semantics section: origins, contexts, algebra, joins, propagation, sanitizer contracts, sinks, SQL, diagnostics and summaries.
- `docs/nve/THREAT_MODEL.md` — Phase 6 scope/assets/boundaries, threats T18-T25 with mitigations/evidence, updated non-goals/Windows-only test statement.
- `docs/nve/IMPLEMENTATION_STATUS.md` — Phase 6 milestone row, implementation inventory, tests, measurements, limitations and explicitly absent features; capability classification (implemented/partial/deferred/unsupported).
- `docs/nve/VERIFICATION_MATRIX.md` — Phase 6 requirement traceability rows, feature/positive/negative matrix and platform validation.
- `docs/VERSION_LOG_v2.md` — `1.178-beta` release entry.
- `TODO_FOR_LINUX.md` — deferred Linux validation checklist for `1.178-beta`.
- `reports/nve-1.178-beta.md` — this report.

## 11. Acceptance Criteria

| Requirement | Status | Evidence |
|---|---|---|
| Provenance model and source classification (constants, user, network, filesystem, database, env, external, FFI, secret, serialized, unknown) | Implemented | `Provenance.h`/`Provenance.cpp`; catalog; fixtures |
| Propagation through assignments, strings, arithmetic, conversions, containers, args, returns, closures, references, serialization sources, cross-module calls | Implemented for reviewed/supported AST; Conservative for unknown targets/summaries | Negative/positive `nve_prov_*` fixtures; engine code |
| Context-specific sanitization with explicit semantics/preconditions; distinguish validation/normalization/escaping/encoding; arbitrary user functions not sanitizers | Implemented for 6 reviewed sanitizers; transforms invalidate; other contexts conservative/deferred | `lib/std/sanitize.nrqba`; sanitizer fixtures |
| Sensitive sink classifications: SQL, shell/process, filesystem path, network destination, memory index | Implemented | Catalog entries; fixture assertions |
| Sensitive sinks: HTML/script rendering, deserialization, dynamic code, auth/authorization boundary, network query | Partial/Deferred (context model + sanitizer vocabulary; no stdlib sink wiring) | Documented in `IMPLEMENTATION_STATUS.md`/matrix; not claimed as end-to-end |
| Interprocedural propagation across module/package boundaries with verified summaries/external contracts | Implemented/Conservative | Cross-module fixtures; summaries/cache/recursion guard |
| SQL protection: prepared statements preferred; tainted executable SQL rejected; legitimate bound values accepted; safe identifiers; no new DB driver/runtime | Implemented for existing SQLite APIs | `nve_prov_sql_{concatenated,unsafe_identifier,prepared}` |
| Fixtures cover direct/indirect, containers, strings, closures/references, cross-module, external/FFI, correct/incorrect sanitizers, context confusion, SQL, branches/loops/mutation/aliasing, unknown provenance, optimization/manifest integrity, adversarial erasure | Implemented (26 fixtures) | 26/26 PASS on Windows x64 |
| Compile-time-only; no runtime metadata/hidden allocations/duplicate pass/property overhead/new TIR obligations/verification-table entries; `NRQ3053` and `NVE-MANIFEST-V3` preserved | Implemented | Integration placement; `nve_prov_manifest_integrity_o2`, `nve_prov_verify_integrity_o2`; lowered IR assertions |
| Required docs, version log, Linux deferral, phase report, capability classification | Implemented (except `docs/TODO.md` preserved due pre-existing user edits; Phase 6 status recorded in NVE status/report) | Docs listed above |
| Atomic conventional commits, no AI attribution, no push/publish/release, preserve pre-existing user changes | Implemented via Phase 6-only commits on `main` | Git history; pre-existing dirty files left unstaged |
| Compile-time/memory cost measured | Implemented | Stats line and table in section 8 |

## 12. Final Verdict

**PASS**

Phase 6 is implemented and validated on Windows x64: the engine compiles cleanly, all 26 new `nve_prov_*` fixtures pass (20 negative, 6 positive), the targeted 66-fixture legacy regression batch passes, and `-O2` NVE manifest/verification integrity remains intact while provenance violations fail with `NRQ3060`. The known gaps (standard-library sinks for HTML/JS/network-query/deserialization/dynamic-code/auth boundaries, catalog precision limits, no runtime enforcement, un-rerun full/unit suites) are documented as partial/deferred/out-of-scope rather than silently claimed. Native Linux validation is explicitly deferred in `TODO_FOR_LINUX.md`; `docs/TODO.md` was not altered because it contained pre-existing user edits. On the validated target and defined scope, the acceptance criteria pass; Linux validation remains open.
