# NVE S8 Secure IPC and Inter-Process Trust Qualification (`1.276-beta`)

## Release identity and repository integrity

- **Baseline:** `c6c6ed13712fb97406814b2eea8707ea3c7ae5b4` (`1.268-beta`, S7
  complete and verified before S8 changes).
- **Commit range:** `c6c6ed13712fb97406814b2eea8707ea3c7ae5b4..HEAD`; **57
  commits including this report commit** (56 commits before it), starting at
  `e69a29a0` and ending at `fd72b4a2` before this report. All commits are
  conventional atomic commits on parent `main` with explicit staged paths and
  no AI attribution or co-author trailers. No push, tag, publish or release was
  performed.
- **Version label:** `1.268-beta` -> `1.276-beta` (`CMakeLists.txt` line 11
  only); numeric project version remains `0.431.0`.
- **Working tree preservation:** all pre-existing unrelated dirty/untracked
  work was left untouched (the same 38 porcelain entries remain, including
  pre-existing modified/deleted files and untracked `.kilo/`, `tools/` and
  `project_context/SECURITY_ENGINEERING_REVISED.md`). Only explicit S8 paths
  were staged; `git add -A` was never used.
- **Confidentiality:** no threat model, attack matrix, vulnerability
  inventory, exploit note, attack-path analysis, security workpaper or
  equivalent document was created, copied, staged or committed inside the
  Nirqoba repository during S8. Such material remains only in the private
  external workpaper at `/tmp/nirqoba-s8-workpaper.md`, outside the repository
  and not part of any commit or release deliverable. This report gives only
  that external location and a high-level completion status; it contains no
  sensitive analysis.

## Delivered architecture and API

### Transport abstraction and lifecycle

The public ABI is in `runtime/include/nirqoba/runtime/ipc.h`; the internal
transport contract is in `runtime/src/ipc_transport.h`.

- **Windows x86_64 (qualified):** `runtime/src/ipc_transport_windows.cpp` uses
  local named pipes under `\\.\pipe\<endpoint_name>`. Each instance carries a
  security descriptor granting access only to the creating user's SID and
  `LocalSystem`, `PIPE_REJECT_REMOTE_CLIENTS`, duplex byte mode, overlapped
  I/O, and `FILE_FLAG_FIRST_PIPE_INSTANCE` on creation. The listener
  pre-creates its next instance. Timeouts cancel pending I/O with
  `CancelIoEx` and wait for completion; partial reads/writes are bounded and a
  write failure/timeout after transmission starts marks the session failed to
  avoid frame-boundary ambiguity. `server_close` stops accepting while
  existing sessions remain valid until closed, revoked or freed.
- **Linux x86_64 mirror (source-only, unqualified):**
  `runtime/src/ipc_transport_linux.cpp` mirrors the contract with a
  `/tmp/nirqoba-ipc-<uid>/` directory owned by the current uid with mode
  `0700`, socket mode `0600`, `SO_PEERCRED` and `/proc/<pid>/exe` hashing.
  This file is in the Linux build source list but was **not compiled or run**
  on a Linux host during `1.276-beta`.
- **Ownership and cleanup:** `close` releases OS resources and keys while
  leaving wrapper storage for `free`; sessions own their connection wrappers.
  Stdlib `Drop` implementations close and free. Abrupt peer termination closes
  the OS handle; the other side observes closure and releases session
  resources. Ordinary process, socket and networking APIs are unchanged;
  callers opt in explicitly.

### Endpoint identity, trust policy and sessions

- `nrq_ipc_trust_create` copies a required 32-byte channel key and explicit
  policy. `NRQ_IPC_TRUST_SAME_USER` is the only public trust flag; optional
  pins restrict peer PID, user identity and executable path hash. Unknown
  flags or malformed pins are rejected, and the runtime zeroes its key copy on
  free.
- Windows observes peer process ID, user SID string and SHA-256 of the
  lower-cased full executable path (UTF-8); the Linux mirror observes
  `SO_PEERCRED` PID/uid and `/proc/<pid>/exe` SHA-256. Incomplete or
  unavailable identity fails closed. A claimed identifier in HELLO/CHALLENGE
  is compared with the OS-observed identity; a mismatch fails the handshake.
- The `Hello` -> `Challenge` -> `ClientAuth` -> `Ready` handshake binds
  endpoint, fresh client/server nonces, both identities, timeout and max
  payload in a canonical transcript. Server and client proofs are
  domain-separated HMAC-SHA256 with the channel key; the client checks the
  server proof before sending its proof and the server checks the client proof
  before READY. HKDF-SHA256 derives fresh client-to-server and server-to-client
  keys imported as non-exportable S4 provider handles; the public 16-byte
  session ID is a domain-separated transcript hash truncation. Temporary raw
  key bytes are zeroed.
- Sessions enforce a negotiated lifetime (default 60000 ms, max 86400000 ms),
  server session limit (default 16, max 256), status flags, send/receive
  timeouts, concurrent send serialization, concurrent send/receive operation,
  graceful authenticated close, immediate revoke, expiry, peer-closed and
  abrupt-disconnect cleanup. A reconnection requires a fresh handshake with
  fresh nonces and keys; stale session IDs or keys are never reused.
- Client-initiated key rotation uses authenticated `RekeyInit`/`RekeyAck` with
  fresh nonces; new direction keys are derived from current keys by
  HKDF-SHA256 with session ID and new epoch in the info field. Sequence
  numbers continue, the epoch increments, old-epoch frames are rejected as
  replay, and epoch overflow fails closed. Server sessions reject client
  rotation as unsupported.

### Message framing, parser safety and replay protection

- Canonical version-1 big-endian 44-byte header: magic `NRQI`, protocol
  version, frame type, flags (must be 0), epoch, `u64` sequence, 16-byte
  session ID, `u32` payload length and reserved field (must be 0), followed by
  payload (0..65536 bytes) and 32-byte HMAC-SHA256 tag. Maximum frame is
  65612 bytes. Frame types cover handshake, data, close, rekey and delegated
  read/write/result messages.
- Handshake frames use sequence 0, epoch 0, zero session ID and a channel-key
  MAC with a handshake domain prefix. Session frames use direct HMAC-SHA256
  over `header || payload` with the direction key and constant-time tag
  comparison before trusted processing. **S8 provides integrity and
  authenticity only; it does not encrypt payloads or claim confidentiality.**
- Bounded `Writer`/`Reader` codecs check remaining bytes before every field,
  validate lengths before allocation, enforce string/path/payload maximums,
  reject trailing bytes, unknown/unsupported versions, unknown types, non-zero
  flags/reserved fields, malformed lengths and truncated input. Handshake
  payloads are capped at 2048 bytes; delegated paths at 4096 bytes without
  NUL; endpoint names are 8..96 bytes starting `nirqoba-`.
- Each direction has a strict replay guard: expected sequence starts at 1 and
  expected epoch at 1 across all control and data frames. Duplicate or stale
  epoch returns `-NRQ_IPC_ERR_REPLAY`; a sequence gap returns
  `-NRQ_IPC_ERR_ORDER`; future epoch or malformed state returns a protocol
  error; sequence exhaustion returns a limit error. Violations fail the
  session closed. Replay state is session-bound and discarded on disconnect.

### Capability delegation across IPC

- Delegation is server/host-session only (`nrq_ipc_session_delegate` on a
  client returns `-NRQ_IPC_ERR_UNSUPPORTED`) and supports only `fs.read_text`
  and `fs.write_text`. The host attenuates an existing S2 runtime authority
  with `nrq_cap_attenuate` for the same operation, same resource and
  non-extending TTL, stores the child handle in the session-local table under
  a fresh CSPRNG 64-bit identifier (max 64 per session) and serves
  `DelegRead`/`DelegWrite` via authenticated `DelegResult` frames inside
  receive.
- Only the identifier crosses the channel; capability handles are never
  serialized. Identifiers are accepted only by the owning session table and
  carry no authority in another session or process. Parent revocation,
  expiry, operation and exact path checks remain enforced by S2 when the
  stored child handle is used. Close, revoke, expiry and free release every
  child capability and clear the table.
- S2 registers operations `ipc.listen` (capability `ipc.listen`) and
  `ipc.connect` (capability `ipc.connect`) with
  `nrq_cap_ipc_server_create` and `nrq_cap_ipc_connect`; low-level `nrq_ipc_*`
  remains the explicit unmediated API. The compiler runtime operation catalog
  maps those operations and recognizes the mediated stdlib wrappers.

### Isolation, shared memory evaluation and audit

- **S7 integration:** an isolated child reaches a parent endpoint only through
  the explicit trust/capability API and inherits no IPC or capability handle.
  S7 Job Object, environment, launch-root and cleanup behavior is unchanged.
  Parent termination closes handles and peers fail closed; server/payload
  limits bound IPC resources; channels stay local-only. IPC authentication
  does not turn an unrestricted process into a sandbox.
- **Shared memory / zero-copy:** explicitly evaluated and **not implemented**.
  No guarantee bit is claimed. Transfers are copy-based bounded messages with
  runtime-allocated receive buffers (`nrq_ipc_free`) and stdlib-owned byte
  lists.
- **S5 audit:** all fifteen `runtime.ipc_*` catalog events are emitted through
  the trusted runtime path: `ipc_listen`, `ipc_connect_attempt`,
  `ipc_auth_success`, `ipc_auth_failed`, `ipc_session_established`,
  `ipc_integrity_failure`, `ipc_replay_rejected`, `ipc_message_rejected`,
  `ipc_key_rotated`, `ipc_delegation_granted`, `ipc_delegation_denied`,
  `ipc_delegation_used`, `ipc_session_revoked`, `ipc_session_closed`,
  `ipc_session_expired`. Resources are hashed; channel keys, session keys,
  nonces, credentials and payload contents are never logged. Required-mode
  delivery failure fails security-sensitive operations closed with
  `-NRQ_IPC_ERR_AUDIT`.

### Standard library and benchmark

- `lib/std/ipc.nrqba` provides `Trust`, `Server`, `Session`,
  `PeerIdentity`, `SessionStatus`, error/guarantee/status helpers, binary and
  text messaging, status/identity/session ID queries, key rotation,
  revoke/close, session-bound delegation and mediated `create_runtime` /
  `connect_runtime` wrappers with `Drop` cleanup. `docs/stdlib/ipc.md` documents
  APIs and limits.
- `benchmarks/ipc/` contains a reproducible Windows x64 benchmark for header
  codec, frame HMAC, handshake proof, HKDF derivation, replay guard,
  delegation codec, authenticated handshake latency and 1 KiB/64 KiB message
  round trips, with checked-in `results-1.276-beta.json` and README.

## Validation and platform qualification

All checks below were executed on Windows x64 `RelWithDebInfo` after the final
source changes. `build/msvc-dev/bin/nirqoba.exe --version` reported
`Nirqoba version 1.276-beta`.

| Check | Command | Result |
| --- | --- | --- |
| Runtime and compiler build | `powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/build.ps1 -Configuration RelWithDebInfo -Target nirqoba` | Build succeeded; parity 502 invariant checks present in both configurations |
| Unit test target build | same command with `-Target nirqoba_unit_tests` | Build succeeded |
| Runtime test target build | same command with `-Target nirqoba_ipc_runtime_test` | Build succeeded |
| Required-audit test target build | same command with `-Target nirqoba_ipc_audit_required_test` | Build succeeded |
| Protocol unit tests | `build/msvc-dev/tests/nirqoba_unit_tests.exe ipc_protocol` | **7/7 passed**, exit 0 |
| Audit schema tests | `build/msvc-dev/tests/nirqoba_unit_tests.exe AuditSchemaTest` | **6/6 passed**, exit 0 |
| IPC runtime and adversarial tests | `build/msvc-dev/tests/nirqoba_ipc_runtime_test.exe` | **15/15 passed**, exit 0 |
| Required-audit fail-closed executable | `build/msvc-dev/tests/nirqoba_ipc_audit_required_test.exe` | Exit 0 (fail-closed required mode verified) |
| Integration fixtures | `python tests/run_tests.py --compiler build/msvc-dev/bin/nirqoba.exe --skip-memory-model --filter nve_ipc_` | **2/2 passed** (`nve_ipc_stdlib`, `nve_ipc_runtime_mediation`); 0 failed, 0 skipped |
| Benchmark | `build/msvc-dev/benchmarks/ipc/nirqoba_ipc_bench.exe > benchmarks/ipc/results-1.276-beta.json` | Exit 0; all scenarios `ok: true` |

Test coverage includes protocol header canonical byte order, malformed header
and unsupported fields, frame size limits, handshake payload codecs, proof and
HKDF domain binding/determinism, MAC and replay guard duplicates/gaps,
delegation and identity codec bounds; runtime ABI validation, binary/empty
messages and identity/status, wrong key, policy mismatch and pinned identity,
raw-peer endpoint substitution/identity/bad proof, tamper integrity failure,
replay/duplicate/order/stale epoch, malformed/oversized/session mismatch,
partial writes and truncated headers/payloads, concurrent sessions/senders and
session limit, key rotation and stale-epoch, expiry/revocation/abrupt
disconnect, capability-mediated listen/connect, delegation read/write/
revocation/expiry/session binding, isolated-child round trip and abrupt
termination cleanup, and audit event presence with secret/payload redaction.
The dedicated required-audit executable verifies fail-closed required mode.

**Not run:** the full unit suite, full integration/memory-model suite, Linux
compilation or runtime validation, Debug builds, and stress/PGO/installer
suites were not rerun for S8. Only focused S8 and directly related audit
schema checks are claimed.

### Platform qualification

- **Qualified:** Windows x86_64 `RelWithDebInfo` only, for the transports,
  authentication, framing, sessions, delegation, isolation compatibility,
  audit integration, stdlib wrappers and benchmark listed above.
- **Unqualified source-only:** Linux x86_64 Unix-domain socket transport mirror
  and its build-list entry were not compiled or run on a Linux host in this
  milestone. No Linux enforcement, performance or interoperability claim is
  made.
- **Debug:** not qualified for S8.

## Performance measurements

From `benchmarks/ipc/results-1.276-beta.json` on the qualification host
(Windows x64 `RelWithDebInfo`, single-host observations, not portable
guarantees):

| Scenario | Measurement |
| --- | --- |
| Header encode + decode | 12.660 ns/op (1,000,000 iterations) |
| Frame HMAC-SHA256, 1024-byte payload | 1.728 us/op (20,000 iterations) |
| Handshake server proof | 3.218 us/op (2,000 iterations) |
| HKDF session key derivation | 10.326 us/op (1,000 iterations) |
| Replay guard check + advance | 3.575 ns/op (1,000,000 iterations) |
| Delegation write codec, 1024-byte body | 1.013 us/op (10,000 iterations) |
| Authenticated session handshake | p50 0.254 ms, p95 0.731 ms, p99 1.149 ms (80 samples) |
| 1 KiB messages, 4096 messages | median 37.871 ms; 9.246 us/message; 108,156 messages/s |
| 64 KiB messages, 512 messages | median 82.432 ms; 161.000 us/message; 6,211 messages/s |

## Known limitations and unsupported guarantees

- **No confidentiality:** S8 provides integrity and authenticity only. Message
  payloads are not encrypted and are visible to observers of the local
  transport or process memory.
- **Trust boundary:** authentication combines a shared 32-byte channel key with
  OS-observed identity. A same-user process with access to the key or process
  memory, an administrator, `LocalSystem`, debugger or kernel attacker is
  inside or can bypass the boundary. Endpoint ACLs and remote-client rejection
  are not a substitute for channel-key authentication or key protection.
- **No sandbox:** IPC authentication does not sandbox an unrestricted process.
  S8 adds no filesystem, network, CPU or memory isolation; S7 guarantees are
  unchanged and the Linux IPC mirror is unqualified.
- **Shared memory/zero-copy not implemented:** no shared-region ownership,
  stale-data, synchronization or zero-copy guarantee is claimed.
- **Single platform and limited suites:** only Windows x64
  `RelWithDebInfo` is qualified; focused S8 tests and related audit schema tests
  ran, not the full regression suites. Benchmark numbers are single-host
  observations.
- **Delegation scope:** only server sessions, only `fs.read_text` and
  `fs.write_text`, max 64 delegations per session, one outstanding delegated
  request per session; the host receive loop must run. Concurrent ordinary
  receives during a delegated request are not supported.
- **Audit:** audit is evidence, not a policy engine. Unconfigured audit events
  are not persisted; in non-required mode delivery failure does not itself
  grant or deny beyond the documented required-mode fail-closed path.

## Documentation and version updates

- New: `docs/nve/IPC_ARCHITECTURE.md`, `docs/nve/IPC_PROTOCOL.md`,
  `docs/nve/IPC_SESSIONS.md`, `docs/nve/IPC_DELEGATION.md`,
  `docs/runtime/secure-ipc.md`, `docs/stdlib/ipc.md`,
  `benchmarks/ipc/README.md`.
- Updated: `docs/stdlib/audit.md` (emitted `runtime.ipc_*` coverage),
  `docs/nve/EXECUTION_ISOLATION_DESIGN.md` (S8 integration section),
  `docs/nve/IMPLEMENTATION_STATUS.md` (1.276-beta heading and S8 section),
  `docs/nve/VERIFICATION_MATRIX.md` (S8 rows),
  `docs/releases/VERSION_LOG_v2.md` (`Version 1.276-beta`), root
  `CMakeLists.txt` (label `1.276-beta` only; numeric `0.431.0` unchanged).
- Qualification report: `reports/nve-1.276-beta.md` (this file).
- External private workpaper location: `/tmp/nirqoba-s8-workpaper.md`.
  High-level status only: S8 implementation scope complete on Windows x64
  `RelWithDebInfo`, Linux transport source-only/unqualified, shared memory and
  zero-copy not implemented, integrity/authenticity only without
  confidentiality.
