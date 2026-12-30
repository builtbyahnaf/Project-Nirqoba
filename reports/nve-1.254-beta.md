# NVE S5 Structured Security Auditing and Tamper Evidence Qualification (`1.254-beta`)

## Release identity and repository integrity

- **Baseline:** `efd1c3d8` (`1.247-beta`, S4 complete and verified
  before changes).
- **Commit range:** `efd1c3d8..HEAD`; **52 commits including this report
  commit** (51 commits before it), starting at `5c70e38a` and ending at
  `18454af8` before this report. All commits are conventional atomic commits
  with explicit staged paths and no AI attribution or co-author trailers. No
  push, tag or release was performed.
- **Version label:** `1.247-beta` -> `1.254-beta` (`CMakeLists.txt` line
  11 only); numeric project version remains `0.431.0`. The rebuilt compiler
  reports `Nirqoba version 1.254-beta`.
- **Working tree preservation:** all pre-existing unrelated dirty/untracked
  work was left untouched. The status count went from 107 to 106 porcelain
  entries solely because the untracked S5 `docs/stdlib/audit.md` was committed;
  the pre-existing deletion of the old `docs/VERSION_LOG_v2.md` and all other
  unrelated entries remain. Only explicit S5 paths were staged. Existing
  `docs/nve/THREAT_MODEL.md` was not modified, staged or committed.
- **Confidentiality:** no threat model, attack matrix, vulnerability
  inventory, exploit note, attack-path analysis, security workpaper or
  equivalent document was created, copied, staged or committed inside the
  Nirqoba project directory during S5. No threat-related workpaper was created
  for S5; therefore there is no workpaper location to report.

## Delivered architecture and API

### Event schema, canonical encoding and catalog

`runtime/include/nirqoba/runtime/audit.h` defines the public C ABI;
`runtime/src/audit_schema.*` implements schema version `v:1`, validation and
deterministic canonical JSON Lines serialization. Each record has fixed field
order and includes schema version, unique sequence-derived event ID, global
sequence, wall-clock timestamp, monotonic clock/boot identity and process ID,
origin/component/category/event, outcome, reason, operation, SHA-256-hashed
resource, authority, correlation and explicit absent sentinels
(`correlation:""`, `detail:0`). The strict parser rejects malformed,
reordered, non-canonical, duplicate-ID and unsupported-version records rather
than guessing semantics.

Runtime-originated events are emitted only through the internal trusted bridge
(`runtime/src/audit_internal.h`). Public application emission fixes origin and
component/category to `application` and permits only `app.*` names, so
application code cannot impersonate runtime evidence.

The schema catalog contains both emitted and reserved names. The actual
`1.254-beta` coverage boundary, verified against runtime source, is:

| Component | Emitted in `1.254-beta` | Catalog-only / reserved names |
|---|---|---|
| `capability` | `capability.bind`, `capability.attenuate`, `capability.revoke`, `capability.release`, `capability.authorization` (including denied outcomes), `capability.operation_failed` | `capability.operation_denied` |
| `secret` | `secret.secure_allocate`, `secret.secure_allocate_failure`, `secret.secure_duplicate`, `secret.secure_release`, `secret.secure_zero`, `secret.copy_rejected` | `secret.copy`, `secret.declassify`, `secret.access_denied` |
| `crypto` | `crypto.key_generate`, `crypto.key_import`, `crypto.key_rotate`, `crypto.key_revoke`, `crypto.key_destroy`, `crypto.key_export_denied`, `crypto.aead_auth_failure`, `crypto.certificate_verify_failure`, `crypto.signature_verify_failure`, `crypto.csprng_failure`, `crypto.provider_failure` | `crypto.policy_violation` |
| `compiler` | none | `compiler.verification_failure`, `compiler.security_policy_violation`, `compiler.ffi_trust_failure`, `compiler.dependency_trust_failure` |
| `runtime` | `audit.init`, `audit.recovery`, `audit.rotation`, `audit.checkpoint`, `audit.shutdown`, `runtime.init`, `runtime.nve_guard_rejected`, `runtime.nve_rejection`, `runtime.nve_enforcement_error`, `runtime.nve_resource_limit` | `audit.integrity_failure`, `audit.delivery_failure`, `audit.rollback_detected`, `audit.truncation_detected`, `runtime.shutdown`, `runtime.provider_failure`, `runtime.permission_failure` |
| `application` | `app.*` only | none beyond the `app.*` rule |

Compiler diagnostics are **not** audited in this milestone; NVE evidence comes
from runtime guard/rejection paths. No comprehensive coverage of
uninstrumented runtime, compiler or platform components is claimed. Catalog
only names are reserved schema entries, not silent claims that a component is
instrumented.

### Integrity, authenticity and independent checkpoints

Each record carries an HMAC-SHA256 tag chained over the previous record's MAC
using the active record key. Key IDs are derived from key material. Record-key
and anchor-key rotation install new active keys while retaining historical
keys in verification rings so earlier records/checkpoints remain verifiable.

`nrq_audit_verify` verifies retained archives oldest-to-newest followed by the
active log: canonical encoding, schema version, sequence and MAC chain,
duplicate IDs, key availability and configured anchor agreement. Checkpoints
are canonical signed `v:1` files binding log ID, sequence, chain head,
record-key ID, timestamp and anchor-key ID, written via temporary file +
atomic replace + durability sync. `nrq_audit_export_checkpoint` and
`nrq_audit_verify_checkpoint` allow independently held/offline checkpoints.

Guarantees depend on the anchor trust boundary:

- **Independently held/anchored:** rollback, truncation, deletion gaps and
  complete log replacement are detectable even if the local log and record key
  are rewritten.
- **Locally anchored:** detects accidental or partial tampering and rollback
  against the local anchor, but an attacker controlling the host, log, anchor
  and keys can rewrite them together.
- **No anchor configured:** verification succeeds as explicitly unanchored; no
  rollback or complete-replacement guarantee is claimed.
- **Anchor unavailable/missing:** reported as unanchored; a malformed configured
  anchor fails explicitly.
- **Global non-claim:** local hash chains do not prevent full log replacement
  or protect against an attacker who controls all trust anchors and keys.

### Storage, durability, recovery, retention and backpressure

`runtime/src/audit_storage_windows.cpp` and the Linux source mirror implement
exclusive writer locking, one-line appends, durability flush before reporting
success in `NRQ_AUDIT_SYNC_DURABLE`, and OS-cached writes in
`NRQ_AUDIT_SYNC_NONE`. Configuration validates an existing chain, truncates
only an incomplete trailing record, emits `audit.recovery` and continues the
sequence. Corrupt interior records, chain/MAC mismatches, duplicate IDs and key
failures are rejected explicitly.

Record limits without archives return counted backpressure; archive retention
rotates to `<log>.1`, shifts older archives and deletes archives above the
limit, making deleted history detectable as a missing prefix during
verification. Storage, permission, lock, checkpoint-write and backpressure
failures are surfaced through return codes and status. `nrq_audit_shutdown`
flushes, emits `audit.shutdown` when possible, attempts a final checkpoint and
reports persistence failures through degraded status rather than hiding them.

Mandatory trusted events that cannot be delivered increment
`dropped_mandatory`. In `required_mode`, failed mandatory delivery fails the
calling mediated operation with `NRQ_CAP_ERR_AUDIT` (`-11`) and marks the
sink degraded. Capability revocation/release still take effect fail-safe before
audit delivery. Optional application events fail explicitly when unconfigured,
closed or backpressured and do not alter unrelated operations.

### Confidentiality and redaction

The runtime never records secret contents, raw key material, plaintext or
sensitive payloads. Keys are copied into runtime memory and never written to
the log, diagnostics or stdout. Resources are hashed with SHA-256 before
persistence; string fields permit only safe printable ASCII without whitespace,
quotes, backslashes or control characters. Malformed environment
auto-configuration values, missing required keys or invalid retention
combinations fail closed without creating a log. `audit.forget_keys()` (and
runtime teardown) best-effort zeroizes active, historical and pending runtime
key copies; copies held by callers, the OS, external backups or hardware are
outside that guarantee.

### Capability-mediated standard-library API

`lib/std/audit.nrqba` exposes synchronous, process-wide wrappers over the C
ABI:

| Operation | Authority binding | Notes |
|---|---|---|
| `audit.configure_runtime` | `audit.configure` / capability `audit.admin` / exact `log_path` | Copies keys, configures sink; invalid key text emits `capability.operation_failed`; failed configure leaves prior valid sink active |
| `audit.read_runtime` | `audit.read` / capability `audit.read` / exact `log_path` | Reads active log bytes as caller-owned string; archives separate |
| `audit.status_runtime` | `audit.status` / capability `audit.read` / resource `"status"` | Consistent status/flags/counters snapshot |
| `audit.emit_application` | none | Optional `app.*` event; explicit error when unconfigured/closed/backpressured |
| `audit.forget_keys` | none | Best-effort zeroization/discard of runtime key rings |

Missing, revoked, expired, released, wrong-operation or wrong-resource
authorities fail closed with the corresponding capability error and produce
capability authorization/denial evidence into the active sink. Audit
operations avoid recursive logging for themselves. Key strings are validated as
16..64 key bytes in hex, and anchor key is required whenever an anchor path is
configured.

### Component integration

- **Capability:** bind, attenuate, revoke, release, authorization decisions,
  denial outcomes and mediated operation failures emit trusted evidence.
- **Secret:** secure allocation/failure, duplicate, release, zero and rejected
  copy paths emit evidence without altering allocator validation, zeroization
  or failure semantics.
- **Crypto:** key generate/import/rotate/revoke/destroy, export denial, AEAD
  authentication failure, certificate/signature verification failure, CSPRNG
  failure and provider failure emit evidence; no key bytes or payloads are
  recorded.
- **NVE runtime:** guard rejection, reject-guard denial, enforcement error and
  resource-limit paths emit runtime evidence before fixed diagnostics/fatal
  semantics remain authoritative.
- **Runtime lifecycle:** `runtime.init` and audit
  init/recovery/rotation/checkpoint/shutdown events are emitted; Windows and
  Linux runtime lifecycle sources are mirrored, with Windows only qualified.

## Validation results (Windows x64 `RelWithDebInfo`)

- **Build and version:** `scripts/build.ps1 -Configuration RelWithDebInfo
  -Target nirqoba` succeeded; `nirqoba version` and `nirqoba --version`
  report `Nirqoba version 1.254-beta`. The focused unit, environment and
  capability-runtime test targets were rebuilt against the current runtime
  before running the tests below. Runtime configuration parity check passed
  (502 invariant checks present in both configurations).
- **Audit unit filter:** `nirqoba_unit_tests.exe Audit` **61/61 passed**,
  covering schema/catalog/field safety, canonical encoding/parsing, storage
  primitives, component instrumentation and runtime chain/recovery/checkpoint/
  key/configuration/concurrency cases.
- **Audit environment suite:** `nirqoba_audit_env_test.exe` **passed**.
- **Capability runtime:** full `nirqoba_capability_runtime_test.exe` **21/21
  passed**, including the six audit/required-mode/redaction cases.
- **Focused S5 integration:** filter `nve_audit_` **4/4 passed**
  (`nve_audit_configure_requires_admin`,
  `nve_audit_runtime_denials_redaction`, `nve_audit_runtime_mediated`,
  `nve_audit_runtime_required_failure`).
- **Adjacent regressions:** `CryptoRuntimeTest` **21/21 passed**;
  `AllocatorTest` **74/74 passed**; integration filter
  `nve_secret_|nve_capability_runtime|nve_crypto` **114/114 passed**.
- **Scope of validation:** these focused and adjacent checks were run after the
  final runtime/version rebuild. A full repository unit/integration run and
  Linux runtime tests were not performed in this session and are not claimed.

## Performance and storage findings

Recorded by `benchmarks/audit_s5/benchmark.cpp` into
`benchmarks/audit_s5/results-1.254-beta.json` on Windows x64
`RelWithDebInfo`. Percentiles are nearest-rank values over timed batch
samples (not individual record calls); `median_ms` is p50. All values are
single-host observations, not portable guarantees.

| Scenario | Samples | Median | p95 | p99 | Derived rate/size |
|---|---:|---:|---:|---:|---|
| Unconfigured trusted emit (100,000 events/batch) | 20 batches | 66.533 ms | 75.394 ms | 101.541 ms | 665.3 ns/event; 2,000,000 dropped mandatory |
| `SYNC_NONE` generation (2,000 application events/batch) | 20 batches | 18.969 ms | 27.049 ms | 34.694 ms | 9,484.3 ns/event; 105,437.7 events/s |
| `SYNC_DURABLE` persistence (200 events/batch) | 10 batches | 106.530 ms | 129.962 ms | 129.962 ms | 532,649.8 ns/event; 1,877.4 events/s |
| Verification (5,001 records) | 20 runs | 72.908 ms | 77.826 ms | 78.261 ms | 14,578.8 ns/record; 68,593.0 records/s |
| 4-thread emits (4 x 500 events) | 20 runs | 17.671 ms | 19.639 ms | 19.676 ms | 113,183.0 events/s |
| Checkpoint emission | 20 runs | 0.993 ms | 1.629 ms | 1.736 ms | chain record + signed anchor write |
| Export + offline verify checkpoint | 20 runs | 5.124 ms | 5.776 ms | 5.796 ms | standalone checkpoint path |
| Storage growth | 1,000 trusted events | — | — | — | 607.9 bytes/record average; chain total 3,466,620 bytes for 5,001 records |

Observations: unconfigured trusted emission remains a sub-microsecond fast path
and is observable through the mandatory-drop counter. Durable persistence is
dominated by per-record flush latency; buffered generation and serialized
4-thread emission are an order of magnitude faster. Verification scales
roughly linearly with record count and includes canonical parsing, key lookup,
HMAC chain checks and anchor agreement. Checkpoint writes are sub-millisecond
at this chain length, while export+verify includes signed-file write,
atomic-replace and independent verification. Storage growth is dominated by
the fixed canonical field set and HMAC metadata rather than application payload
size; application resources are stored as SHA-256 digests. These are
single-host observations affected by filesystem/OS cache and device behavior.

## Platform qualification

- **Qualified:** Windows x86_64 (`x86_64-pc-windows-msvc`),
  `RelWithDebInfo`, using the compile-time selected Windows CNG/BCrypt S4
  provider for SHA-256/HMAC-SHA256/CSPRNG and the Windows audit storage layer.
- **Not qualified:** Linux audit storage/runtime sources are mirrored in the
  source tree but no Linux runtime tests or performance numbers were produced
  in this milestone. Debug configuration is unsupported by design. No other
  platform is claimed.

## Remaining limitations and explicit non-claims

- Local HMAC chains prove consistency only under the trust boundary of the
  record key; they do not prevent complete log replacement by an attacker who
  can rewrite the log and every locally stored key and checkpoint. Rollback,
  truncation and replacement detection require an independent checkpoint trust
  anchor outside the attacker's control.
- No protection is claimed against an attacker who controls every trust
  anchor, key, checkpoint, host and log. Timestamps are not protected against
  clock manipulation.
- Coverage is limited to the instrumented emitters listed above. `compiler.*`
  entries and other catalog-only names are reserved and have no current
  emitter; compiler diagnostics and other uninstrumented components are not
  comprehensively audited.
- Storage durability depends on the storage device, filesystem and OS honoring
  flush/atomic-replace semantics. Key zeroization is best-effort only.
- Audit logging is synchronous/blocking and serialized by the process audit
  lock; there is no background delivery queue. Application APIs do not
  provide an async-specific audit interface.
- Benchmark numbers are single-host measurements for this milestone, not
  portable performance guarantees. Full repository and Linux test runs were
  not performed for this report.
