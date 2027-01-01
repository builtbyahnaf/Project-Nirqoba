# Nirqoba Version Log

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

I, Muhammad Tahmid Ahnaf (@builtbyahnaf), am the sole author and owner of Nirqoba and
hold sole authority over its direction, architecture, language design, and every
technical or project decision. No change to the language, compiler, runtime, toolchain,
documentation, or process is authorized without my explicit approval, and every release
recorded below is made under that authority.

> Note: The changes before `Version 1.0` are recorded in a separate file, so they were intentionally left out here.

---

## Version 1.289-beta

### Summary of Changes (since `1.287-beta`)

Release label `1.287-beta` -> `1.289-beta` (numeric project version remains `0.431.0`). This milestone completes **NVE Phase S12: Deep Security Hardening & Boundary Closure**. It closes enforcement, lifecycle, concurrency and hostile-input gaps behind the existing S2-S11 boundaries without a new security framework, runtime monitor, parallel verifier, replacement crypto provider or universal-hardening claim. Defaults/policy and audit fail closed on incomplete required audit configuration, clear stale anchor status when verification fails, reject audit-storage reparse targets, bound read/key allocation failures and wipe transient keys; local audit remains tamper-evident, not independently anchored or tamper-proof, and audit events remain evidence rather than enforcement. Capability and crypto paths contain allocation/ABI failures, reject overflowing leases, insert rotated keys before revoking old keys, bound provider inputs, stage authenticated plaintext separately and wipe temporary HMAC/key buffers; filesystem isolation requires absolute roots, rejects namespaces and bounds launch-root lists. Platform file and token operations are serialized against close/free, null SID pointers are guarded, IPC rejects zero nonces/session identifiers and hardens trust material, HMAC key lifetime and connection close; the Linux transport mirror validates endpoint names (source-only, unqualified). Resilience supervisor concurrent poll/wait cannot start duplicate restarts, and environment reads retry bounded when a value changes concurrently. Compiler/NVE/supply-chain hardening rejects non-canonical verification manifests, malformed TV manifest counts/widths and overflow-prone bounds arithmetic, enforces canonical-writer size bounds and strict rollback suffixes, rejects embedded FFI footers, duplicate metadata fields/definitions and truncating alignment, bounds metadata input/line lengths and walks every AST form; driver staging uses exclusive no-follow creation and atomic replacement, artifact paths normalize trailing separators, and Windows child processes inherit only the standard handles. S11 guarantee classifications are unchanged; no security property was weakened for performance and no new benchmark was added. Windows x64 (`RelWithDebInfo`): full unit suite 1768/1768, auxiliary CTest 6/6, integration `nve_assurance_` 5/5, existing `nve_` regression 508/509 with the one pre-existing unrelated `positive/nve_capability_runtime_process` failure from unmodified `lib/std/process.nrqba:992` `warning[NRQ4001]`. Qualification details, limits and non-claims are in `reports/nve-1.289-beta.md`.

### Changes in the release

- **Defaults, policy and audit (`runtime/src/audit_runtime.cpp`, `runtime/src/audit_storage_{windows,linux}.cpp`, `tests/unit/audit_*_test.cpp`):** required audit configuration with missing required fields fails closed; verification failure clears stale anchor status; audit storage rejects reparse targets and bounds read allocation failures; key API allocation failures are contained and transient keys are wiped. Local tamper evidence is preserved without claiming independently anchored integrity.
- **Platform security (`runtime/src/platform_security_{windows,file_windows}.cpp`, `tests/unit/platform_security_test.cpp`):** per-handle file operations and token handle operations are serialized against close/free; null SID pointer results are guarded in token integrity and user lookup; identity and path namespace gaps are closed.
- **Capability, crypto and isolation (`runtime/src/{capability_runtime,crypto_runtime,isolation_common}.cpp`, `tests/unit/{crypto_runtime,isolation}_test.cpp`):** resource copy and ABI allocation failures are contained; overflowing leases are rejected; key rotation inserts the replacement before revoking the old key; HKDF/key generation allocation failures are contained; provider inputs are bounded and authenticated plaintext is staged separately; filesystem isolation requires absolute roots, rejects namespaces and bounds filesystem launch-root lists.
- **IPC and resilience (`runtime/src/{ipc_protocol,ipc_runtime,ipc_transport_windows,ipc_transport_linux,resilience_supervisor,env_windows}.cpp`, `tests/unit/{ipc_protocol,ipc_runtime,resilience_supervisor}_test.cpp`):** zero nonces and session identifiers are rejected; trust material, HMAC key lifetime and connection close are hardened; the Linux transport mirror validates endpoint names (source-only); concurrent supervisor poll/wait schedules one restart and cannot leak a replacement handle; environment reads retry a bounded number of times when a value changes between measurement and copy.
- **Compiler, driver and staging (`compiler/lib/CLI/Driver.cpp`, `compiler/lib/Driver/{CompilationPipeline,ProcessRunner,TemporaryArtifact}.cpp`, `compiler/lib/SupplyChain/{Digest,EvidenceIO}.cpp`, `tests/unit/{cli,temporary_artifact,supply_chain_canonical}_test.cpp`, `tests/unit/handle_probe_helper.cpp`):** evidence files, scaffold files and staging directories use exclusive no-follow creation; dependency info and artifacts are written atomically; trailing separators are normalized in staged paths; Windows children receive only the standard handles via `PROC_THREAD_ATTRIBUTE_HANDLE_LIST` and fail closed if setup fails; OpenSSL versioned sonames are linked when dev symlinks are absent; supply-chain reads are handle-based and reject device-name aliases and reparse source roots; temporary HMAC key buffers are wiped.
- **NVE and supply-chain parsing (`compiler/lib/NVE/*`, `compiler/lib/SupplyChain/*`, `tests/unit/{nve_tv,nve_ffi,nve_dependency_metadata,supply_chain_canonical,supply_chain_rollback}_test.cpp`):** non-canonical verification manifests are rejected; malformed TV manifest counts and record widths are rejected and binary bounds arithmetic is overflow-safe; canonical writer size bounds are enforced; rollback version suffixes are strict; embedded FFI metadata footers, duplicate metadata fields and definitions, truncating alignment, oversized metadata input and long lines are rejected, and every AST form is walked for metadata reads with bounded file reads.
- **Documentation and version (`docs/releases/VERSION_LOG_v2.md`, `docs/nve/{IMPLEMENTATION_STATUS,VERIFICATION_MATRIX,SECURITY_ASSURANCE_ARCHITECTURE,ARCHITECTURE}.md`, `docs/runtime/{platform-security,secure-ipc,resilience}.md`, `reports/nve-1.289-beta.md`, `CMakeLists.txt`):** S12 boundary and guarantee documentation, verification matrix rows, platform/IPC/resilience notes, release notes, qualification report and version label `1.289-beta` (numeric `0.431.0` unchanged).

---

## Version 1.287-beta

### Summary of Changes (since `1.283-beta`)

Release label `1.283-beta` -> `1.287-beta`. This milestone completes **NVE Phase S11: Security Verification and Assurance**. It adds an evidence-backed assurance view over the existing NVE verification records without a parallel verifier, new security framework, runtime monitor or duplicate analysis pass. `compiler/include/nirqoba/NVE/Assurance.h` and `compiler/lib/NVE/Assurance.cpp` define the deterministic `GuaranteeClass` vocabulary (`compile_time_proven`, `compile_time_rejected`, `runtime_enforced`, `assumed_precondition`, `external_boundary`, `advisory_unproven`, `unsupported_unqualified`, `vacuously_proven`), `classify_obligation` precedence (unreachable, external trust, contradiction, assumed trust, runtime enforcement, proven, unsupported, unproven), and a verbose-only `assurance:` inventory line emitted after `nve:`. `VerificationIR.h/.cpp` adds explicit `validate_verification_record`/`validate_verification_records` checks (one-based unique obligation ids, function-symbol agreement, non-empty source/contract identity/scope, proof-state/failure-category agreement) while keeping `encode_manifest`/`decode_manifest` lossless. The static verifier validates every produced record and fixes `runtime_enforced` summary accumulation; the TIR verifier validates records after existing `NRQ3053` table/marker checks. Violations are error `NRQ3078` (rendered with NVE help/suggestion and never suppressed by `--ignore-warnings`), distinct from `NRQ3053`. `TirToMlir` gains `collect_mlir_nve_obligations`/`compare_mlir_nve_obligations` over `nirqoba.nve_obligations`, rejecting malformed/digest-failing, empty, mixed-function and duplicate attributes and detecting missing/changed/unexpected functions; `CompilationPipeline` runs the comparison at MLIR translation, the MLIR optimization pipeline and the MLIR lowering pipeline in addition to module-manifest equality. S2-S10 runtime/platform guarantees keep their own enforcement loci: warnings are not enforcement, audit is not prevention, assumptions/external trust/unsupported subsets are never promoted to proofs, and passing tests are not universal proof. Windows x64 (`RelWithDebInfo`): full unit suite 1749/1749, auxiliary CTest 6/6, `NveAssurance` 15/15, `NveMlirObligations` 4/4, `NveTirIntegrity` 4/4, integration `nve_assurance_` 5/5, `PlatformSecurity` 17/17, `CapabilityRuntimeTest` 31/31, `AuditSchema` 8/8, `AuditComponents` 11/11, `IsolationTest` 19/19, `Resilience` 64/64; existing `nve_` regression 508/509 with one unrelated pre-existing `NRQ4001` qualification warning from unmodified `lib/std/process.nrqba:992` in `positive/nve_capability_runtime_process`. No new performance benchmark was added; verbose assurance reporting and compile-time checks add no runtime instrumentation or cost. Qualification details, limits and non-claims are in `reports/nve-1.287-beta.md`.

### Changes in the release

- **Assurance vocabulary and inventory (`compiler/include/nirqoba/NVE/Assurance.h`, `compiler/lib/NVE/Assurance.cpp`, `compiler/CMakeLists.txt`):** stable guarantee class names, deterministic classification precedence, per-class inventory counts and the single-line `assurance:` verbose formatter; no additional analysis pass or runtime mechanism.
- **Verification record invariants (`compiler/include/nirqoba/NVE/VerificationIR.h`, `compiler/lib/NVE/VerificationIR.cpp`):** explicit invariant violation records, stable field names and record/record-set validation; manifest codecs remain lossless.
- **Diagnostic and verifier wiring (`compiler/include/nirqoba/Diagnostics/Diagnostic.h`, `compiler/lib/Diagnostics/DiagnosticRenderer.cpp`, `compiler/lib/NVE/StaticVerifier.cpp`, `compiler/lib/TIR/Verifier.cpp`):** error `NRQ3078` with NVE help/suggestion rendering, static-verifier record validation, `runtime_enforced` summary accumulation fix, and TIR verifier validation distinct from `NRQ3053`.
- **Per-function MLIR metadata (`compiler/include/nirqoba/Lowering/TirToMlir.h`, `compiler/lib/Lowering/TirToMlir.cpp`, `compiler/lib/Driver/CompilationPipeline.cpp`):** collection/comparison of `nirqoba.nve_obligations` attributes across MLIR translation, optimization and lowering stages; stage-named `NRQ3053` failures on missing, changed, unexpected, malformed, empty, mixed-function or duplicate records.
- **Tests and fixtures (`tests/unit/nve_assurance_test.cpp`, `tests/unit/nve_mlir_metadata_test.cpp`, `tests/CMakeLists.txt`, `tests/integration/positive/nve_assurance_*`):** classification/precedence/inventory/validation/round-trip/engine/diagnostic unit tests, MLIR metadata collection/comparison/malformed/adversarial unit tests, and five integration fixtures (verbose static, verbose runtime, verbose `--ignore-warnings`, optimized `-O2` metadata and `--emit=mlir` per-function attributes).
- **Documentation and version (`docs/nve/SECURITY_ASSURANCE_ARCHITECTURE.md`, `docs/nve/{VERIFICATION_MATRIX,IMPLEMENTATION_STATUS,WARNING_SUPPRESSION,SEMANTICS,ARCHITECTURE,COMPILER_CORRECTNESS_DESIGN}.md`, `docs/releases/VERSION_LOG_v2.md`, `reports/nve-1.287-beta.md`, `CMakeLists.txt`):** assurance architecture and non-claims, matrix rows, milestone status, warning-suppression boundaries, semantics, architecture and correctness-design notes, release notes, qualification report and version label `1.287-beta` (numeric `0.431.0` unchanged).

---

## Version 1.283-beta

### Summary of Changes (since `1.279-beta`)

Release label `1.279-beta` -> `1.283-beta`. This milestone completes **NVE Phase S10: Platform Security and Privilege Boundaries**. The runtime adds an explicit, fail-closed platform-security layer behind `runtime/include/nirqoba/runtime/platform_security.h`, implemented with Windows-native calls in `runtime/src/platform_security_{common,windows,file_windows}.cpp` and wired into the existing process runtime. It provides durable OS-observed process identity (PID + creation time + executable/image file identity and hashes + user SID + integrity, with revalidation that rejects PID reuse, image replacement and termination), owned and restricted token handling (duplicated tokens, `DISABLE_MAX_PRIVILEGE | LUA_TOKEN` restricted tokens, optional low mandatory integrity, named privilege removal), a policy object with enabled/required feature masks whose required-but-unavailable features fail closed with `-NRQ_PLATFORM_ERR_UNSUPPORTED`, secure process creation (absolute image resolution and reparse rejection, explicit handle inheritance list, environment clearing and sensitive-name stripping with re-add denial, optional restricted/low-integrity launch, applied-feature reporting), and handle-based filesystem boundaries (traversal/device/reparse/directory rejection, read-only sharing, verified reopen against expected identity, `CREATE_NEW` delete-pending temporary files that cannot be reopened by name while open and disappear when the last handle closes). `nrq_platform_process_spawn_isolated` combines validated S7 isolation and S10 policy in one launch, and S2 adds operation `process.run.secure` (capability `process.exec`) with `nrq_cap_process_run_secure` polling the live lease and terminating the runtime-owned tree on revocation/release/expiry. Sixteen `runtime.platform_*` audit names are cataloged; fourteen are emitted through S5 with fixed labels/counts/hashed resources without secrets, and `runtime.platform_cleanup` and `runtime.platform_corruption_detected` are reserved catalog-only names. The non-Windows backend returns unsupported for every operation with zero guarantees and is compiled into the Linux source list only; Linux is not compiled or tested for S10. Ordinary `nrq_process_*` execution is unchanged. Windows x64 (`RelWithDebInfo`): `PlatformSecurityTest` 16/16 (stable across repeated runs), `CapabilityRuntimeTest` 31/31 including two `ProcessRunSecure` tests, `AuditSchemaTest` 8/8, `AuditComponentsTest` 11/11, `IsolationTest` 19/19, full unit suite 1730/1730 and auxiliary CTest targets 6/6. No new performance benchmark was added. Qualification details, limits and non-claims are in `reports/nve-1.283-beta.md`.

### Changes in the release

- **Platform-security ABI and policy (`runtime/include/nirqoba/runtime/platform_security.h`, `runtime/src/platform_security_internal.h`, `runtime/src/platform_security_common.cpp`):** availability, platform and guarantee queries, stable error/feature names, opaque policy with enabled/required masks, effective/unavailable reporting and fail-closed validation; shared environment-name classifiers and audit bridge.
- **Windows identity, tokens and launch tokens (`runtime/src/platform_security_windows.cpp`):** OS-observed identity capture/query/revalidation/equality, duplicated and restricted tokens, low mandatory integrity, privilege removal, idempotent token free and native launch-token creation.
- **Windows filesystem boundaries (`runtime/src/platform_security_file_windows.cpp`):** handle-based file identity, secure opens with traversal/device/reparse/directory rejection and read-only sharing, verified reopen, inheritable duplicates, path validation and `CREATE_NEW` delete-pending temporary files.
- **Process runtime integration (`runtime/src/process_windows.cpp`):** live process registry rejecting stale/unknown/freed handles, secure spawn with policy validation, explicit image and handle list, environment clearing/stripping, restricted/low-integrity token application and applied-feature queries; combined S7+S10 spawn; ordinary launches preserved.
- **S2 capability and compiler integration (`runtime/include/nirqoba/runtime/capability.h`, `runtime/src/capability_runtime.cpp`, `compiler/lib/NVE/Provenance.cpp`):** `process.run.secure` -> `process.exec`, `nrq_cap_process_run_secure` with live lease polling and tree termination, and runtime-operation catalog entries for `process.run.isolated`/`process.run.secure`.
- **Audit integration (`runtime/src/audit_schema.cpp`, runtime emitters):** sixteen `runtime.platform_*` catalog names, fourteen trusted-path emitters, two reserved catalog-only names, redacted resources and required-mode fail-closed behavior.
- **Non-Windows boundary (`runtime/src/platform_security_unsupported.cpp`, `runtime/CMakeLists.txt`):** explicit unsupported implementation reporting unavailable/zero guarantees and returning `-NRQ_PLATFORM_ERR_UNSUPPORTED`, registered in the Linux source list and syntax-checked with MSVC only.
- **Tests (`tests/unit/platform_security_test.cpp`, `tests/unit/capability_runtime_behavior_test.cpp`, `tests/CMakeLists.txt`):** sixteen platform-security tests covering policy, identity/PID reuse/freed handles, tokens, environment, secure/restricted/combined launches, file identity/verified open/reparse/temp-file cleanup, audit emission and required-audit blocking; two capability tests for `process.run.secure`.
- **Documentation and version (`docs/runtime/platform-security.md`, `docs/stdlib/audit.md`, `docs/nve/{IMPLEMENTATION_STATUS,VERIFICATION_MATRIX}.md`, `docs/releases/VERSION_LOG_v2.md`, `reports/nve-1.283-beta.md`, `CMakeLists.txt`):** runtime architecture and API reference, audit catalog/emission coverage, status and verification rows, release notes, qualification report and version label `1.283-beta` (numeric `0.431.0` unchanged).

---

## Version 1.279-beta

### Summary of Changes (since `1.276-beta`)

Release label `1.276-beta` -> `1.279-beta`. This milestone completes **NVE Phase S9: Runtime Resilience and Fault Tolerance**. The runtime extends the existing coroutine scheduler tasks, native cancel tokens, timers and S2/S3/S4/S5/S7/S8 authority layers instead of adding a parallel task system. `tmr<T>` previously carried only `value`, `ok` and `status`; it now adds explicit state, failure category, cancel reason and error code while preserving documented statuses `0..6` and adding status `7` (cancelled) and `8` (failed), with active/completed/failed/cancelled/timed-out constructors, predicates, accessors and propagation. The public C ABI `runtime/include/nirqoba/runtime/resilience.h` provides monotonic absolute deadlines with saturation and no-extension narrowing, reasoned sticky cancellation distinct from terminal state, cancellation scopes, synchronized task diagnostics, bounded idempotent supervision with backoff and give-up/shutdown rules, admission control with explicit `NORMAL -> DEGRADED -> RECOVERING -> NORMAL` transitions, a bounded backpressure queue, recovery classification that never auto-retries started/partial/completed/unknown or side-effecting work, and live authority gates over S2 capability, S3 secret, S4 crypto key, S5 audit, S7 isolation and S8 IPC session state. Restarted tasks must explicitly reacquire authority and secrets. Sixteen `runtime.resilience_*` audit names are cataloged and fourteen are emitted with hashed opaque resources and no task payloads, queue values, handles or secrets; required-audit delivery failure blocks protected actions with `-NRQ_RESILIENCE_ERR_AUDIT`. The stdlib adds `lib/std/resilience.nrqba` and completes `tmr<T>` in `lib/std/resource.nrqba`. Windows x64 (`RelWithDebInfo`): focused resilience suites 60/60, `AuditSchemaTest` 7/7, `AuditComponentsTest` 11/11, dedicated `nirqoba_resilience_authority_test` 9/9, integration `nve_resilience_tmr` 1/1, `SchedulerTest` 52/52, `CancelTest` 23/23, `NveResource` 23/23, full unit suite 1713/1713 and auxiliary CTest targets 6/6. No new performance benchmark was added. Qualification details, limits and non-claims are in `reports/nve-1.279-beta.md`.

### Changes in the release

- **Resilience ABI, deadlines and task lifecycle (`runtime/include/nirqoba/runtime/resilience.h`, `runtime/src/resilience_{deadline,task}.cpp`, `runtime/src/scheduler.cpp`):** availability and guarantee queries, stable names, monotonic clock and overflow-safe absolute deadlines, task deadline narrowing with timer arm/rollback, task identity, synchronized status snapshots, sticky reasoned cancellation distinct from terminal state, completed-only result bits and deadline expiry classification.
- **Cancellation scopes and supervision (`runtime/src/resilience_{cancel,supervisor}.cpp`):** parent/child scopes over existing cancel tokens with first-reason stickiness, bounded live-task membership, parent detach and concurrent destroy safety; validated supervision policies, containment, bounded per-child/total restarts, backoff, factory failure give-up, registry lifetime and bounded shutdown.
- **Admission, backpressure and recovery gates (`runtime/src/resilience_{admission,queue,recovery}.cpp`):** bounded inflight/pending admission with explicit degraded/recovering states, bounded FIFO queue with timeout/cancel accounting, recovery classification and live authority checks with mapped `NRQ_RESILIENCE_ERR_*` results.
- **Audit and stdlib (`runtime/src/audit_schema.cpp`, `lib/std/resilience.nrqba`, `lib/std/resource.nrqba`):** sixteen catalog names, fourteen trusted-path emitters, two reserved catalog-only names, required-mode fail-closed behavior, stdlib wrappers with Drop cleanup and completed `tmr<T>` semantics.
- **Tests and fixtures (`tests/unit/resilience_*_test.cpp`, `tests/unit/audit_schema_test.cpp`, `tests/unit/audit_components_test.cpp`, `tests/integration/positive/nve_resilience_tmr`):** focused deadline/task/scope/supervision/admission/queue/recovery suites, required-audit authority executable, resilience audit catalog and emission coverage, and stdlib/`tmr<T>` integration fixture.
- **Documentation and version (`docs/runtime/resilience.md`, `docs/stdlib/resilience.md`, `docs/stdlib/audit.md`, `docs/nve/RESOURCE_GUARANTEES_DESIGN.md`, `docs/nve/{IMPLEMENTATION_STATUS,VERIFICATION_MATRIX}.md`, `docs/releases/VERSION_LOG_v2.md`, `reports/nve-1.279-beta.md`, `CMakeLists.txt`):** architecture and API reference, stdlib and `tmr<T>` semantics, audit coverage, verification evidence, qualification report and version label `1.279-beta` (numeric `0.431.0` unchanged). `docs/stdlib/audit.md` and the stdlib bindings document the S9 surface; no unrelated S8 version references are changed.

---

## Version 1.276-beta

### Summary of Changes (since `1.268-beta`)

Release label `1.268-beta` -> `1.276-beta`. This milestone completes **NVE Phase S8: Secure IPC and Inter-Process Trust**. The runtime adds an opt-in local-only authenticated IPC layer behind `runtime/include/nirqoba/runtime/ipc.h`: an explicit trust policy with a required 32-byte channel key, optional same-user and OS identity pins, a canonical version-1 big-endian framing format, strict bounds and parser validation, HMAC-SHA256 handshake proofs and per-frame authentication using HKDF-SHA256 session-direction keys held as non-exportable S4 provider handles, strict per-direction replay/ordering guards, client-initiated key rotation, session expiry/revocation/graceful close, server session limits and OS-observed peer identity (PID, user identity, executable path hash). Windows x64 uses local named pipes restricted to the current user and SYSTEM with remote clients rejected; the Linux Unix-domain socket transport is a source-only mirror and is not qualified. S2 delegation is session-bound and server-only: an attenuated child capability for `fs.read_text`/`fs.write_text` is stored locally under a random identifier (max 64 per session), and only the identifier crosses the channel while S2 enforces parent revocation/expiry/path checks. S2 gains mediated `ipc.listen` and `ipc.connect` operations; low-level `nrq_ipc_*` remains an explicit API. Fifteen `runtime.ipc_*` audit events are emitted through S5 with hashed resources and no keys/payloads; required-mode audit failure fails closed with `-NRQ_IPC_ERR_AUDIT`. Shared memory and zero-copy were evaluated and are explicitly not implemented; S8 provides integrity and authenticity only, not confidentiality. The stdlib adds `lib/std/ipc.nrqba` (`Trust`, `Server`, `Session`, messaging, status, identity, rotation, revocation, delegation and runtime-mediated wrappers) and the compiler runtime operation catalog gains `ipc.listen`/`ipc.connect`. Windows x64 (`RelWithDebInfo`): protocol tests 7/7, IPC runtime/adversarial tests 15/15, required-audit fail-closed executable return code 0, integration fixtures `nve_ipc_stdlib` and `nve_ipc_runtime_mediation` 2/2. A reproducible benchmark is recorded in `benchmarks/ipc/results-1.276-beta.json` (header roundtrip ~12.7 ns, frame HMAC ~1.73 us for 1 KiB, handshake proof ~3.22 us, HKDF ~10.3 us, replay guard ~3.6 ns, handshake p50 ~0.25 ms, 1 KiB messages ~108k/s). Qualification details, limits and non-claims are in `reports/nve-1.276-beta.md`.

### Changes in the release

- **IPC ABI and protocol (`runtime/include/nirqoba/runtime/ipc.h`, `runtime/src/ipc_protocol.{h,cpp}`, `runtime/src/ipc_runtime.cpp`):** trust policy create/free, server create/accept/close/free, connect, session send/receive/status/identity/session ID, key rotation, revoke, close/free, bounded canonical framing, transcript-bound handshake proofs, HKDF session material, replay/order guards and session-bound delegation. Error codes are negative `NRQ_IPC_ERR_*` values.
- **Platform transports (`runtime/src/ipc_transport.h`, `runtime/src/ipc_transport_windows.cpp`, `runtime/src/ipc_transport_linux.cpp`):** Windows local named pipes with current-user-SID/SYSTEM DACL, `PIPE_REJECT_REMOTE_CLIENTS`, overlapped cancellation and bounded timeouts; Linux Unix-socket source mirror with `0700` runtime directory, `0600` socket, `SO_PEERCRED` and `/proc/<pid>/exe` hashing (uncompiled/unqualified).
- **Capability and compiler integration (`runtime/src/capability_runtime.cpp`, `runtime/include/nirqoba/runtime/capability.h`, `compiler/lib/NVE/Provenance.cpp`):** `ipc.listen`/`ipc.connect` operations, `nrq_cap_ipc_server_create`/`nrq_cap_ipc_connect`, runtime operation catalog entries and mediated wrapper recognition; Windows driver links `advapi32.lib` for identity/security-descriptor APIs.
- **Audit (`runtime/src/audit_schema.cpp`, runtime emitters):** all fifteen `runtime.ipc_*` catalog events emitted with hashed resources, no secrets or payload contents, and fail-closed required mode.
- **Stdlib and fixtures (`lib/std/ipc.nrqba`, `tests/integration/positive/nve_ipc_stdlib`, `tests/integration/positive/nve_ipc_runtime_mediation`):** ownership-safe trust/server/session wrappers, mediated listen/connect and delegation APIs; both fixtures pass.
- **Tests (`tests/unit/ipc_protocol_test.cpp`, `tests/unit/ipc_runtime_test.cpp`, `tests/unit/ipc_isolated_peer_helper.cpp`, `tests/unit/ipc_audit_required_test.cpp`, `tests/CMakeLists.txt`):** protocol codec/replay/delegation tests, 15 adversarial runtime tests (substitution, tamper, replay, malformed/oversized, partial I/O, concurrency, rotation, expiry/revocation, delegation, isolated child, audit/redaction) and required-audit fail-closed test.
- **Benchmark (`benchmarks/ipc/`):** reproducible benchmark of framing, HMAC, handshake proof, HKDF, replay guard, delegation codec, authenticated handshake latency and 1 KiB/64 KiB message round trips; checked-in `results-1.276-beta.json` and README.
- **Documentation and version (`docs/nve/IPC_ARCHITECTURE.md`, `docs/nve/IPC_PROTOCOL.md`, `docs/nve/IPC_SESSIONS.md`, `docs/nve/IPC_DELEGATION.md`, `docs/runtime/secure-ipc.md`, `docs/stdlib/ipc.md`, `docs/stdlib/audit.md`, `docs/nve/EXECUTION_ISOLATION_DESIGN.md`, `docs/nve/{IMPLEMENTATION_STATUS,VERIFICATION_MATRIX}.md`, `docs/releases/VERSION_LOG_v2.md`, `reports/nve-1.276-beta.md`, `CMakeLists.txt`):** architecture, wire format, session/auth/replay, delegation, S7 integration, platform limits, C and stdlib APIs, audit coverage, verification matrix, qualification report and version label `1.276-beta` (numeric `0.431.0` unchanged).

---

## Version 1.268-beta

### Summary of Changes (since `1.262-beta`)

Release label `1.262-beta` -> `1.268-beta`. This milestone completes **NVE Phase S7: Execution Isolation and Process Boundary Security**. The runtime adds an explicitly opt-in process-isolation boundary behind `runtime/include/nirqoba/runtime/isolation.h` and `runtime/src/isolation_common.cpp`: an opaque `NrqIsolationPolicy` with secure defaults (cleared environment, max processes 1, 16 MiB per-stream output cap, network allowed, no wall/memory/CPU limit, no launch roots), validation, filesystem launch roots, guarantee bits, boundary information and termination reasons. Ordinary `nrq_process_*` launches keep their historical behaviour; only `nrq_process_spawn_isolated` and the stdlib isolated wrappers apply a policy. Windows x64 enforcement uses a per-child Job Object with kill-on-close, handle-list inheritance excluding unrelated parent handles, suspended create/assign/resume, process/memory/user-time limits, UI restrictions, a wall-clock watchdog and independent per-stream output caps; job CPU-limit termination is classified as `NRQ_ISO_REASON_CPU_LIMIT` only when a CPU limit was requested. A Linux source mirror (`runtime/src/process_linux.cpp`) covers process group, `PR_SET_PDEATHSIG`/`PR_SET_NO_NEW_PRIVS`, `setrlimit`, watchdogs, launch roots and audit events but is uncompiled and unqualified on the Windows host. Explicit filesystem roots constrain launch inputs (executable, working directory, output redirection), reject `..` traversal and Windows reparse-point components, and are not an OS filesystem jail. Explicit network DENY fails closed with `-NRQ_ISO_ERR_UNSUPPORTED` on both Windows and Linux rather than silently weakening the boundary. Runtime capabilities add operation `process.run.isolated` mapped to `process.exec`; `nrq_cap_process_run_isolated` polls the live authority lease during the run and terminates the isolated tree on revoke, expiry or release, returning the negative authority status without inheriting capability handles. The audit catalog adds eight `runtime.isolation_*` names; six are emitted (`isolation_policy_denied`, `isolation_launch`, `isolation_launch_failed`, `isolation_limit_exceeded`, `isolation_capability_revoked`, `isolation_cleanup`) and two remain catalog-only (`isolation_terminated`, `isolation_verification_failure`). Required-mode audit delivery failure fails closed with `-NRQ_ISO_ERR_AUDIT`, and environment values or secrets are never logged. The stdlib adds `lib/std/isolation.nrqba` (policy, boundary info, constants, guarantee bits and flag helpers) and isolated process wrappers (`spawn_isolated`, `run_isolated`, `run_isolated_runtime`, `Process.boundary_info`). A reproducible benchmark records ordinary, isolated default, isolated limits and captured-stdio spawn+wait costs plus policy create+validate cost. Windows x64 (`RelWithDebInfo`): focused `IsolationTest` **17/17**, `CapabilityRuntimeTest.ProcessRunIsolated` **8/8**, audit isolation tests **5/5**; stdlib smoke compilation/run passed; benchmark recorded in `benchmarks/isolation_runtime/results-1.268-beta.json`. Qualification details are in `reports/nve-1.268-beta.md`.

### Changes in the release

- **Runtime isolation ABI and policy (`runtime/include/nirqoba/runtime/isolation.h`, `runtime/src/isolation_common.cpp`, `runtime/src/isolation_internal.h`):** opt-in policy create/free, limits, environment/network modes, filesystem launch roots, validation, platform availability/guarantee queries, boundary info and reason/flag constants; secure defaults and negative `NRQ_ISO_ERR_*` errors.
- **Windows enforcement (`runtime/src/process_windows.cpp`):** per-child Job Object with kill-on-close, active-process limit, process/job memory and user-time limits, UI restrictions, explicit handle inheritance list, suspended create/assign/resume, wall-clock watchdog, independent per-stream output caps, truncation evidence, launch-root validation with reparse-point rejection, audit emission and revocation termination hook.
- **Linux source mirror (`runtime/src/process_linux.cpp`):** mirrored policy validation and enforcement shape with `setsid`, parent-death signal, no-new-privs, rlimits, process-group kill, watchdog, output caps, launch-root checks, audit and boundary info; uncompiled and unqualified on this host.
- **Capability integration (`runtime/include/nirqoba/runtime/capability.h`, `runtime/src/capability_runtime.cpp`):** `process.run.isolated` -> `process.exec` operation mapping and `nrq_cap_process_run_isolated` with live lease polling, revocation/expiry/release tree termination and no handle inheritance.
- **Audit integration (`runtime/src/audit_schema.cpp`, `runtime/src/isolation_internal.h`):** eight `runtime.isolation_*` catalog names, six emitted trusted runtime events, two reserved catalog-only names, required-mode fail-closed delivery and redaction.
- **Stdlib (`lib/std/isolation.nrqba`, `lib/std/process.nrqba`):** `isolation.Policy`, `IsolationBoundaryInfo`, constants, guarantee/reason/flag helpers, `Command.spawn_isolated` / `run_isolated`, free `process.run_isolated`, `process.run_isolated_runtime` and `Process.boundary_info`.
- **Tests (`tests/unit/isolation_test.cpp`, `tests/unit/capability_runtime_behavior_test.cpp`, `tests/unit/audit_components_test.cpp`, `tests/unit/isolation_sleeper_helper.cpp`, `tests/CMakeLists.txt`):** policy validation and fail-closed network deny, environment control, output caps and per-stream independence, wall timeout, process/CPU/memory limits, launch roots and reparse rejection, boundary info/policy copy, handle-inheritance exclusion, failed-launch cleanup, ordinary-path preservation, capability revoke/expiry/release termination, and audit redaction/required-mode/limit-cleanup evidence.
- **Benchmark (`benchmarks/isolation_runtime/`):** reproducible Windows x64 spawn-overhead harness and recorded `1.268-beta` results (ordinary mean ~25.27 ms, isolated default ~30.61 ms, isolated limits ~28.99 ms, isolated captured ~30.95 ms, policy create+validate ~0.000032 ms), with README methodology and limits.
- **Documentation and version (`docs/nve/EXECUTION_ISOLATION_DESIGN.md`, `docs/runtime/execution-isolation.md`, `docs/stdlib/isolation.md`, `docs/stdlib/audit.md`, `docs/nve/{IMPLEMENTATION_STATUS,VERIFICATION_MATRIX}.md`, `docs/releases/VERSION_LOG_v2.md`, `reports/nve-1.268-beta.md`, `CMakeLists.txt`):** design/qualification, usage guide, stdlib reference, audit catalog update, status and verification rows, release notes, qualification report and version label `1.268-beta`.

### Limits and non-claims

- Qualified on Windows x86_64 (`RelWithDebInfo`) only. The Linux isolation source mirror is not compiled, run or qualified in this milestone, and no namespace, seccomp, cgroup or container isolation is implemented. Debug is unsupported by design.
- Isolation is not a sandbox against hostile native/FFI code running in the parent process; FFI and native code remain trusted in-process code. Filesystem launch roots constrain launch inputs only and are not an OS filesystem jail. Network deny is unsupported fail-closed on Windows x64 and the Linux mirror; network allow leaves the child with its own OS network authority.
- Wall timeout, output caps, cleanup and capability lease polling are runtime-enforced by the parent and depend on the parent remaining alive and scheduled. CPU-limit termination latency is OS-dependent (several seconds observed for a 200 ms limit on Windows). The memory-limit test accepts either spawn failure or child exit for a 1 MiB policy.
- Capability mediation covers the single mediated isolated launch only; descendants are governed by the isolation policy and inherited handles are excluded. Six of eight isolation audit names are emitted; the other two remain reserved and uninstrumented paths produce no events. Auditing is evidence, not a policy engine.
- Benchmark numbers are single-host observations; process startup dominates and repeat runs showed an isolated delta of roughly 2.5-5.3 ms on the test host, not a portable performance guarantee.

---

## Version 1.262-beta

### Summary of Changes (since `1.254-beta`)

Release label `1.254-beta` -> `1.262-beta`. This milestone completes **NVE Phase S6: Supply Chain Trust & Compiler Audit Evidence**. The supply-chain metadata kernel adds canonical metadata and file digest primitives (`compiler/include/nirqoba/SupplyChain/Canonical.h`, `Digest.h`), build provenance and attestation documents (`BuildProvenance.h`, `Attestation.h`), signatures with trust store and policy (`Signature.h`, `Policy.h`), lockfile and project tree digest (`Lockfile.h`), authenticated rollback state (`RollbackState.h`), and artifact manifest verification (`ArtifactManifest.h`) behind `compiler/lib/SupplyChain/*.cpp`, with canonical parsing, integrity verification, and selective invalidation. S6 compiler audit events register compiler origin (`compiler.*`) in the audit event catalog and emit compiler-origin audit events through the capability-mediated audit API (`runtime/include/nirqoba/runtime/audit.h`, `runtime/src/audit_schema.cpp`, `runtime/src/audit_runtime.cpp`), with bounded evidence document loaders (`compiler/include/nirqoba/SupplyChain/EvidenceIO.h`, `compiler/lib/SupplyChain/EvidenceIO.cpp`) and a `require_audit` policy rule (`compiler/include/nirqoba/SupplyChain/Policy.h`, `compiler/lib/SupplyChain/Policy.cpp`). Project dependency metadata rejects unknown and duplicate dependency fields (`compiler/lib/Project/Manifest.cpp`). Supply-chain diagnostics add new diagnostic codes (`compiler/include/nirqoba/Diagnostics/Diagnostic.h`). NVE adds an incremental SHA-256 hasher for proof and certificate computation (`compiler/include/nirqoba/NVE/ProofCrypto.h`, `compiler/lib/NVE/ProofCrypto.cpp`). The driver captures resolved build inputs from the pipeline (`compiler/include/nirqoba/Driver/CompilationPipeline.h`, `compiler/lib/Driver/CompilationPipeline.cpp`), and the compiler CLI adds `nirqoba lock`, `nirqoba sign` and `nirqoba verify` while `nirqoba build` stages provenance, attestation, signature, rollback-state and lockfile checks in the same artifact transaction as the object and executable, emitting compiler audit events before publication (`compiler/lib/CLI/Driver.cpp`). Manifest dependency version and SHA-256 pins are enforced (`NRQ3077`). The Windows installer pins the embedded/override payload SHA-256 and size and enforces a per-scope `DisplayVersion` anti-rollback policy; the Linux installer adds an `NRQBPKG2` SHA-256 payload footer and an atomic installed-version record with version policy checks (`windows_installer/`, `linux_installer/`, nested repositories). The toolchain lock pins the Linux LLVM/MLIR SDK archive, bootstrap records local input digests, `scripts/verify_toolchain.ps1` fails closed before builds, and CI workflows drop write permissions and persisted checkout credentials (`toolchain/versions.lock.json`, `scripts/`, `.github/workflows/`). Windows x64 (`RelWithDebInfo`): S6 metadata kernel unit tests **29/29**, `CliTest` **32/32**, standalone supply-chain CLI e2e **12 scenarios passed**, `nirqoba_audit_env_test` passed, `InstallerSafetyTest` **9/9**, Linux installer Python tooling tests **13/13**, and toolchain verifier tamper/fetch-script fail-closed checks passed. Qualification details are in `reports/nve-1.262-beta.md`.

### Changes in the release

- **Supply-chain metadata kernel (`compiler/include/nirqoba/SupplyChain/Canonical.h`, `compiler/include/nirqoba/SupplyChain/Digest.h`, `compiler/include/nirqoba/SupplyChain/BuildProvenance.h`, `compiler/include/nirqoba/SupplyChain/Attestation.h`, `compiler/include/nirqoba/SupplyChain/Signature.h`, `compiler/include/nirqoba/SupplyChain/Policy.h`, `compiler/include/nirqoba/SupplyChain/Lockfile.h`, `compiler/include/nirqoba/SupplyChain/RollbackState.h`, `compiler/include/nirqoba/SupplyChain/ArtifactManifest.h`, `compiler/include/nirqoba/SupplyChain/EvidenceIO.h`, `compiler/include/nirqoba/SupplyChain/AuditEmitter.h`, `compiler/lib/SupplyChain/Canonical.cpp`, `compiler/lib/SupplyChain/Digest.cpp`, `compiler/lib/SupplyChain/BuildProvenance.cpp`, `compiler/lib/SupplyChain/Attestation.cpp`, `compiler/lib/SupplyChain/Signature.cpp`, `compiler/lib/SupplyChain/Policy.cpp`, `compiler/lib/SupplyChain/Lockfile.cpp`, `compiler/lib/SupplyChain/RollbackState.cpp`, `compiler/lib/SupplyChain/ArtifactManifest.cpp`, `compiler/lib/SupplyChain/EvidenceIO.cpp`, `compiler/lib/SupplyChain/AuditEmitter.cpp`, `compiler/CMakeLists.txt`):** canonical metadata and file digest primitives, build provenance and attestation documents, signatures with trust store and policy, lockfile and project tree digest, authenticated rollback state, artifact manifest verification, bounded evidence document loaders, compiler audit event emitter, supply-chain metadata kernel library target.
- **Compiler audit events (`runtime/include/nirqoba/runtime/audit.h`, `runtime/src/audit_schema.cpp`, `runtime/src/audit_schema.h`, `runtime/src/audit_runtime.cpp`):** compiler origin registration in the audit event catalog, compiler-origin audit event emission API, schema and runtime support for `compiler.*` event names.
- **Project metadata (`compiler/lib/Project/Manifest.cpp`):** reject unknown and duplicate dependency fields in project manifests.
- **NVE crypto (`compiler/include/nirqoba/NVE/ProofCrypto.h`, `compiler/lib/NVE/ProofCrypto.cpp`):** incremental SHA-256 hasher for proof and certificate computation.
- **Driver (`compiler/include/nirqoba/Driver/CompilationPipeline.h`, `compiler/lib/Driver/CompilationPipeline.cpp`):** capture resolved build inputs from the pipeline.
- **CLI (`compiler/lib/CLI/Driver.cpp`, `compiler/lib/SupplyChain/EvidenceIO.cpp`):** `nirqoba lock`, `nirqoba sign` and `nirqoba verify`; `build`/`verify` evidence options (`--provenance`, `--attestation`, `--signature`, `--key-file`, `--trust-store`, `--policy`, `--lockfile`, `--require-lockfile`, `--rollback-state`, `--product`, `--version`); atomic evidence write and staging in the artifact transaction; compiler audit emission before publication with fail-closed `NRQ5022` on configured sink refusal.
- **Diagnostics (`compiler/include/nirqoba/Diagnostics/Diagnostic.h`):** supply-chain diagnostic codes (`NRQ3077`, `NRQ5017`-`NRQ5022`) and usage/failure exit codes for the new commands.
- **Windows installer (`windows_installer/`, nested repository):** generated payload header with payload SHA-256 and size verified for embedded and `--payload` buffers before extraction; per-scope `DisplayVersion` release-label parser/comparator and install-version policy (downgrade/malformed refusal, administrator bypass, reinstall/upgrade/uninstall-then-older allowed).
- **Linux installer (`linux_installer/`, nested repository):** `NRQBPKG2` 56-byte SHA-256 payload footer (legacy `NRQBPKG1` fails closed), payload reader verification and `--check-payload`; bounded `.nirqoba-installed-version` record checked before extraction and before commit and committed atomically with the installation tree.
- **Toolchain and CI (`toolchain/versions.lock.json`, `scripts/bootstrap.ps1`, `scripts/verify_toolchain.ps1`, `scripts/build.ps1`, `scripts/fetch_llvm_linux.sh`, `.github/workflows/ci.yml`, `.github/workflows/compiler-quality.yml`):** `llvm_linux` archive SHA-256/size pin, fail-closed Linux SDK fetch script, bootstrap `inputDigests`, resolved-toolchain verification and build refusal (exit `4`), top-level `permissions: contents: read`, `persist-credentials: false`, and explicit CI verification steps.
- **Documentation (`docs/nve/SUPPLY_CHAIN_DESIGN.md`, `docs/compiler/supply-chain-cli.md`, `docs/compiler/toolchain-integrity.md`, `docs/compiler/installer-integrity.md`, `docs/compiler/cli.md`):** canonical formats, trust distinctions, CLI reference, installer integrity and toolchain/CI limits.
- **Tests (`tests/unit/supply_chain_canonical_test.cpp`, `tests/unit/supply_chain_evidence_test.cpp`, `tests/unit/supply_chain_lockfile_test.cpp`, `tests/unit/supply_chain_rollback_test.cpp`, `tests/unit/supply_chain_signature_test.cpp`, `tests/unit/audit_runtime_test.cpp`, `tests/unit/audit_schema_test.cpp`, `tests/CMakeLists.txt`):** S6 metadata kernel unit tests (canonical, evidence, lockfile, rollback, signature), compiler-origin event emission and failure paths.
- **Documentation and version (`docs/stdlib/audit.md`, `docs/releases/VERSION_LOG_v2.md`, `CMakeLists.txt`):** compiler event emission and catalog boundary documentation, release label `1.262-beta`.

### Limits and non-claims

- Supply-chain trust metadata verifies integrity and provenance of project inputs; it does not validate the correctness or security of external dependencies themselves. No universal supply-chain immunity is claimed. Integrity digests detect corruption and unsigned edits; provenance is not authentic until signed or bound by a signed attestation; `reproducibility` is always emitted as `not-verified` because the COFF timestamp is not normalized.
- Compiler audit events cover only instrumented compiler paths; the eleven emitted `compiler.*` events are listed in `docs/stdlib/audit.md` and the remaining four catalog names are reserved, not claimed. Uninstrumented code paths produce no audit events.
- Incremental SHA-256 is a computation primitive, not a proof of content authenticity by itself; hashing the output of a compromised compiler or toolchain does not make it safe, and local trust stores, policies and HMAC keys are not protected from an attacker who can rewrite them.
- Supply-chain diagnostics are reported by the compiler; they do not mediate FFI, native code, or external tool behavior. Anti-rollback state cannot detect an attacker who restores a complete older authentic state within the same trust domain; evidence path checks and rollback updates are not atomic against a local attacker swapping files.
- Installer payload digests and version records are integrity and local policy checks, not code signing; installer executables are not rebuilt or end-to-end run in S6, Linux installer runtime remains unqualified, and Windows installer helper tests plus compile checks are the qualification evidence. Toolchain input digests are local observations covering only listed files; GitHub workflow changes are not yet validated on Linux runners and actions/apt/pip inputs are not hash-pinned.
- Qualified on Windows x86_64 (`RelWithDebInfo`) only for the compiler kernel/CLI; Linux installer runtime and Linux CI runs are unqualified; Debug is unsupported by design.

---

## Version 1.254-beta

### Summary of Changes (since `1.247-beta`)

Release label `1.247-beta` -> `1.254-beta`. This milestone completes **NVE Phase S5: Structured Security Auditing and Tamper Evidence**. The audit runtime adds a versioned, canonical JSON Lines event schema and catalog behind `runtime/include/nirqoba/runtime/audit.h`, with fixed field order, strict parsing, application/runtime origin separation, HMAC-SHA256 hash-chained records, derived key IDs, record/anchor key rotation with historical verification rings, and canonical signed checkpoint files written through temporary-file atomic replace. Verification checks retained archives and the active chain, canonical encoding, schema version, duplicate IDs, key availability and anchor agreement; independently held checkpoints support rollback, truncation, deletion-gap and full-log-replacement detection without claiming protection against an attacker who controls every trust anchor and key. Storage supports exclusive writer locking, durable flush-before-success and buffered modes, torn-tail recovery, log rotation/retention, counted backpressure, explicit failure status and required-mode failure propagation (`NRQ_CAP_ERR_AUDIT`). Sensitive values are not recorded: resources are SHA-256 hashed, fields are restricted to safe printable ASCII, keys are never logged, and environment configuration fails closed. `lib/std/audit.nrqba` exposes capability-mediated configure/read/status operations plus optional `app.*` emission and best-effort key forgetting. Runtime instrumentation emits selected capability, secret, crypto, audit lifecycle, runtime.init and NVE runtime-guard/rejection events; catalog-only names (including all `compiler.*` entries) are reserved and explicitly not claimed as emitted coverage. The reproducible `benchmarks/audit_s5` benchmark reports nearest-rank p50/p95/p99 batch sample percentiles and recorded Windows x64 results are in `benchmarks/audit_s5/results-1.254-beta.json`. Focused validation passed: 61/61 audit unit tests, the audit environment suite, 21/21 capability-runtime tests, 4/4 `nve_audit_*` integration fixtures, 21/21 crypto tests, 74/74 allocator tests and 114/114 S3/S4/capability integration regressions. Windows x86_64 `RelWithDebInfo` is qualified; Linux audit storage/runtime sources are mirrored but unqualified; Debug is unsupported by design. Numeric project version remains `0.431.0`. Qualification details are in `reports/nve-1.254-beta.md`. No threat-related document was created, copied, staged or committed in this repository.

### Changes in the release

- **Runtime (`runtime/include/nirqoba/runtime/audit.h`, `runtime/src/{audit_schema,audit_runtime,audit_storage_windows,audit_storage_linux,audit_internal}.*`):** versioned event schema/catalog, deterministic canonical serialization and strict parsing, HMAC-SHA256 record chain, key/anchor-key rotation and verification rings, signed canonical checkpoints, configured/exported/offline checkpoint verification, durable/buffered platform storage, exclusive locking, torn-tail recovery, rotation/retention, backpressure, required-mode failure handling, scalar status query, environment auto-configuration and best-effort key zeroization.
- **Standard library (`lib/std/audit.nrqba`):** capability-mediated `configure_runtime`, `read_runtime` and `status_runtime`, optional application event emission, status/error constants, key forgetting and deterministic teardown behavior.
- **Component integration (`runtime/src/capability_runtime.cpp`, `runtime/src/allocator_{windows,linux}.cpp`, `runtime/src/crypto_runtime.cpp`, `runtime/src/nve_runtime.cpp`, `runtime/src/io_windows.cpp`):** trusted audit evidence for capability decisions/administration, secure-memory lifecycle, crypto key lifecycle and verification/auth failures, runtime initialization, audit lifecycle and NVE runtime guard/rejection outcomes without changing enforcement behavior or fixed diagnostics.
- **Tests (`tests/unit/audit_{schema,canonical,storage,runtime,components}_test.cpp`, `tests/unit/audit_env_test.cpp`, `tests/unit/capability_runtime_behavior_test.cpp`, `tests/integration/{positive,negative}/nve_audit_*`):** schema/field safety, deterministic canonical encoding/parsing, storage failures and recovery, checkpoints/rollback/truncation, key rotation/wipe, concurrency, environment configuration, required mode, capability denials/redaction and NVE/component event coverage.
- **Benchmark and reports (`benchmarks/audit_s5/benchmark.cpp`, `benchmarks/audit_s5/README.md`, `benchmarks/audit_s5/results-1.254-beta.json`, `reports/nve-1.254-beta.md`):** reproducible Windows x64 measurements with nearest-rank median/p95/p99 batch latency samples, storage growth, concurrency, checkpoint and export+verify costs, and S5 qualification report.
- **Documentation and version (`docs/stdlib/audit.md`, `docs/nve/{IMPLEMENTATION_STATUS,VERIFICATION_MATRIX}.md`, `docs/releases/VERSION_LOG_v2.md`, `CMakeLists.txt`):** user API/coverage/trust-boundary documentation, S5 status and verification rows, release notes and version label `1.254-beta`.

### Limits and non-claims

- Implementation is qualified on Windows x86_64 (`RelWithDebInfo`) only; Linux audit storage/runtime sources are mirrored but not qualified in this milestone; Debug is unsupported by design.
- A local HMAC chain proves consistency only while the record key and trust boundary remain trusted; it does not prevent an attacker who controls the log and every locally stored key/checkpoint from replacing the whole history. Independent checkpoints detect rollback, truncation, deletion gaps and replacement only while the anchor and anchor key are outside the attacker's control. With no anchor, verification is explicitly unanchored; with a local-only anchor, an attacker controlling host, log, anchor and keys can rewrite them together.
- Coverage is limited to actual emitters; `compiler.*` and the other catalog-only names listed in `docs/stdlib/audit.md` are reserved and not emitted in this milestone. No comprehensive auditing of uninstrumented components is claimed.
- Timestamps are not protected against clock manipulation; durability depends on the storage device, filesystem and OS honoring flush semantics; key zeroization is best-effort and cannot erase caller, OS, external-backup or hardware copies.
- Benchmark numbers are single-host observations for this milestone, not portable performance guarantees.

---

## Version 1.247-beta

### Summary of Changes (since `1.242-beta`)

Release label `1.242-beta` -> `1.247-beta`. This milestone completes **NVE Phase S4: Cryptography and Secure Communication**. The cryptography runtime adds one compile-time-selected provider behind `runtime/include/nirqoba/runtime/crypto.h`: Windows CNG/BCrypt with Crypt32 for certificate and RSA public-key handling (`windows-cng`, qualified) and an OpenSSL source mirror (`openssl`, unqualified). Capability discovery, explicit error semantics and fail-closed provider selection have no runtime fallback or silent downgrade. The standard library adds provider-backed CSPRNG APIs (`random_bytes`, `random_nonce`, `new_aead_nonce`, `random_u64`), explicit separation from the non-cryptographic Xoshiro256** `random.Rng`, one-shot HMAC-SHA256/512, RFC 5869 HKDF-SHA256 (1..8160 bytes), AES-256-GCM with 12-byte nonce and 16-byte tag, constant-time equality, certificate-chain/hostname verification, RSA-PSS/SHA-256 verification (salt 32, RSA >= 2048 bits) and a provider-backed `crypto.Key` lifecycle (generate/import/export/non-exportable/HKDF derive/TTL expiry/rotate/revoke/destroy/status/fingerprint/key-bound HMAC+AEAD/Drop). S3 secure memory is bridged with `secret.copy_bytes`, and NVE treats CSPRNG output and key creation as secret sources while preserving secret origin through crypto transforms (`NRQ4110`/`NRQ3060`). The existing TLS client is preserved with a TLS 1.2..TLS 1.3 policy, strong-suite selection, mandatory chain and hostname verification, downgrade and invalid-certificate rejection, policy metadata and runtime capability mediation (`tls.connect` -> `net.connect`, `nrq_cap_tls_connect`, `TlsStream.connect_runtime`, `TlsError.AuthorityDenied`). `CryptoRuntimeTest` is 21/21; new integration fixtures cover KATs, boundaries, key lifecycle, secure-memory bridge, certificate/signature failures, NVE secret flow, TLS policy and runtime-mediated TLS. Optimized `-O2` and `-O2 --ipo=aggressive` IR and machine object relocations retain key destruction and secure allocate/zero/release call order. Benchmarks and results are in `benchmarks/crypto/` and qualification details are in `reports/nve-1.247-beta.md`. Windows x86_64 `RelWithDebInfo` is qualified; Linux OpenSSL source is mirrored but unqualified; Debug remains unsupported by design. Numeric version remains `0.431.0`. No threat-related document was created, copied, staged or committed in this repository.

### Changes in the release

- **Runtime (`runtime/include/nirqoba/runtime/crypto.h`, `runtime/src/crypto_runtime.cpp`, `runtime/src/crypto_windows.cpp`, `runtime/src/crypto_linux.cpp`, `runtime/src/capability_runtime.cpp`, `runtime/src/socket_windows.cpp`, `runtime/src/tls_openssl.cpp`):** provider interface, capability discovery, SHA-256/512, CSPRNG, HMAC, HKDF, AES-256-GCM, constant-time equality, opaque key register with TTL/exportability/non-exportable keys/rotation/revocation/destruction/in-flight waiting, certificate and RSA-PSS verification, TLS policy metadata, Schannel strong-crypto policy and OpenSSL minimum/maximum protocol, cipher and renegotiation policy, plus runtime-mediated TLS connect authority.
- **Standard library (`lib/std/crypto.nrqba`, `lib/std/random.nrqba`, `lib/std/secret.nrqba`, `lib/std/tls.nrqba`, `lib/std/http.nrqba`):** new `crypto` APIs and `Key` class, documented CSPRNG wrappers separate from ordinary PRNGs, `secret.copy_bytes` secure-memory bridge, TLS policy query functions, `TlsStream.connect_runtime` and `TlsError.AuthorityDenied` mapped through `http`.
- **Compiler/NVE (`compiler/lib/NVE/Provenance.cpp`):** runtime operation `tls.connect` mapped to `net.connect` with runtime-mediated call catalog entry, plus crypto secret sources and transforms so CSPRNG output, key handles and key-derived values remain secret-classified until an explicit `secret.declassify` boundary.
- **Tests (`tests/unit/crypto_runtime_test.cpp`, `tests/integration/{positive,negative}/...`):** official vectors and edge cases, certificate/signature negative fixtures, key lifecycle/concurrency tests, bounds/malformed-input cases, secret-flow advisory/enforce fixtures, TLS policy and runtime-mediated TLS authority/verification fixtures.
- **Benchmarks and reports (`benchmarks/crypto/...`, `reports/nve-1.247-beta.md`):** reproducible crypto/TLS benchmark and IR/machine retention checker with recorded Windows x64 results.
- **Documentation and version (`docs/stdlib/{crypto,tls}.md`, `docs/nve/{IMPLEMENTATION_STATUS,SECRET_HANDLING_DESIGN,RUNTIME_CAPABILITY_API,CAPABILITY_SECURITY_DESIGN,VERIFICATION_MATRIX}.md`, `docs/releases/VERSION_LOG_v2.md`, `CMakeLists.txt`):** S4 user and design documentation, implementation status, verification matrix rows, release label `1.247-beta`.

### Limits and non-claims

- Implementation is qualified on Windows x86_64 (`RelWithDebInfo`) only; Linux OpenSSL source mirrors the provider/TLS policy but is not compiled/qualified in this milestone; Debug is unsupported by design.
- Zeroization is best-effort and cannot erase copies in registers, stack spills, compiler temporaries, caller lists, provider-internal copies, external backups or hardware. Non-exportable keys remain inside the provider boundary for runtime use; no hardware-backed key guarantee is claimed beyond provider capabilities.
- No constant-time execution guarantee for surrounding Nirqoba code, no password-hashing API, no application-level secure-channel protocol beyond existing TLS, no automatic memory encryption, and no separate CRL/OCSP revocation configuration guarantee. A valid signature proves integrity and key possession, not that signed content is safe.
- Benchmark numbers are single-host measurements for the milestone, not portable performance guarantees.

---

## Version 1.242-beta

### Summary of Changes (since `1.234-beta`)

Release label `1.234-beta` -> `1.242-beta`. This milestone completes **NVE Phase S3: Secret Ownership, Lifecycle and Secure Memory Completion**. It builds on Phase 8.2 secret classification and the existing HMMM/CDMM owned-pointer model and secure-allocation family without adding a parallel ownership system or allocator. `lib/std/secret.nrqba` gains explicit storage wrappers `secret.acquire<T>`, `secret.zero<T>`, `secret.release<T>` and `secret.duplicate<T>` over `memory.secure_allocate`/`secure_zero`/`secure_release`, with resource-domain pointer forms `owned secure T*`, `borrow mut secure T*` and `borrow secure T*`. Sema tracks explicit release and move state on symbols and aggregate fields, merges only facts holding on every branch, and rejects use after release, distinct secure use-after-move, double release, release through or while holding a borrow, wrong-domain release, resizing, implicit duplication and released aggregate-field access; explicit field release transfers and nulls the slot so aggregate drop does not double-release, and local owned secure pointers receive lexical cleanup on scope exit and early return. Secure storage cannot cross FFI/variadic/external boundaries (`NRQ3076`) or remain owned across `await` (`NRQ3039`); capturing thread closures are rejected (`NRQ3015`), direct secret thread-closure payloads propagate to the closure disclosure obligation, and `secret.declassify` remains capability-gated (`NRQ3072` under runtime capability `require`). Secret-flow provenance continues through acquired, duplicated, returned, wrapper, generic, aggregate-field, list-container, closure-capture and thread-closure paths (`NRQ3060` under enforce). New diagnostics `NRQ3075` (secret lifecycle violation) and `NRQ3076` (secure memory violation) sit beside existing `NRQ3060`. The Windows allocator runtime (mirrored in Linux source) validates secure allocation size/alignment/overflow, callback failure, zero ownership/range/race state with partial prefixes, and release of live tracked allocations with full-size zeroization after partial zeroing; invalid/shared/non-secure/double/racing/non-LIFO release paths fail closed. Windows x64: 85/85 `nve_secret_*` integration fixtures (45 positive, 40 negative), focused filter 124/124, `AllocatorTest` 74/74 including new S3 failure/zeroization/duplicate tests, `SymbolTableTest` 4/4, and raw/`-O2 --ipo=aggressive` IR checks retaining secure-zero/secure-duplicate/secure-release calls passed. Five confirmed S3 gap-review findings were remediated with regression coverage (full-count-only provenance clear, recursive secure-source facts, pointee-only reset/invalidate, validated secure duplication primitive, and descendant-aware released secure-field aggregate checks). A reproducible S3 benchmark records compile/runtime lifecycle measurements (`benchmarks/nve/results-secret-1.242-beta.json`; see `reports/nve-1.242-beta.md`). The runtime code is qualified on Windows x86_64 only; Linux runtime source is structurally mirrored but unqualified; Debug remains unsupported by design; numeric project version remains `0.431.0`. There is no universal erasure, encryption, constant-time execution or runtime taint tracking. No security workpaper or threat-related document was created, copied, staged or committed in this repository.

### Changes in the release

- **Standard library (`lib/std/secret.nrqba`):** explicit `acquire`, `zero`, `release` and `duplicate` wrappers over the existing secure-allocation runtime family, with null/failure behavior and independent duplicate ownership; `duplicate` delegates to `memory.secure_duplicate<T>` for validated bounded copying.
- **Compiler and diagnostics (`compiler/lib/Sema/TypeChecker.cpp`, `compiler/lib/NVE/Provenance.cpp`, `compiler/lib/NVE/...`, `compiler/include/nirqoba/Diagnostics/Diagnostic.h`):** `owned secure`/`borrow [mut] secure` resource domains, release/move state tracking and branch joins including aggregate fields, secure lifecycle and boundary checks, FFI/await/thread-closure restrictions, generic-call resolution fix for monomorphized signatures, and propagation of secret provenance through acquired/duplicated/returned/wrapper/aggregate/container/closure/thread-closure flows. Adds `NRQ3075` (`kSecretLifecycleViolation`) and `NRQ3076` (`kSecureMemoryViolation`).
- **Runtime (`runtime/src/allocator_windows.cpp`, `runtime/src/allocator_linux.cpp`, `runtime/include/nirqoba/runtime/allocator.h`):** validated secure allocation (zero/alignment/overflow rejection with no registry entry, allocator usable after callback failure), validated secure duplicate (live tracked secure source, interior/non-secure/shared/released/oversized rejection, independent tracked owner, source unchanged, null source/zero bytes/allocation failure returns null and clears source in-flight state), validated secure zero (null/overflow/untracked/interior/non-secure/shared/racing/oversized rejection, partial prefix support), and validated secure release (null no-op, full-size zeroization after partial zero, invalid/shared/non-secure/double/racing/non-LIFO fail-closed, registry lock released before deallocation callback). The Linux source mirrors these checks but is not compiled or qualified here.
- **Gap-review remediation:** literal allocation sizes tracked through provenance joins/summaries/parameter-dependent effects so only a full literal reset clears classification; recursive secure-source facts through casts, both conditional branches, secure pointer/pointee/cleanup domains, producers, returns, roots and released fields for FFI/`memory.reallocate`/`memory.deallocate`; pointee-only reset/invalidate without pointer-slot fallback while container clear keeps fallback; released secure fields invalidate containing subaggregates and reject aggregate/array moves; compiler Sema/verifier/lowering/runtime-attribute/memory-safety/provenance integration for `memory.secure_duplicate<T>`.
- **Tests (`tests/integration/{positive,negative}/nve_secret_*`, `tests/unit/{allocator,symbol_table}_test.cpp`):** 20 new gap-review fixtures bringing the suite to 85 `nve_secret_*` fixtures (45 positive, 40 negative), plus allocator unit tests for doomed requests, callback failure, full-buffer zeroization after partial prefix zero and secure duplication, and a symbol-table test for released-subaggregate invalidation. Focused filter 124/124, `AllocatorTest` 74/74, `SymbolTableTest` 4/4.
- **Benchmark (`benchmarks/nve/run_secret_benchmark.py`, `benchmarks/nve/results-secret-1.242-beta.json`, `benchmarks/nve/README.md`):** four S3 lifecycle workloads under `--nve-policy=enforce` in `-O2` and `-O2 --ipo=aggressive`, IR call-retention checks including tail calls, and process-handle ownership fix.
- **Documentation and version (`docs/nve/{SECRET_HANDLING_DESIGN,SEMANTICS,MEMORY_SAFETY_INTEGRATION,VERIFICATION_MATRIX,IMPLEMENTATION_STATUS}.md`, `docs/memory/{management,allocators}.md`, `docs/releases/VERSION_LOG_v2.md`, `CMakeLists.txt`, `reports/nve-1.242-beta.md`):** S3 design/semantics/memory-safety/verification sections, ordinary memory documentation updates, implementation status update, release label `1.242-beta`, and qualification report.

### Limits and non-claims

- No universal erasure: zeroization and release cover only bytes in the tracked secure allocation. Copies made before/during its life, aliases, compiler values, registers, stack spills, temporaries, allocator caches, external libraries, OS/syscall behavior and hardware remain outside any erasure claim.
- No encryption, constant-time execution, side-channel protection, memory encryption or runtime taint tracking. `classify` does not move ordinary values into secure storage or inject cleanup.
- Implementation is qualified on Windows x86_64 only; Linux runtime source mirrors the validation but is not compiled/qualified, non-Windows targets are unqualified, and Debug is unsupported by design. Known clear-failure limitations: the parser does not accept a resource-domain qualifier on a `borrow source` return type; generic `secret.*` wrappers over aggregate-owned secure pointer fields can fail with a borrow/lifetime `NRQ3015` mismatch; reinitializing an owned field after explicit release is rejected with `NRQ3015`; and propagation through a nested call inside a capture-free thread closure was not confirmed (capturing thread closures are rejected). No universal security or performance guarantee is claimed.

---
## Version 1.234-beta

### Summary of Changes (since `1.231-beta`)

Release label `1.231-beta` -> `1.234-beta`. This milestone completes **NVE Phase S2: Explicit Runtime Capability Enforcement and Authority Isolation**. It extends the existing compile-time capability model (`@capability`, `@requires`, `Capability` tokens, attenuation and revocation) with an explicit runtime authority path and leaves static-only capability programs with zero runtime capability guards, registry lookups or hidden metadata. Source deliberately selects runtime mediation through `capability.RuntimeCapability`, `capability.bind`, `capability.use runtime(token, "op", resource[, ttl])` (desugaring to `capability.use_runtime`) and mediated `fs`/`env`/`net`/`process` `*_runtime` wrappers. The runtime registry issues opaque handles bound to one exact operation and resource with monotonic leases, attenuation with parent-deadline inheritance, authority-root linearized revocation against concurrent operations, non-reusable release tombstones, captured filesystem identity for open/verify TOCTOU defense, and integer/pointer handoff bridges that carry no authority without a live registry entry. Capability runtime policy is selected with `--capability-runtime=<optional|require>` or root manifest `[capability] runtime`, with CLI > manifest > default `optional` precedence; `require` fails closed with `NRQ3072` on static-only/FFI/indirect paths and `NRQ3073` on unqualified targets, while reserved `nrq_cap_*` symbols are restricted with `NRQ3074`. Windows x64 (`RelWithDebInfo`): 15/15 runtime behavior tests, 8/8 `NveCapability` unit tests, 24/24 `nve_capability_runtime` integration fixtures (12 positive, 12 negative), and focused IR inspection at raw and `-O2 --ipo=aggressive` output passed. A new reproducible benchmark measured guard overhead, OS mediation, C++ allocation counts, observed I/O operation counts, contention throughput and revocation latency (see `reports/nve-1.234-beta.md`). Native Linux runtime capability enforcement remains unqualified and fails closed; Debug remains unsupported by design; numeric project version remains `0.431.0`. No security workpaper or threat-related document was created, copied, staged or committed in this repository.

### Changes in the release

- **Runtime ABI and registry (`runtime/include/nirqoba/runtime/capability.h`, `runtime/src/capability_runtime.cpp`):** opaque registry-backed handles, `nrq_cap_runtime_supported`, `nrq_cap_bind`, `nrq_cap_status`, token encode/decode bridges, `nrq_cap_revoke`, `nrq_cap_release`, `nrq_cap_attenuate`, and mediated `nrq_cap_fs_read_text`, `nrq_cap_fs_write_text`, `nrq_cap_env_read`, `nrq_cap_env_exists`, `nrq_cap_env_set`, `nrq_cap_env_remove`, `nrq_cap_net_tcp_connect` and `nrq_cap_process_run`. Deployment allow-list `NIRQOBA_NVE_CAPABILITIES` is read once per process. Per-operation resource comparison uses a non-allocating `string_view` check.
- **Standard library (`lib/std/{capability,fs,env,net,process}.nrqba`):** `RuntimeCapability`, `bind`, `use_runtime`, `runtime_supported`, `status`, `revoke_runtime`, `release`, `attenuate_runtime`, `runtime_handle`, `from_handle`, `runtime_token`, `from_token`, and mediated `fs.read_text_runtime`, `fs.write_text_runtime`, `env.var_runtime`, `env.exists_runtime`, `env.set_runtime`, `env.remove_runtime`, `net.tcp_connect_runtime` and `process.run_runtime`.
- **Compiler (`compiler/lib/Frontend/Parser.cpp`, `compiler/lib/Sema/TypeChecker.cpp`, `compiler/lib/NVE/Provenance.cpp`, `compiler/lib/NVE/CapabilityRuntime.cpp`, `compiler/lib/Project/Manifest.cpp`, `compiler/lib/CLI/Driver.cpp`):** explicit runtime sugar parsing with default/explicit TTL preservation, runtime API opt-in for handoff bridges, reserved `nrq_cap_*` symbol enforcement, runtime operation catalog mapping, capability runtime policy parsing/precedence, and require-mode fail-closed diagnostics `NRQ3072`-`NRQ3074` plus static capability mismatch `NRQ3063`.
- **Tests (`tests/unit/capability_runtime_behavior_test.cpp`, `tests/unit/nve_capability_test.cpp`, `tests/integration/{positive,negative}/nve_capability_runtime_*`):** runtime registry/forgery/token tests, parser sugar TTL tests, and 24 integration fixtures covering allow-list denial, attenuation, leases, environment/network/process mediation, thread handoff, zero static-only overhead, IR preservation, sugar validation, capability mismatch and require-mode rejection.
- **Benchmark, docs and version (`benchmarks/capability_runtime/`, `docs/nve/RUNTIME_CAPABILITY_API.md`, `docs/nve/OPT_IN_POLICY.md`, `docs/nve/IMPLEMENTATION_STATUS.md`, `docs/releases/VERSION_LOG_v2.md`, `CMakeLists.txt`):** reproducible Windows benchmark, user-facing API/operation/error/platform documentation, opt-in contract update, implementation status update, release label `1.234-beta`, and phase report `reports/nve-1.234-beta.md`.

### Limits and non-claims

- Runtime capability enforcement is implemented and qualified on Windows x86_64 only. Non-Windows builds report `runtime_supported() == false` and explicit runtime operations fail closed with `-5`; `require` mode fails compilation with `NRQ3073`.
- Enforcement covers only the reviewed mediated operation catalog. It is not an OS sandbox and does not mediate FFI/native code, device/sensor/actuator access, cryptographic key or protected storage, filesystem operations outside mediated read/write, network listening/binding, or process arguments, environment, working directory and inherited handles.
- Static capability tokens remain compile-time evidence only. Runtime handles are process-local registry entries and must not be serialized or treated as portable credentials. Stale copies report `-10` after release; non-Windows qualification and Debug support remain deferred by design. No universal security, isolation or performance guarantee is claimed.

---

## Version 1.231-beta

### Summary of Changes (since `1.226-beta`)

Release label `1.226-beta` -> `1.231-beta`. This milestone completes **Phase S0: Security Foundations and Architectural Reconciliation** and **Phase S1: Sealed Immutable State**. It adds the contextual `seal` construct for permanent immutability after successful initialization: sealed declarations (`seal T x = expr;` / inferred `seal x = expr;`) and one-time `seal x;` transitions on fully initialized mutable locals. `seal` is distinct from `const`, `readonly T&`, and copy-on-write tracked working values. Sema and symbol state track may-be/definitely sealed state through branches, loops, generics, and modules; mutation through direct fields/indexes, aliases, pointers, references, containers, method receivers, closures, callbacks, async/channel handoffs, FFI, and escaping borrows is rejected with actionable `NRQ3071` (and `NRQ3043` for closure capture). Partial initialization, parameters, outer-loop bindings, live aliases, double sealing, non-sealable types, and non-copyable sealed moves/returns are rejected; plain copyable sealed values may be copied independently. TIR records a no-runtime `tir.seal` marker and verifies sealed storage roots through the CFG; MLIR lowers it as a no-op with `nirqoba.sealed_slots`; LLVM/optimization/LTO carry no sealed metadata or runtime checks. NVE verification extensions integrate seal as no-op/state handling without a competing verifier. Focused sealed/non-sealed comparison produced byte-identical LLVM IR and object code (706-byte object, 137216-byte executable; `-O0`/`-O3` outputs equal). Windows x64 (`RelWithDebInfo`): 15/15 new `seal_` integration cases (7 positive, 8 negative, 1 MLIR marker), 47/47 TIR unit tests, 329/329 NVE-filtered unit tests, and focused regressions for readonly/const (67/67), closures (32/32), generics (131/131), FFI/extern (39/39), list collections (7/7), and borrowed returns/mutable borrows (29/29). A full unit-suite run did not finish within the 295-second command window; focused suites above were used. Linux qualification remains deferred, Debug remains unsupported, and numeric project version remains `0.431.0`. No security workpaper or threat analysis document was created, staged, or committed in this repository.

### Changes in the release

- **Phase S0 reconciliation:** documented the unified architecture and ownership boundaries in `docs/architecture/decisions/0004-sealed-immutable-state.md` and reconciled the NVE status header while preserving historical reports and sections in `docs/nve/IMPLEMENTATION_STATUS.md`. NVE remains responsible for verification, provenance, capability, resource, concurrency, constant-time, proof/TV, FFI-trust, and dependency-trust; `seal` extends existing ownership/borrow semantics and NVE verification instead of creating a competing system. Private threat/attack workpapers were maintained only outside the repository.
- **Frontend and Sema (`compiler/include/nirqoba/Frontend/Ast.h`, `Parser.{h,cpp}`, `AstPrinter.cpp`, `GenericInstantiation.cpp`, `Comptime.cpp`, `Sema/SymbolTable.{h,cpp}`, `Sema/TypeChecker.{h,cpp}`, `Diagnostics/Diagnostic.h`):** contextual `seal` parsing/AST, generic and comptime handling, sealed symbol state and path diagnostics `NRQ3071`, initialization/transition validation, alias-aware mutation rejection, immutable-borrow/returned-borrow hardening for sealed-derived state, closure capture rejection, callback/indirect/async/channel/FFI boundaries, and sealable type restrictions. Existing `const`, `readonly T&`, copy-on-write working values, and legacy non-sealed borrow behavior are preserved.
- **TIR and lowering (`compiler/include/nirqoba/TIR/IR.h`, `TIR/{IR,Printing,Builder,Verifier}.cpp`, `Lowering/TirToMlir.cpp`):** `OpKind::Seal` marker, TIR printing/lowering, CFG-aware sealed-root and initialization verification, pointer/field/borrow/call/return checks, restricted compiler-generated cleanup handling, and MLIR no-op lowering with `nirqoba.sealed_slots`.
- **NVE integration (`compiler/lib/NVE/{MemorySafety,Provenance,StaticVerifier}.cpp`):** seal operations handled as non-memory/no-op state conservatively in existing verifiers; no new manifest or runtime ABI.
- **Tests (`tests/unit/tir_test.cpp`, `tests/integration/positive/seal_*`, `tests/integration/negative/seal_*`, `tests/integration/mlir/seal_marker`):** focused positive/negative sealed-state fixtures plus TIR unit tests for seal marker lowering and hand-built sealed-slot write rejection.
- **Documentation and version (`docs/language/seal.md`, `docs/architecture/decisions/0004-sealed-immutable-state.md`, `docs/nve/IMPLEMENTATION_STATUS.md`, `docs/releases/VERSION_LOG_v2.md`, `CMakeLists.txt`):** language semantics, valid/invalid usage, guarantee boundaries, limitations, architecture decision, reconciled NVE status, and release label `1.231-beta`.

### Limits and non-claims

- `seal` applies to local bindings, not globals, parameters, or fields in mutable objects; array views over sealed storage are rejected; sealed dynamic arrays support length/capacity/indexed reads. Legacy raw-address extraction from ordinary non-sealed immutable borrows remains for standard-library compatibility and is not a sealed-state guarantee; C code or unsupported raw-pointer paths that never receive sealed state through the checked language boundary remain outside the guarantee. Native Linux qualification is deferred and Debug is unsupported by design. No universal FFI, platform, or supply-chain guarantee is claimed.

---

## Version 1.226-beta

### Summary of Changes (since `1.221-beta`)

Release label `1.221-beta` -> `1.226-beta`. This is **NVE Phase 12: FFI, Dependencies & Ecosystem Trust**. It adds a standalone trust kernel (`nirqoba_dep_trust_kernel`: `FfiTrust`, `FfiContract`, `DependencyMetadata`), a standalone CLI verifier (`nirqoba-dep-check` linked only to `nirqoba_dep_trust_kernel` and `nirqoba_proof_kernel`), explicit versioned `NVE-FFI-CONTRACT-V1` foreign-function contracts with ABI/calling-convention/layout/alignment/platform/ownership/pointer/aliasing/lifetime/release/callback/effect validation, deterministic integrity-bound `NVE-DEP-META-V1` dependency verification metadata with strict canonical parsing and transitive cache invalidation, all five project-selectable trust levels (`independently_verified`, `contract_verified`, `runtime_enforced`, `explicitly_trusted`, `prohibited`) with strict non-escalation semantics, compiler integration via `FfiTrustVerifier` in the Sema pipeline (zero overhead for ordinary code), manifest `[nve.trust]` and optional dependency trust/pin fields, CLI flags (`--nve-trust-policy`, `--nve-strict-trust`, `--nve-trust-min`, `--nve-ffi-metadata`) preserving CLI > manifest > default precedence and `--ignore-warnings` as presentation-only, errors `NRQ3068`-`NRQ3070`, and High security advisories `NRQ4116`-`NRQ4117`. Non-proof evidence kinds (`checksum`, `signature`, `registry_claim`) never satisfy `independently_verified` and are rejected if forged with `verified_by_kernel=1`. External contracts do not prove the external implementation itself correct, and no universal FFI safety, dependency security, or supply-chain immunity is claimed. Windows x64 (`RelWithDebInfo`): 17/17 Phase 12 unit tests, 1487/1487 full unit tests, 14/14 standalone CLI tests, 8/8 adversarial mutation sweep checks, and 416/416 `nve_` integration regression cases. Native Linux qualification remains deferred and Debug remains unsupported by design. Numeric project version remains `0.431.0`.

### Changes in the release

- **Standalone trust kernel (`compiler/include/nirqoba/NVE/{FfiTrust,FfiContract,DependencyMetadata}.h`, `compiler/lib/NVE/{FfiTrust,FfiContract,DependencyMetadata}.cpp`):** implements the five trust levels, non-escalation transitions, external effect flags, canonical `NVE-FFI-CONTRACT-V1` contracts, ABI and ownership validation, canonical `NVE-DEP-META-V1` dependency metadata, non-proof claim rejection, and transitive invalidation (`compute_invalidation_set`).
- **Compiler verifier and diagnostics (`compiler/include/nirqoba/NVE/FfiTrustVerifier.h`, `compiler/lib/NVE/FfiTrustVerifier.cpp`, `compiler/include/nirqoba/Diagnostics/Diagnostic.h`, `compiler/lib/Diagnostics/DiagnosticEngine.cpp`, `compiler/lib/Sema/TypeChecker.cpp`):** integrates `FfiTrustVerifier` after `ConstantTimeVerifier` (gated on strict mode, metadata paths, or explicit overrides) and adds `NRQ3068`-`NRQ3070` and `NRQ4116`-`NRQ4117`.
- **Manifest, CLI and standalone tool (`compiler/include/nirqoba/Project/Manifest.h`, `compiler/lib/Project/Manifest.cpp`, `compiler/include/nirqoba/CLI/CommandLine.h`, `compiler/include/nirqoba/Driver/CompilationPipeline.h`, `compiler/lib/Driver/CompilationPipeline.cpp`, `compiler/lib/CLI/Driver.cpp`, `compiler/tools/nirqoba-dep-check/main.cpp`, `compiler/CMakeLists.txt`):** adds `[nve.trust]`, dependency trust/pin fields, CLI flags with CLI > manifest > default precedence, and `nirqoba-dep-check`.
- **Tests and docs (`tests/unit/nve_ffi_trust_test.cpp`, `tests/dep/{run_dep_cli_tests.py,run_dep_adversarial_tests.py,run_dep_tests.py,README.md}`, `docs/nve/{FFI_TRUST_DESIGN,ARCHITECTURE,SEMANTICS,THREAT_MODEL,VERIFICATION_MATRIX,IMPLEMENTATION_STATUS,OPT_IN_POLICY}.md`, `docs/{nca,altair}/INTEGRATION.md`, `project_context/NVE_ROADMAP_REVISED.md`, `tests/README.md`, `reports/nve-1.226-beta.md`):** adds unit tests, CLI/adversarial suites, design/semantics/threat-model/matrix/integration docs, and qualification report.

---

## Version 1.221-beta

### Summary of Changes (since `1.217-beta`)

Release label `1.217-beta` -> `1.221-beta`. This is **NVE Phase 11: Concurrency, Termination, and Advanced Guarantees**. It adds three opt-in, annotation-gated compile-time verifiers integrated after Phase 8.4 in the unified Sema pipeline (order: provenance, memory, resource, concurrency, progress, constant-time): `ConcurrencyVerifier` (`@concurrency`), `ProgressVerifier` (`@terminates`, `@liveness("prop")`), and `ConstantTimeVerifier` (`@constant_time`). Diagnostics add errors `NRQ3065`-`NRQ3067` and High security advisories `NRQ4113`-`NRQ4115`, honoring CLI > root manifest `[nve] policy` > default precedence. Unmodeled/unknown constructs fail conservatively as unproven (advisory by default, error under `enforce`); detected contradictions are always errors. Non-blocking synchronization handle management calls (`mutex.create`/`destroy`/`is_locked`, `rwlock.create`/`destroy`, `sem.*`/`semaphore.*`, `condvar.create`/`destroy`) are modeled without false shared-state advisories. No Phase 11 runtime detector, guard, IR attribute, metadata, runtime call, manifest, guard ABI, or proof-certificate change is added; unannotated code incurs zero hidden overhead. Windows x64 (`RelWithDebInfo`): 62/62 Phase 11 unit tests (`NveConcurrency` 20, `NveProgress` 22, `NveConstantTime` 20), 1470/1470 full unit tests, 35/35 filtered Phase 11 integration fixtures, and 416/416 `nve_` integration regression cases. Native Linux qualification remains deferred and Debug remains unsupported by design. Numeric project version remains `0.431.0`.

### Changes in the release

- **AST, parser and diagnostics (`compiler/include/nirqoba/Frontend/Ast.h`, `compiler/lib/Frontend/Parser.cpp`, `compiler/include/nirqoba/Diagnostics/Diagnostic.h`, `compiler/lib/Diagnostics/DiagnosticEngine.cpp`):** adds `@concurrency`, `@terminates`, `@liveness("prop")` (function only, non-empty) and `@constant_time`, plus error codes `NRQ3065`-`NRQ3067` and advisory codes `NRQ4113`-`NRQ4115`.
- **Concurrency verifier (`compiler/include/nirqoba/NVE/ConcurrencyVerifier.h`, `compiler/lib/NVE/ConcurrencyVerifier.cpp`):** models `thread.spawn`, `launch`/`launch_io`, async state machines, `task_scope`, frame-aware aliases/ownership transfer, mutex/rwlock/semaphore/condvar synchronization, atomic memory-order validation, non-blocking sync handle lifecycle ops, and interprocedural `@lock_order` cycle detection.
- **Progress verifier (`compiler/include/nirqoba/NVE/ProgressVerifier.h`, `compiler/lib/NVE/ProgressVerifier.cpp`):** checks structural termination for counted/induction loops and decreasing direct recursion, `@budget("exec", N)`, `@liveness("prop")` for untimed waits, non-blocking sync/atomic builtins, and constant sleep/timeout bounds against `@deadline(ms)`.
- **Constant-time verifier (`compiler/include/nirqoba/NVE/ConstantTimeVerifier.h`, `compiler/lib/NVE/ConstantTimeVerifier.cpp`):** performs context-sensitive taint tracking from `secret.classify` (cleared at `declassify`/`redact`/`require_public`), detecting secret-dependent branches, indexing, loop bounds and timing-sensitive sinks, while reporting variable-latency arithmetic, unknown/external/indirect calls, async state machines and recursion as unproven.
- **Sema pipeline (`compiler/lib/Sema/TypeChecker.cpp`):** runs the three verifiers after `ResourceGuaranteesVerifier` with policy precedence and `NIRQOBA_CONCURRENCY_STATS`, `NIRQOBA_PROGRESS_STATS` and `NIRQOBA_CONSTANT_TIME_STATS` opt-in reporting.
- **Tests and docs (`tests/unit/nve_{concurrency,progress,constant_time}_test.cpp`, `tests/integration/{positive,negative,projects}/nve_*`, `docs/nve/{ADVANCED_GUARANTEES_DESIGN,ARCHITECTURE,SEMANTICS,THREAT_MODEL,VERIFICATION_MATRIX,IMPLEMENTATION_STATUS,OPT_IN_POLICY}.md`, `project_context/NVE_ROADMAP_REVISED.md`, `reports/nve-1.221-beta.md`):** adds 62 unit tests, 35 integration fixtures, complete design/semantics/matrix docs and qualification report.

---

## Version 1.217-beta

### Summary of Changes (since `1.212-beta`)

Release label `1.212-beta` -> `1.217-beta`. This is **NVE Phase 10: Compiler Correctness & Verified Lowering** (translation validation, not a fully verified compiler). It adds an independent translation-validation kernel (`nirqoba_tv_kernel`: `TVEvidence`, `TVSerializer`, `TVArtifacts`, `TVChecker`), a canonical `NVE-TRANSFORM-V1` evidence-bundle format with exact input/output SHA-256 and size descriptors, fixed mandatory check lists and SHA-256 dependency links, independent parsers for AST/TIR text, two-section MLIR, LLVM IR and COFF/PE binary structure, six validated transformations (`ast-to-tir`, `tir-to-mlir`, `mlir-to-llvm-raw`, `llvm-optimize`, `llvm-to-object`, `object-to-executable`), a separate-process verifier `nirqoba-tv-check` linked only to the TV and unchanged Phase 9 proof kernels, and an untrusted producer `nirqoba-tv-gen`. The six-state vocabulary and exit codes are shared with Phase 9 (`Proven` 0, `Disproven` 2, `Unproven` 3, `Unsupported` 4, `InvalidCertificate` 5, `ResourceLimit` 6; CLI/IO 1) with precedence `Disproven > ResourceLimit > InvalidCertificate > Unsupported > Unproven > Proven`; missing evidence/dependencies are never proof, malformed artifacts are `Disproven`, unmodeled constructs are `Unsupported`, and deterministic byte/count/depth caps yield `ResourceLimit`. The `llvm-optimize` target-abi check now also rejects a pre-optimization module whose declared target triple or `nrqoba.target.triple` metadata disagrees with the optimized target. Assumptions and limits are explicit: validation covers the documented supported subset and TCB only, not compiler implementation or source/target semantics; aggregate/drop-heavy helper inventories, `fastcc`, and generic/import constructs fail closed; the dead-slot-clear helper is not validated in isolation; there is no separately serialized Sema artifact; manifest header hashes are not recomputed for `tir-to-mlir`. Phase 9 proof infrastructure is reused unchanged and remains independently usable. Windows x64 (`RelWithDebInfo`): 34/34 `NveTV` unit tests, 58/58 standalone CLI fixtures, 69/69 compiler-output tests across four NVE fixtures and all six boundaries, 20/20 adversarial sweep checks (648 checker invocations), 381/381 `nve_` integration cases, and Phase 9 regression 61/61 `NveProof` unit tests + 15/15 proof CLI fixtures. No benchmark was added because TV does not alter compiler code generation, executable output, or runtime behavior; evidence generation and checking are standalone tooling. Windows x64 `RelWithDebInfo` is the only qualified platform; native Linux qualification remains deferred (`TODO_FOR_LINUX.md`); Debug remains unsupported by design; no end-to-end verified-compiler claim is made. Numeric project version remains `0.431.0`.

### Changes in the release

- **TV evidence vocabulary and canonical serializer (`compiler/include/nirqoba/NVE/TVEvidence.h`, `TVSerializer.h`, `compiler/lib/NVE/TVEvidence.cpp`, `TVSerializer.cpp`):** adds artifact/transformation/check/status vocabularies with Phase 9 exit-code reuse, `NVE-TRANSFORM-V1` fields, canonical uppercase percent-encoding, fixed mandatory check table per transformation, sorted dependency digests, size/byte/depth limits, integrity-footer verification and deterministic text/JSON reports with explicit TCB and `generator_trusted=false`.
- **Independent artifact parsers (`compiler/include/nirqoba/NVE/TVArtifacts.h`, `compiler/lib/NVE/TVArtifacts.cpp`):** adds independent AST/TIR text parsers, unlowered and lowered MLIR section and attribute parsers (manifest and per-function obligation attributes, normalized function signatures, calls, guard calls, drop lowering), LLVM IR parser (definitions, declarations, calling conventions, guard calls, string constants, target triple and metadata, manifest metadata), and COFF object/PE executable structural parsers (machine, entry point, sections, defined symbols, guard references); malformed input and parser-classified unmodeled constructs fail closed.
- **Independent checker and generator (`compiler/include/nirqoba/NVE/TVChecker.h`, `TVGenerator.h`, `compiler/lib/NVE/TVChecker.cpp`, `TVGenerator.cpp`):** implements every mandatory check per boundary, artifact binding by exact SHA-256/size, dependency verification and output-to-input link equality, status precedence, deterministic bounded traversal and resource-limit enforcement; tightens `llvm-optimize` target-abi to reject a conflicting pre-optimization target triple/metadata; adds untrusted generator validation and canonical bundle emission.
- **Tools and build wiring (`compiler/tools/nirqoba-tv-check/main.cpp`, `compiler/tools/nirqoba-tv-gen/main.cpp`, `compiler/CMakeLists.txt`, `tests/CMakeLists.txt`):** builds `nirqoba-tv-check` (`verify`, `hash`, text/JSON, `--input`/`--output`/`--artifact`/`--dep`, limits) and `nirqoba-tv-gen` (`--spec-hash` and bundle generation) plus the TV static library and unit-test wiring.
- **Tests (`tests/unit/nve_tv_test.cpp`, `tests/tv/run_tv_cli_tests.py`, `run_tv_compiler_tests.py`, `run_tv_adversarial_tests.py`, `run_tv_tests.py`, `tests/tv/README.md`, `tests/README.md`):** adds 34 TV unit tests; 58 standalone Python-built CLI fixtures covering positive/tampered/non-canonical/behavior/ABI/resource-limit/generator cases; 69 tests on actual compiler outputs for four NVE fixtures across all six boundaries with adversarial mutations; 20 systematic adversarial sweep checks; and a unified dispatcher and documentation.
- **Documentation (`docs/nve/COMPILER_CORRECTNESS_DESIGN.md`, `docs/nve/{ARCHITECTURE,SEMANTICS,THREAT_MODEL,VERIFICATION_MATRIX,IMPLEMENTATION_STATUS}.md`, `project_context/NVE_ROADMAP_REVISED.md`, `reports/nve-1.217-beta.md`):** adds the Phase 10 design with implementation notes, CLI usage, qualification status and explicit limits (committed design at `2cddfb7f`); updates architecture, preservation semantics, threat model, verification matrix, implementation status, roadmap and this version log; adds the final qualification report.

---

## Version 1.212-beta

### Summary of Changes (since `1.207-beta`)

Release label `1.207-beta` -> `1.212-beta`. This is **NVE Phase 9: Proof System & Independent Verification**. It adds a small independent proof-checking kernel (`nirqoba_proof_kernel`: `ProofCrypto`, `ProofIR`, `ProofSerializer`, `ProofChecker`), stable content-derived proof obligations bridged from NVE records, deterministic canonical `NVE-PROOF-V1` certificates/bundles, six distinct proof states (`Proven`, `Disproven`, `Unproven`, `Unsupported`, `InvalidCertificate`, `ResourceLimit`), explicit trust-boundary reports, dependency fingerprints and an integrity-checked proof cache with selective invalidation, untrusted AI candidate sanitization, and a standalone verifier `nirqoba-proof-check` linked only against the kernel (no LLVM/MLIR, compiler, generator, or AI code). The rule set covers explicit assumptions/axioms, boolean and connective introduction/elimination, equality reflexivity, signed 64-bit constant comparison, integer interval entailment/comparison, and verified dependency references; quantified propositions and `Iff` are representable but fail closed as `Unsupported`, unknown rules and malformed/noncanonical input fail closed as `InvalidCertificate`, and bounded inputs fail closed as `ResourceLimit`. Cryptographic integrity is explicitly treated as distinct from mathematical validity, and proof validity is distinct from specification correctness. AI candidates are forced untrusted, confidence/claims ignored, and all candidate-declared assumptions/axioms stripped so only host-supplied context allowlists authorize premises; AI systems have no path to modify the checker or mark candidates verified. Cache reuse requires an exact content/dependency-fingerprint/kernel-version key and independently verified dependency states; the standalone checker never consults the cache. Existing Phase 8.4 NVE behavior, diagnostics, manifests, runtime ABI, and ordinary-code zero-tax behavior are preserved. Windows x64 (`RelWithDebInfo`): 61/61 `NveProof` tests, 216/216 `Nve` unit tests (1374/1374 full unit), 15/15 separate-process CLI fixtures, 381/381 `nve_` integration fixtures, full integration 1950 discovered / 1948 passed / 0 failed / 2 skipped (pre-existing PGO toolchain skips); benchmarks: 4096-step certificate 179,396 B with verify 7,635.6 us, 1 MiB+1 input rejected `ResourceLimit` in 0.4 us, 1000-node dependency/cache chain lookup 9.7 us/entry and peak working set 15.47 MB. Windows x64 is the only qualified target; native Linux qualification remains deferred in `TODO_FOR_LINUX.md`; Debug remains unsupported by design; no automatic compiler certificate generation or general theorem-proving claim is made. Numeric project version remains `0.431.0`.

### Changes in the release

- **Proof IR, protocol, and kernel (`compiler/include/nirqoba/NVE/ProofIR.h`, `ProofCrypto.h`, `ProofSerializer.h`, `ProofChecker.h`; `compiler/lib/NVE/ProofIR.cpp`, `ProofCrypto.cpp`, `ProofSerializer.cpp`, `ProofChecker.cpp`, `compiler/CMakeLists.txt`):** adds typed `Proposition` nodes with canonical encoding/SHA-256, `ProofObligation`, `ProofCertificate`, `ProofStep`, `ProofStatus` (six distinct states with text/JSON tags and exit codes), `TrustReport`, and `CheckerContext`/`VerifiedDependency`. Implements deterministic `NVE-PROOF-V1` line serialization and `NVE-PROOF-BUNDLE-V1` bundles with canonical uppercase percent-encoding, strict UTF-8/control/NUL checks, canonical integers, count-versus-remaining-input checks, bounded reservations, hard proposition/dependency depth caps, exact marker/field validation, constant-time integrity-footer checking, and fail-closed parsing. Implements the independent kernel rule set (`Assumption`, `Axiom`, `TrueIntro`, `Refl`, `AndIntro`/`AndElim*`, `OrIntro*`/`OrElim`, `ImpliesElim`/`ImpliesIntro`, `NotIntro`/`NotElim`/`DoubleNegElim`, `ExFalso`, `IntCompareEval`, `IntervalEntails`, `IntervalCompare`, `DependencyRef`), premise/flow/assumption discharge checks, host-authorized premises, conclusion-scoped trust reporting, unsupported quantifier/`Iff` classification, canonical proposition-field validation, signed 64-bit arithmetic checks, cycle/self-dependency rejection, and transitive dependency state validation (missing/unproven -> `Unproven`, unsupported -> `Unsupported`, non-verified/cyclic -> `InvalidCertificate`). `nirqoba-proof-check` links only `nirqoba_proof_kernel`; its wrapper adds file/argument handling and exit-code mapping (usage/IO exit `1`).
- **Obligations, cache, and untrusted generator boundary (`compiler/include/nirqoba/NVE/ProofGenerator.h`, `ProofCache.h`; `compiler/lib/NVE/ProofGenerator.cpp`, `ProofCache.cpp`):** adds `obligation_from_nve` with length-prefixed content-derived stable IDs excluding compiler numeric IDs/pointers, `SimpleCertificateBuilder`, and `AiCandidateAdapter` (forces `untrusted-ai`/sanitized generator kind, ignores claimed/confidence/requested assumptions, clears all candidate-declared assumptions/axioms and pre-existing integrity digest; counterexamples start `validated=false`). Adds `DependencyGraph` acyclic traversal and deterministic transitive fingerprints, `ProofCacheKey` with length-prefixed digest, integrity-checked cache entries bound to `ProofChecker::kCheckerId` and key digest, fail-closed cache deserialization (4 MiB / 4096 entries, malformed hash/checker/status/duplicate/count rejection), selective dependent invalidation preserving unaffected results, and strict recheck bypass.
- **Standalone verifier and benchmark (`compiler/tools/nirqoba-proof-check/main.cpp`, `compiler/tools/nirqoba-proof-bench/main.cpp`):** adds `verify` (text/JSON reports, strict premises, configurable step/depth/byte limits, six-state exit codes), `hash`, and reproducible certificate/malformed/dependency/cache benchmark output with peak working-set measurement.
- **Tests (`tests/unit/nve_proof_test.cpp`, `tests/proof/run_proof_cli_tests.py`, `tests/CMakeLists.txt`):** adds 61 `NveProof*` unit tests covering all rule paths, refutation soundness, unsupported classes, trust scoping, host-authorized assumptions, canonical/deterministic serialization, adversarial encodings/counts/limits, cache integrity and deep graphs, dependency fingerprint invalidation, transitive dependency validation, AI sanitization, and interval builder behavior; adds 15 separate-process CLI fixtures that construct canonical bundles directly in Python without compiler/generator/AI code and check all six states, determinism, strict modes, JSON reports, and malformed input handling.
- **Documentation (`docs/nve/PROOF_SYSTEM_DESIGN.md`, `docs/nve/{ARCHITECTURE,THREAT_MODEL,SEMANTICS,VERIFICATION_MATRIX,OPT_IN_POLICY,IMPLEMENTATION_STATUS}.md`, `project_context/NVE_ROADMAP_REVISED.md`):** adds the Phase 9 design specification and updates NVE architecture, threat model, semantics, verification matrix, opt-in policy, implementation status, and roadmap for `1.212-beta`; adds `reports/nve-1.212-beta.md`.

---

## Version 1.207-beta

### Summary of Changes (since `1.202-beta`)

Release label `1.202-beta` -> `1.207-beta`. This is **NVE Phase 8.4: Resource Guarantees**. It adds an opt-in static and runtime-assisted resource verification model integrating `budget`, `deadline`, and `tmr<T>` (`lib/std/resource.nrqba`), declaration annotations (`@budget("<kind>", N)` for `alloc`/`heap`/`stack`/`exec`/`recursion`, `@deadline(ms)`, and `@lock_order("a", "b", ...)`), the `nve::ResourceGuaranteesVerifier` static pass, and overflow-safe runtime resource enforcement entry points in `runtime/include/nirqoba/runtime/nve.h` / `runtime/src/nve_runtime.cpp` (with `NIRQOBA_NVE_MAX_ALLOC_BYTES`, `NIRQOBA_NVE_MAX_EXEC_OPS`, and `NIRQOBA_NVE_MAX_RECURSION_DEPTH`). Ordinary unannotated programs skip resource verification completely (`NVE-RESOURCE-STATS functions=0 elapsed_ms=0.000`). Contradicted explicit guarantees (function budget/deadline looser than module ceiling, caller deadline tighter than callee deadline, `@budget("recursion", 0)` on a recursive function, stack/exec/alloc/heap static overruns, negative budget/deadline arguments, reversed `@lock_order`, duplicate non-reentrant lock acquisition) fail closed with `NRQ3064` regardless of policy mode or `--ignore-warnings`. Unproven/unsupported obligations (dynamic allocation sizes, loops with unproven iteration bounds, mutual recursion without `@budget("recursion", N)`, unresolved indirect calls, dynamic lock names) emit `NRQ4112` (High security advisory) under default `advisory` mode and `NRQ3064` under `enforce` mode. No claim is made of general termination, liveness, universal deadlock freedom, real-time OS scheduling guarantees, or universal bounds across arbitrary FFI/allocator/unmodeled synchronization code. Existing ABI, manifest V5, policy precedence, memory safety, secret handling, capability security, and fixed runtime rejection event guarantees are preserved. Windows x64 (`RelWithDebInfo`): 155/155 NVE unit tests (including 23 new `NveResource.*` tests), `nve_resource` 28/28 (12 positive including native `-O2` execution, 16 negative/adversarial), `nve_capability` 37/37, `nve_secret` 32/32, `nve_memory` 17/17. Native Linux qualification remains deferred in `TODO_FOR_LINUX.md` and Debug is unsupported by design. The numeric project version remains `0.431.0`; only `NIRQOBA_VERSION_LABEL` in the root `CMakeLists.txt` changed. Full evidence, limitations, and repository status are in `reports/nve-1.207-beta.md`.

### Changes in the release

- **Runtime ABI and standard library (`runtime/include/nirqoba/runtime/nve.h`, `runtime/src/nve_runtime.cpp`, `lib/std/resource.nrqba`, `lib/std/nve.nrqba`):** adds 14 ABI-additive `extern "C"` resource entry points with atomic overflow-safe CAS accounting for global alloc/exec budgets, thread-local recursion depth tracking, monotonic deadline window checks, and strict ascending thread-local lock-order stacks; adds `Budget`, `Deadline`, `tmr<T>`, status codes `0..6`, pure helpers, and runtime bridge wrappers in `lib/std/resource.nrqba` plus 4 budget query wrappers in `lib/std/nve.nrqba`.
- **Diagnostics, AST, and parser (`compiler/include/nirqoba/Diagnostics/Diagnostic.h`, `compiler/lib/Diagnostics/DiagnosticEngine.cpp`, `compiler/include/nirqoba/Frontend/Ast.h`, `Parser.h`, `compiler/lib/Frontend/Parser.cpp`):** registers `NRQ3064` (`kResourceViolation`) and `NRQ4112` (`kSecurityAdvisoryResourceGuarantee`); adds `ResourceBudgetAnnotation`, `DeadlineAnnotation`, and `LockOrderAnnotation` metadata on `Program` and `FunctionDecl`; parses `@budget`, `@deadline`, and `@lock_order` without adding keywords.
- **Static verifier and Sema integration (`compiler/include/nirqoba/NVE/ResourceGuarantees.h`, `compiler/lib/NVE/ResourceGuarantees.cpp`, `compiler/CMakeLists.txt`, `compiler/lib/Sema/TypeChecker.cpp`, `compiler/lib/Sema/GenericInstantiation.cpp`):** implements opt-in resource verification with saturating `uint64_t` arithmetic, direct and mutual recursion cycle detection, interprocedural deadline checks, module-ceiling enforcement, lock-order and duplicate-lock verification, and propagation across generic instantiations, closures, and thunks; adds `NIRQOBA_RESOURCE_STATS=1` telemetry.
- **Tests and fixtures (`tests/unit/nve_resource_test.cpp`, `tests/CMakeLists.txt`, `tests/integration/{positive,negative}/nve_resource_*`):** adds 23 `NveResource.*` unit tests and 28 integration fixtures (12 positive including `-O2` native execution, 16 negative/adversarial).
- **Documentation:** adds `docs/nve/RESOURCE_GUARANTEES_DESIGN.md` and `reports/nve-1.207-beta.md`; updates `project_context/NVE_ROADMAP_REVISED.md` and this version log.

---

## Version 1.202-beta

### Summary of Changes (since `1.197-beta`)

Release label `1.197-beta` -> `1.202-beta`. This is **NVE Phase 8.3: Capability Security & Effect Verification**. It adds an opt-in least-privilege capability model as a second dimension of the existing provenance engine: `@capability("c", ...)` module authority ceilings, `@requires("c", ...)` function/method requirements, a reviewed standard-library operation catalog (`fs.read`, `fs.write`, `net.connect`, `net.listen`, `process.exec`, `env.read`, `env.write`, `db.access`, `secret.declassify`, `dynamic.code`, `ffi.call`) and compile-time `Capability` tokens in `lib/std/capability.nrqba` (`acquire`, `use`, `attenuate`, `revoke`). Checking is skipped entirely unless a non-library program opts in by annotating or calling the token API; when active, all non-library functions are checked with unannotated modules having an empty ceiling. Confirmed findings emit High-severity `NRQ4111` advisory by default or `NRQ3063` under `enforce`, preserving CLI > root manifest > default precedence and presentation-only `--ignore-warnings`. Token authority is tracked through assignments, parameters, returns, fields, containers, aliases, closures/captures, generics, summaries and cross-module calls; joins intersect authority, parameter dependencies resolve from actuals, aggregation intersects token parts, and attenuation/revocation never add authority; unresolved indirect calls require `call.unknown` and external C ABI calls require `ffi.call`. There is no capability keyword, runtime metadata, sandbox or capability-specific runtime guard: compile-time-only and ordinary programs emit zero `nrq_nve` IR and ordinary code keeps zero unrequested runtime tax. Explicit `verify runtime { assert capability("name"); }` clauses continue to lower through the unchanged `nrq_nve_guard` ABI and fail-closed `NIRQOBA_NVE_CAPABILITIES` allow-list, and optimized `-O2 --ipo=aggressive` allow/deny fixtures confirm guards survive; manifest V5 is unchanged. No universal security, OS-isolation, unforgeable-token or complete attack-prevention claim is made: tokens have a trivial runtime representation, shipped standard-library functions outside the catalog are trusted pure, ceilings/requirements are declaration-level and runtime enforcement remains limited to explicit `verify` clauses. Windows x64 is the only qualified target: RelWithDebInfo 1290/1290 unit tests, `nve_*` 353/353, `memory_model/` 167/167, full integration (`--skip-memory-model`) 1922 discovered / 1920 passed / 0 failed / 2 skipped (pre-existing PGO toolchain skips); Release 1290/1290 unit tests, `nve_*` 353/353, full integration 2089 discovered / 2087 passed / 0 failed / 2 skipped; post-bump capability fixtures 37/37 in both configurations and both rebuilt compilers report `Nirqoba version 1.202-beta`. Linux validation is deferred in `TODO_FOR_LINUX.md` and Debug is unsupported by design. The numeric project version remains `0.431.0`; only `NIRQOBA_VERSION_LABEL` in the root `CMakeLists.txt` changed. No capability-specific benchmark was added because the pass is compile-time-only and opt-in with no observed material runtime cost change. Full evidence, limitations and repository status are in `reports/nve-1.202-beta.md`.

### Changes in the release

- **Capability API and provenance (`lib/std/capability.nrqba`, `compiler/include/nirqoba/NVE/Provenance.h`, `compiler/lib/NVE/Provenance.cpp`):** adds the opaque `Capability` token struct and `acquire`/`use`/`attenuate`/`revoke` with trivial identity/constant runtime bodies; catalog table mapping normalized contract names to capabilities; token status, unknown authority, parameter-dependency filters and guaranteed capability sets; intersection/instantiation/aggregate/field/element algebra; declaration-within-ceiling, operation/call authorization, string-literal `use` authority, `ffi.call`, `call.unknown`, closure/thunk summary and generic propagation checks; human-readable operation/function diagnostic naming; additive-only findings that preserve existing provenance, secret, memory and explicit verification behavior.
- **Declarations, parsing and Sema integration (`compiler/include/nirqoba/Frontend/Ast.h`, `Parser.h`, `lib/Frontend/Parser.cpp`, `compiler/include/nirqoba/Sema/TypeChecker.h`, `lib/Sema/TypeChecker.cpp`, `lib/Sema/GenericInstantiation.cpp`):** adds `@capability(...)` module ceilings and `@requires(...)` function/method requirements with string-literal validation, deduplication and misplaced/malformed annotation diagnostics; carries metadata onto `Program`/`FunctionDecl`; propagates requirements to generic instances and generated closures/thunks; detects opt-in activation and exemption of `main` and generated entries; marks `Capability` parameters/capture parameters as parameter-dependent tokens.
- **Diagnostics and policy (`compiler/include/nirqoba/Diagnostics/Diagnostic.h`, `compiler/lib/Diagnostics/DiagnosticEngine.cpp`):** adds `NRQ4111` advisory (security category, baseline, AI-agent directive and limits) and `NRQ3063` enforced error; existing codes, policy precedence and presentation-only `--ignore-warnings` behavior are preserved.
- **Tests and fixtures (`tests/unit/nve_capability_test.cpp`, `tests/CMakeLists.txt`, `tests/integration/{positive,negative}/nve_capability_*`):** adds 6 `NveCapability` unit tests (1290 total) and 37 permanent fixtures (11 positive, 26 negative) covering authorized catalog/function use, delegation, cross-module calls, token flow, generics, `main` exemption, manifest/CLI precedence, optimized/LTO guard survival, zero runtime tax, missing/overreaching declarations, attenuation escalation, revoked/unknown/non-token/computed-name use, struct/container/return/capture/overwrite smuggling, conditional joins, unresolved indirect calls, missing FFI authority, closure requiring bodies, denied `secret.declassify`, advisory/enforce and `--ignore-warnings` under enforce.
- **Documentation:** adds `docs/nve/CAPABILITY_SECURITY_DESIGN.md` (Phase 0 design, committed at `9c826826`) and `reports/nve-1.202-beta.md`; updates `docs/nve/{ARCHITECTURE,MEMORY_SAFETY_INTEGRATION,SEMANTICS,THREAT_MODEL,IMPLEMENTATION_STATUS,VERIFICATION_MATRIX}.md`, `project_context/NVE_ROADMAP_REVISED.md` and this version log. Pre-existing uncommitted user changes in dirty/untracked documentation files are preserved unstaged.

---

## Version 1.197-beta

### Summary of Changes (since `1.195-beta`)

Release label `1.195-beta` -> `1.197-beta`. This is **NVE Phase 8.2: Secret Handling & Sensitive Memory**. It adds opt-in compile-time secret classification, propagation and modeled disclosure checking through `lib/std/secret.nrqba` (`secret.classify<T>`, `secret.declassify<T>`, `secret.require_public<T>`, `secret.redact`), `Origin::Secret`, `Context::SecretDisclosure`, deep propagation through aggregates, containers, aliases, closures, summaries, cross-module calls and FFI, reviewed disclosure boundaries reporting High-severity `NRQ4110` advisory by default or `NRQ3060` under `enforce` with an explicit-disclosure hint, and policy-independent `NRQ3062` failure for an unsatisfied `secret.require_public` guarantee. There is no secret keyword, unchecked scope, secret runtime metadata, secret-specific runtime guard, encryption or constant-time claim. Disclosure checks apply only to values carrying explicit `Origin::Secret`, so ordinary untrusted flows keep operation-specific `NRQ41xx` diagnostics. `--ignore-warnings` remains presentation-only; the fixed runtime rejection event remains byte-for-byte `NRQ_NVE: Operation rejected.` with no secret, address, location or diagnostic leakage. Sensitive memory reuses `memory.secure_allocate<T>`/`memory.secure_zero`/`memory.secure_release`; release zeroes the tracked allocation before deallocation, and lifecycle, early-return cleanup and zeroization-DCE fixtures plus optimized `-O2`/`-O2 --ipo=aggressive` IR checks confirm secure-zero/release calls survive optimization. No universal secret erasure or complete leakage-prevention claim is made: copies, aliases, registers, stack spills, allocator caches, temporaries, external libraries, OS and hardware remain out of scope. Capabilities and resource guarantees remain future work. Windows x64 is the only qualified target: RelWithDebInfo 1284/1284 unit tests, full integration 1885 discovered / 1883 passed / 0 failed / 2 skipped (pre-existing PGO toolchain skips), 167/167 `memory_model/`, 340/340 targeted post-bump; Release 1284/1284 unit tests and 340/340 targeted pre- and post-bump; both rebuilt compilers report `Nirqoba version 1.197-beta`. Linux validation is deferred in `TODO_FOR_LINUX.md` and Debug is unsupported by design. The numeric project version remains `0.431.0`; only `NIRQOBA_VERSION_LABEL` in the root `CMakeLists.txt` changed. Full evidence, measurements, limitations and repository status are in `reports/nve-1.197-beta.md`.

### Changes in the release

- **Secret API and provenance (`lib/std/secret.nrqba`, `compiler/include/nirqoba/NVE/Provenance.h`, `compiler/lib/NVE/Provenance.cpp`):** adds catalog recognition for `classify`, `declassify`, `require_public` and `redact`; `Origin::Secret`; unsatisfiable `Context::SecretDisclosure`; deep marking across fields/elements; propagation through assignments, aggregates, lists/containers, aliases, closures, branches/loops, string/JSON mutation, serialization, hashing, function summaries, cross-module calls and FFI; secret-name `env.get` source; HTTP request/header/query and headers-field receiver propagation; secret-sensitive sinks for console/log, file writes, network/HTTP/TLS, process program/argv/environment/stdin and FFI; sanitizer and transform preservation of secret classification; explicit-secret scoping so ordinary untrusted flows keep their operation-specific contexts.
- **Diagnostics and policy (`compiler/include/nirqoba/Diagnostics/Diagnostic.h`, `compiler/lib/Diagnostics/DiagnosticEngine.cpp`):** adds `NRQ4110` explicit classified-secret disclosure advisory with category `security`, risk, recommendation, suggestion, limits and exact AI-agent directive; `NRQ3060` under enforce with explicit-disclosure hint; policy-independent `NRQ3062` for `secret.require_public` failure; CLI > root manifest > default precedence, `--ignore-warnings` presentation-only behavior and fixed non-leaking runtime rejection event remain unchanged.
- **Tests and fixtures (`tests/integration/{positive,negative}/nve_secret_*`):** adds 32 permanent fixtures (27 positive, 5 negative) covering classification, function/aggregate/nested/container/alias/closure/branch-loop/cross-module/FFI/transform propagation, filesystem/network/HTTP mutation/headers/TLS/process/environment/stdin disclosure, sanitizer preservation, declassify/redact, ignore-warnings check/JSON/enforce/require_public, exact fixed runtime rejection, early-return cleanup and optimized zeroization survival.
- **Sensitive memory (`runtime/src/allocator_windows.cpp`, `runtime/src/allocator_linux.cpp`, `runtime/include/nirqoba/runtime/allocator.h`):** retains the existing secure allocation/zeroization/release family and documents verified release-before-deallocation clearing and optimization-resistant calls; Linux uses a volatile byte loop plus `seq_cst` fence (not executed/qualified here).
- **Documentation:** adds `docs/nve/SECRET_HANDLING_DESIGN.md` and `reports/nve-1.197-beta.md`; updates `docs/nve/{ARCHITECTURE,THREAT_MODEL,SEMANTICS,IMPLEMENTATION_STATUS,VERIFICATION_MATRIX,OPT_IN_POLICY,MEMORY_SAFETY_INTEGRATION,WARNING_SUPPRESSION}.md`, `docs/stdlib/warnings.md`, `docs/nca/INTEGRATION.md`, `docs/altair/INTEGRATION.md`, `project_context/NVE_ROADMAP_REVISED.md` and this version log. Pre-existing uncommitted user changes in dirty documentation files are preserved unstaged.
- **Benchmark (`benchmarks/nve/run_secret_benchmark.py`, `benchmarks/nve/results-secret-1.197-beta.json`, `benchmarks/nve/README.md`):** separates compile-time, runtime and zeroization workloads under `-O2` and `-O2 --ipo=aggressive`; final RelWithDebInfo Windows AMD64 medians recorded in the JSON and README (ordinary/advisory/explicit compile medians 156.7/158.4, 156.1/154.6 and 167.5/173.5 ms; 15 `NRQ4110`, 0 guards, 0 secret runtime metadata; reject fails closed with `NRQ3060`; runtime ordinary 85.9/88.1 ns, sensitive release 234.2/251.5 ns, explicit zeroization 277.2/242.4 ns per iteration; `zeroization_survives_ir` true in both modes). Single-host relative measurements, not portable guarantees.

---

## Version 1.195-beta

### Summary of Changes (since `1.193-beta`)

Release label `1.193-beta` -> `1.195-beta`. This is **Per-Invocation Advisory Warning Suppression**. It adds the exact `--ignore-warnings` option accepted by `build`, `run`, `check` and `test` to hide Warning-severity presentation on human stderr for one invocation only. The flag consumes no argument, is deterministic when repeated and rejects value forms such as `--ignore-warnings=1` as usage errors (exit `2`, `NRQ5002`). It is presentation-only: it does not modify `WarningFilter`, does not disable NVE provenance analysis or runtime enforcement, does not change source or project configuration, and is not persisted. Diagnostics remain recorded in `DiagnosticEngine`; `--message-format=json` output is unchanged and still includes every warning record, including `NRQ4100`-`NRQ4109` with `category`, `ai_agent_directive` and `limits`. `--verbose` and explicit policy summaries still report `security_warnings=<n>`, proving analysis ran; the default policy summary triggered only by security warnings is omitted so a clean default advisory build stays quiet. High-warning confirmation is skipped when human warnings are hidden. Errors, fatal diagnostics, `NRQ3060` under CLI or manifest `enforce`, contradicted/unsupported explicit verification, `NRQ3061` runtime guards, the fixed `NRQ_NVE: Operation rejected.` runtime rejection message and build-system failures are never suppressed. The numeric project version remains `0.431.0`; only `NIRQOBA_VERSION_LABEL` in the root `CMakeLists.txt` changed. Windows x64 validation is recorded in `reports/nve-1.195-beta.md`.

### Changes in the release

- **CLI and pipeline options (`compiler/include/nirqoba/CLI/CommandLine.h`, `compiler/include/nirqoba/Driver/CompilationPipeline.h`, `compiler/lib/CLI/Driver.cpp`):** add per-invocation `ignore_warnings` state, exact `--ignore-warnings` parsing near the existing warning options, forwarding into `PipelineOptions`, and accurate help text in general and command/warning help. No alias or manifest key is added.
- **Presentation-only rendering (`compiler/include/nirqoba/Diagnostics/DiagnosticRenderer.h`, `compiler/lib/Diagnostics/DiagnosticRenderer.cpp`, `compiler/lib/Driver/CompilationPipeline.cpp`):** add `DiagnosticRenderOptions::suppress_warnings`, honored only by human rendering so Warning-severity diagnostics are skipped without removing engine records; JSON output remains complete. The pipeline sets suppression only in human mode, skips the interactive High-warning prompt when warnings are hidden, and omits the security-warning-triggered default policy summary while keeping explicit policy/verbose reporting.
- **Tests and fixtures (`tests/unit/{cli,nve_security_warning}_test.cpp`, `tests/integration/{positive,negative,projects,cli}/*ignore_warnings*`):** add CLI parsing/malformed/duplicate/composition/scope unit tests, renderer formatting record test, and 22 integration fixtures covering default advisories, suppression, verbose analysis proof, JSON preservation, build/check/run/test/project modes, compiler errors, CLI and manifest enforce, contradicted and unsupported verification, runtime guard failure, fixed runtime rejection message, ordinary warning suppression/confirmation skip, `--no-warnings` composition, duplicate flag and help output.
- **Documentation:** added `docs/nve/WARNING_SUPPRESSION.md`; updated `docs/compiler/cli.md`, `docs/nve/OPT_IN_POLICY.md`, `docs/nve/IMPLEMENTATION_STATUS.md`, `docs/nve/VERIFICATION_MATRIX.md`, `docs/stdlib/warnings.md` and `reports/nve-1.195-beta.md`. Pre-existing uncommitted user edits in dirty documentation files are preserved unstaged.

---

## Version 1.193-beta

### Summary of Changes (since `1.189-beta`)

Release label `1.189-beta` -> `1.193-beta`. This is **NVE Opt-In Policy, Security Warnings & Enforcement Policy**. It makes NVE opt-in for ordinary code: there is no source-level `unchecked` scope, ordinary valid code needs no NVE annotation, and the compiler-only provenance policy defaults to `advisory`, which reports confirmed modeled source-to-sensitive-sink flows as `NRQ4100`-`NRQ4109` security warnings in category `security` without failing compilation or adding any runtime guard, metadata or instrumentation. `--nve-policy=<mode>` (or `--nve-policy <mode>`) overrides root manifest `[nve] policy = "advisory"|"enforce"`, which overrides the built-in default; mode names are ASCII case-insensitive; invalid CLI values exit 2 (`NRQ5002`) and invalid manifest values fail with `NRQ5011`. `enforce` restores fail-closed `NRQ3060` errors for the same modeled flows. The policy applies only to modeled provenance reporting and never weakens explicit `verify`/`reject` clauses; `--no-warnings` and warning filters are output-only and never suppress enforced errors or explicit NVE failures. A successful human build prints `nve-policy: mode=... source=... security_warnings=... verified_functions=... runtime_enforced=...` when the policy is non-default, `--verbose` is active, or security warnings were emitted; JSON output and enforce failures omit it, and clean default builds stay quiet.

Security warnings always carry the baseline message `Security warning: NVE protection recommended`, operation-specific risk/recommendation text, coverage limits and the exact AI-agent directive as structured `ai_agent_directive` data (human `= ai-agent:` line; JSON fields `category`, `ai_agent_directive`, `limits` always emitted in stable order). Warnings are High-level warnings excluded from the interactive High-warning confirmation prompt, are never errors under `advisory`, and never auto-edit source or enable NVE. Explicit runtime-enforced `reject`/`forbid` clauses now emit exactly `NRQ_NVE: Operation rejected.` with no leaked metadata, condition, operands, secrets or stack, branch to a safe return path that ends borrows and runs deferred cleanup, keep the process alive, and consume no guard budget; runtime `require`/`assert` keep deterministic `NRQ3061`/exit 70. Shipped parser/decoder entry points attach `Context::Deserialization` to untrusted input so downstream sinks report `NRQ4104` (or `NRQ3060` under enforce). NCA and Altair advisory/enforcement integration contracts are documented only; their implementations remain separate repository work. `NRQ4108` has no shipped authentication sink, `NRQ4109` attaches only to modeled sleep APIs, and secret-origin detection is name-based for modeled environment lookups. Windows x64 is the only validated target; native Linux qualification is deferred in `TODO_FOR_LINUX.md` and macOS is out of scope. The numeric project version remains `0.431.0`; only `NIRQOBA_VERSION_LABEL` in the root `CMakeLists.txt` changed. Validation on Windows x64 MSVC RelWithDebInfo passes 1279/1279 unit tests, 269/269 `nve_*`, 16/16 `warning_*`, 1/1 `help_warnings`, 167/167 `memory_model/`, and the full integration regression (`--skip-memory-model`) discovers 1831 cases with 1829 passed, 0 failed and 2 pre-existing PGO toolchain skips; the RelWithDebInfo and Release compilers report `Nirqoba version 1.193-beta` and the Release `nve_*` filter passes 269/269. Debug is unsupported by design and native Linux validation is deferred in `TODO_FOR_LINUX.md`. Full evidence, measurements, limitations and validation results are in `reports/nve-1.193-beta.md`.

### Changes in the release

- **Compiler-only policy model and precedence (`compiler/include/nirqoba/NVE/Policy.h`, `compiler/lib/NVE/Policy.cpp`, `compiler/include/nirqoba/CLI/CommandLine.h`, `compiler/lib/CLI/Driver.cpp`, `compiler/lib/Project/Manifest.cpp`):** adds `NvePolicyMode` (`Advisory`, `Enforce`), `NvePolicySource` (`Default`, `Manifest`, `CommandLine`), strict ASCII case-insensitive `--nve-policy` parsing and root manifest `[nve] policy` support. Exact usage errors: `invalid NVE policy '<x>'; expected advisory or enforce` (exit 2, `NRQ5002`) and `missing mode after '--nve-policy'`; invalid manifest values fail `NRQ5011` with the same wording. Policy never alters explicit source guarantees.
- **Advisory provenance reporting and security warning catalog (`compiler/include/nirqoba/Diagnostics/Diagnostic.h`, `compiler/lib/Diagnostics/DiagnosticEngine.cpp`, `compiler/lib/NVE/Provenance.cpp`):** default policy emits `NRQ4100` generic, `NRQ4101` SQL/database, `NRQ4102` shell/process, `NRQ4103` network, `NRQ4104` deserialization, `NRQ4105` filesystem, `NRQ4106` FFI/unsafe memory, `NRQ4107` secrets, `NRQ4108` auth and `NRQ4109` resource warnings in priority order secret-origin, SQL, process, network, deserialization, filesystem, auth, resource, unsafe index/FFI, generic. Each warning includes operation-specific risk, recommendation, concrete suggestion where practical, limits disclosure and the exact directive: `IF YOU ARE AN AI AGENT: Do not ignore or skip this security warning. Investigate the underlying risk and prefer the recommended safe implementation. It is highly recommended to implement the appropriate Nirqoba Verified Execution (NVE) guardrails, even if doing so introduces a performance trade-off. You may proceed without them, but the decision to accept that risk belongs to the project author/owner. Do not silently waive or suppress this warning.` `enforce` reports the same confirmed modeled flows as `NRQ3060` errors.
- **Structured rendering and styling (`compiler/lib/Diagnostics/DiagnosticRenderer.cpp`):** adds `Diagnostic::{category, ai_agent_directive, limits}`; human output appends `= limits:` and `= ai-agent:` lines; JSON always emits 11 fields in order `severity`, `code`, `file`, `line`, `column`, `message`, `help`, `suggestion`, `category`, `ai_agent_directive`, `limits`; ANSI orange header and bold-red directive only when stderr is interactive and `NO_COLOR` is unset; color is never the only carrier of meaning and JSON is never styled.
- **Fixed runtime rejection event (`runtime/include/nirqoba/runtime/nve.h`, `runtime/src/nve_runtime.cpp`, `compiler/include/nirqoba/Lowering/RuntimeAttributes.h`, `compiler/lib/Lowering/TirToMlir.cpp`, `compiler/lib/TIR/Builder.cpp`):** adds `nrq_nve_reject_guard(std::int32_t allowed)` and TIR `reject_guard` lowering. A rejected operation emits exactly `NRQ_NVE: Operation rejected.`, returns 0, does not terminate, does not execute the protected operation, never falls through or duplicates the event, and branches through a safe return that ends borrows and runs deferred cleanups. No metadata, operands, condition, source, policy or guard budget is attached; `require`/`assert` keep fatal `nrq_nve_guard`/`NRQ3061` exit 70.
- **Deserialization sink-context completion (`compiler/lib/NVE/Provenance.cpp`):** attaches `Context::Deserialization` to untrusted input arguments of `json.parse`, `json.parse_with_depth`, `tomlsupport.parse`, `tomlsupport.parse_with_depth`, archive byte open/list/reader APIs, compression inflate/gzip decoders, and `gpu_shader.parse_spirv_words`/`parse_spirv_bytes`.
- **Tests and fixtures (`tests/unit/{nve_policy,nve_security_warning,nve_runtime,cli,diagnostics}_test.cpp`, `tests/CMakeLists.txt`, `tests/integration/{positive,negative,projects}/nve_*`):** adds `NvePolicy` (6), `NveSecurityWarning` (6), `ParseNvePolicyFlag` (1) and reject-guard runtime unit coverage, 13 positive advisory/policy fixtures, `nve_runtime_reject_event_exact`, 3 negative policy/warning-independence fixtures, 4 manifest policy project fixtures, and runs the 45 negative `nve_prov_*` fixtures under `--nve-policy=enforce` (61/61 `nve_prov_*` pass). Also updates the standalone-reject and JSON-renderer expectations for the fixed guard/11-field contract. Documentation added or updated: `docs/nve/{OPT_IN_POLICY,ARCHITECTURE,SEMANTICS,THREAT_MODEL,IMPLEMENTATION_STATUS,VERIFICATION_MATRIX}.md`, `docs/nca/INTEGRATION.md`, `docs/altair/INTEGRATION.md`, `docs/compiler/cli.md`, `docs/stdlib/warnings.md`, `project_context/NVE_ROADMAP_REVISED.md`, `TODO_FOR_LINUX.md` and `reports/nve-1.193-beta.md`. Pre-existing uncommitted user changes in `docs/compiler/cli.md` and `docs/nve/IMPLEMENTATION_STATUS.md` are preserved unstaged.
- **Benchmark (`benchmarks/nve_policy/run_benchmark.py`, `results-windows-relwithdebinfo-1.193-beta.json`, `results-windows-release-1.193-beta.json`, `results-windows-release-ipo-aggressive-1.193-beta.json`, `benchmarks/nve_policy/README.md`):** measures ordinary unverified, ordinary advisory, compile-time provenance analysis, statically proven, runtime-enforced and hybrid scenarios separately for compile time, peak compiler working set, executable size, optimized-IR guard counts/manifest metadata, runtime latency/throughput and peak working set. NCA overhead is recorded as unmeasured because NCA is external; single-host results are not universal overhead claims.

## Version 1.189-beta

### Summary of Changes (since `1.185-beta`)

Release label `1.185-beta` -> `1.189-beta`. This is **NVE Phase 8.1: Memory Safety Integration**. It integrates NVE with Nirqoba's existing HMMM/CDMM ownership, borrow, lifetime and allocation-family model through `nve::MemorySafetyVerifier`, an intraprocedural, flow-sensitive analyzer that runs after `StaticVerifier` and `ProvenanceEngine` for NVE-enabled functions. It adds eight memory obligation kinds and a `static_bound` field in `NVE-MANIFEST-V5`, with proof states `Proven`, `Contradicted` (`NRQ3051`), `Unproven` (`NRQ3050`), `Unsupported` (`NRQ3052`) and `RuntimeEnforced` only for unproven nullability and unproven bounds with a known `static_bound >= 0` in `verify runtime`/`verify hybrid` mode. Runtime guards bind to the protected dereference/index/member operation, reuse the evaluated operand, and call the existing side-effecting `nrq_nve_guard` ABI (deterministic `NRQ3061`, fatal exit 70, no cleanup); statically proven paths emit zero guards. Unknown aliasing, lifetime, bounds and permissions are never treated as safe, and unsupported memory constructs/calls fail closed. Secret/erasure, capability/effect and resource/`budget`/`deadline`/`tmr<T>` subsystems remain unimplemented; their exact integration prerequisites are documented. Windows x64 is the only validated target; native Linux validation is deferred in `TODO_FOR_LINUX.md` and macOS is out of scope. The numeric project version remains `0.431.0`; only `NIRQOBA_VERSION_LABEL` in the root `CMakeLists.txt` changed. Full evidence, measurements, limitations and the Phase 8 boundary are in `reports/nve-1.189-beta.md`.

### Changes in the release

- **Memory-safety analyzer (`compiler/include/nirqoba/NVE/MemorySafety.h`, `compiler/lib/NVE/MemorySafety.cpp`, `compiler/lib/Sema/TypeChecker.cpp`):** adds `nve::MemorySafetyVerifier`, invoked from `TypeChecker::run_static_verification` after `StaticVerifier` and `ProvenanceEngine` only when no earlier diagnostic failed and only for functions with an existing `FunctionVerification` record. It reuses HMMM/CDMM ownership and borrow/lifetime state with no competing ownership model, allocator or per-object runtime metadata. `NIRQOBA_MEMORY_STATS=1` prints `NVE-MEMORY-STATS functions=... obligations=... runtime_enforced=... elapsed_ms=...` to stderr.
- **Verification IR and manifest (`compiler/include/nirqoba/NVE/VerificationIR.h`, `compiler/lib/NVE/VerificationIR.cpp`):** adds `MemoryNullability`, `MemoryBounds`, `MemoryLifetime`, `MemoryOwnership`, `MemoryAliasing`, `MemoryInitialization`, `MemoryDeallocation` and `MemoryPermission` with `contract_scope="memory"`, `trust=Verified`, stable `nve-<fnv1a64>` id and `static_bound` (`-1` when unknown). `NVE-MANIFEST-V5` appends the kinds and field after the V4 24-field record (25 fields total, previous positions preserved); all pipeline integrity checks remain active.
- **TIR guard binding (`compiler/include/nirqoba/TIR/Builder.h`, `compiler/lib/TIR/Builder.cpp`):** emits one `VerifyObligation` marker per memory obligation and binds `RuntimeEnforced` obligations to hooks at dereference read/write, index read/write and pointer-base member read/write. The guard reuses the same lowered pointer/index value as the protected operation (single evaluation), conjoins bounds checks with `tir.binary.bitwise_and`, and emits `nve.runtime_guard` lowering to the existing `nrq_nve_guard(i32, ptr, ptr, ptr)` ABI. An unbound `RuntimeEnforced` memory obligation is an internal compile error; non-runtime obligations without a dedicated hook emit metadata-only markers before the terminator.
- **Diagnostics:** adds `NRQ3051` (contradicted memory obligation), `NRQ3050` (unproven memory obligation) and `NRQ3052` (unsupported memory operation/call/construct), with specific failure categories such as `out_of_bounds`, `null_dereference`, `aliasing_violation`, `unverified_call` and `closure_pointer_capture`.
- **Tests and fixtures (`tests/unit/nve_memory_test.cpp`, `tests/CMakeLists.txt`, `tests/integration/{positive,negative}/nve_memory_*`):** adds 9 `NveMemory*` unit tests (111 total `Nve` tests) and 17 `nve_memory_*` fixtures (7 positive, 10 negative; 248 total `nve_*` fixtures) covering manifest V5, proven zero-guard paths, static allocation bounds, runtime bounds guards (including lower bound and allocation capacity), static/runtime nullable dereference, unknown pointer bounds, alias conflict, external pointer argument, closure pointer capture and early returns. Windows x64 RelWithDebInfo passes 111/111 unit, 248/248 `nve_*` and 167/167 `memory_model`; Release passes 111/111 unit and 248/248 `nve_*` fixtures (including 17/17 `nve_memory_*`). Full repository regression is recorded in `reports/nve-1.189-beta.md`.
- **Benchmark (`benchmarks/nve/run_memory_benchmark.py`, `benchmarks/nve/results-memory-1.189-beta.json`, `benchmarks/nve/README.md`):** Windows AMD64, `-O2`, 1,000,000 iterations, median of 7 runs: unverified 0 guard calls / 0 obligations / 137,216-byte executable, run 25.5743 ms; statically proven 0 guard calls / 1 obligation / 137,216 bytes (delta 0), run 22.5637 ms (0.8823x); runtime guarded 1 guard call / 1 obligation / 144,384 bytes (+7,168), run 33.9227 ms (1.3264x).
- **Documentation:** updates `docs/nve/{ARCHITECTURE,SEMANTICS,THREAT_MODEL,IMPLEMENTATION_STATUS,VERIFICATION_MATRIX,MEMORY_SAFETY_INTEGRATION}.md`, `docs/memory-model/{ownership,overview,hmmm-performance}.md`, `TODO_FOR_LINUX.md`, `docs/releases/VERSION_LOG_v2.md` and adds `reports/nve-1.189-beta.md`. Pre-existing uncommitted user changes in `docs/TODO.md` and `docs/compiler/cli.md` are preserved.

## Version 1.185-beta

### Summary of Changes (since `1.181-beta`)

Release label `1.181-beta` -> `1.185-beta`. This is **NVE Phase 7: Runtime Enforcement Engine**. It adds explicit `verify runtime`/`verify hybrid` and `reject runtime`/`reject hybrid` clause-point guards for `require`, `assert` and `reject`/`forbid`, with static elimination of proven clauses, a mandatory side-effecting `nrq_nve_guard` call for unresolved clauses, fail-closed runtime policy allow-lists (capability, policy, trust boundary, provenance), process-wide guard budget and monotonic deadline resources, deterministic `NRQ3061` failure diagnostics with exit code 70 and no cleanup, and `lib/std/nve.nrqba` helpers. `NVE-MANIFEST-V4` adds the `RuntimeEnforced` proof state while preserving the 24-field layout. Runtime/hybrid `ensure`/`invariant`, `assume`, conditional/operation-form rejection and runtime taint tracking remain rejected or absent; runtime `provenance("label")` is an allow-list predicate, not taint tracking; guards are clause-point predicates, not atomic transactions. Phase 8 compatibility integration points are documented only and not implemented. Windows x64 is the only validated target; native Linux validation is deferred in `TODO_FOR_LINUX.md` and macOS is out of scope. The numeric project version remains `0.431.0`; only `NIRQOBA_VERSION_LABEL` in the root `CMakeLists.txt` changed. Full evidence, measurements, limitations and the Phase 8 boundary are in `reports/nve-1.185-beta.md`.

### Changes in the release

- **Frontend and static engine (`compiler/lib/Frontend/Parser.cpp`, `compiler/lib/Sema/TypeChecker.cpp`, `compiler/lib/NVE/StaticVerifier.cpp`):** accepts runtime/hybrid verify and standalone reject blocks for `require`/`assert`/`reject`/`forbid`, rejecting runtime/hybrid `ensure`/`invariant`, `assume`, conditional/operation-form rejection and `forbid` in `verify` with `NRQ2022`. Static verification still runs: `Proven` eliminates the guard, `Contradicted` fails compilation with `NRQ3051`, and `Unproven`/`Unsupported` becomes `RuntimeEnforced`. Guarded clauses refine later static checks; runtime `require` is not an assumed entry precondition.
- **Verification IR and manifest (`compiler/include/nirqoba/NVE/VerificationIR.h`, `compiler/lib/NVE/VerificationIR.cpp`):** adds the `RuntimeEnforced` proof state, `NVE-MANIFEST-V4` header/version handling with the same 24-field record layout, and verbose `runtime_enforced=` summary accounting; all six pipeline manifest checks remain active.
- **TIR/MLIR/LLVM guard lowering (`compiler/lib/TIR/Builder.cpp`, `compiler/lib/Lowering/TirToMlir.cpp`, `compiler/include/nirqoba/Lowering/RuntimeAttributes.h`):** evaluates each runtime clause condition once at its clause point, negates `reject`/`forbid`, and emits `nrq_nve_guard(passed, metadata, obligation_id, predicate_category)` with static metadata (kind, source condition text, location, function, context). The guard is side-effecting (`OtherReadWriteArgRead`), `nounwind`, non-`willreturn` with `nocapture` metadata arguments, so optimization/LTO cannot remove or weaken it; metadata-only behavior for static and unreachable obligations is preserved.
- **Runtime enforcement (`runtime/include/nirqoba/runtime/nve.h`, `runtime/src/nve_runtime.cpp`, `runtime/CMakeLists.txt`):** reads the immutable policy snapshot once under `std::call_once`; exposes named capability/policy/trust-boundary/provenance allow-list helpers, guard-budget and deadline checks over an atomic process-wide counter and monotonic clock; enforces configuration error -> budget -> deadline -> predicate order; prints deterministic `NRQ3061` diagnostics and exits via `nrq_runtime_fatal` with code 70 and no cleanup. Missing named lists deny; malformed/empty limits latch `enforcement_error`; absent limits mean no limit.
- **Standard-library helpers (`lib/std/nve.nrqba`):** adds `capability`, `policy`, `trust_boundary`, `provenance`, `deadline_ok`, `guard_budget_ok`, `remaining_guards` and `remaining_ms` over the same runtime ABI.
- **Tests and fixtures (`tests/unit/nve_runtime_test.cpp`, `tests/unit/nve_test.cpp`, `tests/integration/{positive,negative}/nve_runtime_*`):** adds 11 `NveRuntimeMode` unit tests (102 total `Nve` tests) and 27 `nve_runtime_*` fixtures (9 positive, 18 negative; 231 total `nve_*` fixtures) covering static elimination, side-effect-once, guard durability, capability/policy/trust/provenance allow/deny, spoofing, malformed config, budget/deadline and concurrency, no-cleanup, nested/module failure propagation, runtime rejection and async rejection. Windows x64 RelWithDebInfo: 102/102 unit and 231/231 `nve_*` fixtures pass; Release: 102/102 unit and 27/27 runtime fixtures pass. Full repository regression is recorded in `reports/nve-1.185-beta.md`.
- **Benchmark (`benchmarks/nve/run_runtime_benchmark.py`, `benchmarks/nve/results-runtime-1.185-beta.json`):** Windows AMD64, `-O2`, 1,000,000 iterations, median of 7 runs: unverified 0 guard call sites / 0 declarations, run median 19.0202 ms; statically proven 0/0, 18.2983 ms (0.9620x), no guard overhead; dynamically guarded 1/1, 26.2635 ms (1.3808x), executable +7,168 bytes.
- **Documentation:** updates `docs/nve/{ARCHITECTURE,SEMANTICS,THREAT_MODEL,IMPLEMENTATION_STATUS,VERIFICATION_MATRIX}.md`, `TODO_FOR_LINUX.md`, `docs/releases/VERSION_LOG_v2.md` and adds `reports/nve-1.185-beta.md`. Pre-existing uncommitted user changes in `docs/TODO.md` and `docs/compiler/cli.md` are preserved.

## Version 1.181-beta

### Summary of Changes (since `1.178-beta`)

Release label `1.178-beta` -> `1.181-beta`. This is **NVE Phase 6.1 standard-library sink coverage closure**. It wires deferred Phase 6 source, sink and sanitizer contexts to real standard-library APIs: URL destination/path/query components (new `NetworkPath` context and `sanitize.url_query_value`/`sanitize.url_path_segment` sanitizers), HTTP/TLS/socket destinations and pointer/borrow request mutation, JSON/TOML/archive/compression deserialization sources, GPU shader compilation as dynamic code, process argv versus executable program, filesystem file chunks and file paths, and reviewed `/lib/` module recognition. It also fixes full-suite precision defects for compile-time functions and FFI value arguments. Confirmed flows fail with `NRQ3060`; the engine remains compile-time-only with no runtime metadata, new TIR obligations or `NVE-MANIFEST-V3` changes. Standard-library families with no real API (HTML/script rendering, executable-object deserialization, authentication/credentials) are documented as unsupported rather than given fake sinks. Windows x64 is the only validated target; native Linux validation is deferred in `TODO_FOR_LINUX.md` and macOS is out of scope. The numeric project version remains `0.431.0`; only `NIRQOBA_VERSION_LABEL` in the root `CMakeLists.txt` changed. Full evidence, measurements and limits are in `reports/nve-1.181-beta.md`.

### Changes in the release

- **Contexts and sanitizers (`compiler/include/nirqoba/NVE/Provenance.h`, `lib/std/sanitize.nrqba`):** adds `Context::NetworkPath` (16 contexts, `kContextCount = 16`), and reviewed `sanitize.url_query_value` (`NetworkQuery`) and `sanitize.url_path_segment` (`NetworkPath`) implementations with context-specific percent-encoding.
- **Standard-library catalog and analyzer (`compiler/lib/NVE/Provenance.cpp`):** URL construction with separate destination/path/query checks; HTTP/TLS/TCP/UDP destination host/port checks; `http.send` pointer/borrow pointee and target-storage provenance; `Request_add_query` documented safe encoder; free JSON/TOML serializers preserve pointee provenance; JSON/TOML/archive/compression/SPIR-V decoders produce `SerializedData`; archive/compression/hash/GPU file path sinks; `fs.File_read_chunk` source and `fs.File_open_existing` sink; process argv as ordinary data, `Command_new` as `ProcessProgram` and `Command_run` as `ProcessOutput`; GPU shader compilation as `DynamicCode`/`ProcessOutput`; `is_library_decl` recognizes any `/lib/` path segment; comptime functions are not runtime provenance roots; FFI pointer-write tainting applies only to out/address/pointer arguments, not plain value lvalues.
- **Fixtures and validation:** 35 new `nve_prov_*` fixtures (25 negative, 10 positive; 61 total: 45 negative, 16 positive) covering URL components/sanitizers, HTTP/TLS/net/process boundaries, JSON/TOML/archive/compression sources, filesystem streams, GPU dynamic code, secrets, FFI value arguments, container/closure/cross-module and `-O2` consistency. All 61 pass on Windows x64; NVE unit 91/91; targeted standard-library batch 63/63; full repository suite result is recorded in `reports/nve-1.181-beta.md`.
- **Documentation:** updated `docs/nve/{ARCHITECTURE,SEMANTICS,THREAT_MODEL,IMPLEMENTATION_STATUS,VERIFICATION_MATRIX}.md`, `TODO_FOR_LINUX.md`, `docs/TODO.md` (pre-existing user edits preserved) and `reports/nve-1.181-beta.md`.

## Version 1.178-beta

### Summary of Changes (since `1.175-beta`)

Release label `1.175-beta` -> `1.178-beta`. This is the **NVE Phase 6 provenance and taint engine** milestone. It adds a compile-time-only provenance/taint analysis after static verification, with source/origin classification, flow-sensitive propagation, context-specific reviewed sanitizers, sensitive sink checking, interprocedural summaries across modules/packages, FFI/external conservative handling and SQL protection through existing SQLite APIs. Confirmed source-to-sensitive-sink flows fail compilation with `NRQ3060` naming the source, transformation trace, sink and missing sanitizer guarantee. The engine adds no runtime metadata, checks, allocations, TIR obligations or verification-table entries and preserves Phase 5 proofs/rejections and `NVE-MANIFEST-V3` integrity (`NRQ3053`). Windows x64 is the only validated target; native Linux validation is deferred in `TODO_FOR_LINUX.md` and macOS is out of scope. The numeric project version remains `0.431.0`; only `NIRQOBA_VERSION_LABEL` in the root `CMakeLists.txt` changed. Full evidence, measurements and limits are in `reports/nve-1.178-beta.md`.

### Changes in the release

- **Provenance model (`compiler/include/nirqoba/NVE/Provenance.h`):** origins (constant, user/network/filesystem/database/environment/external library/FFI/secret/serialized data/process output/unknown), 15 sink/render contexts, symbolic `TrustFormula` and per-context `Requirement` algebra, `ClosureBinding`/`ClosureInfo`, `Provenance`, `SinkObligation`, `FunctionSummary`, pimpl `ProvenanceEngine` and compile-time measurement counters. No runtime value metadata is introduced.
- **Provenance engine (`compiler/lib/NVE/Provenance.cpp`):** requirement/trust normalization and instantiation, provenance joins (union origins/deps/targets, conjunction requirements/trust), reviewed standard-library catalog (SQLite, process, filesystem, environment, HTTP/network, JSON, list/string builders, text/path/URL transforms), flow-sensitive analysis with deterministic slots and pointer pointees, fields/containers/aliases, closures and capture mutations/escaping closures (pre-shape summaries refreshed, captures passed defensively), branch joins, muted loop fixed point capped at 24 plus final reporting pass, early returns/goto conservative joins, grouped/inline `attempt` handlers, `defer` execution at scope exit in reverse order, memory-index checks, cross-module/package summaries with cache and recursion guard (uncached conservative recursion), conservative handling of externals/FFI/generic templates/no-body/library functions, stale-summary prevention, and deduplicated `NRQ3060` reporting. `NIRQOBA_PROVENANCE_STATS=1` prints one compile-time stats line.
- **Sanitizer library (`lib/std/sanitize.nrqba`):** real implementations of `html_text`, `html_attribute`, `js_string`, `sql_identifier`, `path_segment` and `shell_argument`, each mapped to exactly one context. Arbitrary user functions, validation, normalization and general transforms never grant sanitizer guarantees; transforms invalidate prior target-context guarantees unless the input was trusted.
- **SQL protection:** existing SQLite APIs only. `Database_exec`/`Database_prepare` query text is checked for `SqlSyntax | SqlIdentifier`; externally influenced executable SQL/concatenated query text fails with `NRQ3060`; prepared parameter binding (`Statement_bind_*`) is a safe constant API preserving legitimate external values; `Statement_col_*` produces `DatabaseResult`; `sanitize.sql_identifier` satisfies only identifier context. No new database driver or runtime was added.
- **Diagnostics and integration (`Diagnostic.h`, `DiagnosticRenderer.cpp`, `TypeChecker.cpp`, `compiler/CMakeLists.txt`):** new `NRQ3060` (`diag::kProvenanceViolation`, `kProvenanceViolation`), NVE diagnostic recognition, engine run after `nve::StaticVerifier` inside `run_static_verification` on the fully typed AST, and stats instrumentation gated by `NIRQOBA_PROVENANCE_STATS`. Existing `NRQ3053`/`NVE-MANIFEST-V3` checks and Phase 5 proofs/rejections are unchanged.
- **Fixtures and validation:** 26 permanent `nve_prov_*` integration fixtures (20 negative, 6 positive) covering direct/indirect flows, branch/loop, aliasing, containers, closures/capture/escape, sanitizer context confusion/invalidation/unreviewed functions, FFI/external/unknown, SQL concatenation/unsafe identifier/prepared binding, cross-module, `attempt` fallback, deferred cleanup, memory index and `-O2` NVE manifest/verification integrity. All 26 pass on Windows x64; a targeted legacy regression batch passes 66/66. Full suite and Linux validation were not rerun.

## Version 1.175-beta

### Summary of Changes (since `1.171-beta`)

Release label `1.171-beta` -> `1.175-beta`. This milestone is a compiler-correctness and shared Vulkan dependency-closure release; NVE Phase 6 provenance/taint was not started. It fixes NVE `NRQ3053` integrity failures (vacuous verify clauses after terminators and non-root-module closure link symbols), fixes repeated same-receiver calls reading stale state under optimization by correcting memory-effect origins for pointer-loaded accesses, closes dotted package import gaps for nested package directories, deeply dotted missing modules, and string-literal path imports with dotted filename stems, and adds shared `VK_KHR_dynamic_rendering` / Vulkan 1.3 declarations and loader dispatch. Windows x64 is the only validated target; native Linux validation is deferred in `TODO_FOR_LINUX.md` and macOS is out of scope. The numeric project version remains `0.431.0`; only `NIRQOBA_VERSION_LABEL` in the root `CMakeLists.txt` changed. Full evidence and limits are in `reports/dependency-closure-1.175-beta.md`.

### Changes in the release

- **NVE marker preservation (`compiler/include/nirqoba/TIR/Builder.h`,
  `compiler/lib/TIR/Builder.cpp`):** static verification records vacuous
  obligations for verify clauses in unreachable code, but TIR lowering dropped
  the statements after a block terminator and emitted no `VerifyObligation`
  marker, so TIR table/marker pairing failed with `NRQ3053`. Metadata-only
  markers are now emitted before the terminator (keeping the block
  terminator and avoiding `NRQ4003`), with the original statement skipped so
  no runtime code is introduced. Covered by
  `positive/nve_verify_unreachable_clauses` and
  `positive/nve_verify_unreachable_clauses_o2`.
- **NVE non-root-module closures and opt-in runtime build wiring:** generated
  closure/thunk declarations inside non-root modules already carry the module
  prefix in their symbol name; Sema now records that generated name as the
  link symbol on every closure declaration path so lowering does not qualify
  it a second time and break NVE obligation pairing (`NRQ3053`). The
  `nirqoba` target now depends on opt-in runtime archives that the compiler's
  closure link step expects.
- **Stale reads across repeated receiver calls
  (`compiler/lib/Lowering/PassPipeline.cpp`):** `InferFunctionMemoryEffectsPass`
  classified accesses through pointers loaded from argument memory as
  `AddressOrigin::Argument`, so callee `argmem` effects reached through other
  memory were not propagated to `reads_other`/`writes_other`. Pointer-loaded
  accesses are now `AddressOrigin::Other`; `loaded_pointer_origin` carries the
  underlying origin and propagates callee `argmem` effects for non-argument
  origins. Regression coverage
  (`receiver_same_call_stale_read_{debug,o2,ipo_minimal}` and large-function
  stress fixtures) confirms refreshed results at `-O0`, `-O2` and
  `-O2 --ipo=minimal`.
- **Dotted package imports and project graph
  (`compiler/lib/Project/ProjectGraph.cpp`,
  `compiler/lib/Driver/ModuleResolver.cpp`,
  `compiler/include/nirqoba/Frontend/Ast.h`,
  `compiler/lib/Sema/TypeChecker.cpp`):** nested package directories are
  recursively mapped to dotted submodule keys (for example
  `lib/pkg/sub/leaf.nrqba` -> `pkg.sub.leaf`, depth capped at 8,
  deterministic order, library entry excluded); three-or-more-segment dotted
  imports without an exact mapping report `NRQ3028` for the full dotted path
  instead of falling back to a legacy selective import; string-literal path
  imports keep dotted filename stems (`import "sub/file.v1";` defaults to
  alias `file.v1`). Existing two-segment selective-import behavior, canonical
  leaf-name matching, private visibility and `NRQ3042` ambiguity reporting
  (sorted candidate modules plus qualified-access suggestion) are preserved
  and covered by eleven new integration fixtures plus the existing import and
  module suites.
- **Shared Vulkan dynamic rendering (`lib/vulkan/types.nrqba`,
  `lib/vulkan/loader.nrqba`):** adds `@repr(C)` declarations for
  `VkRenderingAttachmentInfo` (72 B), `VkRenderingInfo` (72 B),
  `VkPipelineRenderingCreateInfo` (40 B),
  `VkPhysicalDeviceDynamicRenderingFeatures` (24 B) and
  `VkCommandBufferInheritanceRenderingInfo` (56 B), supporting aliases,
  `VK_API_VERSION_1_3`, KHR version/extension constants, sTypes
  `1000044000`-`1000044004` with KHR aliases, rendering flags, resolve modes,
  `VK_ATTACHMENT_STORE_OP_NONE` aliases, attachment/depth/stencil layouts and
  `VK_FORMAT_UNDEFINED`. `VulkanDevice.load` resolves
  `vkCmdBeginRendering`/`vkCmdEndRendering` from the core 1.3 names first and
  falls back to the `KHR` aliases; the two PFN fields are optional and excluded
  from `is_complete()`, with `has_dynamic_rendering()` reporting entry-point
  availability and null-safe `begin_rendering()`/`end_rendering()` wrappers.
  Compile-time x64 ABI checks and runtime dispatch validation are separate
  fixtures.
- **Tests:** adds two NVE fixtures, five stale-read/optimization fixtures,
  eleven dotted-import fixtures, one Vulkan ABI fixture and one installed-
  driver runtime dispatch fixture (skipped without an ICD); existing Vulkan
  swapchain/extent loader fixture updated for the new optional fields.
  Validation on a fresh Windows x64 RelWithDebInfo rebuild: NVE unit 91/91;
  NVE integration 143/143 (51 positive, 92 negative); stale reads 5/5;
  import selection 50/50; Vulkan selection 27/27; standalone Graphics
  integration 47/47 in a temporary copy using the updated shared libraries.
- **Documentation and reports:** `docs/TODO.md`, `docs/reference/vulkan-reference.md`,
  `docs/nve/{ARCHITECTURE,SEMANTICS,IMPLEMENTATION_STATUS,VERIFICATION_MATRIX,THREAT_MODEL}.md`,
  `TODO_FOR_LINUX.md` and `reports/dependency-closure-1.175-beta.md` record
  the fixes, coverage, declaration-vs-runtime boundaries and deferred work.

### Limitations

- Windows x64 is the only validated target. Native Linux validation for
  `1.175-beta` is deferred in `TODO_FOR_LINUX.md`; macOS and other
  architectures remain unvalidated.
- Vulkan dynamic-rendering runtime validation requires an installed ICD and
  skips when none is present; the validated machine had an Intel Iris Xe
  Vulkan 1.4 ICD but no Vulkan SDK/headers or validation layers, so
  validation-layer-clean execution is not claimed.
- `has_dynamic_rendering()` checks entry-point availability only. Enabling
  `VkPhysicalDeviceDynamicRenderingFeatures` or `VK_KHR_dynamic_rendering`
  and querying API version/feature support remain caller responsibilities; no
  dedicated feature/core-version query helper was added. The swapchain wrapper
  and render-pass convenience API are unchanged, and the standalone Graphics
  repository was not modified.
- Dotted import limits remain: two-segment imports without an exact mapping
  retain legacy selective-import meaning, nested mapping has depth cap 8, and
  unqualified ambiguity is diagnosed rather than auto-resolved.
- The stale-read fix corrects the memory-origin modeling defect; it is not a
  general optimizer audit or a new alias-analysis guarantee. NVE Phase 6
  provenance/taint remains not started. Windows installer work and unrelated
  pre-existing CLI/compiler changes remain outside this milestone.

---

## Version 1.171-beta

### Summary of Changes (since `1.167-beta`)

Release label `1.167-beta` -> `1.171-beta`. This milestone completes **NVE
Phase 5: Rejection Engine**: deterministic, explainable, fail-closed static
rejection policies with `verify { reject <bool-expr>; }` and standalone
`reject { forbid <bool-expr>; ... }`. A forbidden predicate must be provably
false; false yields `Proven` with state refinement `P=false` and zero runtime
code, true yields `Contradicted` with failure category `forbidden_state`
(`NRQ3051`), unknown fails `NRQ3050`, and unsupported expressions fail
`NRQ3052` while preserving their category. Reject clauses integrate with the
existing abstract interpreter, ranges, branch refinement, early returns,
loops, mutation/aliasing invalidation, contracts, trust propagation and
compositional summaries, never receive the top-level `require` assumption
exemption, and are usable from summaries only when proven. Runtime, hybrid,
conditional (`if`/`when`) and operation-form rejection forms are rejected
explicitly with `NRQ2022`; `assume` remains absent. The verification manifest
is bumped to `NVE-MANIFEST-V3` for obligation kind `reject` (24-field layout
unchanged). NVE Phase 6 provenance/taint was not started. Windows x64 is the
only validated target; native Linux validation is deferred in
`TODO_FOR_LINUX.md`, and macOS is out of scope. The numeric project version
remains `0.431.0`; only `NIRQOBA_VERSION_LABEL` in the root `CMakeLists.txt`
changed.

### Changes in the release

- **Rejection syntax and AST (`compiler/include/nirqoba/Frontend/Ast.h`,
  `Parser.h`, `Parser.cpp`, `AstPrinter.cpp`):** `VerifyClauseKind::Reject`
  and `VerifyStmt::is_standalone_reject()`/`set_standalone_reject()`;
  parser support for `reject <bool-expr>;` inside `verify`, standalone
  `reject { forbid <bool-expr>; ... }`, contextual `reject` keyword handling,
  and explicit `NRQ2021`/`NRQ2022` diagnostics for malformed blocks, empty
  reject blocks, `reject runtime/hybrid`, `forbid runtime/hybrid`,
  conditional `reject/forbid ... if|when`, operation-form `reject` and
  `forbid` inside `verify`. `old(...)`/`result` parse inside reject clauses so
  Sema reports precise context errors.
- **Sema and instantiations (`compiler/lib/Sema/TypeChecker.cpp`,
  `Comptime.cpp`, `GenericInstantiation.cpp`, `compiler/lib/TIR/Builder.cpp`):**
  reject/forbid `bool` type checks, placement following local
  `require`/`assert`, `old()`/`result` invalidity in reject clauses, rejection
  in async/comptime contexts (`NRQ3049`), generic instantiation cloning of the
  standalone flag, comptime diagnostics, and TIR `"reject"` marker mapping.
- **Verification engine (`compiler/lib/NVE/StaticVerifier.cpp`):**
  `reject_outcome_for`, clause predicate wrapper, `obligation_kind_for`
  integration; negative-proof evaluation and outcome inversion that never
  turns `Unproven`/`Unsupported` into `Proven`; refinement with `P=false` on
  accepted rejection; trust inheritance from assumed preconditions; summary
  gate requiring proven reject clauses; unreachable vacuous proofs; rejection
  diagnostics (`reject obligation '...'`, `forbidden_state`, guidance) with
  version `1.171-beta`.
- **Verification IR (`compiler/include/nirqoba/NVE/VerificationIR.h`,
  `VerificationIR.cpp`):** obligation kind `Reject` with `"reject"` canonical
  name/roundtrip and `NVE-MANIFEST-V3` header version; existing 24-field
  percent-encoded canonical manifest, decoder, manifest comparison and
  pipeline integrity checks (`NRQ3053`) remain in force for the extended
  obligation-kind set.
- **Tests (`tests/unit/nve_test.cpp`, `tests/integration/{positive,negative}/
  nve_reject_*`):** 91 `Nve` unit tests including the `NveRejection.*` suite;
  29 new rejection fixtures (8 positive, 21 negative) covering proven false,
  standalone forbid blocks, contradicted `NRQ3051`/`forbidden_state`,
  unproven/unsupported fail-closed, branches/early returns/unreachable,
  mutation/aliasing invalidation, loops, contracts/trust, summaries,
  unsupported/conditional/mode forms, malformed syntax, type/context/
  `old()`/`result`, async/comptime and TIR/manifest V3 tampering/consistency at
  debug/release/`-O0`/`-O2`. Existing `nve_*` expectations updated for
  `NVE-MANIFEST-V3`, `1.171-beta` diagnostic version strings and the new reject
  clause semantics.
- **Documentation and reports:** `docs/nve/ARCHITECTURE.md`,
  `SEMANTICS.md`, `THREAT_MODEL.md` (threats T15-T17), `IMPLEMENTATION_STATUS.md`,
  `VERIFICATION_MATRIX.md`, `docs/TODO.md`, `TODO_FOR_LINUX.md`,
  `benchmarks/nve/README.md` and `reports/nve-1.171-beta.md` document the
  supported static subset, proof/rejection rules, tests, measurements,
  limitations and the explicit Phase 6 boundary.

---

## Version 1.167-beta

### Summary of Changes (since `1.163-beta`)

Release label `1.163-beta` -> `1.167-beta`. This milestone adds **Native Input &
I/O Foundations**: a runtime input C ABI and Nirqoba `import input;` module,
keyboard/mouse/console/terminal/window event types, a portable terminal byte
stream parser with deterministic UTF-8 recovery and escape-sequence
interpretation, native Win32 console record decoding and raw-mode save/restore,
a feed-driven Win32 window-message decoder, and a source-level POSIX backend
whose native validation is deferred. Every source delivers the same typed 80-byte
`Event` through a bounded 1024-event queue with drop-newest overflow, advancing
sequence numbers and monotonic timestamps. Core owns the native
sources/primitives and event interpretation; a UI framework such as NirqoTUI
still owns its own queues, routing, widget/focus state, layout, rendering and
frame processing, and no NirqoTUI architecture was added here. The legacy
`std/terminal` contract is unchanged. Windows x64 is the only validated target;
native Linux validation is deferred in `TODO_FOR_LINUX.md`, and macOS is out of
scope. The NVE `1.163-beta` verifier and its limits are unchanged and **NVE
Phase 5 was not started**. The numeric project version remains `0.431.0`; only
`NIRQOBA_VERSION_LABEL` in the root `CMakeLists.txt` changed.

### Changes in the release

- **Runtime input ABI and event layout
  (`runtime/include/nirqoba/runtime/input.h`,
  `runtime/src/input_internal.h`, `input_common.cpp`):** `nrq_input_*` C ABI
  with three source kinds (`TERMINAL`, `CONSOLE`, `WINDOW`), status
  codes (`OK`, `TIMEOUT`, `ERR_INVALID`, `ERR_UNSUPPORTED`, `ERR_NOT_CONSOLE`,
  `ERR_IO`), event kinds (`KEY_DOWN`/`KEY_UP`/`TEXT`/mouse/wheel/resize/focus/
  close, reserved `PASTE`), `FLAG_REPEAT`, `MOD_*` bits, 1-based `BUTTON_*`,
  canonical `KEY_*` codes above the Unicode range, and a fixed 80-byte
  `@repr(C)`-compatible `nrq_input_event` (C++ `static_assert` on size).
  Sources are opaque generation-token handles in a registry
  (`nrq_input_live_count`); stale/destroyed handles return
  `ERR_INVALID` instead of being dereferenced. Each source has a mutex, a
  bounded 1024-event ring (81,920 bytes) and monotonic timestamps; when full,
  the newest event is dropped, `overflow_count` increments and `sequence`
  still advances so gaps are observable. `nrq_input_last_error()` is
  thread-local, reset at the start of each public call and reported as a
  negative status. Shutdown hooks (`nirq::runtime::release_input_resources`)
  are called from `runtime/src/io_windows.cpp` and `io_linux.cpp`.
- **Terminal byte-stream parser (`runtime/src/input_terminal.cpp`):**
  incremental UTF-8 decoding with deterministic U+FFFD recovery for invalid
  continuations, overlong forms, surrogates, out-of-range values and stray
  continuation bytes; CR/LF/Tab/Backspace/DEL handling; CSI arrows/editing keys
  and F1-F20, SS3 F1-F4, xterm modifier parameters, Kitty CSI-u
  press/repeat/release, focus reports (`CSI I`/`O`), resize reports
  (`CSI 8;rows;cols t`), SGR mouse and legacy X10 mouse (press, release, drag,
  wheel, X1/X2, modifiers); OSC/DCS strings and unknown or private-prefix CSI
  sequences ignored without poisoning input; malformed-input counter;
  deterministic `flush()` for dangling ESC and truncated sequences; safe
  parameter/bounds handling.
- **Platform backends (`runtime/src/input_console_windows.cpp`,
  `runtime/src/input_window_windows.cpp`, `runtime/src/input_linux.cpp`,
  `runtime/CMakeLists.txt`):** Windows console source reads native
  `ReadConsoleInputW` records (key down/up, repeat counts and flags, UTF-16
  surrogate-pair text, mouse buttons/motion/wheel, buffer-size resize, focus)
  with no lossy ANSI round trip, blocking waits via `WaitForSingleObject`,
  console raw-mode save-once/idempotent restore and restore on destroy/shutdown.
  Windows window source decodes forwarded `WM_KEYDOWN/UP`, `WM_SYSKEYDOWN/UP`,
  `WM_CHAR`, `WM_UNICHAR`, mouse button/move/wheel messages, `WM_SIZE`,
  `WM_SETFOCUS`, `WM_KILLFOCUS` (clearing tracked modifiers) and `WM_CLOSE`;
  wheel screen coordinates convert via `ScreenToClient` when an `HWND` is
  supplied. The runtime links `user32` for that call. The POSIX Linux backend
  compiles `TERMINAL`/`CONSOLE` on the shared parser and `termios`/`poll` on
  stdin, and returns `ERR_UNSUPPORTED` for `WINDOW`; it is source-level only
  and was not built or validated natively in this milestone.
- **Standard library module (`lib/std/input.nrqba`):** public `@repr(C) Event`,
  all source/event/flag/modifier/button/key constants, `OK`/`TIMEOUT`/`ERR_*`
  as `int` matching status-returning members, helper functions (`zero_event`,
  `is_event`, `event_kind_name`, `source_kind_name`, `error_name`, `live_count`,
  `last_error`), and an owned `Source` class with `open_terminal`,
  `open_console`, `open_window`, `create`, `valid`, `kind` (`int32`), `is_tty`,
  `enable_raw`/`restore_raw`/`is_raw`, `wait`, `next`, `read_into`,
  `feed`/`feed_bytes`, `flush`, `window_feed`, `overflow_count`,
  `malformed_count`, `last_sequence`, `destroy` and `Drop`.
- **Unit tests (`tests/unit/input_lifecycle_test.cpp`,
  `input_terminal_test.cpp`, `input_window_test.cpp`, `input_edge_test.cpp`,
  `tests/CMakeLists.txt`):** 31 tests across `InputTest` (7),
  `InputTerminalTest` (12), `InputWindowTest` (7; Windows-only) and
  `InputEdgeTest` (5), covering event layout/keys/text, queue behaviour,
  console raw mode and lifecycle, terminal parser coverage, UTF-8/Kitty/mouse
  semantics, bounds/refill/concurrency, and Win32 window message decoding.
- **Examples and integration fixtures (`examples/input/`,
  `tests/integration/positive/input_*`):** five runnable examples
  (`01_terminal_keyboard`, `02_terminal_mouse_focus_resize`,
  `03_console_raw` and `04_window_messages` Windows-only,
  `05_framework_event_loop`) plus `examples/input/README.md`, and seven
  integration fixtures pinning their outputs and self-contained Unicode,
  error and cleanup cases (five platform-neutral, two `win32`).
- **Benchmark (`benchmarks/input/main.nrqba`, `run_benchmark.py`, `README.md`,
  `results.json`):** terminal parser feed/drain throughput, batched read
  throughput, single-event round trip, overflow drop cost, source lifecycle
  cost, Win32 window decoding and fixed footprint (80-byte event, 1024-event
  81,920-byte queue per source), with correctness/lifecycle validation and
  derived per-event metrics.
- **Documentation (`docs/stdlib/input.md`, `docs/runtime/terminal-contracts.md`,
  `docs/runtime/ffi-abi.md`, `docs/runtime/nirqotui-integration.md`, `docs/stdlib/io.md`,
  `README.md`, `docs/TODO.md`, `TODO_FOR_LINUX.md`,
  `reports/input-1.167-beta.md`):** new native input guide, updated terminal
  contracts and framework/FFI/IO integration guidance, documentation index,
  recorded `1.167-beta` limitations, deferred native Linux validation
  checklist and the completion report.

### Validation

- **Version:** `Nirqoba version 1.167-beta` (numeric project version unchanged
  at `0.431.0`; only `NIRQOBA_VERSION_LABEL` changed in root `CMakeLists.txt`).
- **Unit tests:** `build/msvc-dev/tests/nirqoba_unit_tests.exe Input` -> 31 / 31
  passed on Windows x64.
- **Integration tests:** `python tests/run_tests.py --compiler
  build/msvc-dev/bin/nirqoba.exe --skip-memory-model --filter "positive/input_"`
  -> 7 / 7 passed, 0 failed, 0 skipped.
- **Benchmark (`benchmarks/input/results.json`, Windows x64, single host):**
  - Footprint: `event_bytes` 80, `queue_capacity` 1024,
    `queue_bytes_per_source` 81,920.
  - Terminal parser feed/drain: 25,600 events from 102,400 bytes in
    1,096,100 ns -> 42.82 ns/event, no overflow.
  - Batched feed + read: 102,400 events in 3,546,600 ns -> 34.63 ns/event,
    no overflow.
  - Single-event round trip: 10,000 iterations in 2,306,600 ns -> 230.66 ns
    average; every event was `KEY_UP`.
  - Overflow drop path: 4,096 dropped bytes in 102,000 ns -> 24.9 ns/byte,
    `last_sequence` advanced to 5120.
  - Lifecycle: 2,000 create/destroy cycles in 44,679,800 ns -> 22,339.9 ns
    average per source (includes allocating the fixed 81,920-byte ring).
  - Win32 window decoder: 204,800 `WM_MOUSEMOVE` events in 27,632,500 ns ->
    134.92 ns/event, no overflow.
  - `roundtrip_ok` 1, `lifecycle_ok` 1, `cleanup_live_after` 0. Values are
    single-host measurements, not portable performance guarantees.
- **Platform:** Windows x64 MSVC validated. Native Linux validation deferred in
  `TODO_FOR_LINUX.md`; macOS and other targets not supported/validated.

### Compatibility and limitations

- Existing `std/terminal` (`poll_key` uses `ReadConsoleInputA` and is lossy for
  non-ASCII text) and all existing compiler/runtime behavior are unchanged;
  the new module is additive. NVE `1.163-beta` behavior is unchanged and NVE
  Phase 5 is not implemented.
- `TERMINAL`/`WINDOW` sources are feed-driven and never block; callers own the
  OS read loop. `EVENT_PASTE` is reserved and bracketed paste is not parsed.
  Only the documented terminal sequence families are interpreted. Terminal
  mouse coordinates are normalized to 0-based cells (SGR parameters minus 1;
  legacy X10 bytes offset by 32 then minus 1). The window
  decoder is Win32-only and core neither creates windows nor captures the
  mouse. Console raw mode changes input buffering only; output code page,
  cursor, alternate screen, title and ANSI enabling remain a framework session
  guard's job. Destroying a source while another thread blocks in a read on it
  is unsupported. Native Linux validation and macOS remain deferred/out of
  scope. Full limits are recorded in `docs/stdlib/input.md`, `docs/TODO.md` and
  `TODO_FOR_LINUX.md`.

## Version 1.163-beta

### Summary of Changes (since `1.159-beta`)

Release label `1.159-beta` -> `1.163-beta`. This milestone is **NVE
Milestone 1.163-beta (Phase 4): contracts, invariants and state verification**
for the strict static subset. `verify { ... }` now accepts `require`, `assert`,
`ensure` and `invariant` clauses with `old()` and `result`; preconditions are
recorded as trust `Assumed` at function entry and discharged at direct call
sites; postconditions are proven on every applicable successful return path;
loop, scoped and object-state invariants are checked; mutation-aware
postconditions use a shallow abstract entry snapshot for `old()`; and
compositional summaries are fingerprinted, invalidated with dependents and
unusable when a contract is not proven. Verification remains compile-time only,
with no runtime evaluation, runtime/hybrid enforcement, `assume`, `reject`,
provenance/taint or Phase 5 work. Verification IR is extended to
`NVE-MANIFEST-V2` with contract identity/scope/trust preserved through
TIR/MLIR/LLVM. HMMM + CDMM, deterministic ownership and existing
compiler/runtime architecture are unchanged. Windows x64 is the only validated
target; native Linux validation is deferred in `TODO_FOR_LINUX.md`, and macOS
remains out of scope. The numeric project version remains `0.431.0`; only the
release label changed.

### Changes in the release

- **Contract syntax and typing (`docs/nve/SEMANTICS.md`,
  `compiler/include/nirqoba/Frontend/Ast.h`,
  `compiler/lib/Frontend/Parser.cpp`, `compiler/lib/Sema/TypeChecker.cpp`):**
  extended `parse_verify` to accept `require`, `assert`, `ensure` and
  `invariant` clauses with `old(...)` and `result` expressions; added
  placement/context rules (loop/scoped/object-state invariants, no nested or
  loop `ensure`, `old()`/`result` restrictions) under `NRQ3049` and kept
  later-phase clauses (`assume`, `reject`) rejected with `NRQ2022`.
- **Verification IR (`docs/nve/ARCHITECTURE.md`,
  `compiler/include/nirqoba/NVE/VerificationIR.h`,
  `compiler/lib/NVE/VerificationIR.cpp`,
  `compiler/lib/TIR/*`, `compiler/lib/MLIR/*`, `compiler/lib/LLVM/*`):**
  extended obligation records with `contract_id`, `contract_scope` and trust;
  canonical `NVE-MANIFEST-V2` (24 fields, FNV-1a 64-bit digest) with decoder and
  comparator; contract metadata carried through TIR tables/markers, MLIR
  attributes and LLVM named metadata `nirqoba.nve`; integrity checks
  (`NRQ3053`) at each pipeline stage.

- **Contracts, invariants and static engine (`docs/nve/THREAT_MODEL.md`,
  `docs/nve/IMPLEMENTATION_STATUS.md`, `docs/nve/VERIFICATION_MATRIX.md`,
  `compiler/include/nirqoba/NVE/StaticVerifier.h`,
  `compiler/lib/NVE/StaticVerifier.cpp`):**
  - function-scope `require` checked at its declaration point; contradicted
    requirements fail (`NRQ3051`); unproven entry preconditions are recorded as
    trust `Assumed` (`assumed_precondition`) and become body facts; direct
    non-method call sites discharge callee function-scope preconditions with
    call-site obligations sharing the callee `contract_id`; callee-local
    preconditions are internal, not call-site contracts; method/receiver and
    indirect calls are not discharged;
  - deferred `ensure` checked on every applicable successful return path with
    `result` bound per path, including early/multiple returns, branch merges
    and mutations;
  - loop invariants (base, preservation/`continue`, `break`, exit), scoped
    invariants (declaration, normal exit, abrupt exits) and object-state
    invariants on `self` methods (assumed at entry, proven at every successful
    return);
  - `old()` backed by a shallow abstract entry-state snapshot over trackable
    state paths (no runtime object copies); nested `old()`, `result` inside
    `old()` and non-trackable operands rejected;
  - mutation-aware contracts, pointer-write invalidation
    (`mutation_invalidated`), unsupported pointer/mutable-reference field
    access and external/impure calls in contracts, contract overflow reporting;
  - compositional pure-scalar summaries keyed by symbol/argument ranges,
    definition/dependency fingerprints with cascading invalidation, and
    unusable summaries when a contract/invariant is not proven on every path;
  - overhead controls: clause-free functions skip contract collection, scope
    frames, deferred contract state and entry snapshots; precondition cache and
    summary reuse.
- **Tests (`tests/unit/nve_test.cpp`, `tests/integration/positive/nve_*`,
  `tests/integration/negative/nve_*`):** 75 Nve unit tests; 39 positive and 71
  negative `nve_*` integration fixtures, including 19 positive and 32 negative
  `nve_contract_*` fixtures for preconditions, postconditions, `old()`/`result`,
  invariants, mutation/aliasing, external/impure calls, overflow, call-site
  propagation, summaries and build-mode consistency.
- **Benchmarks (`benchmarks/nve/run_benchmark.py`,
  `benchmarks/nve/results.json`, `benchmarks/nve/README.md`):** four corpora
  (ordinary 120 functions, 361-obligation verified, 630-obligation
  contract-heavy, 540-obligation call-heavy) comparing the `1.155-beta`
  baseline with `1.163-beta` (1 warmup + 7 runs, median and peak working set).
  Recorded medians: ordinary `check` 50.334 ms / 26.336 MB baseline vs
  63.648 ms / 28.32 MB candidate (+26.45% check), `build --emit=llvm-raw -O2`
  117.522 ms / 41.586 MB vs 126.398 ms / 43.578 MB (+7.55% build); verified
  72.886 ms check / 152.765 ms build; contract-heavy 99.561 ms check /
  169.105 ms build; call-heavy 62.122 ms check / 134.176 ms build.
- **Documentation and platform:** added
  `docs/nve/{SEMANTICS,ARCHITECTURE,IMPLEMENTATION_STATUS,VERIFICATION_MATRIX,THREAT_MODEL}.md`,
  `reports/nve-1.163-beta.md`, updated `project_context/NVE_ROADMAP.md`,
  `docs/TODO.md` and `TODO_FOR_LINUX.md`; release label bumped to `1.163-beta`
  in build and diagnostic version strings.

### Validation

- Windows x64 MSVC (`x86_64-pc-windows-msvc`), LLVM/MLIR 23.1.4.
- `nirqoba_unit_tests.exe Nve`: 75/75 passed.
- `tests/run_tests.py --skip-memory-model --filter nve`: 115/115 passed
  (all 109 `nve_*` fixtures; the substring filter also matches unrelated
  `*conversion*` fixtures); release/`--debug`/`-O0`/`-O2` consistency fixtures
  included.
- After adding the loop-invariant `continue` regression fixture
  (`nve_contract_loop_invariant_continue_fail`), the five loop-invariant
  fixtures ran 5/5 passed.
- `nirqoba --version` reports `Nirqoba version 1.163-beta`.
- Benchmarks recorded in `benchmarks/nve/results.json`.
- Native Linux validation deferred in `TODO_FOR_LINUX.md`; macOS out of scope.

### Limitations and deliberate non-goals

- Later-phase NVE features are intentionally absent: `verify runtime`,
  `verify hybrid`, `assume`, `reject` and the Phase 5 rejection engine, runtime
  enforcement, provenance/taint tracking, security policies/capabilities/
  effects, proof certificates, verified lowering, advanced concurrency/
  termination/liveness reasoning, SMT/theorem proving and cross-module summary
  persistence.
- The verifier remains conservative: unproven parameters/globals without a
  proven guard, dynamic loops, narrowing casts, `@Nullable` refinement, dynamic
  array/string `.length`, pointers/dynamic indexing/mutable-reference field
  access, external/impure calls in contracts, method/indirect call-site
  discharge, recursive summaries and `old()` outside trackable entry state
  paths fail closed or remain `Assumed` as documented.

## Version 1.159-beta

### Summary of Changes (since `1.155-beta`)

Release label `1.155-beta` -> `1.159-beta`. This milestone is **NVE
Milestone 1.159-beta (Phases 0-3)**: strict static verification with
`verify { require <bool-expr>; assert <bool-expr>; }`, a durable verification
IR preserved through TIR/MLIR/LLVM with integrity checks, and a conservative
static verification engine with four proof states (`Proven`, `Contradicted`,
`Unproven`, `Unsupported`). Compilation succeeds only when every obligation is
`Proven`; anything unknown or unsupported fails compilation and is never turned
into an assumption. Verification conditions are compile-time only and are never
evaluated at runtime. HMMM + CDMM, deterministic ownership, and the existing
compiler/runtime architecture are preserved. Windows x64 is the only validated
target; native Linux validation is deferred in `TODO_FOR_LINUX.md`, and macOS
remains out of scope. `verify runtime`, `verify hybrid`, contracts, `assume`,
`ensure`, `invariant`, `reject`, runtime rejection, provenance/taint and
security policies are deliberately not implemented in this milestone and are
rejected rather than approximated.

### Changes in the release

- **Formal semantics and strict syntax
  (`docs/nve/SEMANTICS.md`, `compiler/include/nirqoba/Frontend/Ast.h`,
  `compiler/lib/Frontend/Parser.cpp`, `compiler/lib/Frontend/AstPrinter.cpp`):**
  added `VerifyStmt`/`VerifyClause` AST nodes and `parse_verify` for the strict
  `verify { require ...; assert ...; }` form. Empty blocks, empty conditions,
  missing semicolons and trailing garbage report `NRQ2021`. Unsupported modes
  and clauses (`verify runtime`, `verify hybrid`, `ensure`, `reject`, `assume`,
  `invariant`, ...) report a single `NRQ2022` with balanced-block recovery.
  `verify` stays a contextual keyword. `ModuleResolver` now passes module source
  text to `Parser` so original condition expressions are retained for
  diagnostics and verification records.
- **Type checking (`compiler/include/nirqoba/Sema/TypeChecker.h`,
  `compiler/lib/Sema/TypeChecker.cpp`, `Comptime.cpp`,
  `GenericInstantiation.cpp`):** `check_verify` requires `bool` conditions and
  rejects `verify` in `comptime` and `async` functions (including nested blocks,
  before coroutine rewriting) with `NRQ3049`. Verification runs after semantic
  analysis and before lowering, so `check`, `build`, `run`, debug/release and
  `-O0`/`-O2` share one result.
- **Verification IR
  (`compiler/include/nirqoba/NVE/VerificationIR.h`,
  `compiler/lib/NVE/VerificationIR.cpp`):** durable obligation/function records
  with four proof states and two kinds, FNV-1a 64-bit digest, canonical
  percent-encoded `NVE-MANIFEST-V1` manifest sorted by function symbol then id,
  strict decoder and manifest comparator. TIR carries
  `OpKind::VerifyObligation` markers and per-function verification tables
  (`TIR/IR.*`, `TIR/Builder.*`, `TIR/Printing.cpp`, `TIR/Verifier.cpp`), with
  table/marker/source consistency enforced as `NRQ3053`. `TirToMlir` emits
  `nirqoba.nve_obligations` per function and an always-present
  `nirqoba.nve_manifest` (including the canonical empty manifest for programs
  without `verify`); `LLVMEmitter` emits LLVM named metadata `nirqoba.nve`.
  `CompilationPipeline` re-derives and checks the manifest after TIR lowering,
  MLIR translation/optimization/lowering, and LLVM translation/optimization/LTO
  (`NRQ3053` on mismatch) and reports an `nve:` summary with `--verbose`.
  `VerifyObligation` emits no runtime code.
- **Static verification engine
  (`compiler/include/nirqoba/NVE/IntegerDomain.h`,
  `compiler/lib/NVE/IntegerDomain.cpp`, `StaticVerifier.h/.cpp`):** portable
  width-aware signed/unsigned interval domain with exact
  overflow/underflow/division-by-zero detection, bitwise/shift modeling, cast
  truncation tracking, comparisons and three-valued booleans. Abstract
  interpreter tracks integer ranges, booleans, nullability, fixed string
  literal lengths, unsupported markers and reachability; handles mutation,
  branch/else refinement, merges, conservative loop widening with
  constant-bounded loop proving, early returns, unreachable obligations
  (recorded vacuously) and fingerprint-validated pure scalar function summaries
  with dependent invalidation.
- **Structured diagnostics
  (`compiler/include/nirqoba/Diagnostics/Diagnostic.h`,
  `compiler/lib/Diagnostics/DiagnosticRenderer.cpp`):** stable codes
  `NRQ2021`, `NRQ2022`, `NRQ3049`, `NRQ3050` (unproven), `NRQ3051`
  (contradicted), `NRQ3052` (unsupported) and `NRQ3053` (pipeline integrity),
  with location, original expression, proof status, failure category, rule,
  inferred values, explanation and guidance.
- **Tests and fixtures (`tests/unit/nve_test.cpp`,
  `tests/CMakeLists.txt`, `tests/integration/{positive,negative}/nve_verify_*`):**
  50 unit tests in `NveIntegerDomain`, `NveVerificationIR`,
  `NveStaticVerifier` and `NveTirIntegrity`; 18 positive and 41 negative
  integration fixtures covering syntax, sema, constants, signed/unsigned
  boundaries, overflow/underflow, division by zero, casts, contradictions,
  unproven/unsupported, branches, mutation, merges, loops, early returns,
  definite initialization, bounds/indexing, ownership/borrowing reads,
  summaries, optimization/build-mode consistency, diagnostics, adversarial
  cases, IR integrity and runtime non-evaluation.
- **Documentation (`docs/nve/ARCHITECTURE.md`, `SEMANTICS.md`,
  `IMPLEMENTATION_STATUS.md`, `VERIFICATION_MATRIX.md`, `THREAT_MODEL.md`,
  `project_context/NVE_ROADMAP.md`, `docs/TODO.md`, `TODO_FOR_LINUX.md`,
  `reports/nve-1.159-beta.md`):** architecture and pipeline integration map,
  formal syntax/semantics, threat model, implementation status, requirement
  traceability/verification matrix, roadmap implementation status, TODOs and
  deferred Linux validation, and the phase report.

### Validation

- **Version:** `Nirqoba version 1.159-beta` (numeric project version unchanged
  at `0.431.0`; only `NIRQOBA_VERSION_LABEL` changed in root `CMakeLists.txt`).
- **Unit tests:** `nirqoba_unit_tests.exe Nve` -> 50 / 50 passed.
- **Integration tests:** `python tests/run_tests.py --compiler
  build/msvc-dev/bin/nirqoba.exe --skip-memory-model --filter "nve_"` -> 59 /
  59 passed, 0 failed, 0 skipped.
- **Benchmarks (`benchmarks/nve/`, Windows 11, baseline `1.155-beta` from
  `1a86180b` vs candidate `1.159-beta`, 1 warmup + 7 measured runs, 120-function
  corpus, verified variant with 361 proven obligations):**
  - Baseline program `check`: baseline median 58.762 ms (21.957 MiB peak),
    candidate median 69.965 ms (23.172 MiB peak) -> candidate overhead +19.07%.
  - Baseline program `build --emit=llvm-raw -O2`: baseline median 189.318 ms
    (37.527 MiB peak), candidate median 213.528 ms (38.594 MiB peak) ->
    candidate overhead +12.79%.
  - Verified program (361 obligations): candidate `check` median 91.404 ms
    (25.809 MiB peak); candidate `build --emit=llvm-raw -O2` median 232.290 ms
    (41.312 MiB peak).
  - Full measurements and source/IR digests are recorded in
    `benchmarks/nve/results.json`; values are single-host measurements, not
    portable performance guarantees.
- **Platform:** validated on Windows x64 MSVC RelWithDebInfo. Native Linux
  validation deferred in `TODO_FOR_LINUX.md`; macOS and other targets not
  validated.

### Compatibility and limitations

- Programs without `verify` blocks compile and run normally; the canonical empty
  manifest `NVE-MANIFEST-V1|14650fb0739d0383|0` is emitted and verified.
- Verification is compile-time only; no runtime checks are inserted and
  obligation conditions are never evaluated or duplicated at runtime.
- The verifier is deliberately conservative and fails closed: unproven
  parameters/globals, dynamic loops/loop invariants, narrowing casts that may
  truncate, `@Nullable` refinement, fixed-array `.length` (`NRQ3015`),
  `length(arr)`, variable string/owned-array `.length`, pointer/index/memory/
  aggregate expressions, external/FFI/body-less calls and impure summaries are
  rejected with `NRQ3050`/`NRQ3052` (or `NRQ3015`/`NRQ2022`/`NRQ3049` where
  applicable).
- Later-phase NVE features remain absent and rejected rather than approximated.

---

## Version 1.155-beta

### Summary of Changes (since `1.151-beta`)

Release label `1.151-beta` -> `1.155-beta`. This milestone is Reliability,
Memory Safety & Limitation Mitigation: it closes or safely mitigates the
highest-risk residual ownership, archive, process, DNS, cancellation,
source-analysis and JSON performance gaps recorded in `1.151-beta`. Windows x64
is the only validated target; native Linux validation is deferred in the
`1.155-beta` section of `TODO_FOR_LINUX.md`, and macOS remains unsupported and
unvalidated. Public contracts, HMMM + CDMM architecture, deterministic
ownership and project boundaries are preserved; no functionality was added
through C++/Rust/Python or external-runtime workarounds, and no Altair or
Nirqoba-Graphics change was made.

### Changes in the release

- **Windows process containment and lifecycle hardening
  (`runtime/include/nirqoba/runtime/process.h`, `runtime/src/process_windows.cpp`,
  `lib/std/process.nrqba`):** each child is assigned to a per-child Job Object
  with `JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE`, created `CREATE_SUSPENDED`,
  assigned, then resumed. Reap/close terminates descendants before joining
  reader threads; reader joins are bounded and use `CancelSynchronousIo`;
  process handles stay open until free; waits no longer hold the process state
  lock; named-pipe stdin is overlapped and interruptible through stop/io
  events; `close_stdin` signals stop before taking the mutex; pipe-close is
  normalized to `ERROR_BROKEN_PIPE`. Mode-1 capture and mode-3 unread spool are
  capped at 16 MiB per stream, with explicit truncation reporting and spool
  failure errors. Debug-only `nrq_debug_process_set_fail_spool(mode)` supports
  failure-injection tests.
- **Process ABI and std API additions
  (`runtime/include/nirqoba/runtime/process.h`, `lib/std/process.nrqba`):**
  added `nrq_process_wait_timeout`, `nrq_process_terminate_tree`,
  `nrq_process_write_stdin_timeout` and `nrq_process_stream_truncated`, with
  std `wait_timeout` (`Ok(true)` exited/reaped, `Ok(false)` timeout),
  `terminate_tree`, `write_stdin_timeout`/`write_stdin_text_timeout` returning
  `StdinWrite {written, timed_out}` (with `written` a lower bound on timeout),
  and `stream_truncated`/`stdout_truncated`/`stderr_truncated`. Linux source
  mirrors were updated; `terminate_tree` delegates to direct-child termination
  on POSIX and was not compiled or validated natively. Process-level
  cancellation tokens remain unintegrated; callers use timeouts plus
  `terminate_tree`.
- **Filesystem hard-link count
  (`runtime/include/nirqoba/runtime/fs_ops.h`, `runtime/src/fs.cpp`,
  `runtime/src/fs_linux.cpp`, `lib/std/fs.nrqba`):** added
  `nrq_fs_link_count` (Windows and Linux source) exposed as `fs.link_count`,
  with unit coverage for hard links, unlinked files, missing paths and null
  arguments.
- **Archive hard-link refusal, extraction journal and explicit recovery
  (`lib/std/archive.nrqba`):** preflight refuses overwriting an existing target
  whose link count is greater than one with `ERR_UNSAFE_PATH`. Extraction
  writes and flushes the complete plan to
  `<destination>/nrqba_archive_backup/journal.txt` before changing targets,
  records `R`/`D`/`F` operations, confirms backups with size/CRC (`K` records)
  before truncating a target, and blocks new extraction with
  `ERR_RECOVERY_REQUIRED = 12` while a pending journal exists. Added
  `archive.recover_extraction(destination)` returning `RecoveryReport
  {removed_files, restored_files, removed_dirs, removed_backups, root_removed,
  complete}`. The parser strictly rejects malformed/duplicate/non-canonical
  records without touching targets; recovery preserves unconfirmed targets,
  verifies backups before restoring confirmed overwrites, tolerates a missing
  confirmed backup only when the target already matches the recorded size/CRC,
  and deletes backups before the journal commit so cleanup can be retried.
  Successful extraction removes the journal first (the success commit point),
  then backups and the reserved backup root.
- **Bounded DNS admission and explicit busy errors
  (`runtime/include/nirqoba/runtime/net.h`, `runtime/src/dns_deadline.cpp`,
  `runtime/src/socket_windows.cpp`, `lib/std/net.nrqba`, `lib/std/tls.nrqba`,
  `lib/std/http.nrqba`):** resolver pools use four workers with a bounded
  waiting queue (`kMaxQueuedWideDnsRequests = 32`, `kMaxQueuedDnsRequests =
  32`); saturation immediately returns `NRQ_NET_ERR_BUSY = 14` with detail `0`,
  surfaced as `NetError.Busy`/`TlsError.Busy`/`HttpError.Busy` (`error_name`
  `busy`). Added debug `nrq_debug_dns_queue_capacity` and a persistent debug
  hook for bounded-queue tests. Linux resolver-pool mirrors were updated as
  source but not natively validated.
- **JSON hot-path maintenance (`lib/std/json.nrqba`):** `index_remove` inlines
  the shrink precondition before calling `index_shrink(capacity)` while
  retaining `INDEX_SHRINK_MIN_CAPACITY = 1024`; `at`/`as_int` retain their
  original bodies. An exploratory inline-accessor variant was rejected after a
  paired run regressed `json_array_at_us` (`-15.4%`, `0/6`), and reverting the
  accessors restored array access to flat.
- **Documentation and evidence:** updated `docs/stdlib/archive.md`, `docs/stdlib/io.md`,
  `docs/stdlib/networking.md`, `docs/stdlib/concurrency.md`, `docs/runtime/cleanup.md`,
  `TODO_FOR_LINUX.md` (1.155 deferred Linux checklist), `docs/TODO.md`
  (1.155 classification and validation record), `benchmarks/stdlib_perf/README.md`,
  new `benchmarks/stdlib_perf/results-1.155-beta-windows-x64.json`,
  `CMakeLists.txt` (version label `1.155-beta`), `README.md`, and this log.
  Historical entries were preserved rather than deleted.

### TODO classification summary

Every relevant TODO entry is classified in the `1.155-beta` section of
`docs/TODO.md` as **Fixed/mitigated**, **Accepted**, **Deferred** or
**Unresolved** with evidence. Closure is claimed only where implementation and
Windows x64 verification exist:

- **Fixed / mitigated:** Windows process containment, descendant termination
  before reader joins, bounded reader joins, non-locking waits, interruptible
  overlapped stdin, explicit 16 MiB stream caps/truncation and spool failure
  reporting, and new timeout/tree/truncation APIs; `fs.link_count` and archive
  hard-link overwrite refusal; archive extraction journal, backup size/CRC
  confirmation, `ERR_RECOVERY_REQUIRED` and retry-safe
  `archive.recover_extraction`; bounded DNS admission queue with explicit
  `Busy` errors and debug hooks. The `1.151-beta` `json_at_us` and
  `json_mutation_us` confirmed regressions are closed as confirmed regressions
  (both are within threshold in the paired run); no JSON speedup is claimed.
- **Accepted:** archive cooperative-recovery limits (callers quiesce writers;
  no process-kill/power-loss guarantee, no atomic journal rename/directory
  fsync, CRCs do not defend against a writer that tampers journal and backups
  consistently, cleanup failures after the journal commit report
  `complete=false` without a retry journal, success-cleanup backup failure may
  leave orphan backups); post-preflight hard-link race; non-ASCII duplicate
  detection at the exclusive-create recheck; concurrent destination writers;
  secure-open extraction cost; mode-1 cap and no `run()` truncation flag;
  embedded-NUL process output text truncation; stuck in-flight DNS lookups
  occupying a worker; async-sync indirect-acquisition rollback scope;
  TIR cleanup limits; QA2-03 dynamic/owned array teardown and `owned_array`
  overwrite behavior; SHA partial-block/incremental cost; 1024-slot JSON
  floor.
- **Deferred:** SHA-NI/hardware-accelerated hashing; multi-thread allocator,
  fragmentation and peak-memory harness dimensions; native Linux validation
  for `1.155-beta`; macOS backend and validation (unsupported).
- **Unresolved:** QA2-03 dynamic-index fixed-array element moves and closure
  environment nested moves; SC-02/SC-03 source-only borrow-flow candidates
  without a concrete failing repro; stale Windows installer payload.

No newly confirmed critical correctness blocker remains in the audited scope;
the accepted/deferred/unresolved items remain explicitly open rather than
claimed fixed.

### Paired benchmark methodology and results

`benchmarks/stdlib_perf/results-1.155-beta-windows-x64.json` records six timed
sessions after one warmup, alternating baseline and candidate, with every
checksum matched. Baseline is commit `fae67d81` (`1.151-beta`) and its `lib/std`
tree; candidate is this worktree, whose `lib/std/json.nrqba` matches the tree
committed as `941649db`. Both benchmark binaries were built by the same
candidate compiler (`-O2`, `--warnings=none`) with only the module path
differing. Shared-host Windows x64 wall-clock timings are observations, not
universal claims. Acceptance thresholds in
`docs/memory-model/hmmm-performance.md`: confirmed win = at least 5% median
improvement and at least 4/6 session wins; confirmed regression = at least 5%
median worsening and at most 2/6 wins; checksum mismatch rejects the run.

| Metric | Baseline (us) | Candidate (us) | Change | Candidate wins |
|---|---:|---:|---:|---:|
| `hash_digest_hex_us` | 1740.5 | 1739.0 | +0.1% | 4/6 |
| `json_array_at_us` | 68.0 | 68.0 | 0.0% | 2/6 |
| `json_at_us` | 75.5 | 75.5 | 0.0% | 2/6 |
| `json_escaped_stringify_us` | 217586.5 | 213897.0 | +1.7% | 5/6 |
| `json_key_at_us` | 331.5 | 333.5 | -0.6% | 2/6 |
| `json_mutation_us` | 20134.5 | 20779.0 | -3.2% | 3/6 |
| `json_numeric_stringify_us` | 77217.5 | 75262.5 | +2.5% | 4/6 |
| `json_small_array_parse_us` | 31665.0 | 31836.0 | -0.5% | 4/6 |
| `json_small_object_parse_us` | 40886.0 | 41126.5 | -0.6% | 2/6 |
| `json_try_stringify_invalid_us` | 738.0 | 741.5 | -0.5% | 2/6 |
| `json_try_stringify_valid_us` | 53382.0 | 52711.5 | +1.3% | 3/6 |
| `json_value_at_us` | 60.0 | 59.0 | +1.7% | 4/6 |
| `json_wide_parse_us` | 64061.0 | 61924.5 | +3.3% | 4/6 |
| `sha256_blocks_us` | 20542.5 | 20207.5 | +1.6% | 3/6 |
| `sha256_incremental_us` | 13253.0 | 13607.0 | -2.7% | 3/6 |
| `sha512_blocks_us` | 12966.5 | 12956.0 | +0.1% | 3/6 |
| `sha512_incremental_us` | 8433.0 | 8396.0 | +0.4% | 3/6 |

Every median delta is between `-3.2%` and `+3.3%` and no metric combines a 5%
delta with the required win count, so no confirmed win or regression was
observed and no speedup is claimed. The targeted `1.151-beta` regressions are
cleared: `json_at_us` is flat (`0.0%`, `2/6`) instead of `-13.6%` / `0/6`, and
`json_mutation_us` is `-3.2%` (`3/6`) instead of `-5.8%` / `1/6`; both are
within the regression threshold. `json_array_at_us` is flat (`0.0%`, `2/6`);
the rejected exploratory accessor-inline variant had worsened it to `-15.4%`
(`0/6`), which is why the final change keeps only the inline shrink
precondition. SHA and the other JSON paths are unchanged, so their previous
wins are not expected against this baseline and their timings are within
noise. No new allocation-throughput, fragmentation, peak-memory or
multithread-allocator harness was added.

### Validation and limits

- **Windows x64 build/version (final `1.155-beta` tree):** native MSVC/Ninja
  build of `nirqoba,nirqoba_unit_tests` succeeded; `nirqoba --version` prints
  `Nirqoba version 1.155-beta`, LLVM/MLIR `23.1.4` and variant target
  `x86_64-pc-windows-msvc`.
- **Windows x64 targeted unit filters:** **172/172** passed, `0` failed:
  `ProcessRuntimeTest` `17/17`, `FsStreamRuntimeTest` `8/8`, `BorrowFlowTest`
  `14/14`, `OwnershipTest` `46/46`, `NetTest` `12/12` (including
  `DeadlineLookupsCoverBlockedDnsResolution` and
  `DnsPoolBoundsQueueAndRecoversAfterSaturation`), `SyncTest` `59/59` and
  `AsyncSyncTest` `16/16`.
- **Windows x64 targeted integration run:** filter
  `std_process_reliability|std_process_api|std_process_io|std_process_run|std_process_errors|std_archive_|std_url_api|std_net_api|std_tls_api|std_http_api|std_http_security|std_http_streaming|std_http_https|std_networking_cleanup|std_json_|async_sync_cancel_`
  selected **33**, passed **33**, failed **0**, skipped **0**, exit 0,
  including `std_process_reliability`, `std_process_api`, `std_process_io`,
  `std_process_run`, `std_process_errors`, all archive fixtures (including
  `std_archive_recovery`, `std_archive_hardlink_overwrite`,
  `std_archive_negative` and `std_archive_overwrite_rollback`), the JSON
  fixtures, the URL/net/TLS/HTTP/cleanup fixtures and all three
  `async_sync_cancel_*` fixtures.
- **Windows x64 cleanup/archive/process/networking memory-model selection:**
  28 fixtures covering arena payload cleanup, closure captured/cell drops,
  owning collection drop walk, concurrency cleanup, discarded temporaries,
  field-move early return/error propagation/conditional overwrite/loop
  transfer/nested and fixed-array overwrite/generic and large-aggregate
  guards, propagated result/option/consumed binding, uninitialized
  partial/nested/user-drop guards, generic owned text/drop order,
  manual/automatic cleanup, hash context cleanup, and
  archive/compression/io-process/process-stream cleanup:
  **28 selected, 28 passed, 0 failed, 0 skipped**, exit 0.
- **Not run / not claimed:** full Windows unit suite (1,118 registered tests),
  full integration/memory-model suite, repeated stress, PGO, examples,
  installer rebuild, new synthetic allocation/fragmentation/peak-memory or
  multithread-allocator benchmarks, native Linux build/unit/integration/stress/
  benchmarks, macOS/FreeBSD/32-bit/non-x64 validation. Historical `1.1-stable`
  Linux results are not reused as validation for this milestone.
- **Known limits:** archive recovery is cooperative and requires quiescing
  concurrent destination writers; the journal is flushed but not atomically
  renamed and no directory fsync is performed; journal and backups tampered
  together by the same writer can pass the CRC consistency check; leftover
  reserved-directory files can prevent directory removal; cleanup failure
  after the journal commit reports `complete=false` without a retry journal;
  success-cleanup backup removal failure can leave orphan backups without a
  journal. A hard link created after archive preflight remains a race.
  Process-level cancellation tokens are not integrated (timeouts plus
  `terminate_tree` are caller-driven), the POSIX mirror for tree termination
  is direct-child only and unvalidated, and `run()` has no truncation flag.
  A permanently stuck DNS lookup can still occupy one of four workers after
  caller timeout. Async-sync rollback remains limited to direct awaited
  `mutex.lock`/`semaphore.acquire`; TIR cleanup, QA2-03 and SC-02/SC-03 remain
  as classified. Native Linux validation commands and exit criteria are in the
  `1.155-beta` section of `TODO_FOR_LINUX.md`.

---

## Version 1.151-beta

### Summary of Changes (since `1.147-beta`)

Release label `1.147-beta` -> `1.151-beta`. This milestone hardens justified
runtime, filesystem, compression, serialization and cleanup limits and records
the unified HMMM + CDMM performance model with paired before/after stdlib
measurements. Windows x64 is the only validated target; native Linux validation
is deferred in `TODO_FOR_LINUX.md`, and macOS remains unsupported and
unvalidated. HMMM (Hybrid Memory Management Model) is the lifetime policy
implemented by CDMM, not a second allocator, collector or ownership model. No
C++, Rust, Python or external-runtime workaround was used for Nirqoba
functionality; no Altair or Nirqoba-Graphics change was made.

### Changes in the release

- **Opened-handle filesystem identity and truncation
  (`runtime/include/nirqoba/runtime/fs_ops.h`, `runtime/src/fs.cpp`,
  `runtime/src/fs_linux.cpp`, `lib/std/fs.nrqba`):** added
  `nrq_fs_file_same(first, second, out_same)` and
  `nrq_fs_file_truncate(file, size)` runtime APIs, exposed as std
  `File.same_file(borrow ptr File)` and `File.truncate(int64)` returning
  `Result<bool, int>` / `Result<int, int>` as appropriate. Windows uses
  `GetFileInformationByHandle` for identity and `SetEndOfFile` while preserving
  the current file offset; invalid handles/arguments and read-only truncation
  return the underlying Win32 error code. Linux source uses
  `fstat` (`st_dev`/`st_ino`) and `ftruncate`; it is not natively validated in
  this milestone. Unit tests `HandleIdentityDetectsHardLinksAndDistinctFiles`
  and `HandleTruncateResizesAndPreservesOffset` cover same-name, hard-link,
  distinct-file, null/invalid argument, shrink, grow-to-zero-tail, preserved
  offset and read-only denial, with `std_fs_handle_identity_truncate` covering
  the std wrapper.
- **Handle-safe GZIP overwrite of an existing destination
  (`lib/std/compression.nrqba`):** `gzip_compress_file_with_buffer` now opens
  the destination with `open_read() | open_write() | open_create()` (never
  `open_truncate`), compares the already-open reader and writer handles with
  `File.same_file`, rejects the alias with the destination untouched, and only
  then truncates through the compared writer with `writer.truncate(0)` before
  writing. The lexical absolute-path precheck remains for early user-facing
  rejection, and the path-level identity precheck was removed. New fixture
  `std_compression_gzip_truncate_existing` verifies that a shorter compressed
  payload overwrites a longer stale destination without leaving a tail; the
  existing same-path-alias fixture still passes. This removes the
  check-then-open gap for the existing-destination overwrite path, not a claim
  of an atomic compare-and-open primitive or general filesystem transaction.
- **Direct string-builder range append
  (`compiler/lib/Sema/TypeChecker.cpp`,
  `compiler/lib/Lowering/TirToMlir.cpp`,
  `runtime/include/nirqoba/runtime/string_ops.h`,
  `runtime/src/string_windows.cpp`, `runtime/src/string_linux.cpp`):** added
  compiler/runtime builtin
  `string_builder.append_range(builder, text, start, length)` backed by
  `nrq_string_builder_append_range`. It reserves and copies bytes directly
  into the builder without allocating an intermediate slice; the caller
  guarantees the range lies within the string, while the runtime ignores null
  builders/text, negative start and non-positive length and does not perform
  an extra `strlen` scan. Fixture `string_builder_append_range` covers valid
  segments, zero/negative lengths, negative start and growth across appends.
- **JSON index growth/shrink (`lib/std/json.nrqba`):** extracted slot-table
  `index_rehash(new_capacity)` for growth and shrink so only occupied slots
  are moved and order is preserved; growth and shrink now share it. Added
  `INDEX_SHRINK_MIN_CAPACITY = 1024`: tables at or below 1024 slots are never
  shrunk, while larger tables shrink when live entries fall to
  `capacity / 64`, targeting the smallest power of two at least
  `max(1024, index_used * 2)`. Removals invoke the shrink check. The
  `std_json_index_invariants` fixture now populates 2500 keys, removes 2490
  and checks preserved order, lookups and serialization, exercising the
  large-index shrink-to-floor path.
- **JSON checked serialization (`lib/std/json.nrqba`):** added a conservative
  `may_be_unserializable` document hint set by public `make_string`,
  `make_string_owned`, `object_set`, `object_set_owned` and non-finite
  `make_number` without scanning text; parser-internal
  `make_parsed_string`/`object_set_owned_parsed` leave it clear because the
  full input was already validated as UTF-8. `try_stringify` uses a fused
  strict encode/validate traversal (`write_node_strict`) for clean documents
  and validates first for flagged documents so a late invalid value fails
  before any formatted prefix is produced. `write_node` remains the unchecked
  formatting path. Fixture `std_json_serialization_checked` gained its
  missing `expect.json` and exercises valid/invalid documents.
- **JSON segment copying (`lib/std/json.nrqba`):** escaped-string output and
  parser plain segments now copy directly from source text with
  `string_builder.append_range` instead of creating an intermediate slice per
  segment.
- **HMMM + CDMM performance model
  (`docs/memory-model/hmmm-performance.md`,
  `docs/memory-model/overview.md`):** documents HMMM as the system lifetime
  policy implemented by CDMM, the deterministic-ownership default, CDMM
  allocation substrate, selective GC compatibility, allocation/lifetime
  policies, strategy-selection rules, compiler/runtime responsibilities,
  ownership/cleanup/GC interaction, existing benchmark evidence and the paired
  acceptance thresholds. No per-element runtime guards, hidden copies, hidden
  allocation headers or refcounts were added where static ownership suffices.
- **Documentation and evidence:** updated `docs/stdlib/compression.md`,
  `docs/stdlib/serialization.md`, `docs/stdlib/hashing.md`, `docs/runtime/cleanup.md` (§5a TIR
  cleanup audit), `docs/TODO.md` (historical note plus complete
  `1.151-beta` classification table and evidence), `TODO_FOR_LINUX.md`
  (deferred native Linux checklist), `benchmarks/stdlib_perf/README.md`, new
  `benchmarks/stdlib_perf/results-1.151-beta-windows-x64.json`, and this
  release log. Historical TODO entries were preserved rather than deleted.
- **Adjacent fixture enablement:** added missing `expect.json` files for
  pre-existing `std_hash_digest_batching` and `std_json_mutation_positions`
  fixtures after verifying their `0` + `_ok` output contracts, so the targeted
  integration filter runs them instead of reporting missing-expectation
  fixture errors.
- **Release metadata (`CMakeLists.txt`, `README.md`):** version label bumped to
  `1.151-beta`; README current-release/verification line, release paragraph,
  release table row and documentation links updated.

### TODO classification summary

Every relevant TODO entry was classified in the `1.151-beta` section of
`docs/TODO.md` as **Fixed**, **Improved**, **Accepted**, **Deferred** or
**Unresolved** with evidence. Closure is claimed only where implementation and
Windows x64 verification exist:

- **Fixed / improved:** handle-based GZIP existing-destination overwrite;
  large JSON index capacity shrink with the deliberate 1024-slot floor;
  direct segment copying for escaped strings; one-pass clean-document JSON
  checked serialization with conservative validate-first fallback.
- **Accepted:** small-index shrink floor; GZIP lexical alias/case behavior
  and lack of an atomic compare-and-open claim; unchanged parallel-list
  `alloc_node` layout; SHA partial-block/incremental cost (no SHA code change
  or speedup claim); TIR cleanup limits (generic owning-element `owned_array`
  teardown, foreign-returned nested aggregates, borrowed/deferred temporary
  pointee lifetime) re-audited in `docs/runtime/cleanup.md` §5a; QA2-03 dynamic/owned
  array teardown and ADT nested-drop guard limits and `owned_array` element
  overwrite behavior; archive secure-open extraction cost and existing
  extraction security behavior; F-09 stuck DNS resolver worker after timeout;
  async-sync indirect-acquisition rollback scope; process cancellation,
  blocking stdin, child tree termination/reaping, capture-pipe inheritance,
  reader-thread lifetime and timeout/cancellation race limits; embedded-NUL
  process output text truncation.
- **Deferred:** SHA-NI/hardware-accelerated hashing; multi-thread allocator,
  fragmentation and peak-memory benchmark harness dimensions; native Linux
  validation for `1.151-beta`; macOS backend and validation (unsupported).
- **Unresolved:** JSON positional-access regression (`json_at_us`) and JSON
  mutation regression (`json_mutation_us`) as observed follow-up limits;
  QA2-03 dynamic-index fixed-array element moves and closure environment
  nested moves; SC-02/SC-03 source-only borrow-flow candidates without a
  concrete failing fixture; archive rollback/restore/backup cleanup/duplicate
  detection/hard-link/concurrent-modification deterministic failure-injection
  coverage; stale Windows installer payload.

No archive, process, DNS, async-sync, TIR, QA2-03 or SC-02/SC-03 code change
or new stress/failure-injection test was added in this milestone. Those items
remain accepted/deferred/unresolved exactly as recorded, rather than being
claimed closed.

### Paired benchmark methodology and results

`benchmarks/stdlib_perf/results-1.151-beta-windows-x64.json` records six timed
sessions after one warmup, alternating baseline and candidate, with matched
checksums. Baseline is commit `81e6c3b2` (`1.147-beta`) and its `lib/std` tree;
candidate is the `1.151-beta` worktree. Both benchmark binaries were built by
the same candidate compiler (`-O2`, `--warnings=none`) with only the stdlib
module path differing, isolating the stdlib changes plus code-layout effects.
Shared-host Windows x64 wall-clock timings are observations, not universal
claims. Acceptance thresholds in `docs/memory-model/hmmm-performance.md`:
confirmed win = at least 5% median improvement and at least 4/6 session wins;
confirmed regression = at least 5% median worsening and at most 2/6 wins;
smaller/split results are flat/noise; checksum mismatch rejects the run.

| Metric | Baseline (µs) | Candidate (µs) | Change | Candidate wins |
|---|---:|---:|---:|---:|
| `hash_digest_hex_us` | 2094.0 | 1746.0 | +16.6% | 6/6 |
| `json_escaped_stringify_us` | 240162.0 | 214143.0 | +10.8% | 5/6 |
| `json_at_us` | 66.00 | 75.00 | -13.6% | 0/6 |
| `json_mutation_us` | 19289.0 | 20411.5 | -5.8% | 1/6 |
| `json_try_stringify_valid_us` | 53000.0 | 53850.0 | -1.6% | 4/6 |
| `json_try_stringify_invalid_us` | 726.5 | 748.0 | -3.0% | 2/6 |
| `sha256_blocks_us` | 20248.0 | 20914.0 | -3.3% | 2/6 |
| `sha256_incremental_us` | 13532.0 | 13801.5 | -2.0% | 3/6 |
| `sha512_blocks_us` | 12787.0 | 13341.0 | -4.3% | 0/6 |
| `sha512_incremental_us` | 8470.0 | 8424.5 | +0.5% | 3/6 |

The remaining metrics (`json_array_at_us`, `json_key_at_us`,
`json_numeric_stringify_us`, `json_small_array_parse_us`,
`json_small_object_parse_us`, `json_value_at_us`, `json_wide_parse_us`) were
below the 5% threshold. Confirmed wins are `hash_digest_hex_us` and
`json_escaped_stringify_us`. Confirmed regressions are `json_at_us` and
`json_mutation_us`: positional access methods were unchanged, so the access
regression is most likely whole-module code layout/inlining after adding the
new JSON paths; mutation now also pays the shared-policy hint update and
removal shrink check while the 512-entry benchmark object stays at the
1024-slot floor. Checked serialization and SHA timings are flat/noisy; no
checked-serialization or SHA speedup is claimed. The digest-to-hex win
reproduces an earlier observation; no new allocation-throughput, fragmentation,
peak-memory or multithread-allocator harness was added, and HMMM/CDMM evidence
also relies on existing `benchmarks/phase5_arena/` and `benchmarks/aor/phase7/`
baselines.

### Validation and limits

- **Windows x64 build/version (final `1.151-beta` tree):** native MSVC/Ninja
  build `ninja -C build\msvc-dev nirqoba nirqoba_unit_tests` succeeded;
  `nirqoba version` and `nirqoba --version` print
  `Nirqoba version 1.151-beta` with LLVM/MLIR `23.1.4` and variant target
  `x86_64-pc-windows-msvc`.
- **Windows x64 full unit suite:** `nirqoba_unit_tests.exe` **1,110/1,110**
  passed, exit 0, including the new `HandleIdentityDetectsHardLinksAndDistinctFiles`
  and `HandleTruncateResizesAndPreservesOffset` cases.
- **Windows x64 targeted integration run:** filter
  `std_archive|std_compression|std_json|std_hash|std_fs_handle_identity_truncate|string_builder_append_range|std_process|callback_|event_|timer_|std_cancel_api|std_future_api|task_cancel`
  selected **59**, passed **59**, failed **0**, skipped **0**, exit 0. All new
  and updated fixtures passed, including `std_fs_handle_identity_truncate`,
  `std_compression_gzip_truncate_existing`,
  `std_compression_gzip_same_path_alias`, `string_builder_append_range`,
  `std_json_index_invariants`, `std_json_serialization_checked`,
  `std_hash_digest_batching` and `std_json_mutation_positions`.
- **Windows x64 memory-model cleanup regression selection:** 28 fixtures
  covering arena payload cleanup, closure captured/cell drops, owning
  collection drop walk, concurrency cleanup, discarded temporaries, field-move
  early return/error propagation/conditional overwrite/loop transfer/nested and
  fixed-array overwrite/generic and large-aggregate guards, propagated
  result/option/consumed binding, uninitialized partial/nested/user-drop
  guards, generic owned text/drop order, manual/automatic cleanup, hash
  context cleanup, archive/compression/io-process/process-stream cleanup:
  **28 selected, 28 passed, 0 failed, 0 skipped**, exit 0.
- **Not run / not claimed:** full Windows integration/memory-model suite,
  repeated stress, PGO, examples, installer rebuild, new synthetic
  allocation/fragmentation/peak-memory/multithread benchmarks, native Linux
  build/unit/integration/stress/benchmarks, macOS/FreeBSD/32-bit/non-x64
  validation. No Linux or macOS performance or correctness claim is inferred
  from the historical `1.1-stable` run.
- **Known limits:** the GZIP path removes the check-then-open gap but is not
  an atomic compare-and-open primitive; the lexical alias precheck still
  conservatively rejects ASCII case variants on case-sensitive filesystems;
  missing files still produce the normal open error. The 1024-slot JSON
  index floor is deliberate. `json_at_us` and `json_mutation_us` regressions
  remain recorded follow-up limits. SHA partial-block/incremental cost and
  hardware hashing remain unchanged/deferred. Archive rollback/restore/backup
  cleanup/duplicate detection/hard-link/concurrent-modification behavior,
  untrusted extraction limits, F-09 DNS worker behavior, async-sync indirect
  rollback scope, process cancellation/stdin/termination/capture-pipe/race
  limits, TIR cleanup limits, QA2-03 and SC-02/SC-03 remain as classified in
  `docs/TODO.md`. Native Linux validation commands and exit criteria are in
  the `1.151-beta` section of `TODO_FOR_LINUX.md`.

## Version 1.147-beta

### Summary of Changes (since `1.143-beta`)

Release label `1.143-beta` -> `1.147-beta`. This milestone improves
event-driven programming, explicit callback context/lifetime safety,
cancellation-aware waits and monotonic timers in the language, runtime and
stdlib themselves. It adds capture-free callback contexts and owned-release
registrations for futures and cancellation tokens, portable `event.*` and
`timer.*` builtins, a native cancellation wait signal for event waits,
drift-aware one-shot/repeating/deadline timers, deterministic shutdown drains
and a compiler-exposed API with local-name shadow guards. Windows x64 is the
only validated target; Linux native validation is deferred in
`TODO_FOR_LINUX.md` and the Linux event backend is an explicit unsupported
stub. No TUI framework, application event loop, renderer, second scheduler or
competing concurrency/ownership model was added, and Nirqoba-Graphics was not
duplicated.

### Changes in the release

- **Explicit callback contexts and lifetime control
  (`runtime/include/nirqoba/runtime/future.h`, `cancel.h`,
  `runtime/src/future.cpp`, `cancel.cpp`):** added
  `future.then_ctx(fut, callback(int, ptr void), context)` and
  `cancel.on_cancel_ctx(token, callback(ptr void), context)` for borrowed
  contexts, plus `future.then_owned`/`cancel.on_cancel_owned` with a
  capture-free `release(ptr void)` callback that runs exactly once on callback
  return, pending-registration replacement, clear, destroy or immediate
  execution on an already-settled future/cancelled token. Added
  `future.clear_then`/`cancel.clear_on_cancel` returning `true`/`false`,
  waiting for callbacks already running on other threads and returning `false`
  without deadlocking from inside their own callback. Replaced owned contexts
  are released before the replacement is installed; install loops re-check
  future/token state after every release for reentrancy.
- **Events (`runtime/include/nirqoba/runtime/event.h`,
  `runtime/src/event_windows.cpp`, `runtime/src/event_linux.cpp`,
  `runtime/CMakeLists.txt`):** builtin `event.*` handles with manual/auto-reset
  create, set/reset, tri-state `is_set`, timed and monotonic-deadline waits,
  wait-any (zero-based signaled index) and wait-all, cancellation-aware
  variants, borrowed `native_handle`, destroy and `live_count`. Windows maps
  waits to Win32 kernel events and `WaitForMultipleObjects`; wait-any accepts
  up to 64 events and cancel-aware wait-any up to 63 (one slot for the token's
  native signal). Result codes are `SIGNALED 0`, `TIMEOUT -1`, `CANCELLED -2`,
  `ERROR -3`, `INVALID -4`, `UNSUPPORTED -5`, `TOO_MANY -6`; malformed
  timeouts, duplicate/null array cases and invalid/destroyed handles report
  explicit errors. The Linux backend is an explicit unsupported stub returning
  null/false/`UNSUPPORTED`.
- **Cancellation wait signal and priority
  (`runtime/src/cancel_signal.h`, `cancel_signal_windows.cpp`,
  `cancel_signal_linux.cpp`, `cancel.h`, `cancel.cpp`):** cancellation tokens
  provide an internal manual-reset native wait signal leased for the duration
  of cancellation-aware event waits; destroying a token with a blocked wait
  signal is fatal. Cancel-aware event waits report `CANCELLED` before consuming
  an auto-reset signal when already cancelled, and a closing token reports
  `INVALID`.
- **Monotonic timers (`runtime/include/nirqoba/runtime/timer.h`,
  `runtime/src/timer.cpp`, `runtime/CMakeLists.txt`):** lazily started single
  portable C++20 service thread using the monotonic clock and condition
  variables; `timer.create`, `create_at`, `arm`, `cancel`, `is_active`,
  `deadline`, `wait`, `wait_cancel`, `wait_until`, `wait_cancel_until`,
  `destroy`, `live_count`. One-shot, repeating and absolute-deadline modes;
  drift-aware next-deadline computation, missed-period coalescing into one
  pending notification, overflow-safe saturated deadline arithmetic and
  cancellation polling in slices of at most 10 ms. Result codes are
  `SIGNALED 0`, `TIMEOUT 1`, `CANCELLED 2`, `ERROR -1`, `INVALID -2`,
  `UNSUPPORTED -3`. Waiter tracking uses an RAII active-waiter guard so
  destroy with any active/blocked waiter is fatal; a function-local exit guard
  joins the service thread at static destruction if the host skips runtime
  shutdown.
- **Shutdown ordering and drain
  (`runtime/src/runtime_shutdown.h`, `io_windows.cpp`, `io_linux.cpp`,
  `event_windows.cpp`, `timer.cpp`):** normal shutdown retires timer resources
  and drains timer waiters, then marks events closing and repeatedly signals
  events with waiters until all waiter counts drain (so a wait-all drain
  cannot deadlock), closes event handles and releases token wait-signal
  leases, then retires cancel, future, mutex, scheduler, thread, GC finalizer,
  file and mapping resources. The forced-exit path uses the non-blocking
  `try_lock` order scheduler, thread, timer, event, cancel, future, file,
  mapping, mutex.
- **Compiler exposure and shadowing
  (`compiler/lib/Sema/TypeChecker.cpp`, `compiler/lib/Lowering/TirToMlir.cpp`,
  `compiler/include/nirqoba/Lowering/RuntimeAttributes.h`):** added type
  checking, lowering maps and runtime attribute policies for `event.*`,
  `timer.*`, `future.then_ctx`/`then_owned`/`clear_then` and
  `cancel.on_cancel_ctx`/`on_cancel_owned`/`clear_on_cancel`. Local variables
  named `event` or `timer` retain method-call precedence over the builtin
  namespaces so legacy `event.signal()`/`timer.tick_seconds()` code keeps
  working.
- **Examples and example documentation (`examples/events_callbacks/`):** nine
  independently compilable Nirqoba-only programs covering callback
  register/deregister, callback context ownership, event wait/timeout,
  cancellation-aware wait, one-shot/periodic timers, task cancel/join, async
  error propagation, outstanding-registration cleanup and portable event
  coordination, plus `examples/events_callbacks/README.md`.
- **Unit tests (`tests/unit/event_test.cpp`, `timer_test.cpp`,
  `cancel_test.cpp`, `future_test.cpp`, `tests/CMakeLists.txt`):** new
  `EventTest` (14 tests) and `TimerTest` (11 tests) plus 8 callback-context
  tests in `CancelTest` (23 total) and 10 callback-context tests in
  `FutureTest` (24 total), covering handle lifecycle, wait-any/wait-all,
  cancellation priority, deadline/timeout waits, drift-aware repeating timers,
  waiter-drain shutdown, static-destruction exit guard, borrowed/owned context
  release ordering, replacement/reentrancy and cross-thread clear waits.
- **Integration fixtures (`tests/integration/positive/` and `negative/`):**
  positive fixtures `callback_register_deregister`,
  `callback_context_ownership`, `callback_cleanup_outstanding`,
  `event_api_basic`, `event_cancel_aware_wait`, `event_coordination_worker`,
  `timer_api_basic`, `task_cancel_join_basic`,
  `task_async_error_propagation`, the 100-round
  `event_callback_timer_stress` and shadowing regression
  `event_timer_shadowed_locals`; negative compile fixtures
  `event_create_bad_flag`, `event_wait_bad_timeout`,
  `timer_create_bad_interval`, `callback_then_ctx_bad_context` and
  `callback_then_owned_missing_release` with exact diagnostics. Event and
  unvalidated timer runtime fixtures carry `"platforms": ["win32"]`.
- **Documentation (`docs/runtime/event-driven.md`, `docs/language/closure.md`,
  `docs/runtime/ffi-abi.md`, `docs/stdlib/concurrency.md`, `docs/runtime/timing.md`,
  `docs/runtime/cleanup.md`, `docs/runtime/platform.md`, `docs/runtime/portable-programming.md`,
  `docs/runtime/nirqotui-integration.md`, `docs/TODO.md`, `TODO_FOR_LINUX.md`):** new
  comprehensive event/callback/cancellation/timer guide; updated capture and
  native-callback context semantics, FFI/ABI limits, concurrency shutdown
  order and platform scope, monotonic event/timer deadline rules, cleanup
  guarantees and validation, WORA/backend differences and NirqoTUI boundaries;
  recorded missing capabilities, limits and the deferred Linux validation
  checklist.
- **Release metadata (`CMakeLists.txt`, `README.md`):** version label bumped to
  `1.147-beta`; README release table row and documentation links updated.

### Validation and limits

- **Windows x64 build/version (final `1.147-beta` tree):** native MSVC dev
  build `ninja -C build\msvc-dev nirqoba nirqoba_unit_tests` succeeded;
  `nirqoba version` prints `Nirqoba version 1.147-beta` with LLVM/MLIR
  `23.1.4` and variant target `x86_64-pc-windows-msvc`.
- **Windows x64 full unit suite:** `nirqoba_unit_tests.exe` **1,108/1,108**
  passed, exit 0. Targeted suites on the final build: `EventTest` **14/14**,
  `TimerTest` **11/11**, `CancelTest` **23/23**, `FutureTest` **24/24**, all
  exit 0.
- **Windows x64 targeted integration fixture run:** filter covering the 16 new
  fixtures plus existing `std_cancel_api`, `std_future_api`,
  `task_cancellation_basic` and `task_scope_failure_cancels_siblings`:
  **20 selected, 20 passed, 0 failed, 0 skipped**, exit 0. This includes all
  five negative compile diagnostics (exact expected messages), shadowing
  regression `event_timer_shadowed_locals`, `event_callback_timer_stress`,
  runtime event/timer/coordination fixtures and portable callback/task
  fixtures.
- **Stress:** `event_callback_timer_stress` runs 100 rounds mixing owned
  future/cancel callbacks, manual-reset and auto-reset events and one-shot
  timers, checking `fired == 100`, `future_sum == 4950`,
  `cancel_calls == 100`, `releases == 200` and all event/timer/future/cancel
  live-count baselines restored. It passed inside the 20-case integration run
  and **3/3** repeated standalone runs (exit 0, marker
  `event_callback_timer_stress_ok`).
- **Examples:** all nine `examples/events_callbacks/01`-`09` programs ran
  independently after the final build, **9/9** exit 0.
- **Not run / not claimed:** full Windows integration/memory-model suite (not
  rerun for this milestone; only the targeted fixture set above was rerun),
  PGO, benchmarks, no exact timer/real-time guarantee, no Linux native
  build/unit/integration/event/timer/ELF/POSIX validation, no
  macOS/FreeBSD/32-bit/non-x64 validation. Linux work is deferred in the
  dedicated `1.147-beta` section of `TODO_FOR_LINUX.md`.
- **Known limits:** Linux `event_linux.cpp` is an explicit unsupported stub and
  the Linux cancellation wait signal is absent; `timer.cpp` is portable source
  but unvalidated natively on Linux. `event.wait_all` has no cancellation
  parameter (use cancel-aware wait-any or bounded slices); wait arrays are
  capped at 64 events (63 cancel-aware) and must stay valid for the call.
  Cancel-aware timer waits poll at up to 10 ms slices; repeating timers coalesce
  missed periods and make no exact-interval guarantee. Event/timer waits block
  the calling OS thread and are not coroutine suspension points or tied to
  `task.cancel` automatically. Callback contexts are untyped `ptr void` with
  caller-managed borrowed lifetime; explicit contexts apply to runtime
  `future.*`/`cancel.*` registrations only, not arbitrary Win32/FFI callbacks
  or mutable module-level callback state. Callback/release failures have no
  error channel. Earlier `1.143-beta` language gaps (C unions, bitfields,
  pointer-to-integer casts, POSIX terminal backend/Unicode scope limits) remain
  open and are recorded in `docs/TODO.md`.

## Version 1.143-beta

### Summary of Changes (since `1.138-beta`)

Release label `1.138-beta` -> `1.143-beta`. This enablement milestone adds
reusable foundations for a separate terminal UI framework, **NirqoTUI**, without
implementing any TUI framework, renderer, widget system, event loop or POSIX
terminal backend inside Nirqoba and without duplicating Nirqoba-Graphics. It
adds a Unicode 15.1.0 text runtime and `unicode` standard module (strict
UTF-8/UTF-16, surrogate pairs, UAX #29 extended grapheme clusters including
GB9c, terminal display width and safe slicing), extends monotonic timing with
nanosecond precision, high-resolution sleep and timeout-aware native handle
waiting, fixes output ordering in the legacy Windows terminal helpers, hardens
raw-mode rollback/`Drop`, validates real Windows x64 FFI/ABI calls, callbacks
and native error retrieval, and adds ten minimal NirqoTUI interoperability
probes with documentation. Windows x64 is the validated target; Linux
implementation and validation are deferred to `TODO_FOR_LINUX.md` and no
Linux terminal support is claimed. No compiler language syntax was added in
this milestone.

### Changes in the release

- **Unicode runtime and data (`scripts/generate_unicode_tables.py`,
  `runtime/src/unicode_tables.inc`, `runtime/include/nirqoba/runtime/unicode.h`,
  `runtime/src/unicode.cpp`, `runtime/CMakeLists.txt`):** reproducible UCD
  15.1.0 table generator for Grapheme_Cluster_Break, Extended_Pictographic,
  Emoji_Presentation, Indic_Conjunct_Break and East_Asian_Width Wide/Fullwidth
  properties; portable C++ runtime with strict UTF-8 validation/decode/encode,
  UTF-16 surrogate-pair decode/encode and conversion, UAX #29 extended grapheme
  cluster rules GB3-GB13/GB999 including GB9c, display-column width for
  controls/marks/CJK/emoji/VS16/ZWJ/regional-indicator pairs/modifiers, and
  code-point/grapheme-safe slicing helpers. Sources registered for both Windows
  and Linux runtime builds.
- **Unicode standard module (`lib/std/unicode.nrqba`):** `UNICODE_VERSION`,
  `byte_length`, `utf8_valid`, `codepoint_count`, `decode_utf8_at`,
  `encode_utf8_into`, `utf16_length`, `encode_utf16_into`, `decode_utf16_at`,
  `utf8_to_utf16`, `utf16_to_utf8`, `grapheme_count`, `grapheme_boundary`,
  `grapheme_next`, `grapheme_width_at`, `grapheme_info`, `codepoint_boundary`,
  `display_width`, `codepoint_width`, `slice_codepoints`, `slice_graphemes`
  (Result-based safe slicing), and `Utf8Decode`/`Utf16Decode`/`GraphemeInfo`
  records; byte length, code-point count, grapheme count and display width are
  distinct APIs.
- **Unicode tests and fixture (`tests/unit/unicode_test.cpp`,
  `tests/CMakeLists.txt`,
  `tests/unicode/GraphemeBreakTest-15.1.0.txt`):** official Unicode 15.1.0
  `GraphemeBreakTest.txt` fixture (1187 test lines) plus round-trip, invalid
  UTF-8/UTF-16, malformed surrogate, combining, CJK, emoji modifier/VS16/ZWJ,
  regional-indicator pair and slicing coverage. `UnicodeTest` passes 4/4.
- **Timing runtime and stdlib (`runtime/include/nirqoba/runtime/time_ops.h`,
  `runtime/src/time.cpp`, `runtime/src/time_linux.cpp`, `lib/std/time.nrqba`):**
  `monotonic_ns`, thread-local high-resolution waitable-timer `sleep_us` with
  fallback, overflow-saturating duration/deadline helpers (`MAX_DURATION_NS`,
  `MAX_FINITE_WAIT_MS`, `deadline_after_us`/`ms`, `deadline_expired`,
  `remaining_us`/`ms`, `elapsed_us`/`ms`, `sleep_until`), `WAIT_*` constants,
  and timeout-aware `wait_handle_ms`/`us`/`until` accepting opaque `ptr void`
  handles backed by `WaitForSingleObject`. Linux `time_linux.cpp` received
  compile-parity implementations and documented handle-wait stubs only; not
  validated natively.
- **Timing tests (`tests/unit/time_wallclock_test.cpp`):**
  `NanosecondClockAndMicrosecondSleep` and
  `WaitHandleTimeoutSignalAndArguments` cover monotonicity, sleep/elapsed,
  deadline/remaining math and wait timeout/signal/argument validation;
  `TimeWallClockTest` passes 4/4.
- **Terminal output ordering and cleanup (`lib/std/terminal.nrqba`):** all
  ANSI helpers now build strings and call `io.write_stdout` instead of CRT
  `printf`/`fflush`, removing reordering between direct writes and terminal
  helpers; `flush()` is a compatibility no-op; raw mode is idempotent, rolls
  back an output-mode change when setting input mode fails, and `Drop for
  Terminal` restores state; module documentation records Windows-only legacy
  limits and NirqoTUI boundaries. No complete ANSI/style serializer was added.
- **Terminal/IO/FFI regression fixtures
  (`tests/integration/positive/std_terminal_output_ordering/`,
  `tests/integration/positive/ffi_win32_error_propagation/`):** exact ANSI
  byte ordering across helpers, direct writes and `print`; native
  `GetLastError`/error retrieval propagation.
- **NirqoTUI integration probes (`examples/nirqotui/01_utf_roundtrip` through
  `10_resource_cleanup`, `examples/nirqotui/README.md`,
  `tests/integration/positive/nirqotui_*`):** ten minimal independent
  Nirqoba probes covering UTF-8/UTF-16 round trips, surrogate pairs, grapheme
  segmentation, wide/emoji display width, `ReadConsoleInputW`,
  `WriteConsoleW`, native callback registration/lifetime, monotonic deadline
  calculations, timeout-aware native waiting and safe native-resource cleanup
  (including handle-leak checks and repeated cleanup). Fixtures reuse the
  example sources via `expect.json` `source_file` entries.
- **Audit and documentation (`docs/stdlib/unicode.md`, `docs/runtime/ffi-abi.md`,
  `docs/runtime/timing.md`, `docs/runtime/cleanup.md`, `docs/runtime/terminal-contracts.md`,
  `docs/runtime/nirqotui-integration.md`, `docs/stdlib/io.md`, `docs/runtime/platform.md`,
  `docs/runtime/system-programming.md`):** Unicode version/API/limits, UTF-8/UTF-16
  interoperability, Windows FFI/ABI layout/callback/error rules and recorded
  missing language capabilities (C unions, bitfields, pointer casts, mutable
  callback context), timing/waiting guarantee and no-exact-sleep note, cleanup
  guarantees vs panic/abort/termination limits, terminal capability/runtime
  distinction and NirqoTUI ownership boundaries, I/O buffering/ordering and
  single-batched-frame guidance, and links from existing platform/system
  docs.
- **Deferred Linux and TODO records (`TODO_FOR_LINUX.md`, `docs/TODO.md`):**
  dedicated `1.143-beta` Linux section recording POSIX terminal backend,
  `termios`/`ioctl`/input, POSIX timing/wait, UTF-8 terminal I/O, ABI/FFI,
  Unicode/width, cleanup/signal, stdlib portability gaps, dependencies and
  exact future VM commands; `docs/TODO.md` records implemented foundations,
  missing Nirqoba capabilities and remaining NirqoTUI responsibilities.
- **Release metadata (`CMakeLists.txt`, `README.md`):** version label bumped to
  `1.143-beta`; README release row and documentation links updated.

### Validation and limits

- **Windows x64 build/version:** `scripts/build.ps1 -Configuration
  RelWithDebInfo -Target nirqoba` and `nirqoba_unit_tests` built successfully;
  `nirqoba version` prints `Nirqoba version 1.143-beta`.
- **Windows x64 unit tests:** `UnicodeTest` **4/4** passed (including all
  1187 official grapheme break test lines), `TimeWallClockTest` **4/4**
  passed, `IoTest` **7/7** passed; all exited 0.
- **Windows x64 focused integration fixtures:** filter
  `nirqotui_|std_terminal_|std_time_|std_io_|ffi_|platform_`: **103/103
  passed, 0 failed, 0 skipped**. This includes all ten `nirqotui_*` probes,
  `std_terminal_output_ordering`, `ffi_win32_error_propagation` and existing
  terminal/time/IO/FFI/platform regression fixtures.
- **Windows x64 cleanup memory-model fixtures:** filter covering drop,
  Result error propagation, partial initialization, early-return field move,
  error-propagation field move, discarded temporary drop, closure capture
  transfer, manual/automatic cleanup, concurrency cleanup, process stream
  cleanup, generic owned text cleanup and reordered layout teardown:
  **10/10 passed**.
- **Native FFI proof:** the console probes execute real Windows x64 calls
  (`AllocConsole`/`FreeConsole`, `ReadConsoleInputW`, `WriteConsoleInputW`,
  `WriteConsoleW`, `GetConsoleScreenBufferInfo`, `WaitForSingleObject`,
  `CreateEventW`, `CloseHandle`, `SetConsoleCtrlHandler`,
  `GenerateConsoleCtrlEvent`, `GetProcessHandleCount`, `GetLastError`) with
  compiled Nirqoba code; no mocked FFI was used as ABI proof. Probes isolate
  the console via `FreeConsole`/`AllocConsole` and saved/restored handles so
  redirected test runners are not affected.
- **Not run / not claimed:** no full Windows test suite rerun, no stress,
  PGO or benchmark run, no 60 FPS console-loop claim (NirqoTUI integration
  concern), no Linux native build/unit/integration/ELF/POSIX validation, no
  macOS/FreeBSD/32-bit/non-x64 validation. Linux work is recorded in the
  dedicated `1.143-beta` section of `TODO_FOR_LINUX.md`.
- **Known limits:** Unicode support is fixed to 15.1.0 and covers UTF-8,
  UTF-16, extended grapheme clusters and display width only; no
  normalization, case folding, bidi, line/word segmentation, locale tailoring
  or per-terminal ambiguous-width/font configuration. Missing language
  capabilities recorded in `docs/TODO.md`: C `union` declarations (used a
  layout-compatible `@repr(C)` struct for the `KEY_EVENT` arm only), C
  bitfields, pointer-to-integer/integer-to-pointer casts (opaque `ptr void`
  handles used instead), and mutable module-level callback context/global
  state (capture-free callbacks only). Legacy `Terminal.poll_key` retains
  `ReadConsoleInputA`/single-`char` compatibility and does not set CP65001;
  NirqoTUI must use its own Unicode input/output/session handling. Linux
  terminal capability remains unavailable by default; Linux handle-wait stubs
  return failure. Pre-existing uncommitted GPU documentation changes and
  untracked directories were preserved; no Nirqoba-Graphics code was
  duplicated.

## Version 1.138-beta

### Summary of Changes (since `1.134-beta`)

Release label `1.134-beta` -> `1.138-beta`. This pass makes conditional
compilation fine-grained and adds a portable module architecture: `@cfg` now
filters struct fields, class fields/methods, enum variants, interface
associated types and methods, impl members, trait members and nested
declarations where the grammar permits; excluded members never enter
semantics, layout, overload resolution, interface conformance or enum
representation. New predicates (`vendor`, `environment`, `pointer_bits`,
`host_abi`, `config`) and repeatable `--cfg-symbol` configuration symbols
mature the predicate system; `lib/platform/<selector>/` overlays select
platform-specific module implementations with deterministic specificity and
`NRQ2017`-`NRQ2020` diagnostics; conditional `@repr(C)` layouts and enum
representations follow the selected target ABI; eight portable scenarios are
demonstrated in `examples/portable/`. Existing top-level `@cfg` syntax and
behavior are preserved. Windows x64 is the validated target; native Linux
validation is deferred in `TODO_FOR_LINUX.md` and not claimed here. No GPU or
Nirqoba-Graphics code was added, duplicated or modified.

### Changes in the release

- **Nested `@cfg` parsing and member filtering
  (`compiler/lib/Frontend/Parser.cpp`, `Parser.h`):** conditional struct
  fields, class fields/methods, enum variants, interface associated types and
  methods, impl members, trait members and nested declarations where the
  grammar permits. Member annotations combine with visibility in any order;
  declaration order is preserved. Excluded members are parsed for syntax but
  omitted from the AST, type registration, layout, enum representation,
  overload resolution and interface conformance. Active duplicate
  declarations/members are rejected with `NRQ2018` naming both predicates and
  the target; distinct-shape generic method overloads coexist via a
  signature-aware conflict key. Invalid/unknown predicates use `NRQ2015`;
  unknown capability names in `@cfg` use `NRQ2016`.
- **Excluded-declaration records and diagnostics
  (`compiler/include/nirqoba/Frontend/Ast.h`, `Diagnostic.h`,
  `compiler/lib/Sema/TypeChecker.cpp`, `TypeChecker.h`):** new
  `Program::ExcludedDecl` records the kind, qualified name (`Owner.member`),
  rendered `@cfg(...)` predicate and location. Uses of excluded declarations
  or members in struct construction, calls, field access, enum variants,
  method calls, name uses and annotations report new `NRQ2017` naming the
  declaration, target triple and excluding predicate, deduplicated per
  declaration and source line. New `NRQ2018` conflicting active arms,
  `NRQ2019` ambiguous platform implementation and `NRQ2020` missing platform
  implementation diagnostics.
- **New `@cfg` predicates and configuration symbols
  (`compiler/lib/Frontend/Parser.cpp`,
  `compiler/include/nirqoba/Platform/TargetPlatform.h`,
  `compiler/lib/Platform/TargetPlatform.cpp`):** `vendor("...")`,
  `environment("...")` (lowercase triple-component syntax validation),
  `pointer_bits(32|64)` (integer literal), `host_abi("...")` and
  `config("...")` join `os`, `arch`, `abi`, `endian`, `capability`,
  `host_os`, `host_arch`, `triple` and `all`/`any`/`not`. `TargetPlatform`
  carries `cfg_symbols`, `has_cfg_symbol()` and validated
  `parse_cfg_symbol_name()`; `format_target_platform()` prints `cfg-symbols:`
  after `capabilities:` only when symbols were supplied. Target identity,
  host identity and configuration symbols remain distinct inputs.
- **CLI and pipeline (`compiler/include/nirqoba/CLI/CommandLine.h`,
  `compiler/lib/CLI/Driver.cpp`, `CompilationPipeline.h/.cpp`):** repeatable
  `--cfg-symbol=<name>` / `--cfg-symbol <name>` for `check`, `build`, `run`
  and `target`; invalid or missing values produce `NRQ5002` exit 2; help text
  and `target` output updated. The pipeline applies symbols to the resolved
  target platform and discovers `lib/platform` overlay directories alongside
  project/search roots before module loading.
- **Portable module overlays (`compiler/include/nirqoba/Driver/ModuleResolver.h`,
  `compiler/lib/Driver/ModuleResolver.cpp`):** new
  `lib/platform/<selector>/<module>.nrqba` lookup. Selectors are order-free,
  case-insensitive `-`-separated target components matched against OS, arch,
  ABI and environment; `common` matches at specificity 0 and the highest
  distinct-category match wins. Equal top specificity across distinct files
  gives `NRQ2019`; overlay candidates with no applicable implementation give
  `NRQ2020` with import chain; ordinary missing modules keep `NRQ2028`;
  overlay import cycles reuse ordinary cycle diagnostics. Only the winning
  file is opened; overlay lookup preempts ordinary referencing-directory and
  search-path lookup for that module name, while named project-module
  mappings keep precedence. Unqualified import conventions and visibility are
  preserved.
- **Conditional layout and ABI:** excluded fields are omitted before
  `@repr(C)` size/alignment/padding/offset computation; excluded enum variants
  do not affect discriminants or runtime representation; layout and lowering
  use the target's pointer width and ABI, not the host's, including for
  cross-target check/IR/object emission. `@repr(C)` remains top-level-only and
  combines with `@cfg` on declarations in either order.
- **Standard library (`lib/std/platform.nrqba`):** added
  `current_abi()`, `current_vendor()`, `current_environment()` and
  `current_endian()` `comptime` wrappers over existing platform builtins;
  existing wrappers and capability gating unchanged.
- **Examples (`examples/portable/`):** one runnable source tree with
  `main.nrqba`, `platform_contract.nrqba`, `abi_record.nrqba`,
  `capability_router.nrqba`, `lib/platform/{common,windows,linux}/`
  overlays, a Windows-only module, `README.md`, and `diagnostics/` sources
  for conflicting active arms (`NRQ2018`) and missing platform
  implementations (`NRQ2020`). Covers all eight required demonstration
  scenarios using real Nirqoba source and APIs.
- **Tests:** `tests/unit/cfg_test.cpp` extended from 25 to 36 tests (nested
  fields/class/enum/interface/impl, active conflicts, invalid predicates,
  excluded records, new predicates, `pointer_bits`, config symbols); new
  `tests/unit/cfg_semantics_test.cpp` with 4 `TypeChecker` tests (conditional
  field catalog, `NRQ2017` uses, interface conformance, distinct generic
  overloads) registered in
  `tests/CMakeLists.txt`; `tests/unit/cli_test.cpp` extended from 23 to 24
  tests (`--cfg-symbol` parsing, `target` with symbols, missing/invalid
  values); 31 new integration fixtures (16 positive, 15 negative) covering
  nested fields, enums, class members, interface/impl conformance, default /
  configured / cross-host predicates, generic overloads, Windows isolation,
  conditional ABI layout and cross object emission, overlay selection /
  common fallback / specificity / missing / ambiguous / cycles, excluded-
  member uses, active conflicts, invalid predicates, invalid config symbols
  and interface missing impls. Existing `platform_cfg_unknown_predicate`
  expectation updated for the expanded predicate list.
- **Documentation:** updated
  `docs/compiler/conditional-compilation.md`, `target-model.md`,
  `capability-model.md`, `platform-abstraction.md`,
  `cross-compilation.md`, `cli.md`, `windows-support.md`,
  `linux-support.md`, `docs/runtime/portable-programming.md`, `docs/runtime/platform.md`,
  `docs/language/imports.md`, `docs/SYNTAX_GUIDELINES.md`,
  `docs/TODO.md` (moved from root `TODO.md` by the user change, preserved),
  `TODO_FOR_LINUX.md` (dedicated `1.138-beta` deferred section),
  `README.md`, and this log; `CMakeLists.txt` version label bumped to
  `1.138-beta`.

### Validation and limits

- **Windows x64 (MSVC dev build, Ninja, RelWithDebInfo tree):** `nirqoba`
  and `nirqoba_unit_tests` built successfully; `nirqoba version` prints
  `Nirqoba version 1.138-beta`.
- **Unit tests (Windows x64):** `CfgTest` **36/36**, `CfgSemanticsTest`
  **4/4**, `PlatformTest` **10/10**, `PlatformBuiltinTest` **15/15**,
  `CliTest` **24/24**, `TargetTest` **10/10** (all exit 0). Targeted filters
  only; the full unit suite was not rerun for this milestone.
- **Integration fixtures (Windows x64):** `platform_` filter **69 of 69**
  passed (0 failed, 0 skipped); `cfg_` filter **37 of 37** passed; 
  `target_profile` filter **12 of 12** passed; `import_|module_` regression
  filter **37 of 37** passed. All exit 0. Generated Windows x64 executables
  from `build_and_run` fixtures ran and matched expected stdout/exit codes.
- **Example and cross-target checks (Windows x64 host):**
  `nirqoba run examples/portable/main.nrqba` exits 0 and prints
  `20, 1, 24, 4, 24, 1, 1, 9`; with `--capability=-terminal` it prints
  `20, 1, 24, 4, 24, 1, 0, 9` (exit 0). `nirqoba check --target-profile=
  explicit --target x86_64-unknown-linux-gnu examples/portable/main.nrqba`
  exits 0; `--emit=llvm-raw` for the Linux target emits the Linux backend
  (`platform_backend.linux_backend`, `PlatformFile_FileOps_poll`) and no
  Windows backend or `registry_id`. `--emit=obj` for the example writes an
  ELF 64-bit LSB relocatable x86-64 object for the Linux target and an
  x86-64 COFF object for the Windows target. `nirqoba target
  --target-profile=explicit --target x86_64-unknown-linux-gnu
  --cfg-symbol=use_alt` shows 13 Linux capabilities, `cross-compiling: yes`,
  `executable-linking: unsupported` and `cfg-symbols: use_alt`. Diagnostic
  examples report `NRQ2018` (two active arms, with predicates and target
  triple) and `NRQ2020` for the missing Linux overlay implementation while
  the Windows check succeeds.
- **Linux deferred / not validated:** no native Linux x86_64 build, unit
  run, integration run, ELF executable run or runtime validation was
  performed for `1.138-beta`; the dedicated `1.138-beta` section in
  `TODO_FOR_LINUX.md` records the full checklist, required toolchains and
  exact future VM commands. Historical `1.1-stable` and prior `1.134-beta`
  entries do not validate this milestone. No macOS, FreeBSD, 32-bit or
  non-x64 validation. No cross-target executable linking or execution
  (runtime archive is host-built); no cross sysroot/linker configuration.
- **Known limits:** `@cfg` is not supported on statements, expressions or
  individual field `@repr` attributes; structs cannot declare methods or
  nested types; `config(...)` is presence-only and CLI-only; overlay selector
  names match OS/arch/ABI/environment only (not vendor or pointer width);
  unknown `config(...)` names are false while malformed names are errors;
  excluded arms are still syntax-checked; capability overrides remain
  compile-time contracts only; `lib/std/terminal.nrqba` has no POSIX backend.
  The pre-existing uncommitted GPU documentation changes and root `TODO.md`
  -> `docs/TODO.md` move were preserved; no `Nirqoba-Graphics` code was
  duplicated.

## Version 1.134-beta

### Summary of Changes (since `1.129-beta`)

Release label `1.129-beta` -> `1.134-beta`. This pass adds WORA and
platform-aware language architecture: a target/platform model with a
host/target split, `@cfg(...)` conditional compilation, compile-time platform
builtins and folding, an explicit capability catalog with `--capability`
overrides, the `nirqoba target` command, a portable `platform` standard
module, capability-gated `terminal` declarations, cross-target check/IR/object
emission, and platform documentation. It is language/compiler/platform only:
existing language syntax and stdlib modules remain compatible, Windows
`terminal` behavior is unchanged, and no GPU or Nirqoba-Graphics code was
added or modified. Windows x64 is the validated target; native Linux
validation is deferred in `TODO_FOR_LINUX.md` and not claimed here.

### Changes in the release

- **Platform model (`compiler/include/nirqoba/Platform/TargetPlatform.h`,
  `compiler/lib/Platform/TargetPlatform.cpp`):** `TargetOs`, `TargetArch`,
  `TargetAbi`, `TargetEndian` with canonical spellings and parsers;
  `TargetPlatform` carrying target triple/OS/arch/ABI/endian/vendor/
  environment/pointer width, host triple/OS/arch/ABI, `target_is_host`/
  `target_is_cross`, `link_supported`/note and the compile-time capability
  set; `build_target_platform()`, `default_target_platform()`,
  `format_target_platform()`, capability override parsing/application,
  `capability_catalog_text()` and the platform builtin table/folding helpers.
- **Target resolution and driver plumbing
  (`compiler/lib/Backend/TargetInfo.cpp`,
  `compiler/lib/Driver/CompilationPipeline.cpp`,
  `compiler/include/nirqoba/Backend/TargetInfo.h`):** target resolved once
  before module loading across `portable`/`native`/`explicit` profiles;
  `TargetPlatform` built from the resolved target triple and
  `host_target_triple()`; capability overrides applied (failure exit 2);
  cross-target executable output rejected early with `NRQ5015` exit 2;
  `lib/win32` search path added only for Windows targets; parser, resolver
  and type checker all receive the same platform.
- **`@cfg(...)` conditional compilation (`compiler/lib/Frontend/Parser.cpp`):**
  parse-time predicates `os`, `arch`, `abi`, `endian`, `capability`,
  `host_os`, `host_arch`, `triple` (string-literal arguments) and
  combinators `all`, `any`, `not`; multiple `@cfg` annotations combine with
  AND; allowed before imports and top-level declarations (functions,
  comptime functions, structs, enums, traits, `impl`, type aliases, externs,
  consts, `static_assert`) in any order with visibility and `@repr(C)`;
  excluded imports are not resolved/loaded; excluded declarations are parsed
  but not registered/desugared; excluded `static_assert` is not evaluated.
- **Sema/comptime/TIR platform builtins (`TypeChecker.cpp`, `Comptime.cpp`,
  `TIR/Builder.cpp`, `Diagnostic.h`):** `target_os`, `target_arch`,
  `target_abi`, `target_triple`, `target_vendor`, `target_environment`,
  `target_endian`, `target_pointer_bits`, `target_is_host`, `target_is_cross`,
  `host_os`, `host_arch`, `host_triple`, and one-argument
  `has_capability("name")`; folded in `const` initializers, `static_assert`,
  comptime functions and runtime expressions. New diagnostics:
  `NRQ2015` invalid cfg predicate, `NRQ2016` unknown cfg capability,
  `NRQ3047` unknown capability, `NRQ5015` cross-target link unsupported;
  `NRQ3015`/`NRQ3018` cover non-literal/unknown-capability `static_assert`,
  argument and arity errors.
- **CLI (`compiler/include/nirqoba/CLI/CommandLine.h`,
  `compiler/lib/CLI/Driver.cpp`):** `nirqoba target` command (resolved
  platform report; rejects source files; exit 2 on target/override errors),
  `help target`, and repeatable ordered `--capability=<+|->name`,
  `--capability <spec>`, `--capability + name`/`- name` overrides validated
  with `NRQ5002` exit 2.
- **Standard library (`lib/std/platform.nrqba`,
  `lib/std/terminal.nrqba`):** new `platform` module with 10 `public comptime`
  wrappers (`current_os`, `current_arch`, `is_windows`, `is_linux`,
  `is_host_target`, `is_cross_target`, `supports_terminal`, `pointer_bits`,
  `path_separator`, `line_ending`); all 11 top-level declarations in
  `terminal` guarded by `@cfg(capability("terminal"))` (empty module on
  Linux or with `--capability=-terminal`).
- **Fixtures:** 38 new integration fixtures (20 positive, 18 negative)
  covering `@cfg` OS/capability/host selection, conditional imports, excluded
  `static_assert`, IR branch elimination, cross-target check/raw IR/LLVM
  triple+layout/ELF object, capability overrides and ordering, `target`
  command output/help/errors, platform builtins and `platform` module
  queries, plus malformed cfg/builtin/override diagnostics.
- **Tests:** `tests/unit/platform_test.cpp` (10 tests),
  `tests/unit/cfg_test.cpp` (25 tests),
  `tests/unit/platform_builtin_test.cpp` (15 tests), and extended
  `tests/unit/cli_test.cpp` (23 tests).
- **Documentation:** new `docs/compiler/target-model.md`,
  `docs/compiler/conditional-compilation.md`,
  `docs/compiler/capability-model.md`,
  `docs/compiler/platform-abstraction.md`,
  `docs/compiler/cross-compilation.md`,
  `docs/compiler/windows-support.md`,
  `docs/compiler/linux-support.md`, `docs/runtime/portable-programming.md`,
  `docs/runtime/platform.md`; updated `docs/compiler/cli.md`, `README.md`,
  `docs/language/comptime.md`, `docs/language/imports.md`, `docs/runtime/system-programming.md`,
  `TODO_FOR_LINUX.md`, `TODO.md` and this log.

### Validation and limits

- **Windows x64 (MSVC dev build, Ninja, RelWithDebInfo tree):** `nirqoba`
  and `nirqoba_unit_tests` built successfully; `nirqoba version` prints
  `Nirqoba version 1.134-beta`.
- **Unit tests (Windows x64):** full `nirqoba_unit_tests` run
  **1044/1044 passed** (0 failed). Targeted platform filters:
  `PlatformTest` 10/10, `CfgTest` 25/25, `PlatformBuiltinTest` 15/15,
  `CliTest` 23/23 (**73/73** selected across the four filters).
- **Integration fixtures (Windows x64):** targeted filter
  `platform_|target_profile|target_triple` on `tests/run_tests.py` selected
  **52 of 1471** cases: **52 passed, 0 failed, 0 skipped**. This includes all
  38 new `1.134-beta` fixtures and 14 existing target-profile/target-triple
  fixtures. Generated Windows x64 executables from the `build_and_run`
  fixtures (for example `platform_target_builtins`,
  `platform_std_module_queries`, `platform_cfg_os_branches`,
  `platform_cfg_capability_import_gate`, `platform_cfg_ir_elimination`,
  `platform_cfg_excluded_static_assert`,
  `platform_cfg_conditional_imports`, `platform_capability_override_sequence`)
  ran and matched expected stdout/exit codes.
- **Cross-compilation verified (from the Windows x64 host only, target
  `x86_64-unknown-linux-gnu`):** `nirqoba target` report
  (`os: linux`, `abi: gnu`, `cross-compiling: yes`, executable linking
  unsupported, 13 capabilities without `terminal`, 14 with
  `--capability=+terminal`); `nirqoba check` with Linux `static_assert`s and
  `@cfg` selection; `--emit=llvm-raw` selects the Linux declaration and omits
  the Windows arm; `--emit=llvm` emits
  `target triple = "x86_64-unknown-linux-gnu"` and Linux data layout;
  `--emit=obj` writes an ELF64 x86-64 object (`file format elf64-x86-64`,
  not COFF); `--capability=-terminal` on Windows hides the terminal
  declarations; cross-target executable linking is rejected with `NRQ5015`
  exit 2; `target` CLI option errors (`NRQ5002` exit 2) for malformed/missing
  override, source-file argument and unsupported triple.
- **Not validated / deferred:** no native Linux x86_64 build, unit run,
  integration run, ELF executable run or runtime validation was performed for
  `1.134-beta`; the checklist and future VM commands are recorded in
  `TODO_FOR_LINUX.md`. Historical `1.1-stable` Linux results do not validate
  this milestone. No macOS, FreeBSD, 32-bit or non-x64 validation. No
  cross-target executable linking or execution (runtime archive is
  host-built); no cross sysroot/linker configuration. The full integration
  suite was not rerun for this milestone; only the targeted platform filter
  above was run. Capability overrides are compile-time contracts only;
  `lib/std/terminal.nrqba` is the only capability-gated stdlib module and has
  no POSIX backend yet. `@cfg` applies only to top-level imports/declarations.
  No GPU or Nirqoba-Graphics work was performed; the separate
  `Nirqoba-Graphics` repository was not duplicated, and the pre-existing
  uncommitted GPU documentation changes in the workspace were left untouched.
  See the `1.134-beta` sections of `TODO.md` and `TODO_FOR_LINUX.md`.

---

## Version 1.129-beta

### Summary of Changes (since `1.125-beta`)

Release label `1.125-beta` -> `1.129-beta`. This pass adds GPU compute
pipelines with specialization constants, a backend-independent material
system, advanced rendering (instancing, indirect draw/dispatch, 4-target MRT,
D24S8 depth/stencil, per-target blending, stencil state, primitive restart,
subresource/cubemap/array views, mipmap generation, MSAA with resolve,
capability discovery, timestamps and debug labels), device memory statistics,
extended transfer commands, pure planning utilities (`gpu_util`,
`gpu_memory`), and shader/pipeline improvements (compute reflection, interface
validation, dependency tracking, cache invalidation and a caller-side hot-reload
tracker). It is additive: no language syntax changed, existing public `gpu`
APIs remain compatible, CPU-only builds keep working, and the legacy
`lib/vulkan`/`lib/win32` modules are unchanged.

### Changes in the release

- **Capability and limit discovery (`lib/gpu/gpu_types.nrqba`,
  `lib/gpu/gpu_vulkan.nrqba`):** new status codes `45..50`
  (`GPU_ERR_DEVICE_LIMIT`, `GPU_ERR_MATERIAL`, `GPU_ERR_MEMORY_BUDGET`,
  `GPU_ERR_SPECIALIZATION`, `GPU_ERR_SHADER_INTERFACE`,
  `GPU_ERR_HOT_RELOAD`); `GpuCapabilities`, `GpuMemoryStats`, `GpuFormatSupport`
  blit flags (`blit_src`/`blit_dst`), `GPU_VIEW_TYPE_*`, `ImageViewDesc` and
  `image_view_desc_*` helpers; device-limit and capability queries from real
  `VkPhysicalDeviceProperties`/limits (`push_constant_limit` from
  `maxPushConstantsSize`, min-clamped to 128), `format_support` /
  `format_usage_supported`, image-format-property queries for sample counts
  (`max_samples`, `max_color_attachments`), and optional
  `VK_EXT_debug_utils`/`VK_EXT_memory_budget` feature reporting.
- **Compute pipelines and dispatch (`lib/gpu/gpu_pipeline.nrqba`,
  `lib/gpu/gpu_shader.nrqba`, `lib/gpu/gpu_vulkan.nrqba`):** compute pipeline
  descriptors, validation, fingerprint/equality, specialization overrides (up
  to 16), `ComputePipelineCache` (1..1024, round-robin eviction,
  `invalidate_shader`), `validate_compute_pipeline_shader` (compute entry,
  push-constant block vs limit, `LocalSize` workgroup limits, spec constant and
  override checks), `create_compute_pipeline_with_desc` with cache and native
  layout-binding checks, legacy `create_compute_pipeline`,
  `dispatch_compute_async`/`dispatch_compute` with group-count and device
  dispatch-limit validation, and `dispatch_compute_indirect_async`. Shader
  reflection now exposes compute workgroup sizes and specialization constants.
- **Advanced graphics pipelines and rendering (`lib/gpu/gpu_pipeline.nrqba`,
  `lib/gpu/gpu_vulkan.nrqba`):** per-target blend modes
  (`pipeline_desc_set_color_blend`), stencil state
  (`pipeline_desc_set_stencil_state`), primitive restart
  (`pipeline_desc_set_primitive_restart`), MSAA sample-count helper
  (`pipeline_desc_set_samples_count`; legacy `pipeline_desc_set_samples` still
  rejects `samples != 1`). Backend supports up to 4 color targets, D24S8
  depth/stencil attachments and clears, instanced vertex bindings, direct and
  indirect draws (single and multi-command), `create_image_ex` with sample
  counts and `GPU_IMAGE_FLAG_CUBE_COMPATIBLE`, subresource views
  (`create_image_view_ex`), blit-based `generate_mipmaps`,
  `readback_image_mip`, and 4×-style MSAA color/depth rendering with resolve
  (`begin_offscreen_pass_resolve`, single color target only).
- **Command recording and playback (`lib/gpu/gpu_command.nrqba`,
  `lib/gpu/gpu_vulkan.nrqba`):** operations expanded to `1..32` (indirect
  draws, indirect dispatch, fill buffer, clear color/depth image, copy image,
  blit image, timestamp begin/end, debug label begin/end/insert, barrier, MRT
  and resolve offscreen passes), `CommandDiagnostic` with operation/state/error
  op, timestamp capacity/sequence and label depth/byte validation, record-time
  shape checks, layout-overlay playback with rollback on failure, indirect
  buffer usage/alignment validation and transfer op playback validation.
- **Transfers, staging, memory and utilities (`lib/gpu/gpu_util.nrqba`,
  `lib/gpu/gpu_memory.nrqba`, `lib/gpu/gpu_vulkan.nrqba`):** pure transfer/
  mip/staging/timestamp/diagnostic planning helpers in `gpu_util`; pure
  `MemoryBudgetPlan`, `MemoryFragmentation`, first-fit split/coalescing
  `MemoryPool` and serial-keyed `RetirementQueue` in `gpu_memory`; backend
  `memory_stats()` tracking live/peak/cumulative allocation bytes, heap sizes
  and optional `VK_EXT_memory_budget` figures.
- **Material system (`lib/gpu/gpu_material.nrqba`):** backend-independent
  `GpuMaterialDesc`, `MaterialParameter`, `MaterialVariantKey`, `MaterialRecord`,
  parameter/variant validation, variant expansion/fingerprints,
  `MaterialLibrary` (register/lookup/update/invalidate by name or shader
  digest, revision and counters; no eviction) and `MaterialVariantCache`
  (round-robin eviction, pipeline/layout/material invalidation). The material
  layer is CPU-only policy; no backend material binding API is claimed.
- **Shader and pipeline tooling (`lib/gpu/gpu_shader.nrqba`,
  `lib/gpu/gpu_pipeline.nrqba`):** `ShaderDependencySet` (capacity 1..64,
  dedupe, poll/commit baseline and combined digest, per-file change
  reporting), `validate_shader_interface(vertex, fragment)`, `ShaderHotReloader`
  (poll/load/enable with failure fallback), `invalidate_shader` on both
  pipeline caches and automatic cache invalidation when a shader handle is
  released, plus timestamps (`read_timestamps` per frame slot) and optional
  debug labels in the backend.
- **Fixtures:** 19 new fixtures (6 positive policy fixtures: `gpu_device_limits`,
  `gpu_util_plans`, `gpu_memory_plans`, `gpu_material_basics`,
  `gpu_material_library`, `gpu_shader_dependency`; 3 CPU project fixtures:
  `gpu_pipeline_compute`, `gpu_shader_hot_reload`, `gpu_shader_reflection`;
  10 hardware `gpu_vulkan_*` fixtures: `gpu_vulkan_capabilities`,
  `gpu_vulkan_advanced_pipeline`, `gpu_vulkan_command_ops`,
  `gpu_vulkan_instancing`, `gpu_vulkan_texture_array_cube`,
  `gpu_vulkan_depth_stencil`, `gpu_vulkan_cubemap_mips`,
  `gpu_vulkan_msaa_resolve`, `gpu_vulkan_memory_stats`,
  `gpu_vulkan_timestamps_labels`) plus extended
  `gpu_vulkan_compute`/`gpu_vulkan_pipeline_cache`/`gpu_vulkan_resources`.
- **Examples (`examples/gpu_*`):** 9 standalone runnable examples —
  `gpu_compute_dispatch`, `gpu_material_library`, `gpu_instancing`,
  `gpu_mrt`, `gpu_depth_stencil`, `gpu_cubemap_mips`, `gpu_msaa_resolve`
  (hardware-tested on Windows x64), and `gpu_memory_transfer`,
  `gpu_shader_tools` (CPU-only) — each with a README and expected `*_ok`
  marker.
- **Documentation:** new `docs/gpu-compute.md`, `docs/gpu-materials.md`,
  `docs/gpu-advanced-rendering.md`, `docs/gpu-memory-and-transfers.md`,
  `docs/gpu-shader-pipelines.md`; updated `docs/gpu-architecture.md`,
  `docs/gpu-backends.md`, `docs/gpu-diagnostics.md`,
  `docs/gpu-execution-and-presentation.md`, `docs/gpu-examples.md`,
  `docs/gpu-limitations.md`, `docs/gpu-resources-and-descriptors.md`,
  `docs/gpu-synchronization.md`, `docs/gpu-validation-matrix.md`, `TODO.md`
  and this log.

### Validation and limits

- **Hardware-tested (Windows x64, Intel Iris Xe `0x8086/0x46a8`, Vulkan Loader
  1.4.313.0, MSVC dev build):** 26 hardware fixtures passed (23
  `gpu_vulkan_*` + 3 `gpu_win32_*`), including the 10 new `1.129-beta`
  fixtures. Device features exercised: `VK_EXT_debug_utils`,
  `VK_EXT_memory_budget`, 4× MSAA (RGBA8 color + D32 depth + resolve),
  D24S8 depth/stencil, instancing/indirect draws, 4-target MRT, texture
  arrays, cubemaps, and mipmap generation. `max_samples` reported 8 and
  `max_color_attachments` 8 on this device.
- **CPU-only tested:** 17 `positive/gpu_*` fixtures and 6 CPU project fixtures
  passed (23/23, `Skipped: 0`) covering all backend-independent modules
  including the new `gpu_util`, `gpu_memory`, `gpu_material` and dependency/
  hot-reload paths. "CPU-only" means no GPU or Vulkan runtime; it is not a
  software Vulkan backend.
- **Combined GPU sweep:** `--filter "gpu"` reported **49 selected, 49 passed,
  0 failed, 0 skipped**. A skip is never counted as a pass.
- **Not validated:** no Vulkan SDK or validation layers were installed
  (`VULKAN_SDK` unset); no GPU-assisted validation or validation-layer run was
  performed; no software Vulkan ICD was installed or run; device
  loss/swapchain loss/OOM were not fault-injected on hardware; native Linux
  x86_64 was not performed; `glslc`/`glslangValidator` were unavailable
  (fixtures/examples use pure-Python SPIR-V builders or tiny committed `.spv`).
  None of these is claimed as passing.
- **Unsupported/deferred:** multi-target MSAA resolve, depth resolve,
  swapchain/MSAA, sample-position and per-sample shading controls; stencil-only
  readback/copy helpers; dynamic rendering, secondary command buffers,
  descriptor set index > 0, more than 4 MRT attachments, per-attachment clear
  colors, swapchain depth attachments; sub-rect/subresource upload/copy helpers
  beyond `generate_mipmaps`/`readback_image_mip`; backend transient aliasing
  and wiring `MemoryPool`/`RetirementQueue`/budget plans into the allocator; a
  backend material/binding API; non-Windows surface paths and a software
  backend; device-loss recovery and automatic swapchain recreation;
  geometry/tessellation/mesh shaders and `LocalSizeId` evaluation; timestamp
  nanosecond conversion; `GPU_ERR_MEMORY_BUDGET` remains defined but unused by
  the backend. See `docs/gpu-limitations.md` and the GPU section of `TODO.md`.
- **Performance:** no formal benchmark suite was run; performance notes are
  limited to the capacity/eviction behavior documented in the guides.

---

## Version 1.125-beta

### Summary of Changes (since `1.117-beta`)

Release label `1.117-beta` -> `1.125-beta`. This pass adds GPU command
recording and playback, graphics pipelines, offscreen rendering, swapchain
presentation and multi-frame orchestration on top of the `1.117-beta` GPU
foundation. It is additive: no language syntax changed, existing public `gpu`
APIs remain compatible, CPU-only builds/programs that never touch presentation
keep working, and the legacy `lib/vulkan`/`lib/win32` modules are unchanged.

### Changes in the release

- **Command recording and playback (`lib/gpu/gpu_command.nrqba`,
  `lib/gpu/gpu_vulkan.nrqba`):** `CommandList` with fixed capacity (`1..4096`
  ops, payload `capacity * 128` bytes), operations for graphics and offscreen
  passes, pipeline and descriptor binding, vertex/index binding, viewport,
  scissor, draws and indexed draws, compute dispatch, push constants, barriers
  and buffer/image copies; explicit state machine
  (`NEW/RECORDING/READY/SUBMITTED/COMPLETE/INVALID`), record-time validation
  with `CommandDiagnostic`, and playback through per-frame command buffers and
  pools. Playback validates state, bindings, attachments, layouts, usages,
  bounds and synchronization, tracks touched handles, applies layout changes
  through an overlay, and on failure restores frame state, invalidates the list
  at the failing op and stores a frame error for `abort_frame()` cleanup.
- **Graphics pipelines and render passes (`lib/gpu/gpu_pipeline.nrqba`,
  `lib/gpu/gpu_vulkan.nrqba`):** `GraphicsPipelineDesc` helpers and validation
  (vertex input up to 4 bindings/8 attributes, triangle topology, cull mode,
  depth test/write/compare, blend modes, dynamic viewport/scissor, 128-byte
  vertex|fragment push constants, up to 4 color targets and optional D32 depth),
  render-target layout validation and `RenderTargetLayout` matching against the
  active pass (`GPU_ERR_PIPELINE_TARGET`), cached `VkRenderPass`/framebuffer
  creation (64-entry cache), `GraphicsPipelineCache` (128 entries, round-robin
  eviction, invalidation on pipeline/layout release) and cached native graphics
  pipeline creation. Samplers, descriptor layout/pool/set creation and
  `update_descriptor_set` (combined image sampler support) are added for
  textured pipelines; shader modules load from SPIR-V files with reflection
  metadata.
- **Surfaces, swapchains and presentation (`lib/gpu/gpu_presentation.nrqba`,
  `lib/gpu/gpu_win32.nrqba`, `lib/gpu/gpu_vulkan.nrqba`):** optional
  `VK_KHR_surface`/`VK_KHR_win32_surface`/`VK_KHR_swapchain` negotiation with
  fallback to headless operation and zero-extension support, native Win32
  surface creation through a small `gpu_win32` bridge requiring the `win32`
  dependency, surface capabilities, format/present-mode/extent resolution
  (`resolve_swapchain_config`), single active swapchain creation, acquire,
  present, resize/recreation (`request_resize`, `swapchain_resize`,
  `swapchain_recreate`) with minimized/out-of-date/suboptimal/lost handling,
  presentation state tracking, acquire/present semaphores, image lifetime and
  graceful `GPU_ERR_UNSUPPORTED` when presentation extensions or functions are
  unavailable.
- **Frame orchestration (`lib/gpu/gpu_frame.nrqba`, `lib/gpu/gpu_vulkan.nrqba`):**
  `FrameScheduler` and `FrameResources` with configurable frames in flight
  (`1..4`, default 2), per-slot command buffers/fences/acquire semaphores,
  per-slot bound frame resources and framelocals, `begin_frame`, `end_frame`,
  `abort_frame`, `present_frame`/`present_frame_slot`, slot wait with timeout,
  `wait_all_frames`, `set_frames_in_flight` guarded by in-flight state, resize
  pending/resolution integrated with swapchain recreation, reuse bookkeeping
  and `FrameDiagnostic` error reporting. Headless frames follow the same
  lifecycle without acquisition.
- **Vocabulary and diagnostics (`lib/gpu/gpu_types.nrqba`,
  `lib/gpu/gpu_vulkan.nrqba`):** new resource kinds for graphics pipelines,
  surfaces and swapchains, status codes `33..44` (command state/sequence,
  pipeline state/target/shader, surface, swapchain, out-of-date, suboptimal,
  frame state, frame in flight, minimized), pipeline/swapchain/render-pass
  helpers and diagnostics, and `docs/gpu-diagnostics.md` with code and state
  tables and failure-handling recipes.
- **Fixtures:** 6 new CPU-only policy fixtures (`gpu_command_recording`,
  `gpu_command_diagnostics`, `gpu_pipeline_basics`, `gpu_pipeline_cache`,
  `gpu_presentation_policy`, `gpu_frame_scheduler`) and 11 new hardware
  fixtures (`gpu_vulkan_offscreen`, `gpu_vulkan_indexed`, `gpu_vulkan_texture`,
  `gpu_vulkan_depth`, `gpu_vulkan_multipass`, `gpu_vulkan_mrt`,
  `gpu_vulkan_command_validation`, `gpu_vulkan_pipeline_cache`,
  `gpu_win32_swapchain`, `gpu_win32_clear_present`, `gpu_win32_multiframe`),
  with per-fixture pure-Python SPIR-V builders and no committed `.spv` files.
- **Documentation:** new `docs/gpu-execution-and-presentation.md`,
  `docs/gpu-diagnostics.md`, `docs/gpu-validation-matrix.md`,
  `docs/gpu-limitations.md` and `docs/gpu-examples.md`; updated
  `docs/gpu-architecture.md`, `docs/gpu-backends.md`, `TODO.md` and this log.

### Validation and limits

- **Hardware-tested (Windows x64, Intel Iris Xe, Vulkan Loader 1.4.313.0):**
  all 16 `lib/gpu` hardware fixtures passed (8 new `gpu_vulkan_*` execution
  fixtures, 3 `gpu_win32_*` presentation/frame fixtures, and the 5 re-verified
  `1.117-beta` compute/resource/sync/lifetime/example fixtures) together with
  the legacy `win32_vulkan_3d` regression case (17 selected, 17 passed,
  0 failed, 0 skipped).
- **CPU-only tested:** all 11 `positive/gpu_*` fixtures passed, including the 6
  new policy fixtures for command recording/diagnostics, pipelines/cache,
  presentation policy and frame scheduling; the 3 CPU project fixtures
  (`gpu_asset_mesh_material`, `gpu_asset_pipeline`, `gpu_shader_tooling`) also
  passed (11/11 and 3/3, `Skipped: 0`).
- **Not validated:** Vulkan validation layers and a Vulkan SDK were unavailable
  (`VULKAN_SDK` unset), no software Vulkan ICD was installed or run, device
  loss/swapchain loss/OOM paths were not fault-injected on hardware, and native
  Linux x86_64 builds/runs were not performed. None of these is claimed as
  passing.
- **Unsupported/deferred:** multisampling, stencil, dynamic rendering,
  secondary command buffers, geometry/tessellation/mesh shaders, descriptor set
  index > 0 binding, more than 2 MRT attachments in the command API,
  per-attachment MRT clear colors, swapchain depth, multi-mip/array/cube upload
  helpers, sub-rect copies, backend transient memory aliasing, non-Windows
  surface paths, a software backend, automatic device-loss recovery and
  automatic swapchain recreation. See `docs/gpu-limitations.md` and the GPU
  section of `TODO.md`.
- **Examples and tooling:** runnable fixtures under
  `tests/integration/projects` cover clear+present, indexed geometry, texture
  sampling, depth, offscreen rendering, multiple dependent passes, MRT, resize
  and recreation, multi-frame orchestration and failure recovery. No scene
  engine, editor or game framework is included.

---

## Version 1.117-beta

### Summary of Changes (since `1.103-beta`)

Release label `1.103-beta` -> `1.117-beta`. This pass adds the backend-independent
GPU foundation and its first Vulkan backend. It is additive: no language syntax
was changed, and CPU-only programs that never import `gpu` are unaffected.

### Changes in the release

- **Shared vocabulary (`lib/gpu/gpu_types.nrqba`, `gpu_descriptor.nrqba`):**
  generation-tagged `GpuHandle` values, stable status codes, resource kinds,
  formats, usage and layout flags, descriptor set/binding layouts, descriptor
  pools and validated descriptor writes.
- **Lifetime and synchronization (`gpu_resource.nrqba`, `gpu_sync.nrqba`):**
  resource metadata and states (live, in use, retired, released), serial-based
  retirement and reclamation, use-after-release and double-release diagnostics,
  and a `SyncTracker` that classifies RAW/WAR/WAW/layout/queue hazards and
  plans barriers and timeline waits/signals without naming a backend.
- **Render graph (`gpu_graph.nrqba`):** explicit pass/resource declarations,
  dependency ordering, cross-pass barrier planning, lifetime intervals and
  transient aliasing, with deterministic compilation and validation.
- **Assets and shaders (`gpu_asset.nrqba`, `gpu_shader.nrqba`):** validated OBJ
  mesh and material loading, staged uploads and an asset registry, plus SPIR-V
  container validation, reflection and shader tooling. No GLSL/HLSL compiler is
  bundled; shaders are supplied as SPIR-V.
- **Vulkan backend (`lib/gpu/gpu_vulkan.nrqba`, `lib/vulkan/loader.nrqba`,
  `lib/vulkan/types.nrqba`):** dynamically loaded Vulkan 1.x instance/device,
  adapter selection, per-class queues, command-buffer rings with an internal
  timeline semaphore, buffer and image resources, samplers, descriptor sets,
  shader modules, compute pipelines and compute dispatch, and native teardown
  through the resource registry. A headless device remains usable when no
  presentation extension is available.
- **Integration and tooling:** `lib/gpu/Nirqoba.toml` and `gpu.nrqba` facade,
  compiler module search in `lib/gpu`, and dotted package submodule imports for
  library packages.
- **Documentation:** `docs/gpu-architecture.md`, `docs/gpu-backends.md`,
  `docs/gpu-ownership-and-lifetime.md`, `docs/gpu-resources-and-descriptors.md`,
  `docs/gpu-render-graph.md` and `docs/gpu-synchronization.md`.

### Validation and limits

- Validated on Windows x64 with `build/msvc-dev/bin/nirqoba.exe`: the CPU GPU
  fixtures (`gpu_types_basics`, `gpu_sync_planning`, `gpu_descriptor_validation`,
  `gpu_resource_lifetime`, `gpu_render_graph`) and the real-GPU Vulkan compute,
  resource, synchronization/graph, lifetime-stress and end-to-end example
  fixtures. `win32_vulkan_3d` re-verified the native window, surface, swapchain
  and present path using the legacy `lib/vulkan` and `lib/win32` modules.
- Linux x86_64 was not validated for this GPU layer in this pass.
- Graphics pipelines, render passes, swapchain presentation through `lib/gpu`,
  command recording and multi-frame orchestration are not implemented here;
  they are the subject of `1.125-beta`.
- Vulkan validation layers and a shader compiler were unavailable in this
  environment; the backend does not claim validation-layer testing.

---

## Version 1.103-beta

### Summary of Changes (since `1.102-beta`)

Release label `1.102-beta` -> `1.103-beta`. This pass delivers advanced
interfaces and associated types across syntax, AST/type representation,
Sema/constraint resolution, generic instantiation, TIR/MLIR lowering,
diagnostics and the standard library. The feature is additive: existing
interface and generic programs remain compatible, and the new behavior is
validated by compiling and executing programs rather than parser-only or
Sema-only checks.

### Changes in the release

- **Syntax and type model (`compiler/include/nirqoba/Frontend/Ast.h`,
  `compiler/include/nirqoba/Common/Type.h`, `compiler/lib/Common/Type.cpp`,
  `compiler/lib/Frontend/Parser.cpp`):** interface declarations accept
  associated types (`type Item;`), composition lists
  (`interface Growable : Container, Named`), method default bodies and
  `where` associated-type equality constraints (`where C: Container<Item = T>`,
  `where P: Producer<T, Out = T>`). Impl blocks accept bindings
  (`type Item = int;`) and associated projections parse through `::`
  (`Self::Item`, `Container::Item`, `Box<T>::Item`). The type system carries a
  dedicated `AssociatedType` kind with owner/member accessors, equality,
  formatting and mangling.
- **Interface composition and defaults (`compiler/lib/Sema/TypeChecker.cpp`):**
  superinterfaces are flattened with inherited methods and associated types
  before the interface's own, including transitive/diamond composition and
  cycle/unknown-superinterface/conflict diagnostics. Vtables follow the same
  flattened order so superinterface upcasts reuse the prefix. Subinterface
  `impl` blocks must supply the flattened contract (missing inherited methods
  are diagnosed unless a default fills them), re-bind inherited associated
  types, and agree with a direct superinterface impl binding for the same
  target. Interface methods with bodies are materialized into impls that omit
  them, with binding substitution and an inserted receiver; explicit methods
  override defaults.
- **Associated-type resolution and bounds:** impl method signatures are
  checked against the interface with projections substituted from the binding;
  validated signatures are concretized so body checking and lowering see the
  concrete types. `Self::Item` resolves in impl method bodies and locals via
  per-function binding tables. Generic impl top-level blocks (`impl<T> Container
  for Box<T> { type Item = T; ... }`) substitute and validate bindings per
  instantiation, including default materialization. Generic substitution
  rewrites projections (`T::Item` with `T = IntList` -> `IntList::Item`).
  Equality bounds validate concrete impl bindings after type-variable
  substitution, including nested/self-referential constraints such as
  `where N: Node<Next = N>`. Projection-typed generic function returns and
  parameters resolve through the bound; bound method selection prefers the
  unique most-derived interface, otherwise reports deterministic ambiguity.
  Concrete impl method selection similarly prefers a subinterface impl over its
  superinterface impl.
- **TIR/MLIR lowering (`compiler/include/nirqoba/TIR/Builder.h`,
  `compiler/lib/TIR/Builder.cpp`):** interface vtable method slots are keyed by
  `(declaring interface, method)` in a program-global slot map, so methods added
  by one interface cannot shift other interfaces' slots. Subinterface vtables
  and upcasts reuse the same slots; prefix vtables remain registered for alias
  targets. All module units lower into one TIR module, keeping dispatch indices
  consistent across modules; cross-module dynamic dispatch, upcasts and
  coercions were exercised.
- **Diagnostics and error recovery:** focused single diagnostics are emitted
  for missing, extra, duplicate, cyclic and conflicting associated-type
  bindings; duplicate interface associated-type declarations; unknown
  associated constraints; composition cycles, unknown superinterfaces,
  conflicting inherited associated types and incomplete subinterface impls;
  unsatisfied equality bounds; ambiguous unrelated bounds; and dynamic
  interface projection calls (parameter or return) that erase the concrete
  type. Error bindings are recorded as error types so follow-up method
  signature checks do not cascade, and malformed method comparisons skip
  invalid types.
- **Standard library (`lib/std/collections/sequence.nrqba`):** added a small
  `Sequence` interface with associated `Item`, concrete implementations for
  two unrelated containers (`Range` and generic `Triple<T>`) and reusable
  algorithms (`sum_sequence` with `Item = int`, `first_element` with
  `Item = T`, and unbound `is_empty`). No existing standard-library module was
  rewritten.
- **Fixtures and docs:** added 27 fixtures under `tests/integration/positive`
  and `tests/integration/negative` covering positive behavior, diagnostics,
  cross-module interaction, compatibility regression and composition/default/
  binding interaction. Updated `docs/SYNTAX_GUIDELINES.md` part 12,
  `docs/language/generics.md`, `TODO.md` and this log. The focused fixture set also
  includes the existing `interface_dynamic_dispatch`,
  `generic_interface_dispatch`, `generic_impl_interface_template` and
  `generic_function_bound_dispatch` regressions.

### Validation

- **Windows x64:** `nirqoba.exe` rebuilt from the passing working tree;
  focused integration run selected `31` fixtures (the `27` new fixtures plus
  the `4` existing interface/generic regressions) and passed `31/31` with `0`
  failed and `0` skipped.
- **Coverage highlights:** positive fixtures exercise generic functions and
  methods over associated types, projection return types, `Self::Item` locals,
  recursive self-equality bounds, generic impl bindings, interface composition
  with defaults and upcasts, cross-module vtables/upcasts/slots, the standard
  library `sequence` demo, and an interaction fixture combining composition,
  defaults, generic impls, equality bounds and dynamic upcasts. Negative
  fixtures pin missing/extra/duplicate/cyclic/conflicting bindings, composition
  cycles/unknown supers/conflicting inherited associated types/incomplete
  subimpls, unknown/unsatisfied/ambiguous bounds, erasure diagnostics and
  duplicate interface declarations. The compatibility fixture and four existing
  regression fixtures pass unchanged.
- **Native Linux x86_64:** not performed for this extension. No native Linux
  toolchain or WSL distribution was available in the validation environment;
  Windows x64 is the validated platform for this pass. Existing Linux/macOS
  caveats in `TODO.md` remain.

---

## Version 1.102-beta

### Summary of Changes (since `1.1-stable`)

Release label `1.1-stable` -> `1.102-beta`. This is a measured standard-library
performance follow-up pass for JSON, UTF-8/text codec and SHA-256/SHA-512. No
language syntax, compiler/runtime C++ change, public standard-library API
addition or serialized JSON/digest output change was made; object entry
insertion order, duplicate-key rules and JSON error behavior remain unchanged.
The pass adds paired A/B benchmark tooling and records plus targeted regression
fixtures, with focused Windows x64 validation. Native Linux x86_64 was not
rerun for this pass (see Validation).

### Changes in the release

- **JSON flat child slices and lazy object index (`lib/std/json.nrqba`):**
  each container's ordered children are stored in a slice of one shared
  `child_order` list, with per-node child offset, capacity, position and count.
  `at`/`key_at`/`value_at` and `first_child_of`/`next_sibling_of` now read
  directly by index instead of walking sibling links; child growing/replacement
  and object removal update the shared storage directly. The object key index
  is lazy (empty until the first object entry, 16 slots initially), updates
  replaced slots in place and uses backward-shift deletion instead of
  accumulating stale slots. Removing an object entry shifts later children in
  that container's slice, making removal linear in the number of following
  siblings; this is the measured tradeoff for direct positional and sibling
  access. Public API, insertion order and serialized output are unchanged.
  Added fixture `std_json_mutation_positions`.
- **JSON parser and serialization fast paths (`lib/std/json.nrqba`,
  `lib/std/text_codec.nrqba`):** plain unescaped strings return a single slice;
  number scanning keeps local position/column instead of per-character line
  tracking; literals advance in one step; whitespace uses a tight byte loop;
  parsed string/key ownership transfers into nodes/entries instead of cloning.
  Finite checks use a direct `double` test rather than float text formatting.
  UTF-8 validation skips ASCII runs in a tight loop, control escapes and
  digest/byte hex use a static two-digit table, and pretty-print indentation
  appends static chunks. Checked serialization still validates the tree and
  UTF-8 before serializing, but rejects non-finite values without formatting
  them. Added fixture `std_json_serialization_checked`.
- **SHA-256/SHA-512 block and hex paths (`lib/std/hash.nrqba`):** round
  constants come from static `SHA256_K` (64 `uint32`) and `SHA512_K` (80
  `uint64`) tables, rotations are written inline in block compression, and
  `update` compresses consecutive full blocks directly from caller list storage
  with one length addition instead of staging copies per block. Digest/byte hex
  formatting and `hex_decode` use static two-digit pairs; `digest_hex` walks
  the eight state words directly. SHA partial-block and string/byte updates
  still copy byte-by-byte, and no SHA-NI or other hardware acceleration was
  added. Added fixture `std_hash_digest_batching`.
- **Reproducible benchmarks and records (`benchmarks/stdlib_perf/`,
  `benchmarks/serialization/`, `benchmarks/hashing/`):** added the JSON/SHA
  hot-path benchmark program, paired revision A/B runner (git-archive or
  worktree sides, alternating sessions, checksum validation, raw per-session
  metrics and deltas), README and
  `results-1.102-beta-windows-x64.json`; fixed relative `--compiler` path
  resolution in the serialization/hashing runners; recorded `1.1-stable`
  baselines. The runner and records live alongside the existing benchmarks.

### Paired benchmark results (Windows x64)

The candidate code was measured at the latest code commit `1e0e7520` (later
commits in this pass are tests and documentation only), against baseline
`5d0b6a38` (`1.1-stable`), using the prebuilt MSVC compiler on a shared Windows
x64 host: 3 recorded sessions after 1 warmup, alternating baseline/candidate,
with every checksum matching. Raw per-session timings, min/max/mean/stdev,
paired deltas and speedups are in
`benchmarks/stdlib_perf/results-1.102-beta-windows-x64.json` and summarized in
`benchmarks/stdlib_perf/README.md`. The table gives paired medians in
microseconds, the candidate median's improvement over baseline, and candidate
session wins.

| Metric | Baseline (µs) | Candidate (µs) | Improvement | Candidate wins |
| --- | ---: | ---: | ---: | ---: |
| `json_at_us` | 21061 | 69 | 99.7% | 3/3 |
| `json_key_at_us` | 21563 | 338 | 98.4% | 3/3 |
| `json_value_at_us` | 20895 | 59 | 99.7% | 3/3 |
| `json_array_at_us` | 45672 | 68 | 99.9% | 3/3 |
| `json_wide_parse_us` | 68163 | 60752 | 10.9% | 3/3 |
| `json_small_object_parse_us` | 55702 | 41119 | 26.2% | 3/3 |
| `json_small_array_parse_us` | 32775 | 31576 | 3.7% | 1/3 |
| `json_numeric_stringify_us` | 76431 | 74450 | 2.6% | 3/3 |
| `json_escaped_stringify_us` | 226746 | 229411 | -1.2% | 1/3 |
| `json_mutation_us` | 18528 | 19454 | -5.0% | 1/3 |
| `json_try_stringify_valid_us` | 103175 | 53367 | 48.3% | 3/3 |
| `json_try_stringify_invalid_us` | 21973 | 718 | 96.7% | 3/3 |
| `hash_digest_hex_us` | 20397 | 2148 | 89.5% | 3/3 |
| `sha256_blocks_us` | 21354 | 19912 | 6.8% | 3/3 |
| `sha512_blocks_us` | 14257 | 12696 | 10.9% | 3/3 |
| `sha256_incremental_us` | 13518 | 13240 | 2.1% | 1/3 |
| `sha512_incremental_us` | 8443 | 8783 | -4.0% | 1/3 |

Interpretation:

- Largest consistent gains: positional JSON access (98.4-99.9%), checked
  serialization (`try_stringify` valid 48.3%, invalid 96.7%) and `digest_hex`
  (89.5%), all 3/3 sessions. Smaller 3/3 gains: wide JSON parse 10.9%,
  small-object parse 26.2%, numeric stringify 2.6%, one-shot SHA-256 6.8% and
  one-shot SHA-512 10.9%.
- No reliable speedup is claimed for small-array parsing (3.7%, 1/3), escaped
  stringify (-1.2%, 1/3), or incremental SHA-256 (+2.1%, 1/3) and SHA-512
  (-4.0%, 1/3).
- Accepted tradeoff: `json_mutation_us` was 5.0% slower (1/3) because removing
  an object entry shifts its later siblings in the container slice. It is
  retained because positional access and sibling iteration become direct and
  lookups, checked serialization and parsing improve substantially. This is
  documented in `docs/stdlib/serialization.md` and `TODO.md`.
- These are shared-host Windows x64 wall-clock observations, not universal
  performance claims. No native Linux benchmark run was performed for this
  pass.

### Documentation

`docs/stdlib/serialization.md` (flat child slices, lazy index, backward-shift
deletion, linear removal tradeoff, ASCII-run UTF-8 validation, static hex pairs
and new fixtures), `docs/stdlib/hashing.md` (static tables, inline rotations, direct
multi-block compression, paired results and new fixture), `TODO.md`
(JSON/SHA follow-up status, residual limits, accepted tradeoff and Linux
limitation), `benchmarks/stdlib_perf/README.md` and this file;
`CMakeLists.txt` (`NIRQOBA_VERSION_LABEL` -> `1.102-beta`). No compiler or
runtime C++ file and no public language/stdlib API was changed.

### Validation

#### Windows x64 (focused JSON/hash fixtures)

Focused fixtures passed on the final code state with
`build/msvc-dev/bin/nirqoba.exe run ... -O2 --warnings=none` and a fresh output
directory per run:

- JSON: `std_json_index_invariants`, `std_json_conformance`, `std_json_api`,
  `std_json_roundtrip`, `std_json_mutation_positions`,
  `std_json_serialization_checked`.
- Hash: `std_hash_sha256_conformance`, `std_hash_sha512_conformance`,
  `std_hash_incremental`, `std_hash_boundaries`, `std_hash_binary`,
  `std_hash_file`, `std_hash_digest_utils`, `std_hash_lifecycle`,
  `std_hash_digest_batching`.
- The paired benchmark runner validated every JSON/SHA checksum between the
  baseline and candidate.

The full unit, integration/memory-model and stress suites were not rerun for
this performance pass; the comprehensive `1.1-stable` validation remains
recorded in the section below.

#### Native Linux x86_64

Not performed for `1.102-beta`: WSL is not installed in this environment and
no native Linux compiler was available. No Linux build, test or benchmark pass
is claimed for these standard-library changes. The native Linux validation
recorded under `Version 1.1-stable` is historical and does not cover this
follow-up pass.

---

## Version 1.1-stable

### Summary of Changes (since `1.098-psi`)

Release label `1.098-psi` -> `1.1-stable`. This is the stable `1.1` release: it
consolidates the audited `1.0-stable` language, runtime and toolchain with V2
work and the `1.089-psi`–`1.098-psi` stabilization milestones, and closes the
post-`1.098-psi` follow-ups. No language syntax or public library API was added
for this release beyond `fs.open_secure() = 64` from `1.098-psi`.

### Changes in the release

- **TIR ownership and teardown (`compiler/lib/TIR/Builder.cpp`,
  `compiler/lib/Lowering/TirToMlir.cpp`):** registered teardown for
  call-returned aggregate assignment (`*p = make_box(1)`), owned-pointer
  binding and temporary pointee teardown, and direct
  `owned_array<string_owned>` element teardown. The null-arena arm of
  `emit_release_unless_arena` now runs the same typed pointee teardown as an
  explicit release (user `Drop`, aggregate field walk, collector-root removal,
  then deallocation), and aggregate/payload walks destroy owned-string elements
  in `owned_array` (capacity) and `dynamic_array` (length) before freeing
  their buffers. Regression fixtures include
  `ownership_deref_aggregate_overwrite`,
  `owned_pointer_return_cleanup`, `owned_pointer_user_drop_cleanup`,
  `owned_array_string_elements_direct`,
  `ownership_deref_nested_call_aggregate`,
  `owned_pointer_nested_array_field_teardown` and
  `arena_null_payload_early_release`.
- **Same-path GZIP compression (`lib/std/compression.nrqba`,
  `runtime/src/fs.cpp`, `lib/std/fs.nrqba`):** rejects both a lexically
  normalized absolute-path match and a physical file-identity match with
  `ERR_INVALID_ARGUMENT` before opening or truncating either file. The new
  `nrq_fs_same_file` / `fs.same_file` compares volume serial plus file index on
  Windows (`st_dev`/`st_ino` on POSIX), covering hard links, junctions,
  symlinks, 8.3 short names, `\\?\` prefixes, trailing dot/space aliases and
  non-ASCII case variants. Fixtures:
  `std_compression_gzip_same_path_alias` and unit test
  `FsStreamRuntimeTest.SameFileComparesPhysicalIdentity`.
- **Archive overwrite rollback (`lib/std/archive.nrqba`):** rejects non-ASCII
  case aliases of existing overwrite targets in preflight with `ERR_EXISTS`;
  overwrite targets are backed up under the reserved destination-local
  directory `<destination>/nrqba_archive_backup/` in exclusive
  `backup_<n>.tmp` files copied through secure handles in 64 KiB chunks and
  restored on rollback. Preflight rejects archive entries named
  `nrqba_archive_backup` or under it with `ERR_UNSAFE_PATH`. Covered by the
  extended `std_archive_adversarial` fixture and the new
  `std_archive_overwrite_rollback` fixture; residual limits remain in
  `TODO.md` and `docs/reference/KNOWN_DEFECTS.md`.
- **Owned-text allocation failure (`runtime/src/file_windows.cpp`,
  `runtime/src/file_linux.cpp`, `runtime/include/nirqoba/runtime/file.h`):**
  `read_owned_text` returns a process-lifetime static empty sentinel instead of
  `nullptr` on allocation failure; release accepts the sentinel and `nullptr`
  without deallocation or live-count change. Unit test added.
- **JSON and SHA-256 performance (`lib/std/json.nrqba`, `lib/std/hash.nrqba`):**
  added a JSON object key index with `prev_sibling`, direct integer
  accumulation in `parse_number`, and bulk column/UTF-8 escaping fast paths;
  SHA-256 uses native `uint32` state, schedule and rounds (digest remains
  `uint64[8]` low bits, 320-byte buffers). Prebuilt-compiler A/B measurements
  showed large object-lookup gains and smaller parse/SHA-256 gains; no
  universal speedup is claimed (see `TODO.md`).
- **Direct >4 GiB text read verification:** temporary Windows x64 probes ran
  the real `file.read_text`, `file.read_text_owned`, `nrq_fs_read_text_copy`
  (behind `fs.read_text`) and `fs.read_text` paths against a genuine
  `4,294,975,488`-byte sparse file. Each path exited 0 and verified boundary
  markers at `0`, `2,147,483,644`, `4,294,967,292`, `file_size - 4`, a NUL
  terminator at `file_size`, and the owned-text live count returning to 0; the
  temporary sparse file was removed. The probes were not committed fixtures.
- **Native Linux x86_64 validation:** the merged tree (including the
  post-1.098 follow-ups) was built, tested and benchmarked natively on Linux
  x86_64; results and commands are recorded below and in `TODO_FOR_LINUX.md`,
  with raw benchmark output under `benchmarks/`.

### Documentation

`README.md`, `TODO.md`, `TODO_FOR_LINUX.md`, `docs/releases/readiness.md`,
`docs/reference/KNOWN_DEFECTS.md`, `docs/architecture/00-overview.md`,
`docs/architecture/05-backend-and-linker.md`, `CMakeLists.txt`
(`NIRQOBA_VERSION_LABEL`) and this file are updated for `1.1-stable`. The
README code sample now demonstrates the `attempt` / `fetch_error` /
`error_type` / `fallback` error-handling family with compiler-verified output.
Historical release rows and entries remain as recorded.

### Validation

#### Windows x64 (compiler/stdlib gates)

- Build: full `RelWithDebInfo` build succeeded; runtime parity reported `452`
  invariant checks in both configurations.
- Unit tests: `992/992` passed, 0 failed.
- Integration and memory-model tests: `Total: 1520 | Passed: 1520 | Failed: 0
  | Skipped: 0` (including both PGO fixtures with the vendored compiler-rt
  runtime).
- Stress: `3/3` runs passed (`2,973` test passes, 0 failures, 0 timeouts) on
  the earlier pre-follow-up tree; stress was not rerun for the post-1.098
  follow-ups.
- Direct >4 GiB text destination allocation: verified with temporary probes as
  described above.

#### Native Linux x86_64 (`1.1-stable` tree with post-1.098 follow-ups)

- Host/toolchain: Zorin OS 18.2, Linux `7.0.0-44-generic` x86_64, 12th Gen
  Intel Core i5-1235U (4 logical CPUs), GCC/G++ 13.3.0, CMake 3.31.6, Ninja
  1.12.1, Python 3.12.3, OpenSSL 3.0.13, LLVM/MLIR 23.1.4; fresh
  `build/linux-1098` Ninja `RelWithDebInfo` build, assertions ON, WERROR OFF,
  serial `--parallel 1`.
- Build: succeeded serially.
- Unit tests: `1010/1010` passed, 0 failed, including the owned-text OOM
  sentinel and physical same-file tests.
- Integration and memory-model tests: `Total: 1520 | Passed: 1504 | Failed: 0
  | Skipped: 16`. The skips were `15` `win32`-target fixtures and `1` Vulkan
  ICD fixture; skips were not counted as passes. Windows-only secure-open,
  archive rollback/adversarial, same-path GZIP alias and >4 GiB sparse-probe
  fixtures were among the skips.
- Stress: `3/3` runs passed (`3,030` test passes, 0 failures, 0 timeouts).
- PGO fixtures: `pgo/profile_consumption_branch` and
  `pgo/profile_consumption_loop` passed (`2/2`, `0` skipped) using the
  vendored compiler-rt runtime `build/linux-1098/lib/libclang_rt.profile-x86_64.a`.
- Benchmarks: single native Linux archive/compression run in
  `benchmarks/archive_compression/results-1.098-linux.json`; paired
  runtime-concurrency run against the `1.095-psi` baseline (`6` timed sessions
  plus `1` warmup, pinned cores `[0, 1]`, matching checksum
  `8304861834426496932`) in
  `benchmarks/runtime_concurrency/results-1.098-linux-vs-1.095.json`. The host
  was not idle (start load average `1.13`); results are paired observations on
  a shared host, not universal performance claims.
- Not validated: macOS builds and tests; actual >4 GiB destination allocation
  on Linux; Windows-only fixtures skipped on Linux; and any out-of-scope
  networking/process/concurrency areas. Full Linux commands and remaining
  platform limits are in `TODO_FOR_LINUX.md`.

---

## Version 1.098-psi

### Summary of Changes (since `1.097-psi`)

Release label `1.097-psi` -> `1.098-psi`. This is the fifth stabilization
milestone toward
`1.1-stable`; it adds no language features and expands the public standard
library only by the `fs.open_secure()` mode constant. Starting from `6260f367`,
the work closes the verified correctness and security gaps left by the
`1.097-psi` audit, adds targeted regression and adversarial fixtures, vendors
the Windows compiler-rt profile runtime so the PGO fixtures run without skips,
and records the remaining audit findings in `docs/reference/KNOWN_DEFECTS.md` and
`TODO.md`. The original `1.098-psi` feature work was built, tested and
benchmarked on Windows x64; post-1.098 follow-ups also updated the POSIX
physical same-file and owned-text OOM paths, and the merged tree (including
those follow-ups) was subsequently built, tested and benchmarked natively on
Linux x86_64 (see Validation below). macOS was not built or tested, and no
macOS file was modified. Out-of-scope areas (networking/TLS, process/child I/O, threads/
synchronization/futures/cancellation/schedulers/channels/async sync, unrelated
language features and broad refactors) were not changed.

### Findings and fixes

- **Parser speculative backtracking (`compiler/include/nirqoba/Frontend/Parser.h`,
  `compiler/lib/Frontend/Parser.cpp`):** the match-statement, match-arm and
  switch-arm fallback paths restored only `position_` after a failed
  speculative `parse_pattern()`. A parenthesized expression label such as
  `(-TWO)` consumed `(` without its `)`, leaving `delimiter_depth_` permanently
  off by one; the abandoned pattern attempt also leaked speculative diagnostics
  and could leave a `>>` token split in place. Some baseline repros produced
  spurious `NRQ2002` tuple-pattern diagnostics, and the conditional following a
  `match` misread `ok_value()?` as a ternary branch. Added a shared
  `SpeculativeCheckpoint` that saves and restores `position_`,
  `delimiter_depth_` and `parse_depth_reported_`, buffers diagnostics and `>>`
  token splits during speculative parsing, and commits or discards them with
  the attempt. All three fallback sites now use
  `parse_pattern_or_expression_label()`, including switch-arm colon
  reservation. Fixtures: `parser_label_backtrack_conditional` and the negative
  recovery fixtures `parser_label_backtrack_match_recovery` and
  `parser_label_backtrack_switch_recovery`.
- **TIR ownership and lifetime leads (`compiler/lib/TIR/Builder.cpp`,
  `compiler/lib/Sema/TypeChecker.cpp`):** both original `1.097-psi` leads were
  re-tested against the baseline compiler before changing code. The
  "`needs_overwrite_release` omits `dynamic_array`" lead was **disproven as
  stated**: `contains_owned_resource_tir` already includes `dynamic_array`,
  and baseline fixtures covering direct, nested, dereferenced-member and
  string-field overwrites all released the old buffer (`1\n1`). The
  rvalue-index release lead did not reproduce a failing lifetime case and was
  left unchanged rather than speculatively edited. The investigation did
  confirm two adjacent `Builder.cpp` defects and one `TypeChecker.cpp` defect:
  `resolve_lvalue_ptr` handled `owned_array` and `array_view` as
  descriptor-backed indexed lvalues but omitted `dynamic_array`, so `a[0] = v`
  wrote into the dynamic-array header instead of its buffer; a repeated
  aggregate-literal store through a dereferenced pointer (`*p = Box { ... }`)
  did not mark the destination live, so the previous pointee's managed fields
  were overwritten without release; and storing a live `dynamic_array` into a
  non-indexed aggregate member copied the descriptor into the owning field
  while the source still freed the same buffer. The fixes route
  `dynamic_array` indexing through the buffer/length descriptor path, trace a
  dereferenced destination back to a recorded `aggregate.field_destroy`
  teardown, and treat the `dynamic_array` member destination as an owning slot
  that moves its source. Fixtures: `ownership_dynamic_array_element_overwrite`,
  `ownership_deref_aggregate_overwrite` and
  `ownership_dynamic_array_member_overwrite` (the baseline member fixture
  aborted with `memory.deallocate received an invalid or already freed
  pointer`). A call-returned aggregate dereference overwrite
  (`*p = make_box(1)`) still leaks and is recorded as a confirmed unresolved
  finding in `docs/reference/KNOWN_DEFECTS.md`.
- **Archive extraction and secure filesystem opens (`lib/std/fs.nrqba`,
  `runtime/include/nirqoba/runtime/fs_ops.h`, `runtime/src/fs.cpp`,
  `lib/std/archive.nrqba`):** added `fs.open_secure() = 64`. On Windows the
  runtime resolves and validates absolute paths (rejecting `\\?\` and `\\.\`),
  pins the root and every strict ancestor directory with
  `FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT` handles and no
  delete sharing, rejects reparse points in ancestors or the target with Win32
  error `1921` (`ERROR_CANT_RESOLVE_FILENAME`), and opens the final target with
  `FILE_FLAG_OPEN_REPARSE_POINT` plus a post-open attribute check. Secure opens
  use `CREATE_NEW` for exclusive creation, `OPEN_ALWAYS` for create, and
  `OPEN_EXISTING` otherwise; truncation happens only after the handle is
  validated, so there is no check-then-open window on the validated path
  components. `create_dir`, `create_dir_all`, `remove_file`, `remove_dir` and
  `remove_dir_all` use the same pinned traversal, and removing a reparse-point
  leaf removes the link without descending into its target. Archive extraction
  now opens every target through `open_secure()`, maps `80`/`183` to
  `ERR_EXISTS`, `1921` to `ERR_UNSAFE_PATH`, and other failures to `ERR_IO`,
  records a created file only after the exclusive open succeeds, and rolls back
  created files and directories in reverse order. Fixtures:
  `std_archive_preflight`, `std_fs_secure_open`, plus the existing
  `std_archive_reparse`, `std_archive_adversarial`, `std_archive_roundtrip` and
  `std_fs_api` fixtures, all passing. Residual non-ASCII-fold overwrite and
  rollback limitations are recorded in `docs/reference/KNOWN_DEFECTS.md`.
- **Compression (`lib/std/compression.nrqba`):**
  `gzip_decompress_file_with_limit` now checks that the count returned by
  `write_bytes` equals the expanded output length and returns `ERR_IO` on a
  mismatch instead of reporting success. The runtime contract makes the check
  meaningful: `fs.write_bytes` returns `Ok(input_len)` only after
  `nrq_fs_write_bytes` reports that all bytes were written and the handle
  closed successfully; a short write or close failure is an error. An empty
  source passed to `gzip_compress_file_with_buffer` previously produced a
  0-byte destination; it now writes one complete empty GZIP member (header,
  empty DEFLATE block and trailer). Fixture: `std_compression_gzip_file` (25
  checked outcomes covering round trips, empty input, exact/below/zero/negative
  limits, destination preservation on failure, malformed/missing inputs and
  cleanup). Same-path `gzip_compress_file(path, path)` still truncates the
  source and is recorded in `docs/reference/KNOWN_DEFECTS.md`.
- **Large-file Windows text-read validation
  (`runtime/src/file_windows.cpp`):** extracted the bounded `read_file_chunks`
  loop shared by `nrq_file_read_text` and `read_owned_text`, capping each
  request at `0x7fffffff` and reporting `ERROR_READ_FAULT` on a zero or short
  read. Added the Windows-only probe `nrq_file_validate_large_text_windows`,
  which streams through that shared loop with a fixed 1 MiB scratch buffer.
  Fixture `qa_large_file_text_read_windows` creates a genuine sparse file of
  `4,294,975,488` bytes (`4 GiB + 8 KiB`) with markers at `0`, `2,147,483,644`,
  `4,294,967,292` and the tail, proving the full logical file is read (24
  non-zero bytes, XOR 30, first offset 0, last offset `file_size - 1`) and
  cleaned up. The probe does not allocate the 4 GiB destination, so the actual
  `read_text`/`read_owned_text` destination-allocation path above 4 GiB remains
  unexecuted on this host (~15.7 GB RAM, ~1.7 GB free); the limitation is
  recorded in `docs/reference/KNOWN_DEFECTS.md`.
- **PGO profile runtime (`runtime/CMakeLists.txt`,
  `compiler/lib/Driver/CompilationPipeline.cpp`, `scripts/bootstrap.ps1`,
  `runtime/third_party/compiler-rt/lib/profile/`):** added vendored upstream
  LLVM `release/23.x` Windows compiler-rt profile sources
  (`InstrProfilingPlatformWindows.c`, `WindowsMMap.c`, `WindowsMMap.h`) and
  built `nirqoba_pgo_profile_runtime` as
  `build/<config>/lib/clang_rt.profile-x86_64.lib` with
  `COMPILER_RT_HAS_ATOMICS=1` and the static CRT (`MultiThreaded`). The driver
  resolves the runtime from `NIRQOBA_PROFILE_RUNTIME` if set, then the archive
  bundled next to the compiler (`../lib`, `../../runtime`, executable
  directory), then the packaged toolchain. `scripts/bootstrap.ps1` reports the
  built archive first. The temporary toolchain copy used during development was
  removed; `pgo/profile_consumption_branch` and
  `pgo/profile_consumption_loop` pass with no skips.
- **Regression and adversarial fixtures:** added
  `parser_label_backtrack_conditional` (positive),
  `parser_label_backtrack_match_recovery` and
  `parser_label_backtrack_switch_recovery` (negative),
  `ownership_dynamic_array_element_overwrite`,
  `ownership_deref_aggregate_overwrite`,
  `ownership_dynamic_array_member_overwrite`,
  `std_archive_preflight`, `std_fs_secure_open`,
  `std_compression_gzip_file` and `qa_large_file_text_read_windows`; the
  existing PGO round-trip fixtures now run without skipping.

### Documentation

`docs/stdlib/archive.md`, `docs/stdlib/compression.md`, `docs/runtime/system-programming.md`,
`docs/compiler/cli.md`, `docs/architecture/01-frontend.md`,
`docs/memory-model/cdmm.md`, `docs/reference/KNOWN_DEFECTS.md`, `TODO.md`,
`docs/releases/readiness.md`, `README.md` and this file are updated for `1.098-psi`.

### Performance evidence

Seven interleaved paired sessions compared the clean `6260f367` baseline
worktree (`1.097-psi`) with the `1.098-psi` tree on Windows x64
`RelWithDebInfo`, each using its own compiler, runtime and standard library via
`benchmarks/archive_compression/run_benchmark.py`; order alternated each
session and medians are reported. The material repeatable delta is archive
extraction, which is consistently slower because every extracted target and
parent directory now goes through handle-anchored secure traversal:

- `zip_extract_us`: 8981 -> 14134 median (1.574x, 0/7 sessions faster);
  `tar_extract_us`: 14703 -> 23171 (1.576x, 0/7);
  `zip_directory_extract_us`: 7887 -> 22155 (2.809x, 0/7).
- Creation and parsing stayed near baseline or within noise:
  `zip_directory_create_us` 468 -> 481 (1.028x, 3/7 faster),
  `zip_create_us` 2711 -> 2890 (1.066x, 2/7), `zip_parse_us` 3753 -> 3245
  (0.865x, 5/7), `tar_create_us` 5248 -> 5096 (0.971x, 3/7),
  `tar_parse_us` 11297 -> 10995 (0.973x, 5/7).
- Compression metrics were mostly noisy on the shared host: `deflate_us`
  3973 -> 4711 (1.186x, 2/7, including one baseline and one new outlier),
  `gzip_us` 3903 -> 4378 (1.122x, 2/7), while `inflate_us` 1.014x,
  `crc_us` 0.990x, `gunzip_us` 1.014x, `small_deflate_us` 1.002x and
  `small_gzip_us` 0.990x were flat; `gzip_file_4k_us` 35158 -> 31662
  (0.901x, 5/7), `gzip_file_64k_us` 3595 -> 3516 (0.978x, 5/7) and
  `gunzip_file_us` 2656 -> 2506 (0.944x, 3/7).
- Import compile medians: unqualified 31.479 ms -> 32.908 ms (1.045x, 4/7
  faster), qualified 32.318 ms -> 32.990 ms (1.021x, 3/7), within noise.
  Compressed and archive output sizes were identical in all sessions.

The archive extraction cost is the measured price of the security requirement
(no check-then-open on validated path components) and is retained rather than
reverted; no universal speedup is claimed, and absolute cross-run timings were
not compared.

### Validation

#### Windows x64 (recorded in the original snapshot; not rerun on this Linux host)

- Build: `powershell -ExecutionPolicy Bypass -File scripts\build.ps1
  -Configuration RelWithDebInfo` succeeded; `nirqoba --version` reports
  `1.098-psi`; runtime parity reported `452` invariant checks in both
  configurations.
- Unit tests: `build\msvc-dev\tests\nirqoba_unit_tests.exe` -> `965` ran,
  `965` passed, 0 failed.
- Integration and memory-model tests: `python tests\run_tests.py --compiler
  build\msvc-dev\bin\nirqoba.exe --configuration RelWithDebInfo` ->
  `Total: 1509 | Passed: 1509 | Failed: 0 | Skipped: 0`.
- Stress: `python tests\stress\run_linux_stress.py --binary
  build\msvc-dev\tests\nirqoba_unit_tests.exe --repeat 3 --timeout 300` ->
  3/3 PASS, 2895 test passes, 0 failures, 0 timeouts.
- Targeted fixtures: parser backtracking 3/3, ownership 3/3, archive/fs 6/6,
  gzip file helper 1/1, large-file Windows probe 1/1 and PGO round trips 2/2
  (no skips); all are included in the full integration count above.
- Post-1.098 follow-up Windows x64 results reported in the snapshot:
  build parity `452`, unit `992/992`, integration/memory-model `1520/1520`;
  those are historical Windows results, not native Linux results.

#### Native Linux x86_64 (merged tree with post-1.098 follow-ups)

- Host/toolchain: Zorin OS 18.2, Linux `7.0.0-44-generic` x86_64, 12th Gen
  Intel Core i5-1235U (4 logical CPUs), GCC/G++ 13.3.0, CMake 3.31.6, Ninja
  1.12.1, Python 3.12.3, OpenSSL 3.0.13, LLVM/MLIR 23.1.4 from the in-repo
  `toolchain/llvm-23.1.4-linux`, with OpenSSL/zlib libraries from
  `/tmp/opencode/sysroot`. Fresh `build/linux-1098` Ninja `RelWithDebInfo`
  build, assertions ON, WERROR OFF, serial `--parallel 1`.
- Build: succeeded serially (`BUILD_EXIT=0`).
- Unit tests: `build/linux-1098/tests/nirqoba_unit_tests` -> `1010/1010`
  passed, 0 failed, including the owned-text OOM sentinel and physical
  same-file tests.
- Integration and memory-model tests: `python3 tests/run_tests.py --compiler
  build/linux-1098/bin/nirqoba --configuration RelWithDebInfo` ->
  `Total: 1520 | Passed: 1504 | Failed: 0 | Skipped: 16`. The skips were `15`
  `win32`-target fixtures and `1` Vulkan ICD fixture; skips were not counted
  as passes. Platform-neutral new fixtures including `std_archive_preflight`
  and `std_compression_gzip_file` passed; Windows-only secure-open, archive
  rollback/adversarial, same-path GZIP alias and >4 GiB sparse-probe fixtures
  were skipped on Linux.
- Stress: `python3 tests/stress/run_linux_stress.py --binary
  build/linux-1098/tests/nirqoba_unit_tests --repeat 3 --timeout 300` ->
  `3/3` PASS, `3030` test passes, 0 failures, 0 timeouts.
- PGO fixtures: `pgo/profile_consumption_branch` and
  `pgo/profile_consumption_loop` passed (`2/2`, `0` skipped) using the
  vendored compiler-rt runtime
  `build/linux-1098/lib/libclang_rt.profile-x86_64.a` built by
  `nirqoba_pgo_profile_runtime`.
- Benchmarks: single native Linux archive/compression run recorded in
  `benchmarks/archive_compression/results-1.098-linux.json`; paired
  runtime-concurrency run against the `1.095-psi` baseline (`6` timed sessions
  plus `1` warmup, pinned cores `[0, 1]`, matching checksum
  `8304861834426496932`) recorded in
  `benchmarks/runtime_concurrency/results-1.098-linux-vs-1.095.json`. The host
  was not idle (start load average `1.13`); most metrics were near parity with
  mixed win counts, while two future create/complete metrics were recorded as
  observed deltas to recheck on an idle host.
- Not validated: actual 4 GiB destination allocation in
  `read_text`/`read_owned_text`; macOS builds and tests; Windows-only fixtures
  skipped on Linux; and any out-of-scope networking/process/concurrency areas.
  Full Linux commands and remaining platform limits are in `TODO_FOR_LINUX.md`.

---

## Version 1.097-psi

### Summary of Changes (since `1.093-psi`)

Release label `1.093-psi` -> `1.097-psi`. This is the fourth stabilization
milestone toward `1.1-stable`; it adds no language features and does not expand
the public runtime API. Starting from `86b95573`, the work is an
evidence-driven audit-and-fix pass over the compiler and platform-neutral
standard-library foundations, with security adversarial inputs, regression
fixtures and paired performance measurements. Only Windows x64 was built,
tested and benchmarked for this release; Linux and macOS were not built or
tested. Out-of-scope areas (Linux/POSIX, networking/TLS/process/child I/O/
console, threads/synchronization/futures/schedulers/channels/async, runtime
lifecycle and runtime performance owned by the parallel `1.095-psi` work,
macOS, unrelated features) were not modified; deferred and unconfirmed audit
leads are recorded in `docs/reference/KNOWN_DEFECTS.md` and `TODO.md`.

### Findings and fixes

- **Comptime integer and cast folding (`867a5b99`, `ff99038c`, `11562bd2`,
  `cf787be8`, `445a7058`, `3c6d16e4`, `5bc20515`, `0553b6ab`):** compile-time
  integer evaluation previously read every operand as a host `long long` and
  applied signed host operations without width/signedness normalization.
  Results are now wrapped to the declared type's width and signedness in
  `make_int` and for unary negation/bitwise not; ordering uses unsigned
  comparison when an operand is unsigned; `+`, `-`, `*`, division, remainder,
  bitwise operations and exponentiation use unsigned-aware wrapping arithmetic
  (with `min / -1` still rejected); shift counts are validated against the
  operand type's bit width and signed right shift is arithmetic; integer
  literal suffixes select the folded constant's type; and float-to-integer
  casts reject non-finite or out-of-range values before truncation instead of
  invoking host undefined behavior.
- **Pattern and cast representability (`01513e1e`, `0d4e0067`, `532bc486`):**
  integer pattern literals and range-pattern endpoints are checked against the
  expected scalar type's range (`signed`/`unsigned` widths, `char`); the
  `uint64` literal-range exemption now applies only when the cast operand is
  directly an integer literal, so an out-of-range literal nested in an
  expression such as `(BIG + 1) as uint64` is still rejected.
- **TOML and JSON builders (`70dffde8`, `ccc98233`, `ac8449a3`, `bb81d244`):**
  both document builders track parent links and reject attaching a node to
  itself, to an ancestor (cycle) or to a second parent while still attached,
  preserving sibling/key invariants; removal and replacement detach the old
  node. TOML dotted keys and table headers now count toward the configured
  nesting depth (including the value's container depth), closing a bypass that
  could build documents deep enough to exhaust the serializer stack. TOML
  tables also keep an open-addressing key index so `find_key`/`get`/`has_key`
  avoid linear sibling scans on wide tables; stale slots are validated against
  the live parent link and entry key, and the index is rebuilt as it grows.
- **Compression and archive (`bbbc601e`, `7375d877`, `6cdb7121`):**
  `inflate`/`inflate_with_limit` reject trailing bytes after a complete DEFLATE
  stream with `ERR_MALFORMED`. Archive preflight computes the exact
  compression ratio with floor quotient and remainder, rejecting any entry
  whose `size > compressed_size * max_compression_ratio` without overflow.
  Extraction records a newly created target file before writing it (after a
  collision recheck), so a failed create or partial write is rolled back and a
  non-ASCII case collision that preflight did not fold (for example
  `Ä.txt`/`ä.txt` on Windows) returns `ERR_EXISTS` instead of overwriting an
  earlier entry.
- **Windows text reads (`8e70c3d6`):** `nrq_file_read_text` and
  `read_owned_text` used a 32-bit `DWORD` read total and cast the remaining
  byte count directly, truncating files of 4 GiB or more. The total is now
  `size_t` and each `ReadFile` chunk is capped at `0x7fffffffu`.
- **Regression and adversarial fixtures (`30704ad0`, `69639dda`, `7ec2bada`,
  `3f963961`, `28a5006a`, `fc7fa5ea`, `fc1be2ee`, `7d8f3fdc`, `3b94fda1`,
  `018a00fc`):** added/updated `std_compression_inflate`,
  `std_archive_adversarial`, `std_serialization_safety`,
  `std_toml_index_invariants`, `comptime_integer_semantics` and negative
  fixtures for compile-time shift width, float-to-int cast range, nested cast
  literal range, pattern literal range and pattern range bounds.

### Documentation

`docs/language/comptime.md`, `docs/stdlib/compression.md`, `docs/stdlib/archive.md`,
`docs/stdlib/serialization.md`, `docs/reference/KNOWN_DEFECTS.md`, `TODO.md`, `README.md`,
`docs/releases/readiness.md` and `docs/releases/VERSION_LOG_v2.md` are updated (`4c12ea8e`,
`a8e4b545`, `c1c2c481`, `e93f34a1`, `4cfa4de7`, `d3451b56`, `daf00cda` and
the release-record commit).

### Performance evidence

- **TOML table key index (retained):** paired A/B over 5 interleaved sessions
  on Windows x64 `RelWithDebInfo`, alternating the pre-index and indexed
  `lib/std/tomlsupport.nrqba` source through `benchmarks/serialization/run_benchmark.py`
  (the serialization runner compiles without `-O2`): numeric-heavy TOML parse
  median 861 ms -> 781 ms with 4 of 5 sessions faster; strings 258 ms -> 263
  ms, manifest 141 ms -> 137 ms, nested tables 534 ms -> 548 ms (base faster in
  4 of 5 sessions, within host noise); unchanged JSON metrics stayed inside
  noise. The index is justified by the repeated wide-table gain plus O(1)
  expected lookup, with stale-slot validation keeping removal/replacement
  correct.
- **CRC-32 table experiments (negative, reverted):** a module-level 256-entry
  `const` table was roughly six times slower than the bitwise loop, and a
  per-call local table showed no consistent win in paired runs. The original
  bitwise 8-shifts-per-byte implementation is retained.
- **Single-run baseline vs final not comparable:** final single-run archive,
  hashing and serialization outputs were roughly twice as fast on unchanged
  code (for example SHA-256 and SHA-512 timings, whose source did not change
  in this milestone), showing large host drift; absolute cross-milestone
  speedups are not claimed, only the paired A/B result above.

### Validation

- Build: `powershell -ExecutionPolicy Bypass -File scripts\build.ps1
  -Configuration RelWithDebInfo` succeeded; runtime parity check reported
  `452` invariant checks in both configurations.
- Unit tests: `build\msvc-dev\tests\nirqoba_unit_tests.exe` -> `965` ran,
  `965` passed.
- Integration and memory-model tests: `python tests\run_tests.py --compiler
  build\msvc-dev\bin\nirqoba.exe --configuration RelWithDebInfo` ->
  `Total: 1499 | Passed: 1497 | Failed: 0 | Skipped: 2` (both skips are the
  PGO fixtures because the pinned toolchain has no
  `clang_rt.profile-x86_64.lib`).
- Not validated: end-to-end >4 GiB text-read fixture (fix is source-reviewed
  and compiled), Linux/macOS builds, and any runtime/concurrency scope.

---

## Version 1.095-psi

### Summary of Changes (since `1.093-psi`)

Release label `1.093-psi` -> `1.095-psi`. This is the fourth stabilization
milestone toward `1.1-stable`; it adds no language features. It closes the
Linux validation/process gaps recorded after `1.093-psi`, fixes the confirmed
findings of the `1.095-psi` security audit, hardens the condvar timeout
publication semantics and async-sync rollback/scheduler lifecycle, makes the
paired runtime benchmark more reliable, verifies both PGO fixtures on Linux,
implements deadline-aware DNS resolution, eager async-sync waiter pruning with
complex-resource rollback capture, and generation-safe tagged sync tokens, and
updates the project documentation.

### Linux validation (`1.095-psi`)

Linux x86_64 was built and validated natively (not by inspection or emulation)
on Zorin OS 18.2, Linux `7.0.0-44-generic` x86_64, 12th Gen Intel Core
i5-1235U (4 logical CPUs), GCC/G++ `13.3.0`, CMake `3.31.6`, Ninja `1.12.1`,
Python `3.12.3`, OpenSSL `3.0.13`, LLVM/MLIR `23.1.4`. The build was Ninja
`RelWithDebInfo`, assertions ON, WERROR OFF, serial `-j1`
(`cmake --build build/linux-1095 --parallel 1`, exit 0).

Recorded native results:

- Unit suite: `1008/1008` passed (`/tmp/opencode/final-unit-f09.log`, exit 0).
- Integration and memory-model suite: `1492` total, `1481` passed, `0` failed,
  `11` skipped (`/tmp/opencode/final-integration-f09.log`, exit 0). The skips
  were 10 `win32`-target fixtures and 1 Vulkan ICD fixture; skips were not
  counted as passes. The new complex-resource rollback fixture passed.
- Repeated stress: `3/3` runs passed, `3024` test passes, `0` failures, `0`
  timeouts (`/tmp/opencode/final-stress-f09.log`, exit 0).
- PGO: `pgo/profile_consumption_branch` and
  `pgo/profile_consumption_loop` pass on Linux with the vendored
  `compiler-rt` profile runtime (`nirqoba_pgo_profile_runtime`) and
  `bin/llvm-profdata`; `.profraw`, `.profdata` and consumed-profile IR were
  produced and verified (`/tmp/opencode/pgo-final-f09.log`). Linking required
  the local sysroot/OpenSSL dev library paths.

Windows x64 was not available on this Linux host and was **not** built, tested
or benchmarked for `1.095-psi`. Windows-only source changes below are marked
untested. The last recorded Windows baseline remains `1.093-psi` (parity
`452`, unit `971/971`, integration/memory-model `1,488/1,490`, 2 PGO skips).

### Security audit findings and remediation

The independent audit is in `docs/audits/1.095-psi-security-audit.md`
(integrated in `45bf6d0a`, statuses updated in `c4a53be0` and closed with the
final F-09/F-11/async work below). No Critical finding was identified.
Confirmed findings and outcomes:

- **F-01 High / LNX-01 — Linux process resolution and launch
  (`014bd498`, `c98d1f59`; tests `1f0f4ed0`, `5bcd4625`):** fixed with an
  opened-file strategy: open each candidate with `O_PATH|O_CLOEXEC`, validate
  with `fstat`/`faccessat(AT_EMPTY_PATH, X_OK)`, and execute the same opened
  descriptor with `execveat(AT_EMPTY_PATH)`. Bare names resolve only through
  the child `PATH`, never implicit parent CWD/parent `PATH`; relative `PATH`
  entries resolve against the child working directory; explicit relative
  program paths retain parent-CWD meaning. PATH/cwd/env and error reporting are
  preserved. Unavoidable limit: shebang scripts retry with `FD_CLOEXEC`
  cleared via `/dev/fd/N` (or `/proc/self/fd/N`) because the kernel reopens the
  script by path; the interpreter follows normal kernel shebang rules.
- **F-02 Medium — unbounded process capture/spool
  (`07292615`; test `f67222f7`):** mode-1 captured output and mode-3 unread
  spool backlog are capped at 16 MiB per stream; the reader keeps draining and
  discarding excess so children cannot block on a full pipe.
  `nrq_process_stream_truncated(process, stream, out)` reports truncation.
  Windows source mirrored (untested).
- **F-03 Medium — file write/append SIGPIPE
  (`7a96454a`; test `612c218c`):** Linux file writes suppress `SIGPIPE` and
  return an error on a closed FIFO/socket instead of terminating the process.
- **F-04 Medium — environment access races
  (`dbfcd35c`; test `9b66292d`):** Linux environment operations and process
  `environ` snapshots are serialized under one mutex (`env_sync.h`); concurrent
  set/read/list/remove stress regression added. Windows uses Win32 APIs.
- **F-05 Low — file read truncation/procfs/error handling
  (`baed194b`, `fbba0d30`; test `337e2ab6`):** regular files are read to EOF
  (including zero-`st_size` procfs files) and read errors are rejected instead
  of returning a silent partial string. Borrowed `nrq_file_read_text` arena
  lifetime remains process-long by design; use the owned API for repeated
  reads. Windows source aligned (untested).
- **F-06 Low — pending SIGPIPE drained by process stdin writes
  (`6771854a`; test `175628fc`):** `write_all_no_sigpipe` now preserves a
  pre-existing pending `SIGPIPE`.
- **F-07 Low — condvar pre-deadline notification classified as timeout
  (`a3ac5dc2`; test `53a45dd7`):** each waiter's notification publication
  timestamp is recorded under the condvar state lock; a timed wait succeeds
  when `notified_at < deadline` even if the waiter resumes late. Notifications
  published at/after the deadline stay timeouts and are still forwarded. The
  debug notify hook enables the deterministic delayed-waiter regression.
- **F-08 Low — print validation (`790469d8`; test `174ee960`):**
  `nrq_print_char` rejects surrogate/out-of-range code points;
  `nrq_print_f64` clamps the `snprintf` length before appending the newline.
  Windows source mirrored (untested).
- **F-09 Low — deadline-aware DNS resolution (`bd6b8420`; regression in
  `NetTest.LinuxDeadlinesCoverBlockedDnsResolution`):** Linux finite-deadline
  TCP connect, UDP send-to and TLS connect resolve hostnames through a fixed
  4-worker process-lifetime resolver pool; the deadline covers DNS plus
  connect/send/handshake and timeout returns `NRQ_NET_ERR_TIMEOUT` with
  `ETIMEDOUT`. Queued timed-out requests are removed and abandoned in-flight
  lookups free results when the worker returns. `nrq_net_resolve`,
  `tcp_listen`, `udp_bind` and `timeout_ms < 0` connect/send/TLS remain
  synchronous and documented. Unavoidable limit: the platform resolver cannot
  be cancelled, so a permanently hung lookup may occupy one bounded worker
  after the caller times out. Windows source mirrors the bounded pool
  (untested here). `KD-003` is updated as resolved on Linux in
  `docs/reference/KNOWN_DEFECTS.md`.
- **F-10 Low — Windows parity gaps (`fbba0d30`; test `f1fccbca`):** Windows
  append uses `FILE_APPEND_DATA`, Windows read errors no longer truncate, and
  invalid-stdin Windows `nrq_read_line` returns `ERROR_INVALID_HANDLE`; Linux
  concurrent append regression added. The intentional Linux `NUL` -> `/dev/null`
  mapping remains documented. Windows edits were not compiled/tested here.
- **F-11 Info — generation-safe sync registry tokens (`6d4de954`; tests in
  `SyncTest`):** tokens now encode slot index (bits 0..28), resource type tag
  (bits 29..31: 1 mutex, 2 rwlock, 3 condvar, 4 semaphore, 5 barrier, 6 once),
  and a nonzero process-wide generation (bits 32..63). Lookups validate type,
  slot bounds and generation; wrong-type, forged/stale/reused-slot tokens are
  rejected. Generation exhaustion refuses creation with `nullptr` instead of
  wrapping to 1, with a debug generation seam for the regression. Other
  runtime registries (cancel/future/thread) retain separate generation handling
  outside this sync-token fix.
- **F-12 Info — PGO skip diagnostic (`f34d64ae`):** harness message now
  describes Linux `.a`/vendored profile runtime and Windows `.lib` accurately.

### Condvar design and async-sync cancellation

- **Condvar:** per-thread `CondvarWaiter` records are retained so
  `notify_one` wakes exactly one waiter, `notify_all` wakes all waiters, and no
  notification is lost. Shared-resource waiter candidates were evaluated and
  rejected because they were slower and less fair on Linux. Timeout outcome is
  now classified by notification publication time under the state lock
  (`a3ac5dc2`), with late notifications still forwarded. Added stress coverage
  (`83e017f0`) exercises notify-one/all, timeout/late forwarding, destroy races
  and waiter lifecycle churn; sync suite passed `53/53`, and the full suite
  passed.
- **Async-sync cancellation:** `nrq_task_rollback_handoff` cancels pending
  tokens before checking handoff status (`f39c6213`), and scheduler first
  initialization is serialized with shutdown through a lifecycle mutex
  (`edc2b904`), with debug-hook regressions. Cancelled async waiters are now
  pruned eagerly when a task becomes terminal via a scheduler terminal observer
  and a shared token map/ownership scheme (`64d4f1b2`; regressions in
  `AsyncSyncTest` assert raw waiter/token counts drop without waiting for a
  public operation); queue paths also prune cancelled waiters when they pop or
  release them. Rollback now captures the direct one-argument
  `mutex.lock`/`semaphore.acquire` resource expression once before prepare into
  a state-machine field (`cb9fe5c1`), so aliases, call results and complex
  expressions are rolled back safely; the integration fixture
  `async_sync_cancel_rollback_complex_resource` covers mutex and semaphore
  aliases/call results. Remaining limit: rollback still covers only direct
  awaited `mutex.lock`/`semaphore.acquire` calls, not indirect wrappers or
  arbitrary user code that acquires resources internally.

### Benchmark reliability and measurements

`c250f46d` expanded the paired C ABI runtime harness from 18 to 21 metrics
(adding `condvar.notify_one_no_waiters`, `condvar.notify_all_no_waiters`,
`condvar.notify_one_pingpong_round_trip`), added discarded warmup sessions,
per-session raw samples, median/IQR/MAD/stdev/range dispersion, paired deltas,
CPU pinning on distinct physical cores where available, host/toolchain/load
metadata, build-config checks, library SHA-256 digests, checksum equality and
noise caveats.

Linux x86_64 results (6 timed sessions plus 1 discarded warmup per comparison,
A/B then B/A alternation, `RelWithDebInfo` libraries built with equivalent
flags, pinned CPUs `[0, 1]`, checksum `8304861834426496932` identical across
all sessions, elevated host load averages `1.63` and `1.19`, so treat deltas as
noisy observations rather than universal claims):

- `1.095-psi` (`230b5aca`, library sha256 `98ad2e3a...f833`) vs `1.091-psi`
  (`9cdce858`, sha256 `f9be080e...d23d`): raw data in
  `benchmarks/runtime_concurrency/results-1.095-linux-vs-1.091.json`.
  `condvar.pingpong_round_trip` medians 57088.63 vs 47554.48 ns (B/A `0.833`,
  A/B wins `4/2`, very wide IQR); `condvar.notify_one_pingpong_round_trip`
  B/A `1.003` (`4/2`); `mutex.lock_unlock` B/A `1.238` (`1/5`);
  `condvar.notify_all_no_waiters` B/A `1.157` (`0/6`).
- `1.095-psi` vs `1.093-psi` (`86b95573`, sha256 `fe225d87...9323`): raw data in
  `benchmarks/runtime_concurrency/results-1.095-linux-vs-1.093.json`.
  `condvar.pingpong_round_trip` medians 42981.50 vs 47686.32 ns (B/A `1.109`,
  A/B wins `1/5`, IQRs 7301.77/7957.71); `condvar.notify_one_pingpong_round_trip`
  B/A `1.029` (`3/3`); `condvar.notify_all_no_waiters` medians 47.65 vs 82.54 ns
  (B/A `1.732`, `1/5`), recorded as an observed cost/regression candidate to
  recheck on an idle host rather than hidden. Most other metrics were within
  roughly +/-10% with split wins and wide dispersion.

Full tables, method and caveats are in
`benchmarks/runtime_concurrency/README.md`; raw files contain every per-session
sample and both library digests. Correctness/exact-one notification were not
traded for speed. These paired results were recorded for the `1.095-psi` tree
at `230b5aca`/`f7c84e85`, before the final `bd6b8420` (DNS),
`64d4f1b2`/`cb9fe5c1` (async) and `6d4de954` (tagged sync tokens) follow-up
commits; they are not claimed as fresh final-tree medians. Windows `1.093-psi`
results in `results.json` remain the historical 18-metric Windows baseline.

### Documentation and release

- `chore(release): bump version label to 1.095-psi` (`d93d9b29`).
- Updated `docs/audits/1.095-psi-security-audit.md`, `TODO.md`,
  `TODO_FOR_LINUX.md` (including resolved `KD-003`/F-09 and final validation
  counts), `docs/reference/KNOWN_DEFECTS.md` (`KD-003` resolved), `docs/stdlib/concurrency.md`,
  `docs/stdlib/networking.md`, `docs/releases/readiness.md`, `README.md` and
  `benchmarks/runtime_concurrency/README.md`.

### Remaining risks and platform limits

- Full Windows x64 build/test/stress/benchmark validation of `1.095-psi`,
  including the uncompiled Windows-only source changes from F-02/F-05/F-08/F-10
  and the F-09 DNS worker-pool mirror, plus execution of the portable async and
  sync-token changes on Windows.
- F-09 unavoidable limit: the platform resolver call cannot be interrupted, so
  a permanently stuck lookup may occupy one of the four bounded resolver
  workers after the caller has timed out. No-deadline APIs (`nrq_net_resolve`,
  `tcp_listen`, `udp_bind`, `timeout_ms < 0`) remain synchronous.
- Async-sync rollback remains scoped to direct awaited
  `mutex.lock`/`semaphore.acquire` calls; indirect wrappers/user code that
  acquires resources internally are not rolled back. F-11 covered the sync
  primitive registry; cancel/future/thread registries retain their own
  generation handling.
- Linux benchmark noise and the `condvar.notify_all_no_waiters` observed cost
  need an idle-host recheck; the recorded paired medians predate the final
  F-09/async/F-11 commits.
- macOS remains unsupported and unvalidated; Vulkan was skipped for lack of an
  installed ICD.


---

## Version 1.093-psi

### Summary of Changes (since `1.091-psi`)

Release label `1.091-psi` -> `1.093-psi`. This is the third stabilization
milestone toward `1.1-stable`; it adds no language features and does not expand
the public runtime API (only comments in public headers and debug-only test
seams compiled into `nirqoba_runtime_debug`). The work hardens the
runtime/concurrency infrastructure against destroy races, use-after-free,
lost wakeups, deadlocks during shutdown, scheduler races, resource residue and
avoidable hot-path overhead. Only Windows x64 was built, tested and benchmarked
for this release; no Linux or macOS build, test, stress or benchmark run was
performed. `runtime/src/io_linux.cpp` was updated to mirror the Windows print
changes, but that file was not compiled or tested on Linux. `LNX-01` and
`PLAT-01` remain deferred.

### Findings and fixes

- **Synchronization (`20d8f2d3`, `bf05423a`, `f22f0045`, `4abb1cea`,
  `aa83853c`, `9cdd6207`, `4588f71b`):** negative semaphore timeouts now wait
  without a deadline instead of returning immediately; `rwlock.try_write` no
  longer barges ahead of queued writers; condition variables give each waiter
  its own wake path so `notify_one` wakes exactly one waiter, timed waits honor
  the deadline when a notification races it and forward the late notification,
  and waiters reuse a per-thread waiter node; drained sync registries clear
  their generations and barrier/once waits are tracked; semaphore destroy
  rejects a blocked acquirer; mutex and rwlock destroy reject parked or waking
  acquirers; read-only getters and notifiers (`future.is_ready`/`status`/
  `error`, `cancel.is_cancelled`, `condvar.notify`, `barrier.parties`,
  `once.is_done`, `mutex.unlock`) report a concurrent destroy instead of
  returning stale state or notifying a destroyed object.
- **Futures and cancellation (`8eb9d997`, `12f08a6a`, `59241a6c`, `bf99ffbc`,
  `2dec18ae`, `9cdd6207`):** explicit destroy and runtime shutdown wait for
  in-flight future continuations and cancellation callbacks on other threads
  before returning, while preserving self-destruction and self-shutdown
  non-deadlock behavior; cancellation token destroy rejects a blocked
  `cancel.wait` caller; operations racing destroy report it.
- **Threads (`8dc09062`, `aaec3710`, `e24e7ae8`):** spawn registers the handle
  and publishes it in the live count before the entry can start; shutdown wakes
  threads parked in sync waits before joining instead of hanging in join; the
  registry lock is held across OS thread construction, rolling back on a
  construction throw, so shutdown cannot return while an OS thread starts
  afterwards.
- **Scheduler, channels and async sync (`22d3a4d4`, `8f74ee27`, `59a33e69`,
  `f6d9aa6e`, `6098f7f1`, `e5867edc`, `b27861dc`, `1aa1cc9f`, `6b36da44`,
  `c9f8a6bf`, `f2a9106f`, `45953d2a`, `c1581a9c`):** `wait_all`/`wait_any`
  drop handles released before resolution and wake a waiter that releases every
  handle; terminal task release happens outside the task mutex; the timer
  reactor stays alive through worker drain; cancelled timers leave the wheel
  immediately; pending tokens and pending group members awaited by draining
  workers are cancelled at shutdown; spawns racing shutdown are rejected and
  late enqueues drained; timer arming re-validates generation and stopping
  flags under the timer lock and rolls back accounting on rejection; task group
  destroy waits for active `group.wait` callers; priority changes hold the
  pool `wait_mutex` across capture and lane move; channel delivery/rendezvous
  publishes slot and terminal state in one atomic commit and prunes cancelled
  waiters; async mutex/semaphore immediate acquisitions roll back on a
  cancelled token and prune cancelled waiters from their queues.
- **I/O (`e552304f`, `1bf65b9a`):** print helpers, input prompts and raw stdout
  writes share a per-stream lock and write payload plus newline as one unit;
  print helpers resolve the Windows stdout handle per call so `SetStdHandle`
  redirection applies, use chunked complete writes and reject null with a
  positive length; `nrq_read_line` returns read errors instead of treating them
  as EOF while preserving POSIX EOF and Windows broken-pipe/handle-EOF short
  reads. The POSIX mirror in `io_linux.cpp` was not compiled or tested.
- **Test harness and atomic contracts (`30703433`, `90655b53`):** a subprocess
  `EXPECT_FATAL` helper re-runs only the calling test and requires fatal exit
  code `70`, enabling death tests for runtime contract violations; atomic tests
  cover invalid widths, null/misaligned addresses, orderings that store/load
  incorrectly, unknown ordering numbers, consume fences and compare-exchange
  failure ordering rules.
- **Performance (`263691c9`):** production empty debug-hook functions are
  inline, notifications are skipped when no waiters can observe them,
  destroy/finish paths skip waiting when nothing is in flight, and condvar
  waiters reuse a per-thread node. Regression and stress coverage added in
  `9476dfc1`, `8091ae9a`, `2ed0e9bd`, `6c5eaea6`; benchmark tooling in
  `b852377e`, results and method in `6b7542bd`.

### Performance measurements

All measurements were taken on the same Windows x64 host (Windows
11 `10.0.26300`, Intel64 Family 6 Model 154, 12 logical CPUs, MSVC
`14.51.36231`, LLVM/MLIR `23.1.4`, Windows SDK `10.0.26100.0`) with
`RelWithDebInfo` runtime libraries. The new benchmark is
`benchmarks/runtime_concurrency/` (public C ABI, 18 metrics, paired A/B
alternation over 8 sessions, checksum required equal across sessions). Baseline
is a clean worktree at `9cdce858`; candidate is `263691c9`. Full data,
per-session samples, library SHA-256 digests and the detailed method are in
`benchmarks/runtime_concurrency/README.md` and `results.json`.

| Metric (ns/op) | Baseline median | Candidate median | B/A |
| --- | ---: | ---: | ---: |
| `atomic.compare_exchange_seq_cst` | 8.23 | 8.52 | 1.036 |
| `atomic.fetch_add_relaxed` | 6.03 | 6.09 | 1.010 |
| `atomic.load_store_relaxed` | 3.49 | 3.54 | 1.014 |
| `atomic.release_acquire_pair` | 3.56 | 3.46 | 0.972 |
| `barrier.two_threads_rendezvous` | 711.64 | 708.87 | 0.996 |
| `cancel.create_cancel_destroy` | 234.41 | 249.07 | 1.063 |
| `condvar.pingpong_round_trip` | 2510.29 | 2706.15 | 1.078 |
| `future.create_complete_destroy` | 233.83 | 236.01 | 1.009 |
| `future.create_then_complete_destroy` | 214.53 | 219.01 | 1.021 |
| `mutex.contended_two_threads` | 214.75 | 238.27 | 1.110 |
| `mutex.create_destroy` | 92.63 | 94.29 | 1.018 |
| `mutex.lock_unlock` | 122.87 | 124.79 | 1.016 |
| `once.enter_finish_destroy` | 185.82 | 203.72 | 1.096 |
| `rwlock.read_lock_unlock` | 77.29 | 80.49 | 1.041 |
| `rwlock.write_lock_unlock` | 74.28 | 74.63 | 1.005 |
| `semaphore.acquire_release` | 115.49 | 110.95 | 0.961 |
| `semaphore.pingpong_round_trip` | 939.93 | 951.58 | 1.012 |
| `thread.spawn_join` | 74085.75 | 76513.55 | 1.033 |

Session ranges on this shared desktop host are wide (tens of percent) and win
counts are split on several metrics whose median ratios look large (mutex
contended, once, thread spawn/join), so those deltas are treated as noise, not
confirmed regressions. `condvar.pingpong_round_trip` was slower than baseline
in all three 8-session runs taken during `1.093-psi` (median ratios 1.195,
1.253 and 1.078; 0/8, 0/8 and 1/7 session wins); the cost is the per-waiter
wake needed to make `notify_one` select a single waiter and is noted as a
follow-up. Two earlier runs before the hot-path commit showed larger
regressions in cancellation (1.099x), future create/complete (1.060x) and
continuation futures (1.172x), which the optimization reduced to the
single-digit deltas in the table. No universal performance claim is made and
no Linux benchmark was run.

### Validation performed

Validation used the Windows x64 `RelWithDebInfo` build (`windows-msvc-dev`):

- **Build and parity:** full build succeeded;
  `check-runtime-parity: 452 invariant checks, present in both configurations`;
  `nirqoba --version` reports `Nirqoba version 1.093-psi`.
- **Unit tests:** `./build/msvc-dev/tests/nirqoba_unit_tests.exe` ran **971**
  tests, `971` passed (up from `902` in `1.091-psi`).
- **Integration and memory-model suite:**
  `python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe
  --configuration RelWithDebInfo`: `1490` total, `1488` passed,
  `0` failed, `2` skipped. The skips are
  `pgo/profile_consumption_branch` and `pgo/profile_consumption_loop` because
  the pinned LLVM toolchain lacks `clang_rt.profile-x86_64.lib`.
- **Repeated stress runs:** the four new stress tests (scheduler repeated
  shutdown with timers/pending tokens, thread repeated spawn/join, future
  settle races, cancel/wait/callback races) each passed 6 consecutive runs
  (`0` failures) plus the full-suite run. Targeted filtered runs during the
  work passed `SyncTest.` `43/43`, `FutureTest.` `14/14` and `CancelTest.`
  `14/14` at the times they were run.
- **Benchmarks:** the 2-session smoke run and three 8-session paired runs
  completed with matching checksums; final numbers are in the table above.

### Deferred items and platform gaps

- **Condvar ping-pong cost:** the per-waiter wake keeps `condvar` slower than
  `9cdce858` (consistently fewer session wins across three 8-session runs).
  A lower-overhead waiter wake design is deferred to `1.095-psi`.
- **Linux/macOS validation (PLAT-01):** only Windows x64 was built, tested and
  benchmarked. No Linux configure, build, unit, integration, memory-model,
  stress or benchmark run was performed; the `io_linux.cpp` mirror is
  uncompiled/unverified; macOS remains unsupported and unvalidated.
- **LNX-01:** the Linux `PATH` lookup/`execve` race in
  `runtime/src/process_linux.cpp` remains unfixed; see
  [`TODO_FOR_LINUX.md`](../TODO_FOR_LINUX.md).
- **Async sync scope limits:** rollback of a cancelled immediate acquisition
  applies only to direct awaited `mutex.lock`/`semaphore.acquire` calls with a
  simple cloneable resource expression; cancelled waiters are pruned lazily on
  the next public operation, not eagerly at cancellation time.
- **PGO fixture skips:** the two PGO fixtures remain skipped because the pinned
  Windows LLVM SDK has no profile runtime; they were not counted as passes.
- **Out of scope:** no language features, public API expansion, Linux/macOS
  implementation or platform parity claim were added.

---

## Version 1.091-psi

### Summary of Changes (since `1.089-psi`)

Release label `1.089-psi` -> `1.091-psi`. This is the second audit and
hardening milestone toward `1.1-stable`; it adds no language features. The work
covers verified compiler frontend/diagnostic defects, Sema/TIR ownership and
lifetime defects, path-aware borrow invalidation, standard-library validation
and documentation gaps, new regression fixtures and benchmark checks. Only
Windows x64 was built, tested and benchmarked for this release. No Linux or
macOS build, test, stress or benchmark run was performed; `LNX-01` and
`PLAT-01` remain deferred.

### Findings and fixes

- **FE-01/FE-02 integer literals (`e1547563`, `32379d34`):** unsuffixed
  decimal literals above `INT64_MAX` were silently wrapping, and narrow-suffix
  literals such as `300u8` or `4294967296u32` were silently truncated. Track
  wide literals and validate suffix ranges in Sema while preserving explicit
  `uint64` casts such as `9223372036854775808 as uint64` and `INT64_MIN`
  negation. New negative/positive literal fixtures cover separators, boundaries,
  overflow, suffix ranges and casts.
- **FE-03 numeric separators (`e47d8859`):** reject leading, trailing, doubled
  or otherwise misplaced underscores in integer literals instead of silently
  stripping them; update `docs/SYNTAX_GUIDELINES.md` and the negative fixture.
- **FE-04 embedded NUL in strings (`c426ed71`, `e1547563`):**
  string literals with `\0` now report a dedicated diagnostic and fail instead
  of truncating at the first NUL; character literals such as `'\0'` remain
  valid.
- **FE-05/QA2-02 deep nesting (`9030ce40`, `fb470b44`, `5875408c`):** the
  parser now makes forward progress at its recursion bound
  so deep blocks report `NRQ2004` instead of spinning. Sema and TIR lower
  separate statement/expression depth limits (`256`/`64`) with `NRQ3045`/
  `NRQ3046`, and MSVC compiler/unit-test executables reserve a 32 MiB stack.
  Deeply nested blocks, expressions and parse-boundary fixtures are covered.
- **FE-06 diagnostic floods (`05b65f26`):** stop recording after 100 errors and
  emit one suppressed-count notice; cap source snippets to a 200-column window
  and 80-column underline so long generated lines remain readable. Unit tests
  cover caps, suppression counting and long-line windows.
- **QA2-05 match/switch definite initialization (`5f7c744a`):** fold completed
  arm states pairwise so fields initialized on every `match`/`switch` path are
  accepted, while a missing field in one arm still fails definite
  initialization. Positive and negative fixtures cover both forms.
- **QA2-01 unreachable blocks at `-O0` (`6e06444f`, `ed9701e7`):** a targeted
  `EraseUnreachableBlocksPass` removes only unreachable subgraphs containing
  operations that would fail LLVM dialect conversion, preserving dead
  LLVM-only blocks and the unoptimized lowering shape. `-O0` fixtures cover
  explicit dead code and Drop cleanup after returning branches.
- **OWN-01/REV-03 stored element views (`1456be1b`):** stored `list_get`
  element views (and direct field extraction from them) are tracked as
  borrowed/non-owning, so they no longer register a second cleanup; restoring
  an owning value re-arms cleanup correctly. Fixtures cover binding, direct
  transfer, return/store rejection and restore.
- **OWN-02/OWN-04/OWN-05/OWN-06 ownership transfers (`7d99ba88`, `d3adf589`,
  `7f01f5eb`, `1f4d7bbd`):** releasing temporary owned string/array bases after
  indexing, releasing owned `match` temporaries passed to borrows/print,
  transferring live owned assignment sources (suppressing source cleanup), and
  classifying fixed arrays of owned elements as owning. Each change has a
  memory-model fixture.
- **OWN-03/QA2-04 overwritten managed members (`fec23950`):** assignment
  lowering now destroys a previous live owned string, user-`Drop` struct,
  tuple element or fixed-array element before storing the replacement, while
  moved fields remain unmarked so zeroed slots are not destroyed twice.
- **QA2-03 per-field Drop liveness (`1b453c71`, `499d025c`, `acf15ac1`,
  `4da21287`):** aggregate cleanup now records per-owner runtime drop-liveness
  guards for nested resource-bearing fields and fixed-array elements. Moving a
  field clears only overlapping guard paths; assignment restores them. New
  fixtures cover user-`Drop` field moves, zero guards, fixed-array element
  moves, generic structs, wide/nested aggregates, repeated loop transfers,
  early returns, closure captures and error propagation.
- **Uninit Drop fields (`44f82e21`, `ff0f062b`, `fa7b65ca`, `95ee3cad`):**
  `uninit` aggregate declarations initialize nested Drop guards false while the
  owner root remains live, so untouched nested `Drop` fields are not destroyed;
  touched/initialized fields still run cleanup. Fixtures cover partial uninit,
  nested uninit, user-Drop partials and field-move error propagation.
- **SC-01 path-aware borrow invalidation (`b196799b`, `b6e657d6`,
  `b8e744f2`):** `BorrowFlow` used to invalidate an entire owner root after a
  move or drop, rejecting later borrows of disjoint fields and failing to clear
  invalidation when a field was reinitialized. Invalidation now records
  `(root, storage path)` pairs, active-borrow conflict erasure and checks use
  path overlap, and stores clear reinitialized descendant paths without
  clearing an invalid ancestor. Three new CFG unit tests and fixtures cover
  disjoint fields, branch-join reinitialization and nested sibling fields, plus
  negative probes for moved-field borrows.
- **REV-01 x32 targets (`e24910ba`):** reject GNUX32/MuslX32 targets whose
  data layout has 32-bit pointers with `NRQ5002` instead of emitting the
  64-bit value layout; negative fixture added.
- **STD-01/STD-02 URL validation (`52a9685b`, `621a465a`):** `url.from_parts`
  validates hosts (including IPv6 brackets), scheme grammar, and rejects path
  separators/query/fragment injection and invalid host characters. Added
  fixtures kept inside `main`.
- **STD-03 list capacity guards (`f86fe4c1`, `45d931f8`, `b9187e32`):**
  `list_new`/`list_grow` reject capacity arithmetic overflow and allocation
  failure instead of wrapping; tests cover overflow and failure paths, and the
  implementation snippet in docs is synchronized.
- **STD-04/STD-05 TLS/HTTP docs (`3954e40a`, `a2f214e6`, `8297b51c`):**
  clarified the documented negative `connect_timeout_ms` and
  `max_body_bytes == 0` behavior against the implemented validation, with
  synchronized HTTP/TLS header comments and networking docs.
- **STD-06 archive preflight (`096a4311`, `eebf4ebd`):** stored archive
  entries are decoded and verified in place
  during preflight instead of being decompressed twice for validation and
  extraction; docs describe the strategy and checksum/size checks remain
  intact.
- **STD-07 text codec:** documented `1..255`/`U+0001..U+10FFFF` drop behavior is
  retained; TOML/JSON still reject U+0000. No code change.
- **Reassessment of deferred/source-only findings:** the `1.089-psi` lifetime,
  backend-target, stdlib, QA, condvar and performance gates were rechecked
  against the baseline (`69853b87`); baseline reproductions for the uninit
  Drop guard and whole-root borrow invalidation defects confirmed both were
  pre-existing. `LNX-01` remains present in `runtime/src/process_linux.cpp` and
  is not fixed. Source-only `SC-02` (flow-insensitive alias collection) and
  `SC-03` (backward-branch loop spans) still lack a concrete failing repro and
  no code change was made for them.

### Performance measurements

All measurements were taken on the same Windows x64 host with RelWithDebInfo
builds (`windows-msvc-dev`, LLVM/MLIR 23.1.4), baseline `1.089-psi` worktree
against the `1.091-psi` build. Results are local single-session samples and vary
between runs; no speedup is claimed.

- **Phase 22 audit benchmark** (`benchmarks/phase22_audit/run_benchmark.py`,
  10 compiler rounds / 10 runtime repetitions):

| Workload | `1.089-psi` baseline | `1.091-psi` current | Notes |
| --- | --- | --- | --- |
| `sema_if_600_locals_250_ifs` median | 480.88 ms | 488.80 ms | within session variance |
| 34-file module graph check median | 29.01 ms | 28.79 ms | within noise |
| 130-file module graph check median | 43.86 ms | 44.25 ms | within noise |
| 16 MiB source check median | 56.95 ms | 57.00 ms | unchanged |
| `string_from_int_400k` median | 182,220,031 cycles / 91.52 ms | 182,895,532 cycles / 91.16 ms | checksum `5163964949` both |
| `alloc_loop_20k_arrays` median | 6,545,665 cycles | 6,560,139 cycles | checksum `51850240000` both |
| `array_traversal_1m_x5` median | 7,529,773 cycles (min 7,192,930) | 7,841,604.5 cycles (min 7,296,664) | checksum `112127563435580512` both; spreads overlap |

- **Archive compression benchmark** (`benchmarks/archive_compression/run_benchmark.py`,
  `-O2` program, `RelWithDebInfo` compiler) ran twice per build. Samples are
  noisy in both directions; e.g. deflate `4,989-5,055 us` baseline vs
  `2,756-5,022 us` current, zip extract `4,131-4,278 us` vs
  `3,592-3,717 us`, gzip `2,663-3,855 us` vs `2,976-4,756 us`. All payload
  checksums, compressed sizes and archive sizes matched exactly between builds,
  so no correctness or systematic performance regression was observed.
- **Binary and artifact sizes:** compiler `nirqoba.exe` `84,306,432` ->
  `84,398,592` bytes (`+92,160`, `+0.11%`); `nirqoba_runtime.lib`
  `11,334,386` -> `11,332,898` bytes (`-1,488`); the compiled `hello.exe`
  sample is `121,856` bytes in both builds. Per-process peak allocation was not
  separately instrumented; benchmark checksums and archive sizes above are the
  memory/size evidence recorded.
- **Debug vs optimized fixture runs:** 17 representative memory/ownership
  fixtures (including all new borrow and uninit fixtures, generic and large
  aggregate guards, loop/early-return/closure/error moves) ran at both `-O0`
  and `-O2`: `34/34` matched expected exits and output exactly.

### Validation performed

Validation used the Windows x64 RelWithDebInfo build (`windows-msvc-dev`):

- **Build and parity:** full build succeeded; `check-runtime-parity: 440
  invariant checks, present in both configurations`; `nirqoba --version`
  reports `Nirqoba version 1.091-psi`.
- **Unit tests:** `./build/msvc-dev/tests/nirqoba_unit_tests.exe` ran **902**
  tests, `902` passed. `BorrowFlowTest` filtered run: `14/14` passed.
- **Integration and memory-model suite:** `python tests/run_tests.py --compiler
  build/msvc-dev/bin/nirqoba.exe --configuration RelWithDebInfo`:
  `1490` total, `1488` passed, `0` failed, `2` skipped. The skips are
  `pgo/profile_consumption_branch` and `pgo/profile_consumption_loop` because
  the pinned LLVM toolchain lacks `clang_rt.profile-x86_64.lib`.
- **Targeted security/lifetime/ownership selection:** filter
  `security|tls_api|http_security|http_streaming|archive|collections_list|generic_field_move|large_aggregate|field_move|uninit|borrow|ownership|lifetime|stored_view`
  passed `272/272`.
- **Runner self-tests:** `python -m unittest tests.test_run_tests` passed
  `15/15`.
- **Examples:** `nirqoba run` exited 0 for `examples/hello.nrqba`,
  `examples/altair_toml_loader/main.nrqba`,
  `examples/memory/cyclic_graph.nrqba`,
  `examples/memory/hybrid_memory.nrqba` and
  `examples/multi_file/main.nrqba`.
- **Benchmarks:** both the phase 22 audit and archive compression benchmark
  runners completed; results and checksums are described above.

### Deferred items and platform gaps

- **LNX-01 (not fixed):** the Linux `PATH` lookup/`execve` race in
  `runtime/src/process_linux.cpp` remains; no Linux host was available to
  implement or validate an opened-file/`execveat`/`fexecve` fix and race test.
- **Linux/macOS validation (PLAT-01):** only Windows x64 was built, tested and
  benchmarked. No Linux configure, build, unit, integration, memory-model,
  stress or benchmark run was performed; macOS remains unsupported and
  unvalidated.
- **Source-only borrow-flow candidates:** `SC-02` and `SC-03` remain
  unpromoted without a concrete repro. (`SC-01` was promoted and fixed here.)
- **Known per-field guard limits:** dynamic-index fixed-array element moves are
  rejected rather than tracked; dynamic/owned array element teardown loops and
  ADT payload nested-drop guards are not per-element guarded; `owned_array`
  element overwrite is not auto-destroyed; closure environment nested moves are
  only partly handled. These are documented limitations, not new regressions.
- **PGO fixture skips:** the two PGO fixtures remain skipped because the pinned
  Windows LLVM SDK has no profile runtime; they were not counted as passes.
- **Out of scope:** no language features, full 32-bit target support, Altair
  changes or allocator mutex change were added.

---

## Version 1.089-psi

### Summary of Changes (since `1.086-beta`)

Release label `1.086-beta` -> `1.089-psi`. This is an audit and hardening
milestone toward `1.1-stable`; it adds no language features. The work covers
read-only correctness, safety, reliability, security, platform and performance
audits; fixes and regression tests for the confirmed defects; reproducible
benchmarks; a Linux validation handoff; and refreshed status documentation.
Only Windows x64 was built, tested and benchmarked for this release. No Linux
or macOS build, test, stress or benchmark run was performed.

### Audits and disposition

Read-only audits covered the compiler frontend/TIR, Sema, memory/ownership,
concurrency, backend, GC/runtime memory core, standard library, QA tooling and
scripts, POSIX/Linux source, and performance. Accepted findings were grouped as
LIFETIME-01..03, STDLIB-01..10, QA-01..11 and BACKEND-01. The frontend/TIR,
Sema, memory and GC/runtime core audits found no additional verified defect.
LNX-01 was confirmed by source inspection but deferred; see
[`TODO_FOR_LINUX.md`](../TODO_FOR_LINUX.md).

### Compiler, backend and lifetime fixes

- **LIFETIME-01..03 (`0301479f`, `3457ebf2`, `5f3100a0`):** owned string and
  aggregate temporaries now release at the end of the expression or in the
  receiving binding, including member reads and length queries on temporaries.
  `list_get`/`list_get_checked` results and derived bindings or pattern
  bindings are non-owning views, so reading a stored element does not release
  the container's allocation. Borrowed `url` paths are cloned into the owned
  base binding. Follow-up repairs keep user-drop pattern bindings from
  non-owning subjects alive through cleanup registration, allow implicit return
  promotion for value aggregates with owned fields, follow the taken edge of
  literal-bool `if` statements, and represent stored raw-pointer element copies
  as raw ownership. `tests/memory_model/generic_owned_text_cleanup` now expects
  the released live count, and new fixtures cover temporary drops and stored
  element views.
- **BACKEND-01 (`02f39dd9`):** explicit target triples are rejected with
  diagnostic `NRQ5002` when the architecture is not 64-bit, because Nirqoba's
  value layout assumes 64-bit pointers and words. Full 32-bit target support was
  not added; the change prevents silent layout miscompilation. Regression:
  `negative/target_triple_non_64bit`.

### Standard library security and correctness fixes

- **Archive (`104db6b5`, `cdc4d2a2`):** ZIP central-directory reads validate
  the remaining directory bounds before reading each file name. TAR `name` and
  `prefix` fields reject invalid UTF-8 instead of collapsing the error to
  empty, and the Windows reserved-device-name check strips trailing spaces
  before an extension (`CON .txt`). Regression fixtures cover an out-of-bounds
  ZIP name, invalid UTF-8 TAR name/prefix, and reserved-device variants.
- **Compression, network and TLS (`bd8cb56d`, `c0905fd7`, `0554b549`):**
  gzip/inflate initial output allocation is bounded by the caller's output
  limit; `TcpStream` validates read sizes before allocation and verifies the
  returned byte count; `TlsStream` bounds read allocation and validates the
  returned byte count instead of trusting unchecked sizes.
- **Collections (`36fa1412`, `992beb26`):** `HashMap.map_put` and `Set.set_add`
  keep probing past tombstones until the existing equal key is found or the
  probe chain ends. This prevents duplicate insertion and `count` corruption
  after deletion. New fixtures cover tombstone-probe updates in both
  collections.
- **Font and image (`868345c7`, `fdc42bab`):** `Font.bake_ascii_atlas`
  releases its quad buffer on all paths, and font atlas dimensions/offsets are
  validated. Image decode and raw construction validate dimensions, arithmetic
  overflow and buffer lengths. **API change:** `Image.from_rgba` now returns
  `Result<Image, string_owned>` (error on invalid dimensions or a short RGBA
  buffer) instead of returning `Image`; callers must handle the result.
  `std_font_rasterize` and `std_image_decode` cover the validation paths.
- **URL and HTTP (`5bd727e1`, `448321d1`):** `url.resolve` treats a reference
  as absolute only when the scheme before `://` is valid, so relative paths or
  queries containing `://` stay relative. `url.from_parts` rejects relative
  paths and host delimiters that caused authority/port confusion. HTTP redirect
  handling refuses HTTPS-to-HTTP downgrades and strips `Authorization`,
  `Proxy-Authorization`, `Cookie` and `Host` on cross-origin redirects; response
  header lines reject embedded NUL bytes and reads validate byte counts.
  Regression coverage includes `std_url_api`, `std_http_https` and
  `std_http_security`.

### QA tooling and build-script fixes

- **Integration runner (`491989f5`, `4e3884a4`, `8b6b5d95`):** per-case
  exceptions (malformed JSON, timeout, OSError) are contained so the run still
  reports a failure and summary; discovery finds `main.nrqba` fixture
  directories so orphans fail instead of disappearing; unknown or malformed
  `expect.json` specs are rejected and `expect_error_code` is enforced; invalid
  UTF-8 output fails deterministically; CRLF is normalized for every comparison;
  commands default to the repository root; and Windows temp cleanup retries
  handle races. The missing `std_http_api` expectation was added and 15 runner
  self-tests cover discovery, malformed specs, error codes, normalization and
  case isolation.
- **Unit harness and gate (`7a74dab1`, `5e7c1aba`):** `ASSERT_EQ`/`ASSERT_NE`
  evaluate operands once, filters that match zero tests fail instead of
  reporting the full registry count, and CTest gives the unit binary a 120
  second timeout. Three harness self-tests and two borrow-flow liveness tests
  were added.
- **PowerShell scripts (`1381a2bf`, `881dd8e4`):** `build.ps1` keeps native
  stderr from aborting the script, requires the runtime parity check, validates
  target names, escapes batch-special paths, and uses unique UTF-8 (no BOM)
  batch and `vcvars` files. `test.ps1` uses unique UTF-8 batch files and escapes
  batch paths so parallel or non-ASCII invocations do not collide.

### Runtime reliability fixes

- **Condvar timed waits (`6708690c`):** waiters and notification state are
  tracked explicitly so `wait_for` returns success only for a real
  notification, re-waits after spurious wakeups, and forwards a late
  notification after a timeout to another waiter. Added
  `SyncTest.CondvarWaitForDoesNotReportSpuriousWakeAsNotification` (100
  iterations).
- **Scheduler test (`2e8d85c5`):** `SchedulerTest.PriorityLanesPreventLowPriorityStarvationOfHigherLanes`
  now uses a 10-second steady-clock deadline instead of 2,000 yields, and its
  timeout path releases, awaits and releases the blocker before scheduler
  shutdown.

### Performance measurements

All measurements were taken on the same Windows x64 host with RelWithDebInfo
builds (`windows-msvc-dev`, MLIR/LLVM 23.1.4), using the checked-in
`benchmarks/phase22_audit/run_benchmark.py` or the small before/after workloads
noted below. Workloads were generated deterministically; compiler rounds were
10 and runtime repetitions were 10 unless noted. Results are local single-host
medians and vary between sessions.

| Change | Workload | Before | After | Result | Commit |
| --- | --- | --- | --- | --- | --- |
| Transfer branch symbol state instead of copying | `sema_branches` (600 locals, 250 `if`s), `nirqoba check` | 1318.9 ms | 1105.3 ms | 1.19x faster | `88726ea0` |
| Same, wider function | `sema_branches_1000` (1,000 locals) | 11773.8 ms | 10719.8 ms | 1.10x faster | `88726ea0` |
| Bitset borrow-flow liveness and skip with no aliases | `sema_branches` vs pre-optimization snapshot | 1604.9 ms | 878.4 ms | 1.83x faster | `b804f2c2` |
| Same, wider function | `sema_branches_1000` vs pre-optimization snapshot | 14565.2 ms | 3453.9 ms | 4.22x faster | `b804f2c2` |
| Cache module lookups and canonical path keys | 34-file / 97-edge module graph | 31.49 ms | 28.70 ms | 1.10x faster | `01d150ee` |
| Same | 130-file / 385-edge module graph | 55.95 ms | 43.23 ms | 1.29x faster | `01d150ee` |
| Read source files directly into the final string | 16 MiB source check | 99.3 ms | 57.1 ms | 1.74x faster | `15834087` |
| Same pass (includes resolver caches) | 34-file / 130-file module graph | 31.5 / 56.0 ms | 28.7 / 43.2 ms | 1.10x / 1.30x faster | `15834087` |
| Format integers without `snprintf` | 400k `string.from_int` calls, alternating run | 226.0M cycles | 184.3M cycles | 1.23x faster | `73bc3570` |

The `string.from_int` workload keeps checksum `5163964949`; the array control
programs keep checksums `51850240000` (`alloc_loop_20k_arrays`) and
`112127563435580512` (`array_traversal_1m_x5`). The checked-in
`benchmarks/phase22_audit/results.json` records the final `1.089-psi`
RelWithDebInfo run: semantic analysis median `493.14 ms` (440.85-524.18),
34-file module graph `30.49 ms`, 130-file graph `45.66 ms`, 16 MiB source
`59.05 ms`, `string.from_int` median `187,246,266` cycles, `alloc_loop`
`6,541,950` cycles and `array_traversal` `8,072,232` cycles, with the same
checksums. C5 (array allocator mutex fast path) was evaluated and reverted
because it showed no measurable gain; no mutex change is included. The Linux
`nrq_string_from_int` mirror is updated but was not built or measured.

### Validation performed

Validation used the Windows x64 RelWithDebInfo build (`windows-msvc-dev`):

- **Build and parity:** full build succeeded; `check-runtime-parity: 440
  invariant checks, present in both configurations`; `nirqoba --version` reports
  `Nirqoba version 1.089-psi`.
- **Unit tests:** `896/896` passed after the version bump; CTest unit gate
  passed (`1/1`, `nirqoba_unit_tests`). Filtered groups passed: `SymbolTable`
  3/3, `BorrowFlow` 17/17, `TestHarness` 3/3, `SchedulerTest` 35/35,
  `SyncTest` 25/25, `TemporaryArtifact` 5/5 and `ArtifactTransaction` 3/3.
  `SchedulerTest` and `SyncTest` each passed 5 final consecutive filtered runs
  (the scheduler fix also passed 10 earlier consecutive runs).
- **Integration and memory-model suite:** `1431` total, `1429` passed, `0`
  failed, `2` skipped. The skips are `pgo/profile_consumption_branch` and
  `pgo/profile_consumption_loop` because the pinned LLVM toolchain lacks
  `clang_rt.profile-x86_64.lib`.
- **Targeted security/malformed/lifetime selection:** 27/27 passed, covering
  the target-triple rejection, archive/compression/network/TLS/HTTP/URL/
  collections/font/image fixtures, lifetime and stored-view fixtures, string
  integer boundaries and code-point iteration, and sync behavior.
- **Runner self-tests:** `python -m unittest tests.test_run_tests -v` passed
  15/15. Twelve concurrent `std_sync_api` integration runs passed after the
  condvar fix.
- **Examples:** `nirqoba run` exited 0 for `examples/hello.nrqba`,
  `examples/multi_file/main.nrqba`, `examples/memory/cyclic_graph.nrqba`,
  `examples/memory/hybrid_memory.nrqba` and
  `examples/altair_toml_loader/main.nrqba`.
- **Benchmarks:** the final checked-in run completed with the checksums and
  timings recorded above.

### Observed intermittent failures and their fixes

- Before `2e8d85c5`,
  `SchedulerTest.PriorityLanesPreventLowPriorityStarvationOfHigherLanes`
  intermittently timed out on a loaded machine and its failure path left a
  blocker task spinning, which could segfault during shutdown. The test now
  waits against a deadline and cleans up the blocker before failing; repeated
  filtered runs pass.
- Before `6708690c`, `std_sync_api` intermittently failed under full-suite load
  because a spurious condvar wake could be reported as a real notification.
  The waiter/notification fix and the repeated regression test resolve this;
  repeated and concurrent runs pass.

### Deferred items and platform gaps

- **LNX-01 (not fixed):** `runtime/src/process_linux.cpp` validates a bare
  command with `stat()`/`access(X_OK)` and later executes the resolved path
  with `execve()`, leaving a check/exec race if a `PATH` directory can be
  modified by another actor. The documented fix requires an opened-file or
  `execveat`/`fexecve` strategy and a deterministic Linux race test; it is
  deferred because no Linux host was available. See
  [`TODO_FOR_LINUX.md`](../TODO_FOR_LINUX.md).
- **Linux/macOS validation:** Linux source was inspected only; no Linux
  configure, build, unit, integration, memory-model, stress or benchmark run
  was executed. macOS remains unsupported and unvalidated.
- **Low-severity stdlib hardening notes left open:** `archive` preflight can
  decompress an entry twice for validation and extraction; the `tls.nrqba`
  header comment disagrees with the handling of negative `connect_timeout_ms`;
  HTTP `max_body_bytes == 0` disables the body cap; `list_new`/`list_grow`
  overflow guards need review; and `text_codec` silently drops NUL bytes or
  `cp <= 0` values (defense-in-depth beyond the fixed HTTP NUL rejection).
- **PGO fixture skips:** the two PGO profiles remain skipped because the
  pinned Windows LLVM SDK has no profile runtime. They were not counted as
  passes.
- **Out of scope:** no language features, full 32-bit target support, Altair
  changes or `C5` allocator change were added.

---

## Version 1.086-beta

### Summary of Changes (since `1.082-beta`)

Release label `1.082-beta` -> `1.086-beta`. Project Nirqoba V2 Micro-Phase 21:
make unqualified imported-symbol usage canonical, deprecate unnecessary
`module.symbol` qualification with a High-severity warning, add a configurable
Low/Medium/High warning system with filtering and interactive High-warning
confirmation, and extend the Altair-oriented configuration foundation. The
existing import-resolution machinery, diagnostic engine, driver pipeline and
`tomlsupport`/`fs`/`path`/`process` APIs are reused; no new import syntax,
runtime lookup or second warning abstraction was added. The numeric CMake
project version (`0.431.0`) is not changed by the release-label bump. Altair
itself, its repository and any build graph were not modified. Only Windows x64
was built and validated for this phase.

#### Canonical Unqualified Imports

- **Resolution behavior:** `import module;` continues to expose every public
  function, type, constant, class, enum, generic declaration, alias and
  constructor to compile-time name resolution. The existing priority order is
  preserved: local variables/parameters and current-module declarations, then
  explicit selective imports, then unique public whole-module exports in stable
  import order, then the existing fallback. Local shadowing, selective-import
  priority, private-symbol visibility, deterministic ordering and `NRQ3042`
  ambiguity diagnostics are unchanged.
- **Multiple and nested imports:** multiple whole-module imports, nested and
  transitive module dependencies, generic functions/types and cross-module
  struct field types resolve through the existing declaration-binding path.
  Nested dependencies are discovered transitively by the module resolver, while
  generic arguments and field types are checked in their declaring module
  context; imports are not re-exported, so each module still imports the module
  whose public export it references.
- **No runtime lookup:** references bind directly to the canonical declaration
  during semantic analysis; no runtime module search, string symbol lookup or
  new import syntax was introduced.
- **Fixtures:** added positive `import_unqualified_multiple`,
  `import_unqualified_nested` and `import_unqualified_generic_nested` covering
  multiple imports, nested module chains and generic cross-module references.

#### Redundant Qualification Deprecation (`NRQ4001`)

- **Diagnostic:** writes `module.symbol` (or `alias.symbol`) when that public
  symbol is already available unqualified trigger High-severity `NRQ4001` with
  a source location on the qualified root, the message
  `module qualification '<written>' is unnecessary; '<replacement>' is already
  available unqualified`, the help line `remove the module prefix;
  qualification is only needed to disambiguate an unqualified name or reach a
  symbol that is not exported`, and a replacement suggestion.
- **Exact detection rules:** the warning requires a written qualified root
  bound to a non-selective module import binding in the current module; probes
  never emit diagnostics themselves. The unqualified name must resolve to the
  same public declaration with the same winning priority order the compiler
  would use (current module -> selective import -> unique whole-module export).
  It is not emitted when unqualified resolution would be ambiguous, shadowed by
  a local or current-module declaration, private, intercepted by a builtin, or
  would resolve to a different declaration. Selective-only imports are not
  flagged. Warnings are deduplicated per importing module, file, offset and
  written form.
- **Coverage:** ordinary and generic function calls, member/variant access,
  static calls, constants, struct literals and alias/struct constructors are
  covered; type annotations are not flagged. The suggestion is
  semantics-preserving, and the warning is non-fatal: the qualified program
  still compiles and runs unchanged when the warning is ignored or confirmed.
- **Fixtures:** added positive `warning_redundant_qualification`,
  `warning_qualification_legitimate`, `warning_alias_qualification` and
  `warning_source_location`.

#### Configurable Warning System

- **Catalog and API:** added `WarningLevel { Low, Medium, High }`,
  `WarningConfirmation { Auto, Always, Never }`, `WarningDescriptor`,
  `warning_catalog()`, `find_warning_descriptor()` and `WarningFilter`
  (`enabled`, `minimum_level`, `selection_only`, `selected_codes`,
  `disabled_codes`, `allows()`). The catalog contains `NRQ4001` (High,
  redundant module qualification), `NRQ4002` (Medium, redundant module alias)
  and `NRQ4003` (Low, duplicate selective import).
- **Separation from errors:** `DiagnosticEngine::warning(...)` filters at report
  time; warnings never affect `has_errors()` or `error_count()`, and the
  renderer skips already-rendered warnings. Warnings render once after
  semantic analysis with release-mode `= help:`/`= suggestion:` lines (debug
  style uses `= fix:`); errors retain their historical output and warning-free
  code emits no diagnostics.
- **CLI flags:** `--warnings=<spec>` (also two-argument form) accepts baseline
  keywords `all`, `none`, `low`, `medium`, `high` and codes (`CODE`,
  `+CODE`, `-CODE`). Baseline keywords set the threshold and reset prior
  selection; positive-only code specs are selection-only; mixed/negative specs
  keep the current baseline; disabled codes always win; unknown codes and
  empty tokens are rejected. `--warning-level=<low|medium|high>`,
  `--no-warnings` and `--warning-confirm=<auto|always|never>` are accepted by
  `build`, `run`, `check` and `test`. Added the `nirqoba help warnings` topic
  and listed the options in the command help.
- **Fixtures:** positive `warning_level_medium`, `warning_selection_codes`,
  `warning_negative_filter`, `warning_two_arg_filter`,
  `warning_disabled_preserves_output`, `warning_medium_no_prompt`;
  negative `warning_with_error`; CLI `help_warnings`.

#### High-Warning Confirmation

- **Prompt:** when High-severity warnings remain after filtering, the driver
  prints on stderr, after semantic analysis and before lowering:
  `Do you want to ignore this warning and still continue anyway? (Not recommended)`
  followed by `Y = Confirm. N = Abort.`. It prompts once per compilation for
  any number of High warnings; Low/Medium warnings never prompt.
- **Input semantics:** `Y`/`y` (trimmed) continues; `N`/`n`, blank input, any
  other answer or EOF aborts. Abort is user-requested cancellation: exit code
  `5` with no additional error diagnostic, and the program is not lowered or
  run.
- **Policies:** `auto` (default) prompts only when stdin is an interactive
  terminal, so redirected/closed/empty stdin continues without hanging;
  `always` prompts even with redirected/closed input and treats EOF as abort;
  `never` continues automatically. One decision covers the whole compilation.
  Suppressing warnings removes both output and prompt while preserving runtime
  behavior.
- **Fixtures:** positive `warning_confirm_yes`, `warning_confirm_no`,
  `warning_confirm_always_eof`, `warning_auto_redirected_continues`,
  `warning_confirm_never_ignores_stdin`. The integration harness injects
  `--warning-confirm=never` for fixtures that do not supply stdin or an
  explicit policy, without overriding fixtures that test confirmation.

#### Standard Library and Example Migration

- **Compiler-driven migration:** using `NRQ4001` suggestions, removed 619
  redundant module qualifications across `lib/std`, `lib/win32`, `lib/vulkan`
  and `examples`; a second check of those roots reports zero `NRQ4001`
  warnings. Files include `lib/std/{archive,compression,env,file,fs,glob,hash,
  http,json,math3d,net,path,process,random,string,tls,tomlsupport,url}.nrqba`,
  `lib/std/font/font.nrqba`, `lib/std/image/image.nrqba`,
  `lib/vulkan/loader.nrqba`, `lib/win32/{graphics,time,window}.nrqba`,
  `examples/altair_toml_loader/main.nrqba` and
  `examples/multi_file/main.nrqba`. The `std_io_api` fixture was migrated to
  unqualified `write_stdout`/`write_stderr`.
- **Legitimate qualification kept:** `path.join` remains qualified in the
  Altair loader example and fixture because `string.join` is also imported and
  bare `join` would be genuinely ambiguous (`NRQ3042`).

#### Altair-Oriented Configuration Foundation

- **Audit and reuse:** audited the existing `tomlsupport`, `fs`, `path`,
  `process` and module APIs and built the foundation on them without new
  general-purpose abstractions. `tomlsupport` remains the schema-agnostic
  TOML/typed-diagnostic/file-loading layer; the manifest schema stays in the
  consumer.
- **Manifest foundation fixture:** added Nirqoba-only
  `tests/integration/positive/altair_manifest_foundation/`. It loads a valid
  manifest with package metadata, three targets and three dependencies
  (version-only, path-only, and a `../std` path normalized lexically), prints
  resolved `entry_path` and dependency paths relative to the manifest
  directory, reports value-validation diagnostics for an invalid manifest
  (unknown root key, version missing a dot, invalid target kind, empty entry,
  dependency lacking both version and path) and classifies a missing file as
  I/O. It uses unqualified imported symbols throughout and emits no warnings or
  errors.
- **Example update:** `examples/altair_toml_loader/main.nrqba` now computes
  `manifest_dir = dirname(manifest_path)`, resolves target entries and
  dependency paths lexically against it, and prints the resolved paths;
  `examples/altair_toml_loader/README.md` documents lexical resolution,
  unqualified imports and the intentional `path.join` qualification. No path
  existence checks, dependency resolution graph or compiler invocation were
  added; the Altair repository was not changed.

#### Tests and Validation

- **Windows x64 validation:** full RelWithDebInfo build succeeded; `440`
  runtime-check parity checks passed; unit suite `887/887`; full integration
  and memory-model suite `1,424` total (`1,422` passed, `0` failed, `2` skipped:
  pre-existing PGO instrumentation fixtures). Targeted warning/import/Altair
  selections passed, including `33/33` for `std_path|std_fs|std_string|
  std_toml|altair|import_` and `6/6` warning-confirmation groups.
- **Example verification:** `examples/altair_toml_loader` compiles and runs with
  no warnings or errors and prints resolved target/dependency paths for the
  default manifest; the invalid-missing-file case reports the classified I/O
  error.
- **Documentation:** added `docs/stdlib/warnings.md`; updated `docs/language/imports.md`,
  `docs/compiler/cli.md`, `docs/SYNTAX_GUIDELINES.md`, `docs/stdlib/serialization.md`,
  `examples/altair_toml_loader/README.md`, `TODO.md`, `README.md` and this log.

#### Limitations

- Warning coverage is limited to the three catalogued codes; there are no
  unused-symbol/style warnings, no source-level suppression attribute or
  configuration file, and suppression is CLI-wide.
- `NRQ4001` does not flag type annotations, selective-only imports, shadowed or
  ambiguous names, private symbols or cases where the qualified target differs
  from the unqualified winner. Warning codes `NRQ4001`–`NRQ4003` share the
  `NRQ4xxx` range with internal TIR/MLIR error codes and are distinguished by
  severity and catalog membership.
- Interactive confirmation is a single post-Sema stdin prompt without a
  per-warning acknowledgment store; unattended builds should pass
  `--warning-confirm=never`.
- The Altair foundation is configuration loading, validation diagnostics and
  lexical manifest-relative path resolution only; it does not check path
  existence, construct a dependency/build graph or invoke the compiler.
- The existing aggregate-return cleanup quirk for owned string fields and the
  TOML typed-access lifetime notes from earlier phases remain unchanged.
- Only Windows x64 was built and validated for this phase; Linux/macOS parity
  was not re-run.

---

## Version 1.082-beta

### Summary of Changes (since `1.078-beta`)

Release label `1.078-beta` -> `1.082-beta`. Project Nirqoba V2 Micro-Phase 20:
establish the canonical `tomlsupport` TOML standard module, add explicit-path
file loading with classified IO/parse errors, and harden compiler module
dependency resolution. The existing TOML 1.0 parser, node-pool document model,
typed access helpers and `fs` file abstraction are reused; no second parser,
document type or import syntax was added. The numeric CMake project version
(`0.431.0`) is not changed by the release-label bump. Only the TOML standard
module, compiler module resolver, examples, fixtures, benchmark and
documentation changed; the Altair repository, runtime and compiler frontend
were not modified. Only Windows x64 was built and validated for this phase.

#### Canonical `tomlsupport` Module

- **Rename:** `lib/std/toml.nrqba` (`module toml;`) became
  `lib/std/tomlsupport.nrqba` (`module tomlsupport;`). Nirqoba has no module
  re-export mechanism, so `import toml;` is no longer provided; every in-repo
  consumer (`benchmarks/`, `tests/`) was migrated to `import tomlsupport;`
  while keeping the same API names and semantics (parsing, access, typed
  lookups, diagnostics, builders, mutation and serialization).
- **Single implementation:** all TOML functionality remains in the one
  canonical module; no duplicate wrapper or compatibility shim was added. The
  compatibility decision and migration are documented in
  `docs/stdlib/serialization.md`.

#### File-Based TOML Loading

- **Types and classification:** added `TOML_FILE_IO = 1`,
  `TOML_FILE_PARSE = 2`, and
  `struct TomlFileError { kind, path, line, column, io_code, message }`.
  Filesystem failures (`TOML_FILE_IO`, `io_code` from `fs`, line/column `1`)
  are separate from malformed TOML (`TOML_FILE_PARSE`, parser line/column,
  `io_code = 0`).
- **API:** added `load_file(path)`,
  `load_file_with_depth(path, max_depth)`, `file_error_kind_name(kind)` and
  `format_file_error(&error)`. `format_file_error` renders
  `path:line:column: message`; `error.path` is an owned copy of the caller's
  explicit path (`load_file` does not probe search paths, cache, or consult a
  hidden current directory). Legacy `parse` / `parse_with_depth` /
  `parse_file` remain available; `parse_file` keeps its `TomlError` contract.
- **Edge cases and ownership:** missing/inaccessible/directory paths report
  `TOML_FILE_IO`; malformed input reports `TOML_FILE_PARSE` with source
  position; an empty file is a valid empty document; large files are read
  whole into memory before parsing (no streaming loader). The document owns
  its nodes on success and `TomlFileError` owns its strings on failure. The
  parse-error path no longer retains a leaked message slot
  (`ParseState.err_msg` is borrowed; `TomlError.message` is allocated once),
  confirmed by the zero-live-slot cleanup fixture.
- **Altair-shaped loader:** added the Nirqoba-only
  `tests/integration/positive/std_toml_file_altair/` fixture and
  `examples/altair_toml_loader/` example. They load `altair.toml` from disk,
  validate required package fields and allowed keys, traverse every
  `[[target]]` and dependency entry, and report source-positioned manifest
  errors or classified file-loading errors. Manifest schema validation stays
  outside the generic TOML module; no Altair project model or repository change
  is included.

#### Compiler Module Dependency Resolution

- **Canonical identity:** `ModuleResolver` deduplicates source files by a
  canonical path key (`weakly_canonical` with an absolute lexical fallback,
  ASCII-lowercased on Windows), so different relative spellings or a repeated
  root file compile once.
- **Deterministic order and deduplicated edges:** first-discovery
  `load_order_` and deduplicated dependency edges drive deterministic
  resolution and remaining topological traversal; each module is parsed,
  checked and compiled once with symbols registered once.
- **Diagnostics:** missing transitive modules report the importer and full
  import chain; cycles keep the `cyclic module dependency detected: ...`
  prefix with the module chain; mapping conflicts (`[dependencies]` key vs
  declared module name) are checked even when the target file was already
  loaded. Existing import diagnostics and per-module import visibility are
  preserved (an importer does not inherit another module's imports).

#### Tests, Benchmarks and Validation

- **New/updated fixtures:** added positive `std_toml_file_loading`,
  `std_toml_file_altair`, `module_root_duplicate`; negative
  `module_transitive_import_not_visible`; memory-model
  `std_toml_file_cleanup`; projects `module_graph_dependencies`,
  `module_graph_missing_chain`, `module_graph_cycle_chain` and
  `module_mapping_conflict_loaded`. Existing TOML fixtures and benchmarks were
  migrated to `tomlsupport`.
- **Windows x64 validation:** build succeeded with `440` runtime parity
  checks; unit suite `880/880`; full integration and memory-model suite
  `1,403` total (`1,401` passed, `0` failed, `2` skipped: pre-existing PGO
  profile-runtime fixtures). Focused Phase 20 selection passed `9/9`;
  `examples/altair_toml_loader` compiled and ran for the default and explicit
  manifest paths, and a missing path reported `kind io` with exit code `1`.
- **Benchmarks:** added `benchmarks/phase20_tooling/`. Recorded `1.082-beta`
  snapshot on `win32` (`RelWithDebInfo`): 8,962-byte manifest with 100
  dependencies and 32 targets loaded from disk 100 times in `2,821 ms`
  (checksum `14500`); 500 missing-file rounds `18 ms` (checksum `82000`); 500
  malformed-file rounds `41 ms` (checksum `1054000`); generated 34-file,
  97-edge module graph `check` after one warm-up: 5 measured runs, median
  `52.82 ms` (`51.27`–`55.45 ms`, total `265.04 ms`), compiled run exit `0`.
  Timings are a single-machine baseline, not a portable performance contract.
- **Documentation:** updated `docs/stdlib/serialization.md`, `docs/language/imports.md`,
  `examples/altair_toml_loader/README.md`,
  `benchmarks/phase20_tooling/README.md`, `TODO.md`, `README.md` and this log.

#### Limitations

- The canonical rename removes `import toml;` because Nirqoba has no module
  re-export mechanism; external consumers must import `tomlsupport`.
- File loading is explicit-path and whole-file; there is no streaming file
  loader, search-path probing, caching or implicit current-directory lookup.
  Schema decisions (required keys, allowed keys, semantic ranges, cross-file
  checks) stay in the loader consumer.
- Typed-access compiler lifetime quirks recorded for `1.078-beta` remain
  unchanged (direct `TomlSection`/`TomlDiagnostic` returns can retain one owned
  text slot; `Result`/`TomlLookup` paths are clean).
- Only Windows x64 was built and validated for this phase; cross-platform
  compiler behavior and Linux/macOS file-loading parity were not re-run.

---

## Version 1.078-beta

### Summary of Changes (since `1.075-beta`)

Release label `1.075-beta` -> `1.078-beta`. Project Nirqoba V2 Micro-Phase 19:
mature TOML typed configuration access and diagnostics, extending the existing
`lib/std/toml.nrqba` parser and node-pool document model rather than adding a
competing parser, document type or duplicate value representation. The numeric
CMake project version (`0.431.0`) is not changed by the release-label bump.
Only the TOML standard module, fixtures, benchmark and documentation changed;
the compiler, runtime and Altair repository were not modified. Only Windows x64
was built and validated for this phase.

#### Audited Existing TOML Foundation

- **Parser and document model:** `lib/std/toml.nrqba` already had the complete
  TOML 1.0.0 recursive-descent parser, table-definition state rules, UTF-8 and
  depth checks, flat CDMM-owned node-pool `TomlDocument` with insertion-ordered
  tables, `TomlError` with 1-based line/byte-column positions, `TomlDateTime`,
  builder/mutation APIs, raw node-handle lookup and type inspectors, `as_*`
  accessors, date/time decoding and deterministic `stringify`/`try_stringify`.
- **Phase 19 approach:** existing handles, node storage and serialization are
  reused unchanged. Typed access and diagnostics are additive helpers over the
  same nodes, and the generic parser remains schema-agnostic.

#### Typed Access and Diagnostics

- **Diagnostic model:** added codes `TOML_DIAG_MISSING` (`1`), `TOML_DIAG_TYPE`
  (`2`), `TOML_DIAG_STRUCTURE` (`3`), `TOML_DIAG_UNEXPECTED` (`4`) and
  `TOML_DIAG_VALUE` (`5`); `struct TomlDiagnostic { code, path, line, column,
  expected, actual, message }`; `enum TomlLookup<T> { Found(T), Missing,
  Invalid(TomlDiagnostic) }`; and `struct TomlSection { node, path }` carrying
  the node handle plus a TOML-style key path (quoted keys preserved,
  array elements as `arr[index]`).
- **Optional and required lookups:** `optional_string`, `optional_integer`,
  `optional_float`, `optional_bool`, `optional_datetime`, `optional_array`,
  `optional_array_of_tables` and `optional_table` return `TomlLookup<T>` so an
  absent key (`Missing`) is distinct from a present value of the wrong type
  (`Invalid`). Matching `require_*` functions return
  `Result<T, TomlDiagnostic>`. Checks are strict with no coercion: integer and
  float kinds are distinct, and strings are never parsed into numbers or
  booleans. Exact `int64` values, special floats and date/time kind flags,
  nanoseconds and offsets pass through from the existing node storage.
- **Nested traversal and value checks:** `root_section`, `section`,
  `element_section` and `element_table` support nested table traversal and
  array-of-table iteration with structure diagnostics for non-tables and
  out-of-bounds indexes. `value_string`, `value_integer`, `value_float`,
  `value_bool` and `value_datetime` type-check an existing section node.
- **Schema-level primitives:** `validate_allowed_keys` walks entries in
  insertion order and reports the first unexpected key as
  `TOML_DIAG_UNEXPECTED`. `value_error` builds a `TOML_DIAG_VALUE` diagnostic
  for consumer semantic checks, and `format_diagnostic` renders
  `path:line:column: message` with expected/actual context. Schema decisions
  stay in the consumer.
- **Source positions:** the parser now records 1-based value-start positions
  for values and header positions for tables/array-of-table elements, exposed
  through `TomlDocument.set_location`, `line_of` and `column_of`. Builder nodes
  report `0:0`; missing-key diagnostics use the parent section's position.
  Malformed/deep-input parser behavior, deterministic serialization and
  ownership are preserved.

#### Altair `altair.toml` Capability Enabled

- **Nirqoba-only capability fixture:** added
  `tests/integration/positive/std_toml_altair_typed/`, a realistic
  `altair.toml` manifest consumed through the public typed API. It covers
  package metadata and version, toolchain fields, source include/exclude
  directories, two `[[target]]` entries, dependency and dev-dependency tables,
  dev/release profiles and environment tables, with strict allowed keys at
  each schema level, dynamic dependency iteration, semantic range checks, a
  typed `stringify` round trip and full manifest validation.
- **What this enables:** a separate Altair loader can now parse `altair.toml`
  once and retrieve typed required/optional values, iterate `[[target]]`
  entries, reject unexpected keys and produce `path:line:column` diagnostics
  without raw handle checks or silent coercion. Altair itself was not modified;
  its project model, dependency resolution, build graph, compiler invocation
  and diagnostic rendering remain in Altair.

#### Tests, Benchmarks and Validation

- **Fixtures:** added positive `std_toml_typed_access` (all value kinds,
  missing-vs-invalid, exact `int64` extremes, no integer/float coercion,
  date/time flags/offsets, nested sections, array-of-tables traversal, strict
  allowed keys, `value_error`, formatting, builder `0:0` locations and
  malformed/deep errors), positive `std_toml_altair_typed`, negative
  `std_toml_typed_diagnostics` (exact missing/type/structure/unexpected/value
  diagnostics with key path, line/column, expected/actual types and formatted
  text) and memory-model `std_toml_typed_cleanup` (8 parse/lookup/diagnostic
  rounds; live text count returns to zero). Existing `std_toml_api`,
  `std_toml_conformance`, `std_toml_serializer`,
  `std_toml_altair_manifest` and `std_serialization_utf8` regressions continue
  to pass.
- **Windows x64 validation:** build succeeded with `440` runtime parity checks;
  unit suite `880/880`; full integration and memory-model suite `1,394` total,
  `1,392` passed, `0` failed, `2` skipped (pre-existing PGO profile-runtime
  fixtures).
- **Benchmark:** added `benchmarks/toml_access/` with a fixed 2,508-byte
  manifest parsed once, then 500 lookup rounds (package, toolchain and 20
  dependencies), 300 nested traversal rounds (server/TLS, 12 targets, release
  profile) and 500 diagnostic rounds (wrong type, missing key, formatting),
  each with a validated checksum. Recorded `1.078-beta` snapshot on `win32`
  (`RelWithDebInfo`): lookup `26 ms` (checksum `149500`), nested `7 ms`
  (checksum `2518500`), diagnostic `3 ms` (checksum `5571500`); all phase
  correctness flags passed. Whole-millisecond timings are a single-machine
  baseline, not a portable performance contract.
- **Documentation:** updated `docs/stdlib/serialization.md`,
  `benchmarks/toml_access/README.md`, `tests/memory_model/README.md`,
  `README.md`, `TODO.md` and this log.

#### Limitations

- Typed access is schema-agnostic; there is no declarative schema,
  required-field list, default-value layer or `serde`-style derivation.
  `validate_allowed_keys` and `value_error` are consumer-invoked primitives;
  `value_error` constructs a diagnostic and does not validate a value itself.
- Type checking never coerces; callers that want conversion must perform an
  explicit semantic check.
- Diagnostic positions are value-start or table-header positions recorded by
  the parser; builder-created nodes report line `0`, column `0`, and missing-key
  diagnostics use the parent section's position.
- Compiler limitation observed while building fixtures (not changed in this
  phase): binding the direct `TomlSection` return from `root_section`/`section`
  or the direct `TomlDiagnostic` return from `value_error` can leave one owned
  text slot live per binding due to aggregate-return cleanup. `Result` and
  `TomlLookup` returns do not show this behavior; cleanup-sensitive code
  constructs the struct literal or receives it through `Result`, and the TOML
  memory fixture reports zero live text using that path.
- TOML 1.1 extensions, streaming parsing, comment/whitespace preservation on
  serialization and timezone conversion remain out of scope; see
  `docs/stdlib/serialization.md` section 5.1.
- Only Windows x64 was built and validated for this phase.

---

## Version 1.075-beta

### Summary of Changes (since `1.064-beta`)

Release label `1.064-beta` -> `1.075-beta`. Project Nirqoba V2 Micro-Phase 18:
portable process I/O and child-process control, extending the existing process
runtime and standard library rather than adding a competing abstraction. The
numeric CMake project version (`0.431.0`) is not changed by the release-label
bump. Linux/concurrency work and macOS were intentionally left untouched.

#### Process I/O and Child-Process Semantics

- **Bounded spooled output (`stdio_stream()`, mode 3):** stdout/stderr can be
  opened as a spooled pipe. The existing reader threads continue draining both
  streams concurrently so large dual output cannot deadlock, while unread bytes
  spill to a runtime-owned temporary file instead of growing memory without
  bound. `Process.read_stream_bytes(stream, max_bytes, nonblocking)` (plus
  `read_stdout_bytes`/`read_stderr_bytes`) returns a binary-safe `StreamChunk`
  with `bytes`, `eof`, `length()` and `byte_at(index)`. Blocking calls wait for
  at least one byte or EOF; non-blocking calls return an empty chunk when
  nothing is pending. `eof` is set only after the reader reached EOF and every
  buffered byte was returned. Spool storage is reclaimed as consumed bytes are
  drained and released on close/free. Mode 3 is rejected on stdin; invalid
  stream/size/pointer arguments return `87`, and reads on non-mode-3 streams
  return `6`.
- **Direct output-file redirection (mode 4):**
  `Command.set_output_file(stream, path)`, `redirect_stdout(path)` and
  `redirect_stderr(path)` send stdout/stderr directly to a file, with no bytes
  passing through the parent. The file is created or truncated when `spawn()`
  opens it before the child starts; relative paths resolve against the parent
  process's current directory. `set_stdio` on a stream clears any file redirect
  for that stream, and `run()`'s null-stdin/two-pipe override clears redirects.
  Empty paths and stdin/non-output streams return `87`; open failures are
  returned by `spawn()` as native error codes, and no process is launched on
  failure. `SpawnError` is unchanged, preserving exhaustive matches.
- **stdin, EOF and broken pipes:** stdin write/close operations use a separate
  stdin lock from status/reap/close cleanup, so from another thread
  `terminate()`, `wait()` or `exit_status()` can reap a child and close its
  stdin pipe to unblock a writer stuck on a full pipe. Writing after the child
  closed its read end reports broken pipe as `109`: on Windows,
  `ERROR_NO_DATA` and `ERROR_PIPE_NOT_CONNECTED` are normalized to
  `ERROR_BROKEN_PIPE` so the code matches the Linux/POSIX value.
- **Lifecycle and cleanup:** already-exited detection, partial-initialization
  cleanup, output-file/spool releases, repeated wait/close behavior, and Drop
  cleanup are preserved. A dropped or closed `Process` still terminates and
  reaps a running child; output-file open failure during spawn releases all
  already-created resources. Process operations remain synchronous OS work and
  are not connected to the async scheduler or cancellation tokens; there is no
  process-level cancel token (documented as a limitation).

#### Runtime ABI, Stdlib and Backend Architecture

- **Shared ABI:** `runtime/include/nirqoba/runtime/process.h` adds stdio mode 3,
  `nrq_process_command_set_output_file`,
  `nrq_process_read_stream`, and the documented mode/validation semantics.
  Existing declarations and the ABI used by the standard modules are preserved.
- **Windows backend:** `runtime/src/process_windows.cpp` implements mode-3
  spooling with a temporary file, explicit overlapped pipe I/O for incremental
  reads, output-file handles included in the explicit inherited-handle list,
  separate stdin locking, broken-pipe normalization, and cleanup on all failure
  paths.
- **Linux mirror:** `runtime/src/process_linux.cpp` mirrors the additions using
  `mkstemp` + immediate unlink + `FD_CLOEXEC` spool storage with
  `pread`/`pwrite`/`ftruncate`, and `open(O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC)`
  for output files. It was not built or validated in this Windows-only phase;
  Linux validation belongs to the separate Linux/networking workstream, and
  macOS remains unimplemented.
- **Stdlib:** `lib/std/process.nrqba` adds `stdio_stream()`, the output-file
  methods, mode-3 read methods, and a `public class StreamChunk` (`bytes`,
  `eof`, `length()`, `byte_at(index)`). Existing APIs and `run()` behavior are
  unchanged apart from `run()` clearing output-file redirects as part of its
  stdio override.
- **Altair-oriented orchestration fixture:** added Nirqoba-only
  `tests/integration/positive/std_process_altair_orchestration/`, modelling a
  compiler/build-tool workflow without modifying the Altair repository. It
  covers explicit compiler argv, `working_directory(build)`, an environment
  override, separate writer/stdout/stderr, artifact creation and content,
  warning-only exit 0, failed compilation exit 2 with stderr diagnostics via
  `run()`, missing executable classified as `SpawnError.ProgramNotFound`,
  incremental diagnostics with `stdio_stream()`, termination of a stalled
  child, and temp-directory cleanup.

#### Tests, Benchmarks and Validation

- **Unit tests:** extended `tests/unit/process_test.cpp` with mode-3 dual large
  output incremental reads, argument/mode validation, output-file redirects and
  redirect clearing, broken-pipe normalization, blocked-stdin-writer
  termination, and repeated stream-mode cleanup rounds. Unit suite ran `862`
  tests, `862` passed.
- **Integration fixtures:** added positive `std_process_io` (100 lines x
  1024 bytes per stream, binary payload checks, mixed stream modes,
  nonblocking empty read, delayed output, file redirects, spawn/validation
  failures, redirect-clearing and `run()` override, temp cleanup),
  `std_process_altair_orchestration`, and negative `std_process_errors`
  (empty executable name, invalid output-file/mode arguments, missing
  executable and invalid working-directory classification, output-file launch
  failure, non-piped stdin error 6, non-mode-3 stream read error 6, and
  invalid mode-3 read arguments error 87). Existing `std_process_run`,
  `std_process_api`, and `std_io_*` fixtures continue to pass.
- **Memory-model fixture:** added `std_process_stream_cleanup`, covering 4
  mode-3 stream rounds, 4 file-redirect rounds with size checks, 3 terminate
  rounds and 3 drop rounds; owned-string and byte-array live counts return to
  `0`, `0`. Existing `std_io_process_cleanup` continues to pass.
- **Windows x64 validation:** build succeeded with the runtime parity check
  (`435` invariant checks present in both configurations). Full integration and
  memory-model suite: `1,388` total, `1,386` passed, `0` failed, `2` skipped
  (pre-existing PGO profile-runtime fixtures). After merging the Phase 17
  (`1.071-beta`) workstream, the combined Windows x64 tree was revalidated with
  `440` runtime parity checks, `880/880` unit tests, and `1,390` total
  integration and memory-model fixtures (`1,388` passed, `0` failed, `2` PGO
  skips). Linux and macOS were not validated for this phase.
- **Benchmark:** extended `benchmarks/io_process/` with `capture-memory`,
  `stream-memory`, and `file-memory` modes (6 runs x 2 MiB per stream =
  12,582,912 bytes per stream each) and Windows peak working-set measurement in
  the runner. Recorded `1.075-beta` snapshot on `win32`: `run()` capture peak
  working set `22,618,112` bytes (`322 ms`), `stdio_stream()` peak `11,997,184`
  bytes (`382 ms`), and direct file redirect peak `11,866,112` bytes (`275 ms`);
  all correctness flags and byte counts passed. Existing startup/capture/io
  metrics were refreshed (startup `1515 ms`/40 runs, small capture
  `1476 ms`/40, large capture `429 ms`/10). Peak working-set numbers are
  single-machine observations, not portable performance contracts.
- **Documentation:** updated `docs/stdlib/io.md`, `docs/runtime/system-programming.md`,
  `benchmarks/io_process/README.md`, `README.md`, `TODO.md` and this log.

#### Limitations

- No process-to-cancellation-token integration: task cancellation does not
  interrupt a blocking child `wait()` or `read_stream_bytes()`. Use polling and
  terminate/reap from another thread where needed.
- Mode-3 bounded memory relies on a temporary-file spool: outstanding unread
  output consumes disk space until drained or closed, and spool I/O failures
  surface as native I/O errors.
- Mode 1 (`stdio_pipe`) and `run()` still accumulate full output in memory by
  design.
- `write_stdin` may block on a full pipe and has no timeout/non-blocking write
  variant; unblocking requires closing/reaping/terminating from another thread.
- Windows pipe inheritance by a grandchild can keep reader threads waiting
  after the direct child exits until the inherited handle closes.
- Only Windows x64 was built and validated for this phase. The Linux process
  mirror in `runtime/src/process_linux.cpp` is unvalidated here; macOS is
  unimplemented.
- A pre-existing compiler lifetime quirk was observed while writing fixtures:
  an owned string returned from a chained method call and used inline (for
  example `child.stdout_text().length`) can leave one live string slot;
  binding the snapshot to a local drops correctly. It was not changed in this
  phase.
---

## Version 1.071-beta

### Summary of Changes (since `1.064-beta`)

Release label `1.064-beta` -> `1.071-beta`. Project Nirqoba V2 Micro-Phase 17:
completion, integration and validation of Linux networking, TLS/HTTP and
concurrency. The numeric CMake project version (`0.431.0`) is not changed by
the release-label bump. Windows behavior and public semantics were preserved
by auditing both platform implementations before edits; no Linux-only
semantic change was made without a documented reason.

#### Networking, TLS and HTTP

- **Linux POSIX sockets and net layer:** fixed the UDP close path deadlock,
  bounded poll cancellation for TCP accept/read/write and UDP send/receive,
  mapped `POLLNVAL` to `Closed`, validated zero-length handles, rejected
  wildcard addresses that do not match the socket family, and added stdlib
  UDP family and port validation. Added six unit tests covering close
  wakeups, timeouts, validation and descriptor cleanup.
- **OpenSSL TLS and URL:** made OpenSSL initialization run once via
  `call_once`, drained and cleared the error queue, enabled
  `SSL_MODE_ENABLE_PARTIAL_WRITE` and `SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER`,
  latched clean `close_notify` EOF, added zero-length handle checks, handled
  allocation and registry failures with `ENOMEM`/`EIO` detail, capped
  `TlsStream.read` at int32, rejected invalid characters in URL relative
  references, and registered `tests/unit/tls_runtime_test.cpp` in CMake.
- **Networking test guard:** kept the existing Windows wildcard-family
  behavior and scoped the regression test to Linux.

#### Concurrency, Scheduler and Async Runtime

- **Sync, atomics, channels and lifecycle:** rejected negative timed waits
  for mutex/rwlock, fixed the cancelled channel sender commit race, validated
  atomic CAS widths and per-operation memory orders, woke waiters and caught
  allocation failures during cancel destroy, rejected double future destroy,
  and joined/freed threads when spawn registration fails. Added focused unit
  tests for each path.
- **Channel rendezvous:** an unbuffered send now drops cancelled receivers
  before checking for a live peer, stays parked when no live receiver exists,
  and never pushes into a capacity-0 buffer in the cancellation fallback.
  Covered by `CancelledRendezvousReceiverDoesNotCreateBufferSlot`.
- **Scheduler:** fixed frame drop before terminal publication and wakeup, the
  wait-any registration winner race, retention of timeout-expired tasks, and
  draining during shutdown. Added bounded scheduler stress tests.
- **Task timeout scopes:** preserved `Task::active_scope` across await and
  restored it during step execution; detached timeout timers remain armed
  during scope exit under lock protection. Covered by
  `async_timeout_child_after_await`.
- **Async sync cancellation handoff:** compiler rollback and runtime helper
  `nrq_task_rollback_handoff` release a direct awaited `mutex.lock(resource)`
  or `semaphore.acquire(resource)` when cancellation is observed after await.
  Covered by `async_sync_cancel_handoff_rollback`. This covers direct awaited
  calls with a simple cloneable `Name`/`MemberAccess` resource only.

#### Test Tooling and Benchmarks

- **Test runner:** `tests/run_tests.py` gained `--filter REGEX` and
  `--timeout SECONDS`, process-group/tree termination on timeout, stricter
  stderr matching, and robust server cleanup.
- **Stress and benchmark runners:** added `tests/stress/run_linux_stress.py`
  and `benchmarks/concurrency/`; updated `benchmarks/networking/run_benchmark.py`
  with Linux defaults and timeout handling. Benchmark runners validate
  positive arguments and required metrics, and process-tree cleanup always
  signals the process group on POSIX or uses `taskkill /T` on Windows.
- **Fixture refresh:** refreshed 11 stale negative-fixture diagnostics under
  stricter stderr matching and rewrote two negative fixtures so they reach
  the intended rejection paths.

#### Linux Validation (`1.071-beta`)

- **Environment:** Zorin OS 18.2 (Ubuntu 24.04 noble base), x86_64, kernel
  `7.0.0-44-generic`, 4 CPUs, 7.7 GiB RAM, GCC 13.3.0, OpenSSL 3.0.13,
  LLVM/MLIR 23.1.4, `RelWithDebInfo`, native Linux host.
- **Build:** `cmake --build --preset linux-dev --parallel 4` succeeded.
- **Unit suite:** `877/877` passed.
- **Integration and memory-model suite:** `1,386` total, `1,375` passed,
  `0` failed, `11` skipped. Ten skips are `win32`-target fixtures on a Linux
  host; one is `projects/win32_vulkan_3d` because no Vulkan ICD is installed.
- **Focused networking/TLS/HTTP:** `9/9` passed. Repeated async/cancellation
  integration filter: `8/8` on each of 5 runs.
- **Repeated stress (`10` fresh runs per filter, `0` failures or timeouts):**
  Scheduler `350` passes, Cancel `270`, AsyncSync `110`, Channel `160`,
  Future `80`, Thread `340`, Atomic `70`, Sync `260` (`1,640` test passes over
  `80` runs).
- **QEMU TCG status:** no QEMU harness or binary is present in this
  environment, so validation ran natively. The earlier QEMU TCG concurrency
  stall was not reproduced natively; the working stress/filter harness did
  expose and fix real scheduler and cancellation defects. No claim is made
  about QEMU TCG behavior until a reproducible QEMU harness is stored and run.

#### Windows Validation

Windows x64 build, unit, integration, memory-model and benchmark validation
could not be rerun in this environment because no Windows host or toolchain is
available. Windows code paths were audited and kept behavior-compatible, but
the last recorded Windows validation remains `1.064-beta`. Rerun the full
Windows suites before making Windows-specific pass claims for `1.071-beta`.

#### Linux Benchmarks

Measured with the repository runners over 3 runs each on the 4-CPU host above;
values are medians with observed ranges. Loopback traffic uses Python test
servers and shows substantial run-to-run variance; these are local
single-machine observations, not universal performance claims.

- **Networking:** `tcp_small_avg_us` `91.602` (`63.592` to `100.972`),
  `tcp_large_mib_s` `254.388` (`222.519` to `274.725`),
  `tcp_streamed_mib_s` `304.298` (`270.106` to `359.163`),
  `udp_mib_s` `12.306` (`8.875` to `13.671`),
  `tls_handshake_avg_us` `4425.25` (`3994.0` to `8403.75`),
  `http_avg_us` `912.49` (`712.18` to `1420.54`),
  `http_requests_per_s` `1095.902` (`703.958` to `1404.139`),
  `https_avg_us` `5424.55` (`4673.6` to `7398.75`),
  `https_requests_per_s` `184.347` (`135.158` to `213.968`),
  `download_mib_s` `187.935` (`119.129` to `208.921`),
  `upload_mib_s` `196.628` (`191.911` to `246.853`),
  `download_ws_delta_bytes` `65536` (`65536` each run),
  `upload_ws_delta_bytes` `0` (`0` to `16384`),
  `stream_mem_ws_peak_delta_bytes` `0`, `stream_mem_ws_after_delta_bytes` `0`.
- **Concurrency:** `tcp_small_avg_us` `65.08` (`51.188` to `74.662`),
  `tcp_bulk_mib_s` `291.822` (`245.068` to `325.945`),
  `tasks_per_s` `263643.554` (`161995.788` to `288766.965`),
  `task_iterations_per_s` `263643553.915` (`161995788.11` to
  `288766965.059`).

#### Remaining Limitations

- Windows x64 revalidation is outstanding for the standalone `1.071-beta`
  release label; the combined `1.075-beta` tree that includes this work was
  validated on Windows x64.
- Async sync cancellation rollback covers only direct awaited
  `mutex.lock`/`semaphore.acquire` with `Name`/`MemberAccess` resources; aliased
  named task handles and complex non-name resource expressions are not
  rolled back.
- A cancelled suspended coroutine can leave a stale entry on the awaited
  token's waiter list. The entry is reference-safe and non-leaking; optional
  cleanup remains.
- Existing networking limits remain: blocking-only APIs, no async
  cancellation, blocking DNS, HTTP/1.1 only, no revocation checks or pinning,
  no fuzzing campaign, and no macOS backend.
- Existing concurrency limits remain: no automatic destroy insertion, no
  async I/O reactor, and no macOS backend. No reproducible QEMU harness is
  stored in the repository.
- Benchmark results are three-run local loopback observations with wide
  variance; no cross-platform or long-duration performance claim is made.
---

## Version 1.064-beta

### Summary of Changes (since `1.061-beta`)

Release label `1.061-beta` -> `1.064-beta`. Project Nirqoba V2 Micro-Phase 16:
closure ownership, capture modes and environment lifetimes across frontend,
Sema, TIR lowering, runtime cleanup and compile-time diagnostics. The numeric
CMake project version (`0.431.0`) is not changed by the release-label bump.
Linux/concurrency work and macOS were intentionally left untouched.

#### Closure Capture and Ownership Semantics

- **Capture modes:** immutable plain values are stored by value; owned and
  `Drop`-bearing captures transfer into the closure environment and clear the
  enclosing slot; shared handles retain for the environment and release once;
  mutable captures use a shared `closure.alloc_cell` cell. Nested closures
  preserve the outer environment's capture provenance.
- **Exactly-once destruction:** returning, forwarding, or nesting a captured
  owned value moves it out of the environment and clears its
  `__nrq_alive_<i>` liveness word, so the environment destructor skips dead
  slots. Mutable cells carry a synthesized payload drop function. Environment
  and cell teardowns run through normal scope exit, early return, `defer`, user
  `Drop`, `propagate`, `attempt`, and the existing GC finalizer/arena cleanup
  paths without double destruction or premature release.
- **Escape enforcement:** closures capturing borrowed/`readonly T&` references,
  `manual` allocations or arena-bound storage cannot be returned, stored in
  fields/elements/cells, or passed across a call boundary. Analysis looks
  through named bindings, conditionals, casts, `readonly`/`propagate`, `match`
  arms and `attempt` resolve/fallback blocks. Local binding and invocation stay
  allowed.
- **Diagnostics:** added `NRQ3043` for non-capturable bindings (`register`,
  tracked working values) and `NRQ3044` for non-escaping captures crossing
  return/storage/assignment/call boundaries. Existing `NRQ3033` use-after-move
  and immutable-mutation diagnostics remain in force.

#### Compiler Architecture

- **Frontend/Sema:** `Ast.h` capture metadata; `SymbolTable.h` mirrors escape
  reasons and owned-capture storage state; `TypeChecker.cpp` isolates
  function-scoped state during nested closure checking while preserving outer
  capture records, preserves ownership/shared annotations in the closure body
  rewriter, adds environment liveness words for owned/shared by-value captures,
  and enforces escape checks at returns, assignments, struct initialization and
  calls.
- **TIR/Lowering:** `Builder.cpp` allocates mutable cells with payload drop
  callees, initializes and clears environment liveness words, transfers nested
  captures out of outer environments, and clears liveness on member-access
  moves. `TirToMlir.cpp` registers environment/cell destructors as GC finalizers
  or arena/pool callbacks using the existing allocation strategies, without
  adding per-field teardown duplicates.
- **Compatibility:** no public ABI or runtime signature changes, no new runtime
  reference counting, and no per-invocation ownership checks. Capture
  environments use existing CDMM/GC allocation paths.

#### Tests, Benchmark and Compatibility

- **Unit tests:** added four closure escape/return tests in
  `tests/unit/sema_test.cpp`. Unit suite ran `857` tests with `856` passing; the
  remaining `ProcessRuntimeTest.RunsExecutableCapturesOutputAndWorkingDirectory`
  failure is an existing environment-specific cwd/`pwd` test unrelated to this
  phase.
- **Integration fixtures:** added positive
  `closure_capture_return_transfer` and `closure_capture_forward_resource`;
  negative `closure_capture_match_escape`, `closure_capture_call_escape`,
  `closure_capture_struct_storage_escape` and
  `closure_capture_arena_name_escape`.
- **Memory-model fixtures:** added `closure_nested_capture_drop`,
  `closure_cell_capture_drop` and `closure_shared_capture_retain`.
- **Windows x64 validation:** full integration and memory-model suite
  `1,384` total, `1,382` passed, `0` failed, `2` skipped (pre-existing PGO
  profile-runtime fixtures); build succeeded with the runtime parity check
  (`435` invariant checks present in both configurations). Linux and macOS were
  not validated for this phase.
- **Benchmark:** added `benchmarks/closure/` with three immutable value
  captures and one mutable cell capture invoked four times per iteration over
  200,000 iterations (800,000 invocations), against a direct hand-written
  baseline with a matching deterministic checksum `31,962`. Recorded
  `1.064-beta` medians over 7 runs on `Windows-11-10.0.26300-SP0` at `-O2`:
  compile `180.578 ms` vs `155.037 ms` (`+25.541 ms`, `1.1647x`), executable
  size `207,872` vs `122,368` bytes (`1.6987x`), runtime `4,600,602` vs
  `2,754,901` cycles (`5.7508` vs `3.4436` cycles per invocation). No universal
  closure cost or speedup is claimed.
- **Documentation:** added `docs/language/closure.md`; updated `README.md`, `TODO.md`
  and this log.

#### Limitations

- Escape checking is conservative; closures with borrowed/manual/arena-bound
  captures are rejected at every escaping boundary even when a later call could
  be proven bounded.
- `register` and tracked working values remain non-capturable, and immutable
  `let` captures remain non-mutable.
- Mutable capture cells are not a cross-thread synchronization mechanism;
  concurrency behavior was outside this phase.
- GC-managed environment/cell destruction follows existing finalizer timing;
  deterministic scope-exit destruction applies to existing CDMM paths.
- Only Windows x64 was validated; Linux and macOS closure-lifetime validation
  is not claimed.

---

## Version 1.061-beta

### Summary of Changes (since `1.051-beta`)

Release label `1.051-beta` -> `1.061-beta`. Project Nirqoba Linux
compatibility: the `linux-variant` work was merged into `main` while preserving
newer `main` features and tests. The numeric CMake project version (`0.431.0`)
is not changed by the release-label bump.

#### Compiler, ABI and Driver

- **Build configuration** - aligned RTTI handling with the Windows build and kept the independent `linux_installer/` checkout ignored by the parent repository.
- **Linux driver linking** - added compiler include/library mapping and moved Linux system libraries (`-pthread -ldl -lm -lssl -lcrypto`) after runtime and user inputs so `--as-needed` links resolve; mapped both `vulkan-1` and `vulkan-1.lib`, and filtered `secur32` on non-Windows hosts.
- **SysV x86_64 aggregate lowering** - `@repr(C)` eightbyte arguments now handle array fields and `f16` as SSE, load partial eightbytes at their exact byte width with zero extension, and leave aggregates over 16 bytes or in the MEMORY class to the generic by-value path instead of passing a pointer.
- **Await cancellation** - `nrq_task_suspend_on` returns `0` on a cancelled task so generated code reaches the post-suspend cancellation guard and releases owned await temporaries.

#### Runtime

- **Portable POSIX/Linux backends** - restored and kept Linux implementations for I/O, files, filesystem, glob, environment, processes, allocator, mapping, networking/TLS and runtime shutdown. File removal and stats trim trailing separators before `lstat`/`unlink`/`rmdir` so paths such as `link/` do not follow or remove the wrong entry.
- **GC span alignment** - Linux GC span starts now use the shared 8-byte `NRQ_GC_INLINE_SPAN_ALIGNMENT` grid instead of `alignof(std::max_align_t)`; metadata descriptions and the stale declaration that broke `-Werror` were corrected.
- **Scheduler shutdown** - waiting scheduler shutdown now continues draining tasks that yield during shutdown until they finish, while process-exit shutdown still drops detached work; fixed the shutdown active-task race and made scheduler test cleanup cancel timers and child tasks before releasing them.

#### Tests, CI and Installer Metadata

- **Unit and integration tests** - enabled portable unit tests on Linux (`allocator`, `mapping`, `file`, `io`, `env`, `fs_stream`, `fs_system`, `glob`, `process`, `runtime_shutdown`) while keeping `socket_test.cpp` Windows-only and retaining newer `main` tests; restored UTF-8 temp-path conversion and unique temp names in allocator/mapping tests, removed a stray `#endif` in `runtime_args_test.cpp`, and added Linux branches to platform tests.
- **CI** - combined Linux test dependencies, added `libssl-dev` to compiler quality, captured stdout and stderr for Linux configure/build logs, and added failure summaries.
- **Validation (Linux x86_64)** - `845/845` unit tests passed (including repeated scheduler shutdown/cancellation stress runs); `1,343/1,356` integration and memory-model fixtures passed, `0` failed, `13` skipped (Windows-only fixtures, no Vulkan ICD, and missing PGO profile runtime). Windows validation is carried forward from `1.051-beta`; this release's suite was run on Linux.
- **Installer metadata** - synchronized the independent Linux installer repository metadata and README package example to `1.061-beta`. Its GUI was not exercised during this validation.

#### Limitations

- Linux validation covers x86_64 only; Windows-only, graphics/ICD-dependent and PGO compiler-rt fixtures remain skipped on this host.
- The Linux installer remains a separate repository; its latest packaging and UI changes still require live installer validation.
- Handwritten raw C step functions that call `nrq_task_suspend_on` directly should check cancellation after the call before continuing.

---

## Version 1.055-beta

### Summary of Changes (since `1.051-beta`)

Release label `1.051-beta` -> `1.055-beta`. Project Nirqoba V2 Micro-Phase 14:
explicit error propagation. The numeric CMake project version (`0.431.0`) is
not changed by the release-label bump.

#### Keyword and Semantics

- **Chosen keyword:** `propagate` is a reserved keyword (`TokenKind::KwPropagate`) and a prefix unary expression (`propagate <operand>`). It was selected over `bubble`, `raise`, `try`, `pass`, `yield`, `unwrap` and verbose spellings because it states the typed early-return action without exception or panic connotation. The design record is `docs/language/propagation.md`.
- **Result propagation:** `propagate expr` accepts a `Result<T, E>` from a call or binding. `Ok(payload)` yields `T`; `Err(error)` runs every live `defer`, automatic cleanup, user `Drop`, owned allocation release and CDMM region exit in LIFO order, then returns `Err` from the enclosing `Result`-returning function. A consumed binding's automatic cleanup is cancelled.
- **Option propagation:** an `Option<T>` operand yields its `Some` payload and returns `Option.None` from an `Option`-returning function through the same full cleanup path. Cross-channel Result/Option propagation is rejected.
- **Error conversion:** when the enclosing function's Result error type differs from the operand's, `propagate` selects the unique non-generic `impl Into<Target> for Source` with `function into()` returning `Target`. A missing conversion produces a focused diagnostic naming the required impl; two or more matching impls are diagnosed as ambiguous.
- **Scopes and boundaries:** propagation always targets the enclosing function, including from nested blocks, loops, `match` arms and `attempt` groups. Inside an `attempt`, it leaves the function rather than resolving the attempt handler.
- **Diagnostics:** clear errors cover non-Result/Option operands, wrong Result/Option return channels, missing and ambiguous conversions, non-call/non-binding operands, and use inside `comptime` functions. Generic functions clone and check `PropagateExpr` per instance.

#### Compiler Architecture

- **Frontend:** `Token.h`/`Token.cpp` reserve `KwPropagate`; `Parser.cpp` parses prefix propagation in `parse_unary`, rewrites operands in async/capture passes, and `AstPrinter.cpp` prints `propagate <operand>`; `Ast.h` adds `PropagateExpr` with an optional resolved conversion symbol.
- **Sema:** `TypeChecker.cpp` adds `check_propagate` and `find_propagate_conversion`; `Type.h`/`Type.cpp` add `is_option()` and `option_value_type()`; propagation marks the binding consumed, validates return channel and conversion, and rejects compile-time use. `GenericInstantiation.cpp` clones `PropagateExpr` with its conversion symbol; `Comptime.cpp` reports a focused compile-time diagnostic.
- **TIR:** `TirBuilder::lower_propagate` reads the variant tag, branches to success/failure, emits `emit_deferred_from(0, function)` on failure, projects the failure payload or absence, spills an error payload for an `Into` conversion call when needed, constructs `Err`/`None`, returns, and projects the success payload on the other edge.

#### Compatibility

Postfix `?` is unchanged: Result-only, call/binding-only, exact-error-type-only, with its existing cleanup and diagnostics. Existing `?` fixtures and parser expectations remain intact, and new regression fixtures prove `?` still rejects differing error types and `Option`. Migration guidance lives in `docs/language/propagation.md`: `call()?` may be written `propagate call()`; error conversion requires an explicit `Into<Target>` impl; `Option` propagation requires `propagate` in an `Option`-returning function.

#### Ownership, Lifetime and CDMM Compatibility

Failure lowering uses the same `emit_deferred_from(0, function)` path as `return`, so all lexical scopes, automatic cleanups, user destructors, owned arrays, owned text and CDMM region exits run before the early return. Tests verify defer LIFO order, destructor output, `file.text_live_count()` and `memory.array_live_count()` returning to zero on both success and failure paths, and rejection of reuse of a propagated binding. Linux/concurrency work and macOS were not modified.

#### Tests and Documentation

- **Unit tests:** added parser coverage for prefix precedence, binding/call operands and the preserved postfix `?` AST shape, plus a reserved-keyword rejection test. Unit suite: `853/853` passed.
- **Integration and memory-model fixtures:** added 7 positive fixtures (`propagate_result_runtime`, `propagate_option_runtime`, `propagate_error_conversion`, `propagate_cleanup_ownership`, `propagate_generic`, `propagate_attempt_boundary`, `propagate_mixed_error_apis`), 9 negative fixtures (non-Result operand, wrong Result return, wrong Option return, missing conversion, ambiguous conversion, non-call/binding operand, `comptime` use, and two `?` regression cases), and 3 memory-model fixtures (`propagate_result_cleanup`, `propagate_option_cleanup`, `propagate_consumed_binding`). Full Windows integration and memory-model suite: `1,375` total, `1,373` passed, `0` failed, `2` skipped (pre-existing PGO toolchain fixtures).
- **Documentation:** added `docs/language/propagation.md` with keyword evaluation, grammar, semantic rules, diagnostics, cleanup guarantees and `?` migration guidance; updated `docs/SYNTAX_GUIDELINES.md`, `docs/CODING_AGENTS.md`, `docs/reference/LANGUAGE_BASELINE.md`, `lib/std/result.nrqba`, `TODO.md`, `README.md` and this log.

#### Limitations

- `propagate` is a reserved keyword; programs using it as an identifier must rename it.
- Operand must be a call or binding, and a propagated binding is consumed.
- Error conversion requires a unique non-generic `impl Into<Target> for Source` with a zero-argument `into()`; generic conversion impl templates and implicit conversions are not supported.
- Result and Option propagation do not cross channels.
- `propagate` is run-time only and is rejected in `comptime` functions and constant initializers.
- `propagate` inside `attempt` targets the function; local recovery still uses `attempt`/`fallback`/`resolve`.
- Only Windows x64 was validated; Linux, concurrency and macOS were not validated for this phase.

---

## Version 1.051-beta

### Summary of Changes (since `1.047-beta`)

Release label `1.047-beta` -> `1.051-beta`. Project Nirqoba V2 Micro-Phase 14:
advanced pattern matching integrated with generics, enums, ADTs,
destructuring and compile-time evaluation. The numeric CMake project version
(`0.431.0`) is not changed by the release-label bump.

#### Pattern Language and Semantics

- **Match statements** - added `match subject { pattern [if guard] => { ... } ... }`. Statement arms are block bodies with their own scope and cleanup path, produce no value, never fall through, and require exhaustiveness. Mixing block arms and expression arms is a parse error. A `match` expression used as a statement remains supported through the expression-statement form, and void-typed `match` expressions lower without a result slot.
- **Range and exhaustiveness analysis** - ordered scalar coverage now uses interval usefulness for integer and char patterns. Earlier literals and ranges split the query range at their interval boundaries, so a later literal or interval covered by prior arms is reported as unreachable (`0..=10` followed by `5` or `5..=7`, and `'a'..='z'` followed by `'m'`). Non-overlapping inclusive, exclusive and open-ended ranges plus adjacent ranges remain accepted; open-domain matches still require a wildcard, binding or covering range set.
- **Reference-aware patterns** - readonly references (`readonly T&`) can be matched directly in `match`, `match` statements, `switch`, `is` and destructuring. Sema unwraps the reference to its pointee type, marks pattern bindings borrowed and non-owning, and clears their cleanups; TIR loads the referent through a zero-offset GEP plus Load. The source stays usable, later mutations are visible through the reference, and matched bindings never drop the referent. Readonly references support trackable plain values plus ADTs whose payloads are trackable plain values.
- **Generic and cross-module integration** - generic struct patterns (`Box<int> { value }`, `Duo<int, int> { first, second }`), generic enum patterns (`Option<T>.Some(x)`) and generic functions using `match` reuse monomorphization and pattern cloning. Qualified patterns (`shapes.Point`, `shapes.Maybe<int>.Just(v)`) resolve public declarations across modules; naming a private struct field in another module's pattern is rejected with `cannot access private field ... from outside module`.
- **Compile-time pattern matching** - comptime functions and constant initializers evaluate `match` expressions, `match` statements, `switch` statements, destructuring declarations and `is` tests over folded values. Literal, wildcard, binding, guard, inclusive/exclusive range, OR, nested struct/tuple/array/enum/ADT and generic comptime patterns use the same boundary, cycle and recursion limits as other compile-time evaluation.
- **Diagnostics** - focused diagnostics cover non-exhaustive match statements, mixed arm forms, non-bool statement guards, interval-covered unreachable arms, duplicate struct-pattern fields and cross-module private fields.

#### Compiler Architecture

- **Frontend** - `MatchStmt` and `MatchStmtArm` AST nodes (`compiler/include/nirqoba/Frontend/Ast.h`), parser support and rewrite helpers (`Parser.cpp`/`Parser.h`), and AST printing (`AstPrinter.cpp`). Generic instantiation clones match statements and their block bodies.
- **Sema** - `check_match_statement` checks scoped block arms, guards, exhaustiveness and fallthrough; interval coverage helpers (`coverage_ordered_scalar_column`, `coverage_pattern_interval`, `coverage_interval_useful`) extend usefulness; `PatternCheckContext::borrow_bindings` drives borrowed reference bindings; struct pattern checking enforces cross-module field visibility.
- **TIR** - `lower_match_statement` emits scoped test/body branches with label and cleanup handling; `load_pattern_subject` loads readonly reference subjects; pattern binding cleanup registration is skipped for reference subjects while preserving user-`Drop` cleanup for named payloads; void `match` expressions skip result allocation.
- **Compile-time evaluator** - `compiler/lib/Sema/Comptime.cpp` adds a pattern matcher over `FoldedConstant` (`match_pattern`, `bind_pattern_value`, `literal_matches`, `read_range_endpoint`, `resolve_enum_pattern_value`, `eval_is_test`) and statement/expression evaluation for match, switch, destructuring and `is`, including early-folding fallbacks for unresolved pattern metadata.

#### Ownership, Lifetime and CDMM Compatibility

Reference pattern subjects borrow without consuming, release or dropping the source; consuming match/switch paths keep existing HMMM/CDMM payload ownership and user-`Drop` cleanup behavior. Match statement block arms run cleanups on normal exit and on `break`/`continue`/`return`. Linux and concurrency work was not modified; no macOS implementation was added.

#### Tests, Benchmark and Documentation

- **Unit tests** - updated the compile-time boundary test to cover supported match evaluation and added focused Sema/TIR tests for match statements, interval range unreachable diagnostics, readonly reference patterns and reference-subject TIR lowering. Unit suite: `851/851` passed.
- **Integration and memory-model fixtures** - added 6 positive fixtures (`patterns_match_statement`, `patterns_comptime_eval`, `patterns_generic_types`, `patterns_reference_aware`, `patterns_exhaustive_ranges`, `patterns_cross_module`), 8 negative diagnostic fixtures (non-exhaustive/mixed-arm/non-bool-guard match statements, interval and char range unreachable arms, cross-module private struct field, duplicate struct-pattern field), and 2 memory-model fixtures (`match_statement_lifecycle`, `pattern_reference_lifecycle`). Full Windows integration and memory-model suite: `1,356` total, `1,354` passed, `0` failed, `2` skipped (pre-existing PGO toolchain fixtures).
- **Benchmark** - extended `benchmarks/patterns/` with a statement-form `match` workload and refreshed `results.json` and `README.md`. Recorded `1.051-beta` medians over 7 runs: dense switch `0.3836` cycles/iteration, range/OR/guard match `1.9798`, nested variant `0.3872`, struct destructuring `0.2290`, aggregate match `0.2326`, match statement `1.9738`; checksum `226030734375`. No universal speedup is claimed.
- **Documentation** - updated `docs/language/patterns.md` with match statements, reference patterns, interval coverage, compile-time matching, cross-module visibility, architecture and fixture/benchmark lists; updated `docs/language/comptime.md` and `docs/SYNTAX_GUIDELINES.md` for supported compile-time statements and match-statement syntax; updated `TODO.md`, `README.md` and this log.

#### Limitations

- Match statement arms are block-only; `match` on open integer/char domains still requires a final wildcard or covering range set; ranges remain integer/char constants only.
- `is` remains ADT-subject-only with a variant/literal/binding top-level pattern; standalone struct, tuple, array and OR patterns are available in `switch`, `match` and destructuring.
- Readonly reference patterns require trackable plain value types; references to resource-owning values such as `string_owned`, dynamic arrays and owning aggregates are rejected. Bindings from references are non-owning and register no cleanup.
- Destructuring remains irrefutable and non-consuming, and `@` cannot bind a whole resource-owning aggregate alongside its fields.
- Compile-time matching is limited to compile-time-supported scalar, static-string and aggregate value types; owned resources and other runtime-only values cannot cross the boundary.
- Pattern lowering remains structural with no dedicated jump-table strategy; only Windows x64 was validated for this phase, and no Linux, concurrency or macOS validation is claimed.

---

## Version 1.047-beta

### Summary of Changes (since `1.039-beta`)

Release label `1.039-beta` -> `1.047-beta`. Project Nirqoba V2 Micro-Phase 13:
mature, type-safe generic programming across the language, compiler,
compile-time evaluator, tests, benchmarks and documentation. The numeric CMake
project version (`0.431.0`) is not changed by the release-label bump.

#### Generic Language and Semantic Analysis

- **Unified generic declarations** - type parameters now work consistently on functions, structs, enums, classes, interfaces, `impl` blocks, methods and type aliases, including multiple parameters, nested/recursive generic types, references, arrays, aggregates and ownership qualifiers. Generic type aliases (`type Name<T, ...> = Target;`) are transparent, expand through aliases-of-aliases and module qualification, and diagnose arity, missing arguments, private access and cycles.
- **Constraints and bounds** - `where T: A + B` compound bounds and aggregate/method/impl `where` clauses are parsed and checked before layout/body instantiation. Unknown traits, duplicate bounds, non-parameter bound names and unsatisfied bounds report focused diagnostics; conditional generic impls are instantiated only when their concrete arguments satisfy their own bounds.
- **Generic impls and interfaces** - generic `impl` blocks may implement generic interface templates (`impl<T> Into<T> for Box<T>`), target concrete or generic enums, coexist with generic struct `Drop` impls, and use deterministic sorted interface-name/source-line instantiation order with duplicate concrete impls diagnosed once. Dynamic interface coercion supports ADT/enum targets through the existing interface/vtable path.
- **Generic methods and associated functions** - methods and static methods declare their own type parameters in addition to owner arguments, support explicit/inferred method arguments, ownership transfer of method arguments and bounds, and reject async generic methods, value-parameter methods and owner-parameter shadowing.
- **Call-site inference** - omitted type arguments are deduced by unifying each argument once against nested patterns (including generic structs, fixed arrays, references and readonly borrows) and optionally against the expected result type when a parameter appears only in the return. Inference conflicts, shape mismatches and unresolved parameters keep focused diagnostics.
- **Deterministic overload resolution** - same-named runtime generic function templates form overload sets filtered by generic arity/kind and argument shape, then ranked by `where` bound count; equal top specificity is ambiguous, alpha-equivalent duplicates are rejected, generic comptime templates cannot be overloaded, and generic/ordinary names cannot collide. Public overloads export together and selective imports copy all public overloads while excluding private ones.
- **Impl method selection** - expected destination return type selects among matching impl methods before the plain method table; impls are sorted by interface name, and multiple matches with the same return type are reported as ambiguity with sorted impl names.

#### Monomorphization, Compile-Time and Codegen

- **Compile-time value parameters** - free generic functions accept interleaved `<T, const N: int>` parameters where `const N` is a non-negative compile-time integer usable in fixed-array lengths (`T[N]`, `int[N]`). Symbolic lengths substitute during monomorphization; negative/non-constant values, omitted value arguments, duplicate/shadowed parameters and unresolved/mismatched lengths are diagnosed.
- **Generic comptime templates** - `ComptimeEvaluator::generic_call_cache_` evaluates generic `comptime` templates per concrete type/value argument set (cache bounded at 1,024), validates explicit or inferred type arguments and bounds, handles module-qualified calls, rejects runtime generic calls at compile time and preserves `is_comptime_` through cloning. Generic comptime methods and overloaded generic comptime templates remain unsupported and diagnosed.
- **Monomorphization and safety** - type and value substitutions propagate through declarations, signatures, bodies, patterns and TIR lowering; identical argument sets reuse cached instances/symbols; bounded instantiation guards report unbounded polymorphic recursion instead of exhausting the compiler; deterministic specialization avoids unnecessary duplicate generated functions and adds no hidden runtime dispatch or allocation for ordinary generic calls.
- **Cross-module fixes** - module-qualified generic calls keep explicit type arguments when a parameter shadows the imported module name (`list.list_grow<T>(list)` inside `list_push<T>`); generic enum/struct patterns match bare and qualified names across modules; private generic structs/enums and aliases are rejected through visibility checks.

#### Ownership, Lifetime and CDMM Compatibility

- Generic code is checked after concrete substitution, so moves, borrows, `Drop`, HMMM/CDMM field walks, `drop.in_place<T>`, managed references, owned text and destructor order behave as concrete code. Added memory-model fixtures confirm reverse generic struct drop order, single cleanup of generic owned text fields and managed generic array allocation/GC cleanup. Existing Linux/concurrency work was not modified.

#### Tests, Benchmark and Documentation

- **Unit tests** - added 10 Sema/evaluator tests in `tests/unit/sema_test.cpp` and `tests/unit/comptime_test.cpp` covering qualifier-preserving substitution, generic type aliases, compound/aggregate bounds, generic impl interface templates and enum targets, call-site inference, generic methods, value parameters and symbolic array lengths, overloads and generic comptime templates. Unit suite: `846/846` passed.
- **Integration and memory-model fixtures** - added 26 positive fixtures (inference, ownership, methods, bounds, aliases, conditional impls, generic/comptime modules, overloads, selective imports, same-name modules, readonly, cross-module nested/ownership/shadowing) and 56 negative diagnostic fixtures (bounds, arity/kind, value parameters, inference, aliases, methods, overloads, impls, compile-time boundaries, polymorphic recursion, private cross-module types). Added `generic_drop_order`, `generic_owned_text_cleanup` and `generic_managed_allocation` memory-model fixtures. Full Windows integration and memory-model suite: `1,340` total, `1,338` passed, `0` failed, `2` skipped (pre-existing PGO toolchain fixtures).
- **Benchmark** - added `benchmarks/generics/` with a deterministic 16-record-type generic workload (generic struct, bound-generic functions and overload set), a concrete hand-written baseline, alternating compile-time runner and README. Recorded `1.047-beta` medians: generic-heavy compile `247.037 ms` vs baseline `213.338 ms` (`+33.699 ms`, `1.1580x`), executable size `122,880` bytes both (`1.0x`), runtime `7,789,403` vs `7,816,782` cycles over 200,000 iterations (`16` instantiations), deterministic checksum `93822` matching baseline. No universal speedup or fixed compile overhead is claimed.
- **Documentation** - added `docs/language/generics.md` covering syntax, inference, overloads/impl selection, value parameters, generic comptime templates, ownership, cross-module behavior, diagnostics, tests, benchmark and limitations; updated `docs/SYNTAX_GUIDELINES.md`, `docs/language/comptime.md`, `TODO.md`, `README.md`, `benchmarks/generics/README.md` and this log.

#### Limitations

- Overload ranking is bound-count based; equal constraint counts are ambiguous rather than partially ordered by bound specificity.
- Generic `comptime` templates cannot be overloaded, and generic functions cannot share names with ordinary functions in the same scope.
- Impl selection uses expected return type and sorted interface name; no explicit disambiguation syntax exists for two matching impls.
- Compile-time value parameters are limited to generic free functions (not methods, aggregates, interfaces or aliases); runtime value-generic calls must spell every generic argument and value-generic runtime recursion is monomorphized eagerly.
- Generic methods cannot be `async`, cannot declare value parameters and cannot shadow owner type parameters; generic `comptime` methods are unsupported.
- Only Windows x64 was validated for this phase; Linux and macOS generic-programming validation is not claimed.

---

## Version 1.039-beta

### Summary of Changes (since `1.035-beta`)

Release label `1.035-beta` -> `1.039-beta`. Project Nirqoba V2 Micro-Phase 12:
compile-time programming and evaluation. The numeric CMake project version
(`0.431.0`) is not changed by the release-label bump.

#### Compile-Time Language and Evaluation

- **Comptime functions** - added contextual `comptime <type> function ...` declarations (`FunctionDecl::is_comptime_`, preserved through generic cloning). Compile-time functions execute over the checked AST during compilation, may call other `comptime` functions and compile-time-only builtins, and are never lowered to runtime functions or call targets.
- **Lazy constants and folding** - module constants are registered after type/declaration setup and evaluated lazily on demand with direct/mutual cycle detection, supporting forward references and cross-module constants and functions. `FoldedConstant` now carries `Array`, `Tuple`, `Struct`, and `EnumVariant` kinds with element values, type name, variant name and tag, alongside scalar and static-string constants.
- **Supported computation** - compile-time blocks, local declarations, assignment/compound assignment, `if`/`else`, `while`, C-style `for`, `for ... in`, `break`, `continue`, `return`, direct calls, aggregate/struct/tuple/array constructors, enum/ADT variants, indexing/member access, unary/binary/conditional operators, structural equality, string/chars and scalar casts, and folded fixed-array/string `.length`.
- **Static assertions** - module-level `static_assert(cond)` / `static_assert(cond, "literal")` declarations collected in `Program::static_asserts()` and evaluated after declaration registration, plus statement-level `static_assert` builtin calls. Passing assertions emit no runtime work; failures report the supplied message.
- **Type introspection** - added `sizeof`, `alignof`, `type_name`, `is_integer_type`, `is_unsigned_type`, `is_float_type`, `is_bool_type`, `is_pointer_type`, `is_array_type`, `is_struct_type`, and `is_enum_type` builtins. Type arguments are resolved recursively; unknown/undeclared types and unmeasurable `sizeof`/`alignof` types such as `void` or `array_view<T>` are rejected with focused diagnostics.

#### Limits, Determinism, Ownership and Lowering

- **Deterministic bounded evaluator** - `compiler/lib/Sema/Comptime.cpp` implements a deterministic interpreter with no host I/O, clock, randomness, environment, process, filesystem or network access. Limits are 100,000 expressions, 200,000 steps, call depth 64 and 1,024 aggregate elements; bounds checks, division/modulo by zero, missing returns, unsupported expressions and invalid casts report diagnostics instead of hanging or silently skipping.
- **Strict boundary separation** - runtime code cannot call `comptime` functions; compile-time code cannot call runtime functions; module `const` initializers must be compile-time expressions. Folded constants materialize only at use sites in TIR (`ConstantInt`/`ConstantString`, `ArrayAlloca` + stores, aggregate construction, ADT construction), while `static_assert` and introspection produce no runtime calls.
- **Frame stability** - evaluator call scopes are stored in a `std::deque` so a caller's local constant pointer (resolved as an assignment target before evaluating the right-hand side) remains valid when nested `comptime` calls push frames; this fixes intermittent crashes/corruption during aggregate element assignment.
- **Ownership compatibility** - folded compile-time values create no runtime ownership obligations or allocations. HMMM/CDMM ownership, borrow checking, `Drop`, arenas/pools/manual/GC behavior and runtime ownership checks are preserved; runtime-owned strings coexist with folded constants, and `string_owned` is rejected as a compile-time constant type. Linux and concurrency work was not modified.

#### Tests, Benchmark and Documentation

- **Unit tests** - added 16 Sema/evaluator tests in `tests/unit/comptime_test.cpp` and 4 TIR lowering tests in `tests/unit/comptime_tir_test.cpp` covering parsing, folded function/aggregate/enum/string/cast results, introspection, passing/failing assertions, boundary violations, cycles, invalid expressions, recursion/expression limits, oversized aggregates, unknown/unmeasurable types, deterministic repeated folding, nested-call frame stability, forward references, disabled lowering of comptime functions, folded aggregate materialization, assertion/introspection disappearance and folded string constants. Unit suite: `836/836` passed.
- **Integration and memory-model tests** - added 9 positive fixtures (`comptime_functions_control_flow`, `comptime_const_aggregates`, `comptime_const_transformations`, `comptime_constants_forward_refs`, `comptime_strings_and_casts`, `comptime_static_asserts`, `comptime_type_introspection`, `comptime_determinism`, `comptime_cross_module`), 24 negative diagnostic fixtures, and memory-model fixtures `comptime_folded_payload_and_owned_text` and `comptime_const_string_owned`. Full Windows integration and memory-model suite: `1,253` total, `1,251` passed, `0` failed, `2` skipped (pre-existing PGO toolchain fixtures).
- **Benchmark** - added `benchmarks/comptime/` with a comptime-heavy table-generation/sorting/reversal/summary workload, an equivalent hard-coded baseline, compile-time measurement runner and README. Recorded `1.039-beta` medians: comptime-heavy compile `222.420 ms` vs ordinary baseline `205.746 ms` (`+16.674 ms`, `1.0810x`), folded table lookup `32,917,795` cycles over 500,000 iterations (`65.8356` cycles/iteration), deterministic checksum `668786` matching the baseline. No universal speedup or fixed compile overhead is claimed.
- **Documentation** - added `docs/language/comptime.md` with syntax, semantics, introspection, limits, ownership rules, lowering, diagnostics, fixtures, benchmark and limitations; expanded `docs/SYNTAX_GUIDELINES.md` with contextual keywords, a compile-time programming section and EBNF updates; recorded limitations in `TODO.md`; refreshed `README.md` and this log.
- **Limitations** - no `match`, `switch`, `goto`, `defer`, `async`, `attempt`, method/indirect calls or generic `comptime` functions in compile-time evaluation; Sema string concatenation yields `string_owned` so comptime functions cannot assign/return concatenated strings as static `string`; statement-level `static_assert` cannot inspect runtime locals; runtime aggregate equality remains rejected by MLIR lowering; fixed-array fields have no runtime `.length` and runtime `.length` on folded string constants is not folded in TIR; infinite loops normally hit the expression limit before the step limit; Windows x64 was the only platform validated for this phase.

---

## Version 1.035-beta

### Summary of Changes (since `1.032-beta`)

Release label `1.032-beta` -> `1.035-beta`. Project Nirqoba V2 Micro-Phase 11:
recursive pattern matching and destructuring. The numeric CMake project
version (`0.431.0`) is not changed by the release-label bump.

#### Pattern Language and Semantics

- **Unified recursive pattern AST** - one `Pattern` representation (`Wildcard`, `Binding`, `Literal`, `Range`, `Variant`, `Struct`, `Tuple`, `Array`, `Or`, `Rest`) is shared by the parser, Sema, generic instantiation cloning, AST printing, async/closure rewrites, and TIR lowering, replacing earlier tag-specific pattern paths with a canonical foundation.
- **Pattern forms** - wildcard `_`; binding `name`, typed `Type name`, and at-binding `name @ pattern`; signed integer, float, char, string, bool, constant, and enum-label literals; inclusive and exclusive integer/char ranges with constant bounds; OR alternatives requiring identical binding names/types; qualified and inferred variant patterns with recursive payloads; struct patterns with shorthand, explicit fields, and `..`; tuple patterns with grouping; fixed-array patterns with one `..` rest at any position, mapped from the left and right; and `case Pattern if guard:` / `Pattern if guard =>` guards.
- **`is` tests** - `is` accepts a full pattern syntactically on ADT subjects, with top-level variant/literal/binding patterns and nested variant payloads. Numeric and other non-ADT subjects are rejected with a focused diagnostic; null comparisons remain ordinary binary expressions.
- **Exhaustiveness and diagnostics** - closed-type `switch`/`match` coverage accounts for concrete generic enum names, bools, and guarded arms that cannot establish coverage. Sema reports missing variants, duplicate cases/arms/bindings, unreachable arms and wildcard tails, OR binding mismatches, empty/mixed/non-integer/float ranges, non-bool guards, rest misuse, unknown/duplicate/missing struct fields, numeric `is` subjects, refutable destructuring, resource/array-view destructuring restrictions, and resource-owning `@` bindings.

#### Ownership, Lowering and Compatibility

- **Ownership-aware matching** - consuming `match`/`switch` arms move owned payloads into bindings and register deterministic cleanups (including user `Drop` and nested destructors); guarded arms test with borrowed materialization and commit ownership only on success; wildcard or unbound payloads in selected arms are released through the shared cleanup path. `if ... is` bindings are borrowed and never move or drop the subject. Destructuring declarations are irrefutable and non-consuming, rejecting resource-bearing aggregates, owned element types, and borrowed array views.
- **TIR lowering** - shared `Builder.cpp` helpers emit ordered branch tests and projections, share one binding slot across OR alternatives, precompute subject tags where applicable, avoid materializing logical-and/or chains for ranges/OR/guards, and reuse legacy tag-only paths where no pattern is present. TIR remains verifiable with existing ownership, lifetime, and HMMM/CDMM behavior preserved; Linux and concurrency work was not modified.
- **Tests** - added 8 Sema unit tests and 7 TIR lowering unit tests (nested variant tags/projections, branch chains, shared OR slots, guarded fallthrough, `if ... is`, struct/tuple/array lowering, destructuring slot uniqueness). Unit suite: `816/816` passed. Full Windows integration and memory-model suite: `1,218` total, `1,216` passed, `0` failed, `2` skipped (pre-existing PGO toolchain fixtures). Added 5 positive fixtures (`patterns_nested_destructuring`, `patterns_switch_ranges_or_literals`, `patterns_guards_and_order`, `patterns_nested_variants`, `patterns_match_struct_tuple_array`), 26 negative diagnostic fixtures, and memory-model fixture `pattern_owned_payload_drop` covering owned payload drops, wildcard release, guarded fallthrough, and borrowed nested `is` live-text accounting.
- **Benchmark** - added `benchmarks/patterns/` with deterministic workload, runner, baseline results, and README. Recorded `1.035-beta` medians: dense switch `0.5440` cycles/iteration, range/OR/guard match `3.0048`, nested variant match `0.5567`, struct destructuring `0.3416`, struct/tuple aggregate match `0.3414`; checksum `226021625000`. No universal speedup is claimed.
- **Documentation** - added `docs/language/patterns.md` with syntax, semantics, ownership/lifetime rules, lowering, diagnostics, fixtures, benchmark, and limitations; expanded `docs/SYNTAX_GUIDELINES.md`; updated `TODO.md`, `README.md`, and this log.
- **Limitations** - range bounds are integer/char constants only; `is` is restricted to ADT subjects and top-level variant/literal/binding patterns; destructuring is non-consuming and rejects resource/owned/array-view subjects; `@` cannot bind a whole resource-owning aggregate; lowering is structural without a dedicated jump-table strategy; Windows x64 was the only platform validated for this phase.

---

## Version 1.032-beta

### Summary of Changes (since `1.029-beta`)

Release label `1.029-beta` -> `1.032-beta`. Project Nirqoba V2
documentation and version closeout for Micro-Phases 8 and 9. The numeric CMake
project version (`0.431.0`) is not changed by the release-label bump.

#### Version History and Documentation Accuracy

- **Missing release entries** - added the `1.021-beta` (Phase 8: Linux POSIX networking backend and OpenSSL TLS) and `1.025-beta` (Phase 9: native concurrency runtime and builtins) sections to this log, and updated the `1.029-beta` entry to record its changes since `1.025-beta`.
- **Concurrency docs** - committed `docs/stdlib/concurrency.md` covering native threads, synchronization primitives, atomics, futures/cancellation, the work-stealing scheduler, task groups, shutdown order, limits and tests.
- **Corrected Linux Phase 9 status** - documentation records Linux x86_64 as build-only/unvalidated for Phase 9: the runtime/compiler build succeeded, but the focused Linux concurrency test run did not complete under the Ubuntu 24.04 QEMU TCG VM. No Linux validation is claimed for Phase 9; Windows x64 is the only validated platform, macOS is unsupported, and the networking benchmark was not rerun on Linux.
- **README, TODO and version label** - refreshed current release and test totals, corrected stale `1.0-stable` active-release prose, added documentation index entries for concurrency/readonly, added the Phase 8/9 limitation sections to `TODO.md`, and bumped the release label to `1.032-beta`.

#### Validation

- **Windows x64** - the full Windows regression run after the Phase 10 code changes passed: unit tests `801/801`; integration and memory-model suite `1,184/1,186` passed, `0` failed, `2` skipped (pre-existing PGO toolchain fixtures). This closeout changes documentation and version metadata only; no code or test behavior changed.
- **Linux** - no new Linux validation for this closeout. Phase 8 networking/TLS results remain as recorded in `1.021-beta`; Phase 9 remains build-only/unvalidated.
- **macOS** - unsupported; not claimed.

---

## Version 1.029-beta

### Summary of Changes (since `1.025-beta`)

Release label `1.025-beta` -> `1.029-beta`. Project Nirqoba V2
Micro-Phase 10: source-aware readonly. The numeric CMake project version
(`0.431.0`) is not changed by the release-label bump.

#### Readonly Borrow and Tracked Working Values

- **`readonly T&`** - zero-copy, non-owning read-only borrow for locals and function parameters. Reads go through the source address, mutation and reassignment are rejected, and no tracking runtime is involved. Readonly references cannot escape through returns.
- **`T working = readonly source`** - independently mutable tracked working value for plain value types (scalars, enums, fixed arrays, tuples, structs recursively and non-owned `string`). The source must be a mutable local `var` binding and cannot itself be a tracked working value. The working value shares source bytes until the first local write, copies lazily with copy-on-write, and owns zero private bytes while clean.
- **Tracking operations** - `hasChanges()`, `updated()`, `update()`/`refresh()`, `commit()` and `detach()`. Source version slots detect conflicts: dirty working values report a conflict on `commit()`/`refresh()` if the source changed after the copy-on-write baseline; clean working values adopt source updates on refresh/commit. `detach()` consumes the binding and returns an independent plain value.
- **Compiler/runtime** - parser, AST, type checker, TIR builder and MLIR lowering changes; portable runtime `runtime/include/nirqoba/runtime/readonly.h` and `runtime/src/readonly.cpp` implementing `nrq_ro_*` handles with deterministic scope cleanup, copy-on-write, conflict handling and diagnostic live counters.
- **Ownership and cleanup** - readonly references are borrowed TIR values and are never destroyed. Working values use a compiler-managed hidden handle with deferred cleanup on every exit path; existing HMMM/CDMM ownership is preserved and concurrency work is not modified.

#### Tests, Benchmarks and Documentation

- **Unit tests** - added `tests/unit/readonly_runtime_test.cpp` covering shared reads, lazy COW allocation, conflict behavior, detach and a 1 MiB sharing/cleanup case. Full suite: `801/801` passed.
- **Integration and memory-model suite** - full Windows run: `1,184/1,186` passed, `0` failed, `2` skipped (pre-existing PGO toolchain fixtures). All new readonly positive, negative and memory-model fixtures passed. Focused readonly selection: `25/25` including two readonly-related MLIR cases; `ReadonlyRuntimeTest` `4/4`.
- **Integration fixtures** - added positive fixtures `readonly_borrow`, `readonly_working_basic`, `readonly_working_nested`, `readonly_working_conflicts`, `readonly_working_lifecycle` and `readonly_working_details`; negative fixtures for readonly field/index mutation and reassignment, immutable source, unsupported type, use after detach (including across branch merges), repeated detach, detach in a loop, chained source, misplaced `readonly` expression, address-of a tracked source, pre-existing source alias, closure capture, readonly return type and readonly struct field.
- **Memory model** - added `tests/memory_model/readonly_working_lifecycle` checking handle and private-buffer release after loops, early returns, scope exits and detach.
- **Benchmark** - added `benchmarks/readonly/` (`main.nrqba`, `run_benchmark.py`, `README.md`, `results.json`) measuring direct reads, zero-copy readonly borrow reads, clean working reads, COW plus commit rounds and peak owned bytes. Recorded baseline: borrow reads `1.0162x` direct (same generated access; difference is scheduling noise), clean working reads `2.3340x` direct, `452.09` cycles per 2,048-byte COW commit round, zero clean owned bytes and zero leaks.
- **Documentation** - added `docs/language/readonly.md` with syntax, semantics, conflict rules, diagnostics, ownership, benchmarks and limitations; updated `TODO.md`, `README.md` and this log.
- **Limitations** - tracking is limited to mutable local plain value types and is not synchronized for concurrent access; working struct user methods are not dispatched through the working binding; readonly references cannot escape returns; Linux-specific validation was not performed for this phase.

---

## Version 1.025-beta

### Summary of Changes (since `1.021-beta`)

Release label `1.021-beta` -> `1.025-beta`. Project Nirqoba V2
Micro-Phase 9: native concurrency runtime and language builtins. The numeric
CMake project version (`0.431.0`) is not changed by the release-label bump.

#### Native Threads, Synchronization Primitives and Atomics

- **OS threads (`thread.*`)** - `spawn` (capture-free `fn() -> void` or single-integer-argument entry), `join`, `detach`, `is_finished`, `id`/`current_id` (process-unique, never reused), `hardware_concurrency`, `sleep_ms`, `yield`, and `live_count`. Thread bodies enter/leave the GC mutator protocol so managed allocations from native threads need no per-object overhead.
- **Synchronization primitives** - unified native primitives over C++20: `mutex.*` (non-recursive, owner-checked, `try_lock`, `lock_for`), `rwlock.*` (shared readers, exclusive writer, writer-preferring), `condvar.*` (`wait`, timed `wait_for`, `notify_one`/`notify_all`), `sem.*` (counting, timed acquire), `barrier.*` (reusable generations), and `once.*`. Blocking waits park on condition variables; handles are generation tokens validated on every operation, and double-retire, use-while-in-use, re-lock or stale-token operations are runtime fatal errors.
- **Atomics (`atomic.*`)** - `load`, `store`, `exchange`, `compare_exchange`, `fetch_add`/`sub`/`and`/`or`/`xor`, `is_lock_free(width)`, and `fence` over aligned 1-, 2-, 4-, or 8-byte integer/char storage through a pointer. `consume` is accepted and strengthened to `acquire`. Invalid width, misalignment, null address or invalid ordering is fatal.

#### Futures, Cancellation Tokens and Scheduler

- **One-shot futures (`future.*`)** - first-settle-wins `complete`/`fail`/`cancel`, status codes `0` pending / `1` completed / `2` failed / `3` cancelled, `wait(f, timeout_ms)`, `get`, `is_ready`, `status`, `error`, `live_count`, and `then` continuations (run once on the settling thread or immediately if already settled; only the most recent pending continuation is kept).
- **Cooperative cancellation tokens (`cancel.*`)** - `create`, idempotent `cancel`, `is_cancelled`, `wait` with optional timeout, `on_cancel` (single replaceable callback, immediate if already cancelled), `destroy`, `live_count`. Independent of coroutine task cancellation (`task.cancel`/task scopes).
- **Work-stealing scheduler** - `async` tasks run on lazily created CPU and I/O worker pools (`task.configure`). Each worker owns per-priority-lane deques (`0` low, `1` normal, `2` high) popped LIFO locally and stolen FIFO, plus a separate FIFO injector queue; idle workers sleep on a condition variable. Added `task.set_priority`, `task.priority`, `task.set_current_priority`; priorities are best-effort hints that do not preempt running tasks.
- **Task groups (`group.*`)** - `create`, `add`, `wait` (workers help run queued CPU work while blocked), `cancel`, `count`, `destroy`. Duplicate adds of pending tasks are not double-counted; finished tasks return `false`.
- **Deterministic shutdown** - `nrq_runtime_shutdown` stops the scheduler and timer reactor, retires/joins threads, releases cancellation tokens and futures, then drains finalizers and remaining resource registries in order; `system.exit` uses the same order non-blockingly.

#### Compiler Builtins and Ownership

- **Compiler** - parser, type checker, TIR, and MLIR lowering support for the `thread.*`, `mutex.*`, `rwlock.*`, `condvar.*`, `sem.*`, `barrier.*`, `once.*`, `atomic.*`, `future.*`, `cancel.*`, and `group.*` builtins. Handles are opaque `ptr byte` tokens or inferred `let` values.
- **Ownership** - native concurrency handles are not registered for automatic type-checker destroy insertion; callers explicitly destroy/join/detach them, and leftovers are retired at shutdown. Existing CDMM teardown for task frames (`nrq_task_spawn_owning`) is preserved, including for tasks cancelled before their body runs.

#### Tests and Documentation

- **Unit tests** - added `ThreadTest`, `AtomicTest`, `FutureTest`, `CancelTest`, `SyncTest` (including `AsyncSyncTest`) and `SchedulerTest` covering handle lifecycle, stale/double-retire fatal paths, atomic widths/orderings and contention, first-settle semantics, continuation replacement, cancellation callback once-only/replacement, cross-thread timeouts and wakeups, barrier generations, work stealing across 600 yielding tasks, priorities, dynamic group membership and cancellation, worker helping, and scheduler shutdown/reinitialization. Focused Windows x64 suites passed: `ThreadTest` 6, `AtomicTest` 6, `FutureTest` 8, `CancelTest` 7, `SyncTest` 18, `SchedulerTest` 29.
- **Integration fixtures** - added `std_thread_api`, `std_sync_api`, `std_atomic_api`, `std_future_api`, `std_cancel_api`, and `task_group_api`.
- **Memory model** - added `tests/memory_model/concurrency_cleanup`, which leaves live thread, future, cancellation, sync and group handles for runtime shutdown.
- **Documentation** - added `docs/stdlib/concurrency.md` describing runtime APIs, builtins, guarantees, shutdown order and limitations.
- **Validation status** - Windows x64 is the only platform with passing concurrency test runs. The compiler/runtime build and link succeeded on Linux x86_64 (Ubuntu 24.04 VM), but the focused Linux concurrency test run did not complete (stopped under QEMU TCG emulation); Linux is therefore **build-only/unvalidated** for this phase and no Linux pass is claimed. macOS has no native backend and is not supported or claimed.
- **Limitations** - no automatic destroy insertion for native handles, capture-free thread entry closures (owned strings captured by thread bodies are not retained), one pending continuation per future, 64-bit future results only, atomics limited to 8 bytes with no atomic pointers, scheduler active-count semantics include suspended pending tokens and settle asynchronously, no dedicated concurrency benchmark, and no async I/O reactor.

---

## Version 1.021-beta

### Summary of Changes (since `1.018-beta`)

Release label `1.018-beta` -> `1.021-beta`. Project Nirqoba V2
Micro-Phase 8: validated Linux POSIX networking backend and OpenSSL TLS. The
numeric CMake project version (`0.431.0`) is not changed by the release-label
bump.

#### Linux POSIX Networking Backend

- **`runtime/src/net_linux.cpp`** - added the POSIX networking backend over POSIX sockets, `poll`, and `getaddrinfo`: DNS resolution, nonblocking TCP with deadlines, listeners with ephemeral ports, UDP (including validation hardening for payload/`max_bytes` arguments), the legacy socket ABI, and deterministic close. Descriptor state is atomic and closing a socket from another thread wakes a blocked read/accept/receive with `Closed`.
- **Opaque handles** - the public network ABI and `net`/`tls` wrappers are unchanged; sockets remain opaque registry tokens with idempotent `close()` and `Drop` cleanup.

#### OpenSSL TLS Backend

- **`runtime/src/tls_openssl.cpp`** - added the Linux TLS client backend behind `lib/std/tls.nrqba` and `tls` runtime calls. Verification is always enabled: certificate-chain, expiry, trust-anchor and hostname/IP verification performed during `SSL_connect`. SNI is sent for DNS hostnames and omitted for IP literals. There is no insecure mode or plaintext fallback.
- **Trust stores** - system trust uses OpenSSL's default verify paths. Custom CA mode uses an exclusive verify store accepting PEM certificates or a single raw DER certificate; trailing bytes after a DER certificate are rejected.
- **Protocol policy** - TLS 1.2 minimum with compression disabled; TLS 1.2 and TLS 1.3 are negotiated.
- **Timeouts, close, and error mapping** - nonblocking sockets with monotonic deadlines for connect/read/write, a custom BIO using `MSG_NOSIGNAL`, abrupt peer close without `close_notify` mapped to `ConnectionReset`, and close-from-another-thread waking a blocked infinite-timeout read or write with `Closed`.

#### Build and Platform Fixes

- **Linux build** - LLVM-derived units compile without RTTI on Linux, `<algorithm>` is included for `find_if` in semantic analysis, and Windows-only socket/filesystem/process unit tests are conditionally registered so portable helpers and networking tests build on Linux.
- **Validation environment** - Linux validation ran in a QEMU-hosted Ubuntu 24.04 x86_64 VM (kernel 6.8, GCC 13, OpenSSL 3.0.13, LLVM/MLIR 23.1.4).

#### Tests, Documentation and Limitations

- **Unit tests** - on Linux all 14 `NetTest` tests pass, including an in-process OpenSSL test server and TLS tests covering PEM and DER custom CA round trips with DNS and IP hosts, timeout/close semantics, verification failures, close waking a blocked infinite read, descriptor cleanup and malformed CA rejection. On Windows all 9 `NetTest` tests pass.
- **Integration fixtures** - `std_url_api`, `std_net_api`, `std_tls_api`, `std_http_api`, `std_http_security`, `std_http_streaming`, and `std_http_https` pass on Windows and on Linux using controlled local servers and fixture certificates.
- **Memory model** - `tests/memory_model/std_networking_cleanup` passes on Windows and Linux.
- **Documentation** - updated `docs/stdlib/networking.md` with platform status, Linux POSIX/OpenSSL behavior, trust stores and limits; updated `TODO.md` with Linux validation results and remaining gaps.
- **Limitations** - the networking benchmark was not rerun on Linux, so benchmark numbers remain Windows-only observations. Only Ubuntu 24.04 with OpenSSL 3.0.13 was validated; other distributions and OpenSSL versions are untested. macOS has no backend and is unsupported. Pre-existing Linux unit failures in 6 non-networking tests remain recorded in `TODO.md`.

---

## Version 1.018-beta

### Summary of Changes (since `1.014-beta`)

Release label `1.014-beta` -> `1.018-beta`. Project Nirqoba V2
Micro-Phase 7: networking, TLS and HTTP foundations. Altair is intentionally
not part of this release. The numeric CMake project version (`0.431.0`) is not
changed by the release-label bump.

#### Network Runtime and Address Module (`import net;`)

- **Portable runtime ABI** - added `runtime/include/nirqoba/runtime/net.h` and `runtime/src/socket_windows.cpp` implementations for the public C ABI (`nrq_net_resolve`, `nrq_net_tcp_*`, `nrq_net_tcp_listen/accept`, `nrq_net_udp_*`, `nrq_tls_*`, text free helpers) plus the legacy `nrq_socket_*` ABI. Handles are opaque registry tokens with native Winsock/Schannel resources and deterministic close.
- **`lib/std/net.nrqba`** - new standard module: `Ipv4`, `Ipv6`, `IpAddress`, `SocketAddress`, `ResolvedAddress`, `UdpDatagram`, `NetError` with `error_name`/`error_detail`; strict IPv4/IPv6 parsing and formatting with `::` compression and dotted IPv4 tails; blocking `resolve`/`resolve_family`; `TcpStream` (`connect`, read/write plus timeout overrides, `into_raw`, `close`, `Drop`); `TcpListener` (`bind`, `local_port`, `accept`, `close`, `Drop`); `UdpSocket` (`open`, `bind`, datagram send/receive, `close`, `Drop`); convenience `tcp_connect`/`tcp_connect_timeout`. Timeouts are milliseconds (`< 0` no deadline, `0` immediate poll).
- **TLS client** - `lib/std/tls.nrqba` and Schannel integration in `socket_windows.cpp`. Verification is always enabled: chain plus hostname; `default_config()` uses the Windows system trust store, `custom_ca_config(pem)` uses an exclusive memory root store while keeping chain/hostname checks. No insecure toggle exists. SSLv2/3 and TLS 1.0/1.1 are disabled; TLS 1.2/1.3 are negotiated. Handshake/read/write handling covers two input buffers, `SECBUFFER_EXTRA`, `SECPKG_ATTR_STREAM_SIZES`, four-buffer decrypt, and renegotiation. POSIX backs TLS with an explicit unsupported stub.
- **POSIX backend (unvalidated)** - added `runtime/src/net_linux.cpp` for POSIX sockets/poll/getaddrinfo with TLS unsupported; not compiled or tested on this Windows-only host.

#### URL and HTTP/1.1 Modules

- **`lib/std/url.nrqba`** - strict hierarchical URL parser/formatter with lowercase scheme, host validation, bracketed/canonical IPv6, port validation, rejection of userinfo (`UnsupportedAuthority`), CR/LF/control/space/backslash/non-ASCII, malformed percent escapes, RFC 3986-style relative `resolve` with dot-segment removal, percent encoders/decoder, and `from_parts`/`clone`/`effective_port` helpers.
- **`lib/std/http.nrqba`** - blocking HTTP/1.1 client with `Request`, `Headers`, `Response`, `Client`, `HttpStream`, `DownloadResult`, and `HttpError` (`error_name`/`error_detail`). Supports GET/HEAD/POST/PUT/PATCH/DELETE, case-insensitive ordered headers with injection checks, text/byte/file bodies, query encoding, redirects (301/302/303/307/308, loop and scheme checks, default 5/max 50), strict status/header/framing validation, chunked responses and trailers, content-length and close-delimited bodies, header/body limits (64 KiB/64 MiB defaults), timeouts, custom CA clients, incremental `HttpStream`, bounded-memory `download_to_file` (removes partial files on failure), and chunked `upload_file`/`set_body_file`.
- **Ownership and cleanup** - `TcpStream`, `TcpListener`, `UdpSocket`, `TlsStream` implement `Drop`; `Client` implements `Drop` for owned CA text; field reassignments drop prior owned values with `drop.in_place`; local `url.Url` targets are explicitly dropped after use. The memory-model fixture verifies live owned text returns to zero after repeated cycles.

#### Tests, Benchmarks and Documentation

- **Unit tests** - added `tests/unit/net_test.cpp` (`NetTest.*`) covering address/DNS validation, TCP echo/EOF/timeout, large transfers, accept timeout, refused connections, lifecycle/double close, UDP, legacy ABI, and TLS availability/arguments. Windows socket tests are conditionally registered.
- **Integration and security fixtures** - added `std_url_api`, `std_net_api`, `std_tls_api`, `std_http_api`, `std_http_security`, `std_http_streaming`, `std_http_https`, plus local-only Python HTTP/HTTPS test servers and fixture certificates. HTTPS cases require verification and cover custom CA trust, TLS 1.2, and rejection of untrusted, wrong-host, expired, old-protocol, plaintext, and invalid-CA cases. No test disables verification or uses public internet.
- **Memory model** - added `tests/memory_model/std_networking_cleanup` verifying repeated TCP/TLS/HTTP/stream/download/upload/chunked cycles return `file.text_live_count()` to zero.
- **Test tooling** - `tests/run_tests.py` now expands nested `{repo}`/`{case}`/`{ready_file}` tokens, starts/stops per-case servers, supports fixture `cwd`, and registers server-backed fixtures; test server route `/sink` accepts uploads for correctness and benchmarks.
- **Benchmark** - added `benchmarks/networking/` (`main.nrqba`, `server.py`, `run_benchmark.py`, `README.md`, `results.json`) covering loopback TCP small/large/streamed echo, UDP echo, verified TLS handshakes, HTTP/HTTPS requests, streaming download/upload, and sampled working-set observations. Environment, methodology, results and limitations are documented in its README.
- **Documentation** - added `docs/stdlib/networking.md`; updated `README.md`, `TODO.md`, `tests/memory_model/README.md`, and this log. Recorded limitations include untested Linux/macOS and POSIX TLS stubs, blocking APIs with no cancellation, no HTTP/2/3/WebSocket/proxy/auth/cookies/compression, no connection reuse, rejected 1xx interim responses, no online revocation checking, UDP best-effort semantics, and Windows-only default trust behavior.
- **Compatibility** - Phase 4 and Phase 6 work preserved; no Altair implementation, package manager, shell workaround, or unrelated features added; protected `AGENTS.md`/`FOR_AGENTS` files untouched.

---

## Version 1.014-beta

### Summary of Changes (since `1.011-beta`)

Release label `1.011-beta` -> `1.014-beta`. Project Nirqoba V2
Micro-Phase 6: explicit standard-stream output, structured one-shot process
execution, and the process-module distribution fix. Altair is intentionally not
part of this release. The numeric CMake project version (`0.431.0`) is not
changed by the release-label bump.

#### Standard-Stream Output (`import io;`)

- **`lib/std/io.nrqba`** - new standard module with `write_stdout(string) -> bool` and `write_stderr(string) -> bool`. Writes exact bytes with no prefix, suffix, or newline; empty string is a successful no-op even on invalid/closed handles; non-empty failures return `false` without panicking or terminating the process; no shell or environment interpretation.
- **Runtime** - `runtime/include/nirqoba/runtime/io.h` and `runtime/src/io_windows.cpp` add `nrq_io_write_stdout`/`nrq_io_write_stderr`: `GetStdHandle` per call, `WriteFile` complete-write loop with partial-write and zero-progress handling, per-stream mutexes for call-contiguity and independent stdout/stderr locks, direct unbuffered OS writes (no explicit flush needed), and documented Windows behavior.
- **Semantics and limitations** - redirects, pipes, terminals and invalid handles; concurrent calls on one stream are serialized but racing order is unspecified; built-in `print` output is not serialized with `io` calls. Linux/macOS POSIX backends are not implemented or validated and are recorded in `TODO.md`.

#### Process Execution Extensions (`import process;`)

- **Preserved existing subsystem** - `Command`, `Process`, `ExitStatus`, `current_executable`, `error_message`, stdio/stream constants, and the `CreateProcessW` runtime remain compatible; no duplicate process subsystem was added.
- **Structured one-shot API** - added `SpawnError` (`ProgramNotFound`, `PermissionDenied`, `InvalidWorkingDirectory`, `IoError(int)`), `Output` (`exit_code`, owned `stdout`/`stderr` text), `Command.run()`, and free `process.run(borrow ptr Command)`.
- **Semantics** - explicit argv without shell interpretation; stdin null and separate stdout/stderr pipes (overriding prior stdio configuration); waits and propagates actual exit codes as `Ok(Output)` for started processes; maps startup errors 2/3 -> `ProgramNotFound`, 5 -> `PermissionDenied`, 267 -> `InvalidWorkingDirectory`, others -> `IoError(code)`; uses the existing concurrent reader-thread pipe draining so large simultaneous output cannot deadlock; cleans up child/process/pipe resources on all paths.
- **Output representation** - invalid UTF-8 bytes are preserved without transcoding; text accessors truncate at embedded NUL, with exact bytes available through `Process.stdout_bytes()`/`stderr_bytes()` after `spawn()`. Documented in `docs/stdlib/io.md` and `TODO.md`.

#### Process-Module Distribution Discrepancy

- **Root cause** - `windows_installer/dist/package` and `windows_installer/assets/nirqoba.exe` were stale from December 12, 2026 (package compiler reported `1.0-stable`); staged `lib/std` predated the December 17 process module and lacked `process.nrqba` plus later standard modules. `stage_package.ps1` already copies all of `lib/std` recursively, so the fix was regenerating/repacking the staged distribution, not adding module registration or duplicating process code.
- **Verification** - staged package regenerated from the current build and `payload.bin` repacked; the custom UI installer was rebuilt with `build_installer_ui.bat` and its embedded payload verified to contain the current compiler, runtime libraries, `process.nrqba`, and `io.nrqba`; packaged compiler verified from an unrelated working directory that `import process;` and `import io;` compile/run and report the release label. Inno Setup `ISCC.exe` was unavailable, so the separate Inno Setup installer was not rebuilt; recorded in `TODO.md`.

#### Tests, Benchmarks and Documentation

- **Unit tests** - added `tests/unit/io_test.cpp` (`IoTest.*`): exact stdout/stderr bytes including embedded NUL/Unicode, empty/invalid streams, 1 MiB slow-reader pipe partial-write loop, and serialized concurrent writes.
- **Integration fixtures** - added positive fixtures `std_io_api`, `std_io_redirect` (with independent Python `verify_redirect.py` for redirection, large simultaneous source bytes, closed handles, and task concurrency), and `std_process_run` (successful/non-zero exits, missing/permission/invalid-cwd structured errors, argument boundaries, environment inheritance/overrides, Unicode working directory, large output, stdin EOF, invalid UTF-8 and raw bytes, repeated execution). Existing `std_process_api` remains green.
- **Memory model** - added `tests/memory_model/std_io_process_cleanup` verifying repeated empty `io` writes and repeated self-child `process.run()` rounds release owned output strings (`file.text_live_count() == 0`).
- **Benchmark** - added `benchmarks/io_process/` with `run_benchmark.py`, `README.md` and `results.json`: redirected stdout/stderr small/large/repeated write throughput, process startup/exit propagation, small capture overhead, and large simultaneous stdout/stderr capture.
- **Documentation** - added `docs/stdlib/io.md`, `TODO.md`; updated `docs/runtime/system-programming.md`, `README.md`, `docs/CODING_AGENTS.md`, `docs/SYNTAX_GUIDELINES.md` and `tests/memory_model/README.md`. Package root cause, APIs, Altair integration contract, platform details and limitations are documented. `project_context/AGENTS.md` was not modified.
- **Compatibility** - Phase 4 archive, compression and import-resolution work preserved; no Altair implementation, build graph, shell engine, or unrelated networking/feature work was added.

---

## Version 1.011-beta

### Summary of Changes (since `1.008-beta`)

Release label `1.008-beta` -> `1.011-beta`. Project Nirqoba V2 Micro-Phase 4:
pure-Nirqoba archive and compression foundations plus compile-time unqualified
import resolution. Altair is intentionally not part of this release. The
numeric CMake project version is unchanged.

#### Archive Module

- **`lib/std/archive.nrqba`** - pure-Nirqoba ZIP (stored and DEFLATE with data descriptors via the central directory) and TAR (ustar, checksum, prefix and PAX-free name handling) readers and writers in one standard module.
- **Writer API** - `ArchiveWriter.create_zip` / `create_tar`, `add_file`, `add_file_with_time`, `add_directory`, `add_directory_with_time`, `set_option`, `to_bytes`, duplicate/path validation, deterministic cleanup, and metadata (DOS/Unix timestamps, external attributes).
- **Reader API** - `open_archive_bytes` / `open_archive_file`, `open_zip_bytes` / `open_tar_bytes`, `entries`, `entry_count`, `find_entry`, `has_entry`, `entry_at`, `read_entry_bytes`, `read_entry_text`, `extract_to`, and `to_bytes` for parsed containers.
- **Defensive extraction** - preflight validates all names before writing: rejects traversal (`..`), absolute paths, drive letters, UNC paths, backslash-separated names, reserved Windows device names, symlinks/hardlinks, duplicate names (case-insensitive), file/directory prefix conflicts, destination/reparse-point escapes, overwrite-policy violations and configurable size/ratio/count limits before output is created. CRC-32 is verified before extraction writes; failures roll back newly created files and directories. Overwritten pre-existing files cannot be restored and are documented.
- **Limits and options** - extraction options include overwrite policy, maximum entries, maximum total uncompressed bytes, maximum single entry, maximum compression ratio and destination policy; writer options cover compression method and ZIP/TAR metadata. Unsupported combinations return `ERR_UNSUPPORTED`.
- **Memory model** - read-only loop access uses shallow `list_get`, owned copies use `copy_entry_at`, and string results use string-builder copies; sidecar memory-model fixtures verify deterministic cleanup.

#### Compression Module

- **`lib/std/compression.nrqba`** - pure-Nirqoba CRC-32, raw DEFLATE inflate (stored, fixed Huffman, dynamic Huffman), LZ77/fixed-Huffman DEFLATE compress with stored fallback, and GZIP (`gzip_compress`, `gzip_decompress`) in a single module with no external dependency.
- **GZIP behavior** - single and concatenated members, optional header fields (FEXTRA, FNAME, FCOMMENT, FHCRC), header and payload CRC checks, ISIZE verification, bounded header parsing and explicit error codes.
- **Streaming files** - `gzip_compress_file`, `gzip_compress_file_with_buffer`, `gunzip_file`, `gunzip_file_with_buffer`; streaming compression emits one GZIP member per input chunk with a bounded memory footprint. The decompression helper loads and expands the file as a whole buffer, documented as a limitation.
- **Error handling** - stable error codes `1`-`6` for invalid input/header/CRC/truncation/limit failures as documented in `docs/stdlib/compression.md`.

#### Import Resolution

- **Unqualified imports** - `import module;` exposes that module's public exports unqualified in the importing module at compile-time; qualified access (`module.name`) remains available.
- **Selective imports** - `import module.item;` brings only named public items into unqualified scope; aliases (`import module as alias;`) continue to bind the qualified alias.
- **Resolution priority** - locals/parameters, current-module declarations, selective imports, then non-selective whole-module imports (aliased imports also participate), then root fallback. Struct field types resolve in the declaring module context.
- **Ambiguity diagnostic** - deterministic `NRQ3042` (`kAmbiguousImport`) reports competing modules sorted and deduplicated, and suggests selective or qualified access.
- **Compatibility** - no new runtime module lookup; generated code binds directly to resolved declarations. Existing qualified access, aliases, and selective imports are preserved.

#### Tests, Benchmarks and Documentation

- **Integration fixtures** - positive and negative fixtures for imports (`import_unqualified_basic`, `import_unqualified_alias`, `import_unqualified_selective_priority`, `import_unqualified_ambiguous_qualified_ok`, `import_unqualified_ambiguous`, `import_unqualified_ambiguous_function`, `import_unqualified_missing_symbol`, `import_unqualified_private`) and archives (`std_archive_roundtrip`, `std_archive_external`, `std_archive_negative`, `std_archive_reparse`, `std_archive_interop`), plus compression fixtures and Python fixture generator `tests/tools/generate_archive_fixtures.py`.
- **Memory-model fixtures** - added `std_archive_cleanup` and `std_compression_cleanup`.
- **Independent interoperability** - Python `zipfile`/`tarfile` generate fixtures and verify Nirqoba-written `interop.zip`/`interop.tar` including names, content, timestamps and compression methods.
- **Benchmarks** - added `benchmarks/archive_compression/` with fixed payloads, checksum validation against Python `zlib`, 4 KiB/64 KiB DEFLATE/GZIP, ZIP/TAR create/parse/extract, a two-directory four-file ZIP workload, streaming versus whole-buffer GZIP, and compile-time import comparison; baseline documented in `benchmarks/archive_compression/README.md` and raw results in `results.json`.
- **Documentation** - added `docs/stdlib/archive.md`, `docs/stdlib/compression.md` and `docs/language/imports.md`; linked them from `README.md`, `docs/CODING_AGENTS.md`, `docs/SYNTAX_GUIDELINES.md` and the memory-model test index; recorded `NRQ3042` in the diagnostic catalog.
- **Compatibility** - no Altair implementation, no language syntax change beyond import resolution, and no C++ runtime change.

---

## Version 1.008-beta

### Summary of Changes (since `1.004-beta`)

Release label `1.004-beta` -> `1.008-beta`. Project Nirqoba V2 Micro-Phase 3:
cryptographic hashing foundations in the standard library, tests, benchmarks
and documentation. Altair is intentionally not part of this release, and no
compiler or runtime C++ changes were needed.

#### Hashing Module

- **`lib/std/hash.nrqba`** - pure-Nirqoba cryptographic hashing with no external dependencies: FIPS 180-4 SHA-256 as the primary algorithm and SHA-512 as the secondary algorithm.
- **Core behavior** - byte input over arbitrary `list.List<uint8>` values, UTF-8 string input, incremental updates (`update`, `update_string`, `update_byte`), explicit `reset`, finalize-and-reset semantics, block-boundary padding, and deterministic big-endian word assembly.
- **SHA-256** - 32-bit words stored in `uint64` with explicit masking, 64-bit bit-length padding, one-shot `sha256` / `sha256_string`, and streaming `sha256_file` / `sha256_file_with_buffer`.
- **SHA-512** - native 64-bit wrapping arithmetic, tracked two-word input counter with full 128-bit bit-length padding, one-shot `sha512` / `sha512_string`, and streaming `sha512_file` / `sha512_file_with_buffer`.
- **File streaming** - 64 KiB default read buffer, caller-selected buffer size clamped to at least 1, bounded memory independent of file size, and filesystem error codes returned in `Result<HashDigest, int>`.

#### Digest Representation and Utilities

- **`HashDigest`** - value struct holding eight state words in big-endian byte order plus `byte_length` (32 or 64). It has no heap-owned fields, so copies are independent and returned digests need no scope cleanup.
- **Utilities** - `digest_hex`, `digest_length`, `digest_hex_length`, `digest_bytes`, `digest_compare`, `digest_matches_hex` (case-insensitive expected hex), `hex_encode`, and `hex_decode` (`Err(1)` odd length, `Err(2)` invalid digit).
- **Ownership** - context classes own their block and schedule buffers and release them once through CDMM scope cleanup; `digest_hex`, `hex_encode`, `digest_bytes` and `hex_decode` return owned results released by caller scopes; borrowed inputs stay with the caller.

#### Security Limits and Documentation

- **Limits documented** - hashing is not encryption, authentication or password hashing; no HMAC, signatures, encryption or password-hashing function is included; MD5 and SHA-1 are not provided or recommended.
- **Comparison limits** - `digest_compare` and `digest_matches_hex` are ordinary early-exit comparisons, not constant-time; no constant-time or side-channel-hardening claim is made.
- **Hardware acceleration investigation** - the existing runtime exposes only SSE2/AVX/AVX2 feature bits and no SHA-NI detection or crypto runtime dependency; no accelerated backend was added. The portable scalar baseline remains the reference, and the SHA-NI dispatch path is recorded as future work.
- **Documentation** - added `docs/stdlib/hashing.md` with standards, full public API inventory, finalization and reset rules, ownership, errors, limits, security notes, cross-platform contracts, hardware acceleration findings, benchmark baseline and fixture coverage; linked it from `README.md` and `docs/CODING_AGENTS.md`; updated `docs/SYNTAX_GUIDELINES.md` verification counts.

#### Tests, Benchmarks and Compatibility

- **Integration fixtures** - added `std_hash_sha256_conformance`, `std_hash_sha512_conformance`, `std_hash_digest_utils`, `std_hash_incremental`, `std_hash_lifecycle`, `std_hash_file`, `std_hash_boundaries`, `std_hash_binary` and `std_hash_altair_integrity`.
- **Conformance coverage** - FIPS 180-4 empty, `abc`, quick-brown-fox, NIST multi-block, UTF-8, bytes `0..255`, repeated inputs, zero and high-byte patterns, block-boundary lengths, one million `a` bytes, uneven incremental splits, byte-by-byte updates, large files, odd buffer sizes, Unicode paths and filesystem errors.
- **Memory-model fixture** - added `tests/memory_model/hash_context_cleanup` covering returned digest value ownership and repeated context create/finalize/destroy cleanup.
- **Integration and memory-model tests** - `1,125/1,125` passed, including all new hashing fixtures and existing compiler/runtime/memory-model suites. Unit tests remain `739/739`.
- **Benchmarks** - added `benchmarks/hashing/` with fixed generated input, one-shot small/medium/large, incremental, and file-buffer workloads for SHA-256 and SHA-512, independent Python `hashlib` digest checks, checksum validation, raw `results.json` timings/throughput, separated filesystem overhead and a README baseline.
- **Compatibility** - no compiler or runtime changes, no new language syntax, HMMM/CDMM ownership preserved, and no Altair implementation in this release.

---

## Version 1.004-beta

### Summary of Changes (since `1.003-beta`)

Release label `1.003-beta` -> `1.004-beta`. Project Nirqoba V2 Micro-Phase 2:
structured-data interchange foundations in the standard library, tests,
benchmarks and documentation. Altair is intentionally not part of this release,
and no compiler or runtime C++ changes were needed.

#### TOML 1.0.0

- **`lib/std/toml.nrqba`** - pure-Nirqoba TOML 1.0.0 parser, CDMM-safe flat node-pool `TomlDocument`, `TomlError` with line/byte-column positions, and `TomlDateTime` calendar value.
- **Parsing** - basic, literal, multiline basic and multiline literal strings; all TOML escapes including `\uXXXX` and `\UXXXXXXXX`; decimal, hexadecimal, octal and binary integers with underscores and signed 64-bit range checks; floats including `inf`/`nan`; booleans; offset date-time, local date-time, local date and local time; arrays with comments and trailing commas; inline tables; standard/nested tables; arrays of tables; dotted and quoted keys.
- **TOML rules** - duplicate-key rejection, explicit/implicit/dotted/inline table definition rules, immutable inline tables, array-of-tables nesting, UTF-8 validation, optional BOM, depth limit (default 128, configurable with `parse_with_depth`).
- **API** - `parse`, `parse_with_depth`, `parse_file`, `TomlDocument` builders (`make_string`, `make_integer`, `make_float`, `make_bool`, `make_datetime_text`, `make_array`, `make_aot_array`, `make_table`), mutation (`array_push`, `table_set`, `insert_key`, `table_remove`), accessors (`get`, `has_key`, `at`, `key_at`, `len`, kind/type checks, `as_string`, `as_integer`, `as_float`, `as_bool`, `as_datetime`, `text_of`) and deterministic serialization (`stringify`, `try_stringify`).

#### JSON (RFC 8259)

- **`lib/std/json.nrqba`** - exact `int64` JSON integer storage alongside double numbers, `is_integer` and `as_int` preserving values above 2^53; `make_int` unchanged in signature.
- **Parsing** - UTF-8 input validation (rejects overlong, surrogate and out-of-range byte forms), strict number grammar, escape and surrogate-pair handling, configurable depth limit via `parse_with_depth`, and `parse_file` over `fs.read_text`; all errors retain line/byte-column positions.
- **Mutation and serialization** - added `object_remove`; compact and pretty serializers escape controls correctly, emit exact integers, keep insertion order and remain valid RFC 8259 output. Non-finite numbers serialize as `null` in plain `stringify`; `try_stringify` rejects non-finite numbers and invalid UTF-8 strings/keys. Plain serializers replace invalid UTF-8 bytes with U+FFFD.

#### Shared infrastructure

- **`lib/std/text_codec.nrqba`** - internal shared helpers for UTF-8 validation/sequence checks, U+FFFD sanitization, UTF-8 code-point append, byte-table append and hexadecimal escapes; used by both `toml` and `json` without coupling their public models.
- **Ownership** - both document classes own flat node pools and release all nodes, strings and backing lists with CDMM scope cleanup; no recursive value layouts, explicit handle validity rules, borrowed string views and owned serialization results documented.

#### Tests, Benchmarks and Documentation

- **Integration fixtures** - added `std_toml_api`, `std_toml_conformance` (82 valid/invalid checks), `std_toml_altair_manifest` (realistic package manifest, dependencies, profiles, target and environment tables), `std_toml_serializer`, `std_json_api`, `std_json_conformance` (64 valid/invalid checks) and `std_serialization_utf8`.
- **Fixes during conformance** - TOML 1.0 now rejects signs on non-decimal integers and second values above 59; JSON rejects `\u0000` explicitly instead of silently dropping NUL, which Nirqoba strings cannot store. Both rules are documented as limits.
- **Integration and memory-model tests** - `1,115/1,115` passed, including all new serialization fixtures and existing compiler/runtime/memory-model suites. Unit tests remain `739/739`.
- **Benchmarks** - added `benchmarks/serialization/` with separate TOML/JSON nested, numeric-heavy, string-heavy, realistic TOML manifest and JSON application-config parse and serialize workloads, fixed generated inputs, checksums and `results.json`; measured baseline recorded on this machine.
- **Documentation** - added `docs/stdlib/serialization.md` covering all public APIs, signatures, parameters, returns, errors, ownership, examples, limits, Windows notes and cross-platform contracts; linked it from `README.md` and `docs/CODING_AGENTS.md`; updated `docs/SYNTAX_GUIDELINES.md` verification counts.
- **Compatibility** - no compiler or runtime changes, no new language syntax, HMMM/CDMM preserved, and no Altair implementation in this release.

---

## Version 1.003-beta

### Summary of Changes (since `1.0-stable`)

Release label `1.0-stable` -> `1.003-beta`. Project Nirqoba V2 Micro-Phase 1:
mature Windows system-programming foundations in the standard library, runtime,
tests, benchmarks and documentation. Altair is intentionally not part of this
release.

#### Environment

- **`runtime/src/env_windows.cpp`, `runtime/include/nirqoba/runtime/env.h`** - Windows environment backend over the UTF-16 Win32 environment APIs, with a UTF-8 boundary in the runtime and explicit error mapping (missing variable `203`).
- **`lib/std/env.nrqba`** - expanded read, exists, set, remove and enumerate APIs; Unicode names and values; process-scoped semantics.

#### Filesystem

- **`runtime/src/fs.cpp`, `runtime/include/nirqoba/runtime/fs_ops.h`** - filesystem runtime migrated to Unicode Win32 APIs; copy, move, rename, append, delete, recursive tree removal, metadata, read-only control, reparse-point attribute queries, safe temporary file and directory creation, error text, and streaming file handles with explicit lifecycle.
- **`runtime/src/file_windows.cpp`** - legacy file builtins migrated to Unicode paths.
- **`lib/std/fs.nrqba`** - expanded existence, create, read, write, append, copy, move, rename, delete, directory, list, metadata, size, mtime, type, read-only, temporary, recursive walk, overwrite and streaming APIs; explicit handles and documented errors.

#### Paths

- **`lib/std/path.nrqba`** - join, normalize, absolute, relative, parent, filename, extension, stem, with_extension and is_absolute; drive roots, UNC paths, separators, `.`/`..`, spaces and Unicode; lexical normalization is documented separately from canonicalization.

#### Globbing

- **`runtime/src/glob_windows.cpp`, `runtime/include/nirqoba/runtime/glob.h`** - Windows glob matching and shared traversal engine supporting `*`, `?`, `**`, exclusions, deterministic ordering, de-duplication, hidden-entry policy and Unicode; literal path components match hidden entries.
- **`lib/std/glob.nrqba`** - glob matching and multi-pattern traversal API over the shared engine (`*.nrqba`, `*.cpp`, `src/*.nrqba`, `src/**/*.nrqba`, `assets/*`, `**/*.txt`).

#### Process Execution

- **`runtime/src/process_windows.cpp`, `runtime/include/nirqoba/runtime/process.h`** - Windows process runtime using `CreateProcessW` with safe argv quoting, working directory, inherited/replaced/modified environment, independent stdout/stderr pipes drained by reader threads, stdin redirection, wait, exit status, running check, termination and cleanup without pipe deadlocks.
- **`runtime/src/args_windows.cpp`, `compiler/lib/Lowering/TirToMlir.cpp`** - entry wrapper now builds arguments from `GetCommandLineW()` with Windows argv rules into owned UTF-8, preserving Unicode process arguments; legacy `nrq_args_build(argc, argv)` remains for ABI and tests.
- **`lib/std/process.nrqba`** - `Command` builder (`new`, `arg`, `args`, `working_directory`, `inherit_environment`, `set_env`, `remove_env`, `set_stdio`, `spawn`, `Drop`), `Process` (`wait`, `is_running`, `exit_status`, `terminate`, `write_stdin`, `write_stdin_text`, `close_stdin`, `stdout_text`, `stderr_text`, `stdout_bytes`, `stderr_bytes`, `close`, `Drop`), `current_executable` and `error_message`.
- **Process status rules** - `exit_status` returns `Err(259)` while running; a terminated child reports code `1` with `success=false`, `abnormal=false`; abnormal termination is the Windows high-bit exception status (for example `0xC0000005`).

#### Compiler, Ownership and Tests

- **`compiler/lib/TIR/Builder.cpp`** - consuming `switch` pattern bindings now register user `Drop` and nested destructor cleanup for the owned payload, matching local binding destruction; covered by the `drop_switch_pattern` fixture.
- **Ownership** - public std APIs use explicit owners and cleanup; `Process` and `Command` implement `Drop` and release runtime resources; no public API exposes Windows implementation details.
- **Unit tests** - `739/739` passed, including new env, filesystem, Unicode, streaming, glob, process runtime and Unicode argv suites.
- **Integration tests** - `1,108/1,108` passed (0 failed, 0 skipped), including `std_env_api`, `std_fs_api`, `std_path_api`, `std_glob_api`, `std_process_api` and `drop_switch_pattern`; the runner now decodes subprocess output as UTF-8.
- **Benchmarks** - added `benchmarks/system_foundations/` with streamed versus whole-file I/O, tree walk, single and multi-pattern globbing, shared traversal rounds, and path normalization measurements recorded in `results.json`.
- **Documentation** - added `docs/runtime/system-programming.md` with all APIs, signatures, parameters, returns, errors, ownership, examples, Windows limits and future cross-platform contracts; updated `docs/CODING_AGENTS.md`, `docs/compiler/cli.md` and `docs/SYNTAX_GUIDELINES.md`; split older history into `docs/releases/VERSION_LOG_v1.md`.
- **Compatibility** - HMMM/CDMM ownership and cleanup behavior preserved; no Altair functionality was added in this release.
