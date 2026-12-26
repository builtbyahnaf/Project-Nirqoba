# NVE Phase 6.1 Report — Standard-Library Sink Coverage Closure (1.181-beta)

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

## 1. Phase Overview

- **Phase identifier:** NVE Phase 6.1
- **Phase title:** Standard-library sink coverage closure
- **Implementation date:** 2026-12-26
- **Release label:** `1.178-beta` -> `1.181-beta` (numeric project version remains `0.431.0`)
- **Branch:** `main`
- **Starting commit:** `199bf1b1` (`docs(nve): add 1.178-beta Phase 6 report`)
- **Ending commit:** this report's commit on `main` (the completion report records its exact short hash)
- **Status:** PASS on Windows x64; native Linux validation deferred in `TODO_FOR_LINUX.md`; GitHub CI failures fixed in atomic commits without pushing
- **Objective:** Close the standard-library source, sink and sanitizer integrations deferred by Phase 6 for every context with real APIs, keep unsupported contexts explicit, and qualify the complete NVE unit suite and full repository regression suite.

## 2. Scope and API Inventory

The inventory was taken from the actual standard-library modules under `lib/std` and `lib/gpu`. There are no HTML/template/script-rendering, eval/object-deserialization-execution, or authentication/credential/permission APIs in the shipped library. No APIs or sinks were invented for those families.

| Context | Real API status in `1.181-beta` | Evidence / decision |
|---|---|---|
| `NetworkDestination` | Wired to URL scheme/host/port, HTTP client/request/send/open/upload destinations, TLS connect host/port, TCP/UDP connect/bind/send-to and `net.resolve*` | `url.from_parts`, `http.get`/`post_text`/`request_create`/`send`/`open*`/`upload_file`, `tls.connect*`, `net.TcpStream_connect`, `net.TcpListener_bind`, `net.UdpSocket_*`, `net.resolve*`; pointer/borrow sink arguments join pointee and target-storage slots |
| `NetworkPath` | New context wired to `url.from_parts` argument 3; `sanitize.url_path_segment` grants only this context | `Context::NetworkPath = 1u << 15`, `kContextCount = 16` |
| `NetworkQuery` | Wired to `url.from_parts` argument 4; `sanitize.url_query_value` grants only this context; `http.Request_add_query` is a documented safe encoder | `Request_add_query` percent-encodes both name and value with `url.percent_encode` |
| `Deserialization` / serialized data | JSON, TOML, archive, compression and SPIR-V decoders produce untrusted `SerializedData`; no executable-object deserialization API exists | JSON parse/parse_with_depth/parse_file, TOML parse/load, archive open/list/reader, compression inflate/gzip decompress, SPIR-V/shader-file parsing; free serializers and pointer helpers preserve pointee provenance |
| `DynamicCode` | Wired to real GPU shader compilation APIs | `gpu_shader.compile_glsl_file` and `gpu_shader.compile_glsl_to_module` check source path (arg 0), entry point (arg 2) and output path (arg 3) as appropriate; results are `ProcessOutput` |
| `ProcessProgram` vs argv | `process.Command_new` remains the executable-program sink; `Command_arg`/`Command_args` are ordinary argv data because the runtime invokes directly through `CreateProcessW` without a shell; `Command_run` is a `ProcessOutput` source | Reclassified and tested; no shell-argument conflation |
| `FilesystemPath` | Filesystem, archive, compression, hash and GPU file APIs check paths; `fs.File_open_existing` added; `fs.File_read_chunk` added as `FilesystemInput` source | Archive extraction/writer paths, compression file source/destination, hash file paths, GPU shader/cache paths |
| `SqlSyntax` / `SqlIdentifier` | Existing SQLite protection preserved | `Database_exec`/`Database_prepare` syntax+identifier sinks; `Statement_bind_*` safe constants; `Statement_col_*` database source; `sanitize.sql_identifier` |
| `MemoryIndex` | Existing index checks preserved | Pointer/borrow sink mutation and FFI fixes do not weaken memory-index checks |
| `HtmlText`, `HtmlAttribute`, `JavaScript` | Sanitizer vocabulary and reviewed sanitizers exist, but no rendering API exists in the standard library | Unsupported as standard-library sinks; no fake sinks; tests cover sanitizer contract semantics and FFI boundaries |
| `AuthBoundary` | No authentication/credential/permission API exists; TLS custom-CA configuration is not modeled as an authentication decision | Unsupported as standard-library sinks; documented limitation |
| `ShellArgument` | Reviewed `sanitize.shell_argument` remains; `process.Command_arg(s)` no longer uses this context | Direct process argv is ordinary data per runtime ABI |

### Implemented API locations

- **Contexts and model:** `compiler/include/nirqoba/NVE/Provenance.h` (`NetworkPath`, `All`, `kContextCount = 16`).
- **Catalog, analyzer and fixes:** `compiler/lib/NVE/Provenance.cpp`:
  - `context_name` `"network path"`;
  - reviewed sanitizers `sanitize.url_query_value` / `sanitize.url_path_segment`;
  - URL, HTTP, TLS, TCP/UDP, filesystem stream, process, JSON, TOML, archive, compression, hash and GPU catalog entries;
  - pointer/borrow sink argument dereferencing (pointee fields + target-storage slots);
  - `is_library_decl` matching any `/lib/` source path segment (covers `lib/std`, `lib/sqlite`, `lib/gpu`);
  - compile-time (`comptime`) functions excluded from runtime provenance roots and conservative summaries;
  - FFI writes only through explicit `out`/address/pointer arguments, not plain value lvalues.
- **Sanitizer implementations:** `lib/std/sanitize.nrqba` (`url_query_value`, `url_path_segment`; existing six untouched).
- **Fixtures:** 35 new `nve_prov_*` fixtures under `tests/integration/{negative,positive}` (25 negative, 10 positive) plus existing 26.

## 3. Architecture and Design

- **Compile-time only:** `TypeChecker::run_static_verification` runs `nve::ProvenanceEngine` after `nve::StaticVerifier` on the typed AST. Confirmed flows fail with `NRQ3060`; no runtime provenance metadata, TIR obligation, verification-table entry, allocation or policy engine is added. `NVE-MANIFEST-V3`, `NRQ3053`, Phase 5 proofs/rejections and SQL/SQLite protection are unchanged.
- **Component separation:** URL construction now distinguishes complete destination authority (scheme/host/port), one path component and one query component. `Path` and `Query` sanitizers grant only their own context and never promote to `NetworkDestination`.
- **Pointer/borrow sink checking:** `apply_contract` joins the argument's pointee provenance and target-storage slots before checking a sink. Mutating `request.target.host` after `http.request_create(constant)` and then calling `http.send(&request)` is therefore rejected.
- **Deserialization trust boundary:** parsing/decoding succeeds but never grants trust. Results, documents, entry names, decompressed bytes and parsed SPIR-V carry `SerializedData`; serializers/accessors preserve pointee provenance; only a context-specific reviewed sanitizer (or constant/trusted value) satisfies a later sink.
- **FFI boundary:** FFI returns and explicit output slots remain `Ffi | Unknown` and require sanitization. Plain value arguments passed to an external function (for example a string path passed to CreateFileA's `ptr byte` input) are not treated as output slots. This fixed a full-suite false positive without weakening out-parameter/pointer-write tainting.
- **Compile-time functions:** `comptime` declarations have no runtime frame (TIR lowering skips them) and their parameters carry compile-time values. They are excluded from runtime provenance roots and receive conservative summaries if called as runtime symbols. This fixed a full-suite false memory-index obligation for module comptime indexing.
- **Library catalog scope:** catalog entries apply only to library declarations; user functions with the same name are analyzed from their bodies. `is_library_decl` recognizes any `/lib/` path segment, fixing recognition of shipped `lib/gpu` modules.
- **Transforms vs sanitizers/encoders:** `url.percent_encode*`, `url.parse*`, `url.format`, `url.resolve`, `url.clone`, `text_codec.sanitize_utf8`, `text_codec.valid_utf8`, `string.to_upper` and other transforms invalidate context guarantees; `http.Request_add_query` is safe by its actual percent-encoding implementation, not by a blanket query sink policy.

## 4. Source-to-Sink Coverage Matrix

| Source family | Real APIs producing provenance | Propagates through | Sensitive sinks / boundary checks |
|---|---|---|---|
| User input | `input` | assignments, strings, arithmetic, containers, arguments, returns, closures, references, cross-module summaries, FFI | All catalog sinks |
| Network input | `http.send`/`open*`/`HttpStream_open` responses and streams; `tls.TlsStream_read*`; `net.TcpStream_read*`; UDP receive; peer address | same | Filesystem/process/dynamic/URL/destination/query/path sinks |
| Filesystem input | `fs.read_text`, `fs.read_bytes`, `fs.list_dir`, `fs.walk`, `fs.read_dir`, `fs.File_read_chunk` | same; chunk lists preserve provenance through `list.list_get` | Filesystem, URL, process, dynamic, network sinks |
| Serialized data | JSON parse/parse_with_depth/parse_file; TOML parse/parse_with_depth/parse_file/load_file*; archive open/list/reader; compression inflate/gzip decompress*; SPIR-V/shader parse/load | document/string accessors, free serializers (`pass_pointee_contract`), archive entry names, decompressed byte lists, cross-module helpers | Filesystem path, process program, URL components, network destinations, dynamic code, memory index |
| Process output | `process.Command_run`; process output/stream readers; GPU shader compilation results | result/payload accessors, vars, containers, calls | Filesystem, process, URL, network, dynamic-code sinks |
| Database result | `sqlite.Statement_col_*` | results/containers/calls | All sink contexts; prepared bind parameters remain safe values |
| Environment / secret | `env.args`, `env.entries`, `env.var`; secret-like names (`*secret*`, `*token*`, `*password*`, `*key*`, ...) produce `Secret` | same | Filesystem, shell/process, URL, network, dynamic sinks; requires context sanitizer |
| External / FFI / unknown | extern return values, explicit out/pointer writes, unmodeled indirect calls, missing library summaries | out-parameters, pointer targets, closure/capture joins, cross-module propagation | All sink contexts; `Unknown`/`Ffi` origins never erased |

| Sink family | APIs and contexts | Positive / negative evidence |
|---|---|---|
| URL destination/path/query | `url.from_parts` arg 0/1/2 `NetworkDestination`, arg 3 `NetworkPath`, arg 4 `NetworkQuery` | `negative/nve_prov_url_{host,path,query}_flow`, `negative/nve_prov_url_query_o2`, `positive/nve_prov_url_dynamic_safe`, `positive/nve_prov_network_constant_flows` |
| URL sanitizers | `sanitize.url_query_value` (`NetworkQuery`), `sanitize.url_path_segment` (`NetworkPath`) | `negative/nve_prov_url_sanitizer_confusion`, `negative/nve_prov_url_sanitizer_invalidated`, `negative/nve_prov_url_container_flow`, `negative/nve_prov_url_closure_flow`, `negative/nve_prov_url_cross_module`, `positive/nve_prov_url_cross_module_safe` |
| HTTP destinations / requests | `http.get`, `post_text`, `request_create`/`Request_create`, `send`/`Client_send`, `open`/`open_with_client`/`HttpStream_open`, `upload_file`; `download_to_file`; `Request_set_body_file`; `Request_add_query` safe encoder | `negative/nve_prov_http_destination_flow`, `negative/nve_prov_http_request_mutation`, `negative/nve_prov_http_upload_flow`, `negative/nve_prov_http_file_path_flow`, `positive/nve_prov_url_dynamic_safe` |
| TLS / sockets | `tls.connect`/`connect_with_config`/`TlsStream_connect*`; `net.TcpStream_connect`, `TcpListener_bind`, `UdpSocket_bind`, `UdpSocket_send*_to`, `tcp_connect_timeout`, `resolve*`; `net.parse_socket_address` transform; read/receive/peer sources | `negative/nve_prov_tls_destination_flow`, `negative/nve_prov_net_port_flow`, `positive/nve_prov_network_constant_flows` |
| Process / dynamic code | `process.Command_new` (`ProcessProgram`); `Command_arg`/`args` ordinary argv; `Command_run` (`ProcessOutput`); `gpu_shader.compile_glsl_file`/`compile_glsl_to_module` (`DynamicCode` + path) | `negative/nve_prov_process_program_flow`, `negative/nve_prov_gpu_dynamic_code`, `positive/nve_prov_process_argv_safe`, `positive/nve_prov_gpu_constant_code` |
| Deserialization/file paths | JSON/TOML/archive/compression/SPIR-V decoders; archive extract/recover/writer paths; compression file APIs; hash/GPU file APIs; `fs.File_open_existing` | `negative/nve_prov_json_deserialized_flow`, `toml_deserialized_flow`, `archive_entry_flow`, `archive_path_flow`, `compression_flow`, `fs_file_read_flow`; sanitized positives `json_deserialized_sanitized`, `toml_deserialized_sanitized` |
| Secrets / FFI | `env.var` secret-like; extern return/out writes | `negative/nve_prov_secret_env_flow`, `negative/nve_prov_ffi_url_query_flow`, `positive/nve_prov_secret_env_sanitized`, `positive/nve_prov_ffi_url_sanitized`, `positive/nve_prov_ffi_value_arg_safe` |
| Existing SQL/SQLite | `Database_exec`/`prepare`, `Statement_bind_*`, `Statement_col_*`, `sanitize.sql_identifier` | Existing `nve_prov_sql_{concatenated,unsafe_identifier,prepared}` remain PASS |
| Existing memory index/alias/closure | String/array indexing, pointer alias writes, closures | Existing `nve_prov_{memory_index,alias_pointer_write,closure_*,container_list_flow}` remain PASS |

## 5. Sanitizer Guarantees

All eight reviewed sanitizers in `lib/std/sanitize.nrqba` are real implementations mapped to exactly one context. A sanitizer makes only its target context unconditional; all other contexts remain governed by input trust/requirements. Concatenation preserves context guarantees only when every part is safe for that context; transforms invalidate prior guarantees unless the input was trusted.

| Sanitizer | Context | Exact guarantee | Non-guarantee |
|---|---|---|---|
| `html_text` | `HtmlText` | Escapes `& < > " ' NUL` to named/numeric HTML references; other bytes copied | Not attribute/JS/SQL/path/network safety |
| `html_attribute` | `HtmlAttribute` | HTML text escaping plus backtick/equal and whitespace escaping for quoted attributes | Not HTML text/JS/path safety |
| `js_string` | `JavaScript` | Emits only unreserved ASCII `[A-Za-z0-9_.-]`; every other byte as `\xHH` (also escapes `< > &`) | Not HTML/URL/SQL safety |
| `sql_identifier` | `SqlIdentifier` | Double-quotes a complete identifier token, doubles embedded quotes, drops NUL | Not SQL syntax or values |
| `path_segment` | `FilesystemPath` | Percent-encodes every byte except `[A-Za-z0-9_-]`; one relative segment, no separator/traversal | Not a URL path/query or complete path |
| `shell_argument` | `ShellArgument` | Single-quotes a POSIX shell word, rewrites `'` as `'\''`, drops NUL | Not process program or argv semantics |
| `url_query_value` | `NetworkQuery` | Percent-encodes every byte except ASCII alphanumerics and `-.~`; encodes `& = ? # % +` and whitespace; one query name/value | Not path, host, complete URL or HTML |
| `url_path_segment` | `NetworkPath` | Percent-encodes every byte except ASCII alphanumerics and `_-`; encodes separators, `%`, `.` and whitespace; one path segment | Not query, destination, complete path or traversal of multiple segments |

Validation/encoding helpers (`text_codec.valid_utf8`, `text_codec.sanitize_utf8`, `url.percent_encode*`, `url.parse*`, `url.format`, `string.replace`, `string.to_upper`, path normalization) are transforms, never sanitizers. Arbitrary user functions are analyzed from their bodies and never acquire sanitizer privileges by name.

## 6. Modified and Created Files

Created:

- `reports/nve-1.181-beta.md` — this report.
- 35 new fixtures under `tests/integration/negative/nve_prov_*` and `tests/integration/positive/nve_prov_*`:
  - Negative (25): `archive_entry_flow`, `archive_path_flow`, `compression_flow`, `ffi_url_query_flow`, `fs_file_read_flow`, `gpu_dynamic_code`, `http_destination_flow`, `http_file_path_flow`, `http_request_mutation`, `http_upload_flow`, `json_deserialized_flow`, `net_port_flow`, `process_program_flow`, `secret_env_flow`, `tls_destination_flow`, `toml_deserialized_flow`, `url_closure_flow`, `url_container_flow`, `url_cross_module`, `url_host_flow`, `url_path_flow`, `url_query_flow`, `url_query_o2`, `url_sanitizer_confusion`, `url_sanitizer_invalidated`.
  - Positive (10): `ffi_url_sanitized`, `ffi_value_arg_safe`, `gpu_constant_code`, `json_deserialized_sanitized`, `network_constant_flows`, `process_argv_safe`, `secret_env_sanitized`, `toml_deserialized_sanitized`, `url_cross_module_safe`, `url_dynamic_safe`.
- `benchmarks/nve/results-1.181-beta.json` — measured benchmark record.

Modified:

- `compiler/include/nirqoba/NVE/Provenance.h` — new `NetworkPath` context and `kContextCount = 16`.
- `compiler/lib/NVE/Provenance.cpp` — catalog, analyzer, pointer/borrow sink join, `/lib/` recognition, comptime exclusion, FFI value-argument fix.
- `compiler/lib/TIR/Builder.cpp` — missing `<limits>` include for Linux/GCC build.
- `compiler/lib/CLI/Driver.cpp` — `--dep-info=` path prefix stripped at the full 11-character length.
- `tests/unit/cli_test.cpp` — `ParsesLinkLibAndLinkArgFlags` passes the full 12-entry argv.
- `lib/std/sanitize.nrqba` — `url_query_value`, `url_path_segment`.
- `CMakeLists.txt` — `NIRQOBA_VERSION_LABEL` `1.178-beta` -> `1.181-beta`.
- `docs/nve/{ARCHITECTURE,SEMANTICS,THREAT_MODEL,IMPLEMENTATION_STATUS,VERIFICATION_MATRIX}.md`, `docs/VERSION_LOG_v2.md`, `TODO_FOR_LINUX.md`, `docs/TODO.md` (pre-existing user changes preserved unstaged; Phase 6.1 section appended), `benchmarks/nve/README.md`, `benchmarks/nve/run_benchmark.py`.

Not staged or modified: pre-existing user-dirty `docs/compiler/cli.md` and existing user hunks in `docs/TODO.md`. The pre-existing local two-line fixes in `compiler/lib/CLI/Driver.cpp` and `tests/unit/cli_test.cpp` were committed separately because they fix the GitHub CI unit failures.

## 7. Language and API Changes

- **New context:** `nirq::nve::Context::NetworkPath` (`1u << 15`); `Context::All = (1u << 16) - 1u`; `kContextCount = 16`.
- **New sanitizers:** `sanitize.url_query_value(string) -> string_owned` and `sanitize.url_path_segment(string) -> string_owned` in `lib/std/sanitize.nrqba`.
- **Catalog contracts:** URL/HTTP/TLS/net destination/path/query APIs, JSON/TOML/archive/compression sources, filesystem file chunks/paths, process argv/program/output, GPU shader compile/parse/load paths, hash file paths.
- **Compatibility:** no new language syntax, runtime ABI, database driver, policy engine or Phase 7 feature. Existing Phase 6 and Phase 5 diagnostics remain compatible.

## 8. Testing and Qualification

Environment: Windows x64 (`x86_64-pc-windows-msvc`), MSVC `RelWithDebInfo`, LLVM/MLIR 23.1.4; compiler `build/msvc-dev/bin/nirqoba.exe`; unit binary `build/msvc-dev/tests/nirqoba_unit_tests.exe`.

Fresh builds:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Configuration RelWithDebInfo -Target nirqoba
powershell -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Configuration RelWithDebInfo -Target nirqoba_unit_tests
```

Both succeeded; `nirqoba --version` reports `Nirqoba version 1.181-beta`, variant `x86_64-pc-windows-msvc`.

Complete NVE unit suite:

```text
build/msvc-dev/tests/nirqoba_unit_tests.exe Nve
[==========] 91 tests ran.
[  PASSED  ] 91 tests.
```

NVE provenance fixture suite (`nve_prov_`):

```text
python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --configuration RelWithDebInfo --skip-memory-model --filter 'nve_prov_'
Total: 61 | Passed: 61 | Failed: 0 | Skipped: 0
```

Targeted standard-library batch:

```text
python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --configuration RelWithDebInfo --skip-memory-model --filter 'std_(url|http|tls|net_|process|json|toml|archive|compression|hash|fs_|path_fs)'
Total: 63 | Passed: 63 | Failed: 0 | Skipped: 0
```

Full repository regression suite (all 1766 cases, includes projects and platform-skipped PGO cases):

```text
Total: 1766 | Passed: 1764 | Failed: 0 | Skipped: 2
```

The two skips are the existing `pgo/profile_consumption_branch` and `pgo/profile_consumption_loop` cases (the toolchain has no PGO profile runtime).

GitHub CI failure regression checks (Windows x64):

```text
nirqoba_unit_tests.exe CliTest  -> 25 passed (includes ParsesLinkLibAndLinkArgFlags and ParseDepInfoAndMessageFormat)
python tests/run_tests.py ... --skip-memory-model --filter 'positive/comptime_cross_module|positive/qa_large_file_text_read_windows|positive/gpu_|positive/input_console_raw|positive/nirqotui_05_ffi_read_console_input_w|projects/(audio_polyphonic_mix|gpu_asset_mesh_material|gpu_asset_pipeline|gpu_pipeline_compute|gpu_shader_hot_reload|gpu_shader_reflection|gpu_shader_tooling|std_image_decode|win32_alpha_blend|win32_game_engine|win32_graphics_loop|win32_scaled_present)'
Total: 33 | Passed: 33 | Failed: 0 | Skipped: 0
```

The integration failure set reported at run `52018587117` (`Total: 1898 | Passed: 1841 | Failed: 29 | Skipped: 28`) maps to two provenance false positives (`comptime_cross_module`, `qa_large_file_text_read_windows`) and 27 timeouts caused by `/lib/gpu`, `/lib/win32`, `/lib/audio` and console/GPU/project modules not being recognized as library declarations. Separate CI jobs also failed on the missing Linux `<limits>` include and two CLI unit assertions. The local regression set above covers all 29 failing integration cases; the CLI unit fixes were checked with `CliTest` (25/25). GitHub itself was not re-run from this workspace because nothing was pushed.

Qualification notes:

- The first full-suite run (1765 cases before the added regression fixture) found two real false positives: `positive/comptime_cross_module` (comptime indexing treated as a runtime memory-index sink) and `positive/qa_large_file_text_read_windows` (plain string value passed to an extern pointer input parameter tainted as FFI output). Both were fixed in the engine and covered by targeted reruns; `positive/nve_prov_ffi_value_arg_safe` is the permanent regression fixture. The final full-suite rerun is reported above.
- `NVE-MANIFEST-V3`/`NRQ3053` behavior is covered by `positive/nve_prov_manifest_integrity_o2`, `negative/nve_prov_verify_integrity_o2`, `negative/nve_prov_verify_integrity_o2` and the new `-O2` fixture `negative/nve_prov_url_query_o2` (which requires `NRQ3060` and no `NRQ305*` errors).
- ``NIRQOBA_PROVENANCE_STATS=1`` remains compile-time-only and off by default. No runtime provenance metadata or checks are emitted; emitted IR retains only the existing `nirqoba.nve` named metadata for NVE obligations, and no provenance metadata exists for programs without NVE obligations.

## 9. Performance

### Benchmark method

`benchmarks/nve/run_benchmark.py` compares the `1.155-beta` baseline compiler (commit `1a86180b`) with the `1.181-beta` candidate on Windows x64 `RelWithDebInfo`, using 11 timed repetitions with 2 warmups, median wall time and median/peak working set. Corpora: ordinary 120-function scalar program, verified, contract-heavy, call-heavy, reject-heavy, and the new provenance-heavy corpus (60 sanitizer helpers + 60 URL-building handlers, 121 functions, 180 reviewed sanitizer/component calls). Full JSON is `benchmarks/nve/results-1.181-beta.json`.

| Workload (candidate) | Median wall ms | Median peak MB |
|---|---:|---:|
| `baseline_program_check` (ordinary; baseline 75.38 ms) | 122.57 | 28.73 |
| `baseline_program_build_o2_ir` (ordinary; baseline 210.17 ms) | 262.67 | 44.06 |
| `verified_program_check` | 145.16 | 31.73 |
| `verified_program_build_o2_ir` | 301.63 | 47.04 |
| `contract_heavy_program_check` | 165.28 | 33.80 |
| `contract_heavy_program_build_o2_ir` | 325.14 | 49.16 |
| `call_heavy_program_check` | 101.97 | 28.02 |
| `call_heavy_program_build_o2_ir` | 217.55 | 38.34 |
| `reject_heavy_program_check` | 144.81 | 32.18 |
| `reject_heavy_program_build_o2_ir` | 300.44 | 47.38 |
| `provenance_heavy_program_check` | 220.68 | 50.86 |
| `provenance_heavy_program_build_o2_ir` | 895.69 | 88.91 |

Measured ratios in this host run: candidate vs `1.155-beta` baseline ordinary check **+62.60%**, ordinary O2 IR **+24.98%**; verified vs ordinary check **+18.44%**, O2 IR **+14.83%**. The host baseline itself measured ~1.48x slower than the historical `1.171-beta` record (75.38 ms vs 50.89 ms), so absolute cross-run ratios are contaminated by host drift. The provenance engine's own `NIRQOBA_PROVENANCE_STATS=1` timing on the 121-function ordinary corpus is ~31.5 ms (the loop-heavy synthetic corpus is dominated by the fixed-point analyzer), while a repeated-call provenance-heavy probe is ~3.5 ms; Phase 6.1 adds no runtime code to ordinary programs and no per-expression work outside the existing catalog/analyzer path. No emitted-program runtime slowdown is possible from these compile-time changes; ordinary programs still emit exactly the same lowering apart from the unchanged NVE manifest metadata. The `1.178-beta` Phase 6 report did not publish a separate benchmark JSON; this record uses the same `1.155-beta` baseline commit `1a86180b` as `1.171-beta` so ratios remain comparable to the documented history.

## 10. Platform Validation

- **Windows x64:** primary validated target; fresh compiler/unit builds, NVE unit, provenance, targeted standard-library and full repository suites executed as recorded above.
- **Linux x86_64:** not executed for `1.181-beta`; native validation is deferred with concrete commands in `TODO_FOR_LINUX.md`. No Linux results are claimed.
- **macOS and other architectures:** out of scope / not validated.

## 11. Known Limitations and Residual Risks

- **Unsupported standard-library families:** HTML/template/script rendering, eval/object-deserialization execution, and authentication/credential/permission APIs do not exist in the shipped standard library; `HtmlText`, `HtmlAttribute`, `JavaScript`, `Deserialization` and `AuthBoundary` remain model/sanitizer/FFI vocabulary without invented standard-library sinks.
- **TLS CA trust:** custom-CA configuration is not modeled as an authentication boundary; TLS host/port destinations and stream sources are modeled.
- **Deserialization modeling:** parsed data is untrusted `SerializedData` propagated to concrete sinks; there is no separate executable deserialization sink because no such API exists.
- **Catalog precision:** unmodeled library calls are conservative transforms; externals/indirect calls remain `Unknown`/`Ffi` producers; user-defined sinks are enforced through analyzed bodies, not annotations.
- **Sanitizer scope:** `http.Request_add_query` is accepted because its implementation percent-encodes both name and value; callers constructing raw query strings themselves must use `sanitize.url_query_value`. General URL encoding helpers are not sanitizers.
- **Compile-time cost:** the Phase 6 loop-heavy analyzer overhead is inherited; no runtime penalty is added. No full runtime taint/policy/enforcement, proof certificate or verified lowering exists in Phase 6.1.
- **Residual risk:** catalog/analysis defects remain correctness bugs; tests cover the declared API surface and failure modes, not an exhaustive C/FFI contract for every external function.

## 12. Phase 7 Recommendation

Phase 6.1 closes the deferred standard-library source/sink/sanitizer integrations for every context with real APIs and provides full-suite evidence on Windows x64. It is suitable as the Phase 6 baseline for **NVE Phase 7 runtime enforcement** work: keep the compile-time catalog and requirement algebra as the specification, add only semantics that require runtime evidence where compile-time proof is insufficient, and do not weaken the unsupported-context boundary (no fake HTML/auth/deserialization sinks). Before Phase 7, native Linux qualification should be run from `TODO_FOR_LINUX.md` and the ordinary-corpus compile-time overhead should be measured on a quiet Linux host. Runtime performance must remain the priority; Phase 7 enforcement must not add metadata or checks to paths that Phase 6.1 proves safe unless explicitly required by the Phase 7 design.

## 13. Acceptance Criteria

| Requirement | Status | Evidence |
|---|---|---|
| All deferred Phase 6 sink contexts integrated where real APIs exist | Implemented | URL destination/path/query, HTTP/TLS/net, deserialization sources, GPU dynamic code, process program vs argv, filesystem streams, secrets, SQLite preserved |
| Actual standard-library APIs tested end-to-end | Implemented | 61 `nve_prov_*` fixtures (45 negative, 16 positive); targeted stdlib 63/63 |
| Context-specific, mutation-aware sanitizer guarantees | Implemented | 8 reviewed sanitizers; URL context confusion/invalidation fixtures; pointer/borrow request mutation fixture |
| External/unknown boundaries cannot silently erase provenance | Implemented | FFI out/pointer tainting retained; FFI value-argument precision fix; `Unknown`/`Ffi` fixtures |
| Direct, indirect, interprocedural unsafe flows detected | Implemented | Cross-module, container, closure, indirect, cross-function fixtures |
| Legitimate dynamic data remains usable through safe APIs | Implemented | `url_dynamic_safe`, `process_argv_safe`, sanitized deserialization/secrets/FFI positives, constant network flows |
| SQL/SQLite protections intact | Implemented | Existing SQL fixtures PASS in `nve_prov_` run |
| Full NVE unit and repository regression suites pass | PASS | Section 8: NVE 91/91, `nve_prov_` 61/61, targeted stdlib 63/63, full suite 1764 passed / 0 failed / 2 skipped |
| No known critical gaps within declared supported API surface | Implemented | Inventory/limitations above; unsupported API families explicit |
| Unsupported contexts and platform limits documented | Implemented | `docs/nve/*`, `TODO_FOR_LINUX.md`, this report |
| Atomic conventional commits; no AI trailers; no push/tag/release; user changes preserved | Implemented | Git history; `docs/compiler/cli.md` and existing `docs/TODO.md` user hunks preserved unstaged; required CLI fixes committed separately |
| Compile-time/performance comparison and no-runtime metadata verification | Implemented | Section 9 JSON and manifest/runtime checks |

## 14. Final Verdict

**PASS on Windows x64.** NVE Phase 6.1 closes the deferred standard-library source, sink and sanitizer integrations for all contexts with real APIs, adds no fake sinks for unsupported families, and keeps the engine compile-time-only with no runtime metadata or Phase 7 enforcement. Local qualification passed: NVE unit 91/91, `nve_prov_` 61/61, targeted stdlib 63/63, full suite 1766 total / 1764 passed / 0 failed / 2 skipped, plus the 33 affected CI regression cases. GitHub CI failures were fixed in atomic commits (Linux `<limits>`, CLI unit fixes, `/lib/` recognition, comptime and FFI provenance precision). Native Linux execution was not performed and is deferred in `TODO_FOR_LINUX.md`; GitHub CI was not re-run because this work was not pushed.
