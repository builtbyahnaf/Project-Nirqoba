# Structured Security Auditing (`audit`)

This document describes the S5 structured security auditing API exposed by
`lib/std/audit.nrqba` and the runtime C ABI in
`runtime/include/nirqoba/runtime/audit.h`. The audit runtime records evidence
about security decisions made by other components: S2 runtime capabilities, S3
secure memory, S4 cryptography, NVE runtime guard enforcement and runtime
lifecycle. The coverage boundary is listed in section 1.

Auditing is evidence only. It is not a policy engine and never grants, denies
or changes an operation decision. Existing NVE and runtime enforcement remain
authoritative.

## 1. What is recorded

A configured sink writes canonical, versioned JSON Lines records. Every record
has a fixed field order and includes:

- schema version `v` (`1`), unique event ID (`log_id` prefix + sequence-derived
  suffix), global monotonic `seq`, wall-clock timestamp (`ts_unix_ms`) and
  monotonic ordering data (`clock`, `mono_ns`, process identity, boot nonce)
- origin (`runtime` or `application`), component/category, event name,
  outcome (`success`, `denied`, `failure`, `transition`, `detected`, `info`),
  reason, operation, hashed resource, authority, correlation and optional
  detail (`correlation:""` and `detail:0` are the explicit absent sentinels)
- integrity metadata: HMAC-SHA256 scheme `hmac-sha256-v1`, record key ID and
  the MAC chained over the previous record

Malformed, non-canonical, reordered, duplicate-ID or unsupported-version
records are rejected explicitly during verification. Schema evolution is
versioned through `v`: a future schema version is rejected rather than parsed
with guessed semantics.

The schema catalog also reserves names for paths without a current emitter.
The catalog alone is not evidence that a component is instrumented; the table
below records the actual `1.254-beta` emission boundary as verified against
runtime source.

| Component | Events emitted by the runtime in `1.254-beta` | Catalog-only / reserved names |
|---|---|---|
| `capability` | `capability.bind`, `capability.attenuate`, `capability.revoke`, `capability.release`, `capability.authorization` (including denied outcomes), `capability.operation_failed` | `capability.operation_denied` |
| `secret` | `secret.secure_allocate`, `secret.secure_allocate_failure`, `secret.secure_duplicate`, `secret.secure_release`, `secret.secure_zero`, `secret.copy_rejected` | `secret.copy`, `secret.declassify`, `secret.access_denied` |
| `crypto` | `crypto.key_generate`, `crypto.key_import`, `crypto.key_rotate`, `crypto.key_revoke`, `crypto.key_destroy`, `crypto.key_export_denied`, `crypto.aead_auth_failure`, `crypto.certificate_verify_failure`, `crypto.signature_verify_failure`, `crypto.csprng_failure`, `crypto.provider_failure` | `crypto.policy_violation` |
| `compiler` | `compiler.provenance_recorded`, `compiler.attestation_verified`, `compiler.signature_verified`, `compiler.signature_verification_failure`, `compiler.lockfile_verified`, `compiler.lockfile_mismatch`, `compiler.rollback_rejected`, `compiler.artifact_verified`, `compiler.artifact_verification_failure`, `compiler.dependency_pin_failure`, `compiler.toolchain_identity_recorded` (emitted by the compiler via `nrq_audit_emit_compiler_event`, origin `compiler`) | `compiler.verification_failure`, `compiler.security_policy_violation`, `compiler.ffi_trust_failure`, `compiler.dependency_trust_failure` |
| `runtime` | `audit.init`, `audit.recovery`, `audit.rotation`, `audit.checkpoint`, `audit.shutdown`, `runtime.init`, `runtime.nve_guard_rejected`, `runtime.nve_rejection`, `runtime.nve_enforcement_error`, `runtime.nve_resource_limit`, `runtime.isolation_policy_denied`, `runtime.isolation_launch`, `runtime.isolation_launch_failed`, `runtime.isolation_limit_exceeded`, `runtime.isolation_capability_revoked`, `runtime.isolation_cleanup`, `runtime.ipc_listen`, `runtime.ipc_connect_attempt`, `runtime.ipc_auth_success`, `runtime.ipc_auth_failed`, `runtime.ipc_session_established`, `runtime.ipc_integrity_failure`, `runtime.ipc_replay_rejected`, `runtime.ipc_message_rejected`, `runtime.ipc_key_rotated`, `runtime.ipc_delegation_granted`, `runtime.ipc_delegation_denied`, `runtime.ipc_delegation_used`, `runtime.ipc_session_revoked`, `runtime.ipc_session_closed`, `runtime.ipc_session_expired` (IPC events emitted since `1.276-beta`), `runtime.resilience_task_cancelled`, `runtime.resilience_task_timed_out`, `runtime.resilience_deadline_set`, `runtime.resilience_scope_cancelled`, `runtime.resilience_supervisor_restart`, `runtime.resilience_supervisor_gave_up`, `runtime.resilience_supervisor_cancelled`, `runtime.resilience_supervisor_shutdown`, `runtime.resilience_admission_rejected`, `runtime.resilience_degraded`, `runtime.resilience_recovering`, `runtime.resilience_recovered`, `runtime.resilience_queue_rejected`, `runtime.resilience_authority_rejected` (resilience events emitted since `1.279-beta`), `runtime.platform_policy_denied`, `runtime.platform_policy_required_unavailable`, `runtime.platform_identity_verified`, `runtime.platform_identity_rejected`, `runtime.platform_token_created`, `runtime.platform_token_restricted`, `runtime.platform_privilege_removed`, `runtime.platform_process_launch`, `runtime.platform_process_launch_failed`, `runtime.platform_handle_denied`, `runtime.platform_file_opened`, `runtime.platform_file_denied`, `runtime.platform_environment_filtered`, `runtime.platform_environment_denied` (platform security events emitted since `1.283-beta`) | `audit.integrity_failure`, `audit.delivery_failure`, `audit.rollback_detected`, `audit.truncation_detected`, `runtime.shutdown`, `runtime.provider_failure`, `runtime.permission_failure`, `runtime.isolation_terminated`, `runtime.isolation_verification_failure`, `runtime.resilience_corruption_detected`, `runtime.resilience_cleanup`, `runtime.platform_cleanup`, `runtime.platform_corruption_detected` |
| `application` | events named `app.*` only | none beyond the `app.*` rule |

The S7 execution-isolation events are emitted by the runtime process boundary
through the same trusted runtime audit path when an audit sink is configured:
`runtime.isolation_policy_denied` on policy validation/launch denial,
`runtime.isolation_launch` on launch transition and successful launch,
`runtime.isolation_launch_failed` on launch failure,
`runtime.isolation_limit_exceeded` when a limit termination is classified
(for example `wall_timeout`), `runtime.isolation_capability_revoked` when a
capability revoke/expiry/release terminates the isolated tree, and
`runtime.isolation_cleanup` on teardown. `runtime.isolation_terminated` and
`runtime.isolation_verification_failure` are reserved catalog names without a
current emitter. In required audit mode, a pre-launch or post-launch required
isolation event delivery failure makes the isolated operation fail closed with
`-NRQ_ISO_ERR_AUDIT`. Isolation audit records never include environment
variable values or secrets.

The S8 secure IPC events are emitted through the same trusted runtime path when
an audit sink is configured: `runtime.ipc_listen`, `runtime.ipc_connect_attempt`,
`runtime.ipc_auth_success`, `runtime.ipc_auth_failed`,
`runtime.ipc_session_established`, `runtime.ipc_integrity_failure`,
`runtime.ipc_replay_rejected`, `runtime.ipc_message_rejected`,
`runtime.ipc_key_rotated`, `runtime.ipc_delegation_granted`,
`runtime.ipc_delegation_denied`, `runtime.ipc_delegation_used`,
`runtime.ipc_session_revoked`, `runtime.ipc_session_closed` and
`runtime.ipc_session_expired`. All fifteen `runtime.ipc_*` catalog names have
an emitter in `1.276-beta`. Resources are hashed by the trusted path, and IPC
records never include channel keys, session keys, nonces, credentials or
payload contents. In required audit mode a required IPC event delivery failure
fails the operation closed with `-NRQ_IPC_ERR_AUDIT`.

The S9 resilience events are emitted through the same trusted runtime path when
an audit sink is configured: `runtime.resilience_task_cancelled`,
`runtime.resilience_task_timed_out`, `runtime.resilience_deadline_set`,
`runtime.resilience_scope_cancelled`, `runtime.resilience_supervisor_restart`,
`runtime.resilience_supervisor_gave_up`,
`runtime.resilience_supervisor_cancelled`,
`runtime.resilience_supervisor_shutdown`,
`runtime.resilience_admission_rejected`, `runtime.resilience_degraded`,
`runtime.resilience_recovering`, `runtime.resilience_recovered`,
`runtime.resilience_queue_rejected` and
`runtime.resilience_authority_rejected`. Fourteen of the sixteen
`runtime.resilience_*` catalog names have an emitter in `1.279-beta`;
`runtime.resilience_corruption_detected` and `runtime.resilience_cleanup` are
reserved catalog-only names without a current emitter (S9 has no durable
resilience state corruption detector or separate cleanup subsystem). Resources
are opaque labels or domain names hashed by S5, and records never include task
payloads, queue item values, capability/key/session handles, secrets or raw
application data. Required-mode delivery failure blocks documented protected
rejections, admission transitions and supervisor restarts with
`-NRQ_RESILIENCE_ERR_AUDIT`; cleanup and cancellation on shutdown still proceed
best-effort. Successful authority checks and normal successful acquire/release
paths emit no resilience audit event.

The S10 platform-security events are emitted through the same trusted runtime
path when an audit sink is configured: `runtime.platform_policy_denied`,
`runtime.platform_policy_required_unavailable`,
`runtime.platform_identity_verified`, `runtime.platform_identity_rejected`,
`runtime.platform_token_created`, `runtime.platform_token_restricted`,
`runtime.platform_privilege_removed`, `runtime.platform_process_launch`,
`runtime.platform_process_launch_failed`, `runtime.platform_handle_denied`,
`runtime.platform_file_opened`, `runtime.platform_file_denied`,
`runtime.platform_environment_filtered` and
`runtime.platform_environment_denied`. Fourteen of the sixteen
`runtime.platform_*` catalog names have an emitter in `1.283-beta`;
`runtime.platform_cleanup` and `runtime.platform_corruption_detected` are
reserved catalog-only names without a current emitter (S10 has no separate
cleanup or durable corruption-detection subsystem, and tests verify these names
are not emitted). Resources are fixed labels, counts or hashed values; records
never include tokens, SIDs, environment variable values, raw paths or secrets.
Required-mode delivery failure on protected platform operations (token
creation, secure launch, file open and identity capture) fails closed with
`-NRQ_PLATFORM_ERR_AUDIT`. Ordinary non-privileged process execution and
memory-only policy/path queries emit no platform audit event.

In particular, the compiler emits the S6 supply-chain `compiler.*` events
through `nrq_audit_emit_compiler_event` when an audit sink is configured. That
API fixes the origin, component and category to `compiler`, accepts only exact
catalog `compiler.*` names, hashes the `resource` argument with SHA-256 before
persistence and carries no runtime authority field. A configured delivery
failure is returned to the compiler, which fails the operation closed; an
unconfigured sink returns `NRQ_AUDIT_ERR_NOT_CONFIGURED` and records no event.
The four earlier `compiler.*` names remain catalog-only: ordinary compiler
diagnostics and NVE verifier circuits are not audited, and NVE runtime
evidence still comes from the runtime guard/rejection paths listed above.
Likewise, a catalog-only name does not mean the corresponding failure is
silently unobserved by its component's own error or status path; it means no
audit record is written for that name.

Application events are optional telemetry. `nrq_audit_emit_application` /
`audit.emit_application` fix the origin to `application` and the
component/category to `application`; runtime-originated event names and
components are rejected. Untrusted application code cannot impersonate runtime
evidence.

## 2. Confidentiality and data minimization

- The runtime never records secret contents, raw key material, plaintext or
  sensitive payloads. Keys passed to `configure_runtime` are copied into
  runtime memory and never written to the log, diagnostics or stdout.
- For application events, the `resource` argument is hashed with SHA-256
  before persistence and stored as `sha256:<hex>`. Raw paths, identifiers or
  values are not stored. Runtime events hash their resource the same way.
- Required string fields are restricted to safe printable ASCII without
  whitespace, quotes, backslashes or control characters. Invalid fields are
  rejected before any record is appended.
- Do not pass secret payloads in any application event field; audit records are
  designed to minimize data, not to serve as a secret or payload store.
- `audit.forget_keys()` best-effort zeroizes runtime-held key copies (active
  keys, historical verification rings and pending registration keys) during
  deterministic teardown. It cannot erase copies held by callers, the OS, logs
  or external backups.

## 3. Standard-library API (`lib/std/audit.nrqba`)

All operations are synchronous and process-wide. Configuration and log reading
are runtime-mediated through S2 capabilities.

| Function | Authority binding | Behavior |
|---|---|---|
| `audit.available() -> bool` | none | True when this runtime build supports structured auditing |
| `audit.configure_runtime(authority, log_path, record_key_hex, anchor_path, anchor_key_hex, max_records, max_archives, sync_mode, required_mode) -> Result<bool, int>` | `audit.configure` / capability `audit.admin` / exact `log_path` | Configures the process sink. Key strings are 32..128 hex characters (16..64 key bytes); `anchor_key_hex` is required when `anchor_path` is non-empty. Returns an explicit `Err(code)` on authority or runtime failure |
| `audit.read_runtime(authority, log_path) -> Result<string_owned, int>` | `audit.read` / capability `audit.read` / exact `log_path` | Reads the active log file bytes as a caller-owned string. Archives are separate resources and are not concatenated |
| `audit.status_runtime(authority) -> Result<AuditStatus, int>` | `audit.status` / capability `audit.read` / resource `"status"` | Returns a consistent status snapshot |
| `audit.emit_application(event, outcome, reason, operation, resource, correlation) -> Result<bool, int>` | none | Emits an optional `app.*` event. `Err` when unconfigured, invalid, closed or backpressured |
| `audit.forget_keys() -> Result<bool, int>` | none | Best-effort zeroizes and discards runtime-held record and anchor keys |

`AuditStatus` exposes `flags`, `records`, `dropped_mandatory`,
`dropped_optional`, `last_error`, `anchor_seq` and `rotation_count`. Status flag
bits are:

| Bit | Constant | Meaning |
|---|---|---|
| `1` | `NRQ_AUDIT_STATUS_CONFIGURED` | A sink is configured and open |
| `2` | `NRQ_AUDIT_STATUS_REQUIRED` | Failed mandatory delivery blocks protected operations |
| `4` | `NRQ_AUDIT_STATUS_DEGRADED` | Storage, checkpoint, backpressure or integrity failure occurred |
| `8` | `NRQ_AUDIT_STATUS_ANCHORED` | The configured external anchor verified |
| `16` | `NRQ_AUDIT_STATUS_UNCONFIGURED_EVENTS` | Mandatory events arrived while unconfigured |
| `32` | `NRQ_AUDIT_STATUS_CLOSED` | The sink was closed by shutdown |
| `64` | `NRQ_AUDIT_STATUS_RECOVERED_TAIL` | A torn trailing record was truncated during configuration/recovery |

The stdlib error constants are negative values matching the runtime ABI:
`error_invalid` `-1`, `error_config` `-3`, `error_integrity` `-6`,
`error_key` `-7`, `error_rollback` `-8`, `error_truncated` `-9`,
`error_corrupt` `-10`, `error_version` `-11`,
`error_not_configured` `-13`, `error_reader_denied` `-15`. Other runtime codes
(`-2` unsupported, `-4` storage, `-5` backpressure, `-12` closed, `-14`
locked, `-16` redacted, `-17` entropy) and capability authority codes (`-1`
through `-11`) are returned as negative integers.

### Ownership and lifetime

- `read_runtime` returns a `string_owned` value that the caller owns; the
  runtime buffer is converted and freed before returning.
- Runtime capabilities are registry-backed process-local handles. They are not
  portable credentials and must not be serialized or persisted.
- Configuration, keys and shutdown state are process-wide. Reconfiguring an
  accepting sink replaces the active configuration; invalid reconfigure
  arguments leave the existing verified sink active.
- `forget_keys()` leaves configuration and the output path in place, but later
  emits fail with `NRQ_AUDIT_ERR_KEY` and verification reports unknown key until
  keys are re-registered or the sink is reconfigured.
- `nrq_audit_shutdown()` is best-effort teardown: it flushes, appends a
  shutdown record when possible, attempts a final checkpoint, closes the sink
  and returns success. Any shutdown persistence failure is reported through
  status (`DEGRADED`/`last_error`) rather than the return code.

### Thread and async semantics

- All public audit operations are synchronous, blocking calls serialized by the
  process audit lock. Emits from multiple threads produce one valid global
  sequence chain; there is no per-thread buffer that can reorder records.
- Status, verification and persistence observe one consistent lock-protected
  state. Long durable writes hold the lock for their duration; there is no
  background queue or hidden async delivery.
- There are no async-specific audit wrappers. Calling synchronous audit APIs
  from async code blocks that task; schedule critical audit calls deliberately
  and avoid holding unrelated locks across durable writes.
- A crash between records can leave a torn tail. On the next configure the
  runtime validates the complete chain, truncates only an incomplete trailing
  record, records an `audit.recovery` transition and continues the sequence.
  Corrupt interior records, chain/MAC mismatches, duplicate IDs and key
  failures are rejected explicitly.

## 4. Storage, rotation, retention and backpressure

- Durable append opens the log with an exclusive writer lock; a second process
  attempting the same log fails explicitly with `NRQ_AUDIT_ERR_LOCKED`.
- Records are appended as one line each and synced before success is reported
  in `NRQ_AUDIT_SYNC_DURABLE` mode. `NRQ_AUDIT_SYNC_NONE` writes through the OS
  cache without per-record synchronization and is intended only for optional,
  lower-assurance paths.
- `max_records > 0` with `max_archives == 0` applies backpressure when the
  record limit is reached; the emit returns `NRQ_AUDIT_ERR_BACKPRESSURE` and is
  counted. `max_archives > 0` rotates the active log to `<log>.1`, shifts
  older archives upward and deletes archives above the configured limit.
  `max_archives > 0` requires `max_records > 0`.
- Explicit rotation via `nrq_audit_rotate_log()` appends an `audit.rotation`
  event, moves the active file to `<log>.1` and continues the same global
  sequence and MAC chain.
- Retention policy is deletion, not tamper prevention: when the oldest
  archive is removed by the limit, verification reports the missing prefix
  (`NRQ_AUDIT_ERR_TRUNCATED`) explicitly as a detectable gap. Configure a
  retention policy compatible with your verification requirements.
- Storage failures (missing parent, permission denied, read-only log, lock
  contention, checkpoint write failure) are returned explicitly and reflected
  in status. A failed write is never reported as successful persistence.
  Shutdown remains best-effort and does not hide failures through its status.

## 5. Integrity, authenticity and independent checkpoints

Each record carries an HMAC-SHA256 tag chained to the previous record's MAC,
using the active record key. Key IDs are derived from the keys (`rk-...` for
record keys, `ak-...` for anchor keys). `nrq_audit_rotate_key` and
`nrq_audit_rotate_anchor_key` install a new active key while retaining previous
keys in the verification ring so historical records remain verifiable.
Historical keys can be registered explicitly (`nrq_audit_register_key`,
`nrq_audit_register_anchor_key`) before configure.

A local HMAC chain proves consistency only while the record key remains
trusted. It does **not** prevent an attacker who can rewrite the log and every
locally stored key/checkpoint from replacing the entire history. S5 therefore
supports independent checkpoints/trust anchors:

| C API | Purpose |
|---|---|
| `nrq_audit_checkpoint()` | Appends a checkpoint event and atomically writes/updates the configured external anchor |
| `nrq_audit_export_checkpoint(path)` | Writes a signed checkpoint copy without changing the configured anchor |
| `nrq_audit_verify_checkpoint(path, anchor_key, len, out)` | Verifies a signed checkpoint offline, without touching the configured log |
| `nrq_audit_checkpoint_info(out)` | Reads and authenticates the configured anchor |
| `nrq_audit_verify(out)` | Verifies retained archives oldest-to-newest plus the active log, record chain, HMACs, unique IDs, key availability and configured anchor agreement |

Checkpoint files use canonical text, version `v:1`, a SHA-256 `log_id`
binding, sequence, chain head MAC, record key ID, timestamp, anchor key ID and
HMAC-SHA256 tag. Writes use a temporary file, atomic replace and durability
sync. An anchor that is ahead of local history, disagrees with the local chain
or belongs to another log is rejected (`NRQ_AUDIT_ERR_ROLLBACK`,
`NRQ_AUDIT_ERR_TRUNCATED`, `NRQ_AUDIT_ERR_INTEGRITY` depending on the case):
this detects rollback, truncation, deletion gaps and complete log replacement
when the checkpoint is held outside the attacker's control.

Guarantees depend on where the anchor and anchor key live:

- **Independently held/anchored:** exporting or storing checkpoints outside the
  host or under separate authority allows rollback, truncation and replacement
  detection even if the local log and record key are rewritten.
- **Locally anchored:** detects accidental or partial tampering and rollback
  against the local anchor, but an attacker who controls the host, log, anchor
  and keys can rewrite all of them together.
- **No anchor configured:** verification succeeds with
  `NRQ_AUDIT_VERIFY_UNANCHORED`. Only local chain consistency is shown; no
  rollback or complete-replacement guarantee is claimed.
- **Anchor unavailable/missing:** verification reports
  `NRQ_AUDIT_VERIFY_UNANCHORED` rather than claiming protection. Reconfiguring
  over honest local state regenerates a missing anchor; a malformed configured
  anchor is rejected explicitly and blocks configure/checkpoint inspection
  until restored.

Verification flags report `ANCHORED`, `UNANCHORED`, `ANCHOR_AHEAD` and
`TAIL_AFTER_ANCHOR`. A verified tail after the checkpoint is normal when
records were appended since the last checkpoint, provided the anchor prefix
still matches.

## 6. Required mode and failure behavior

- Optional application events fail explicitly when auditing is unconfigured,
  closed or backpressured, increment `dropped_optional` where applicable, and
  never affect unrelated operations.
- Mandatory security events (capability decisions, secure-memory lifecycle,
  crypto lifecycle/failures, NVE runtime guard enforcement, runtime lifecycle)
  are generated
  by trusted runtime components through an internal bridge, not by public
  application calls. If they cannot be delivered they increment
  `dropped_mandatory`; a nonzero count means some mandatory event was not
  recorded even if the protected operation returned success.
- In `required_mode`, failed mandatory delivery fails the calling mediated
  operation with `NRQ_CAP_ERR_AUDIT` (`-11`) and marks the sink degraded.
  Capability revocation and release still take effect fail-safe before audit
  delivery and report `-11` if mandatory evidence could not be written. Audit
  delivery failure never silently appears as successful persistence.
- Invalid runtime component event arguments are rejected before appending,
  mark the sink degraded and count as a dropped mandatory event.

## 7. Environment auto-configuration

When no explicit configuration has been performed, the first audit operation
may auto-configure from environment variables (read once per process):

| Variable | Meaning |
|---|---|
| `NIRQOBA_AUDIT_PATH` | Log path; absent means auto-configuration is inactive |
| `NIRQOBA_AUDIT_KEY` | Required hex HMAC key (16..64 bytes) |
| `NIRQOBA_AUDIT_ANCHOR_PATH` | Optional external checkpoint path |
| `NIRQOBA_AUDIT_ANCHOR_KEY` | Required hex anchor key when anchor path is set |
| `NIRQOBA_AUDIT_MAX_RECORDS` | Nonnegative record limit (`0` means unlimited) |
| `NIRQOBA_AUDIT_MAX_ARCHIVES` | Nonnegative archive limit; requires a positive record limit |
| `NIRQOBA_AUDIT_SYNC` | `0` (`SYNC_NONE`) or `1` (`SYNC_DURABLE`, default) |
| `NIRQOBA_AUDIT_REQUIRED` | `0` or `1` |
| `NIRQOBA_AUDIT_OLD_KEYS` | Comma-separated historical record HMAC keys (hex) |
| `NIRQOBA_AUDIT_OLD_ANCHOR_KEYS` | Comma-separated historical anchor keys (hex) |

Malformed values, missing required keys or invalid retention combinations fail
closed: the sink is not configured, no log is created, and status reports the
explicit configuration error. Auto-configured `audit.init` records carry
`detail:1`; explicit configuration carries `detail:0`.

## 8. Capability integration

Audit administration and reading require explicit S2 runtime capability
grants:

| Runtime operation | Required capability | Resource |
|---|---|---|
| `audit.configure` | `audit.admin` | exact `log_path` |
| `audit.read` | `audit.read` | exact `log_path` |
| `audit.status` | `audit.read` | `"status"` |

Missing, revoked, expired, released, wrong-operation or wrong-resource
authorities fail closed with the corresponding `NRQ_CAP_ERR_*` code and emit
capability authorization/denial evidence into the active sink. Invalid hex key
text during `audit.configure` emits `capability.operation_failed` with
`audit_key_invalid` or `audit_anchor_key_invalid` before returning
`NRQ_AUDIT_ERR_INVALID`. Capability bind/attenuate/revoke/release and mediated
authorization/operation outcomes emit trusted `capability.*` evidence; events
for audit operations themselves avoid recursive logging.

## 9. Platform qualification, performance and limits

- **Windows x86_64** (`RelWithDebInfo`) is the qualified target for S5. The
  runtime uses the compile-time selected S4 provider (Windows CNG/BCrypt) for
  SHA-256, HMAC-SHA256 and CSPRNG.
- **Linux** storage and runtime sources are mirrored, but Linux behavior is
  **not** qualified in this milestone.
- Debug configuration is unsupported by design.
- Benchmarks and recorded Windows x64 results are in `benchmarks/audit_s5/`
  (`results-1.254-beta.json`): trusted unconfigured emit (~665 ns/event),
  `SYNC_NONE` generation (~9.5 µs/event, ~105k events/s; p95 batch latency
  27.0 ms per 2,000 events), durable persistence (~533 µs/event, ~1.88k
  events/s), verification (~72.9 ms for 5,001 records, ~68.6k records/s; p95
  77.8 ms), storage growth (~608 bytes/record), 4-thread emits (~113k
  events/s; p95 19.6 ms per 2,000 events), checkpoint (~0.99 ms median, p95
  1.63 ms) and export+verify (~5.12 ms median, p95 5.78 ms). Percentiles are
  nearest-rank values over recorded batch samples, not per-call latencies.
  These are single-host observations, not portable performance guarantees.
- Key zeroization is best-effort only. Log durability depends on the storage
  device, filesystem and OS honoring flush semantics. Local-only anchors do not
  protect against an attacker who controls the whole host and all keys.
- The runtime records evidence; it does not enforce policy, prevent log
  deletion by a privileged host administrator beyond checkpoint detection,
  guarantee timestamps against clock manipulation, or protect against an
  attacker who controls every trust anchor and key.
