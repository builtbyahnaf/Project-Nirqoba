# Secure IPC Runtime ABI (`1.276-beta`)

The S8 runtime ABI is declared in `runtime/include/nirqoba/runtime/ipc.h`.
It is implemented on Windows x64 (qualified) with a Linux Unix-domain socket
source mirror (unqualified). Standard-library bindings are documented in
`docs/stdlib/ipc.md`.

## 1. Common conventions

- All functions are C linkage (`extern "C"`).
- Success is `0` (`NRQ_IPC_OK`); failures are negative `NRQ_IPC_ERR_*`
  values. Delegation helpers can additionally return negative S2
  `NRQ_CAP_ERR_*` values.
- Handles are opaque pointers to runtime-owned objects. A handle value alone
  carries no authority beyond the runtime registry lookup.
- `timeout_ms < 0` waits without a deadline, `0` polls and a positive value
  bounds the wait.
- Buffers returned by `nrq_ipc_session_receive` and
  `nrq_ipc_session_delegated_read` are released with `nrq_ipc_free`.
- `close` releases OS resources and keys but leaves the wrapper for `free`;
  `free` releases the wrapper. Freeing a server does not free established
  sessions; sessions own separate handles.
- The low-level `nrq_ipc_*` calls are not S2-mediated. Programs that require
  capability mediation use `nrq_cap_ipc_server_create` and
  `nrq_cap_ipc_connect` or the stdlib `create_runtime` / `connect_runtime`
  wrappers.

## 2. Queries and trust policy

| Function | Purpose |
| --- | --- |
| `nrq_ipc_available()` | `1` when the build has an IPC implementation |
| `nrq_ipc_guarantees()` | Bitmask of `NRQ_IPC_GUARANTEE_*` guarantees enforced by the build |
| `nrq_ipc_trust_create(key, flags, expected_pid, expected_user, expected_hash, &trust)` | Copies the 32-byte key and explicit policy; rejects unknown flags and malformed pins |
| `nrq_ipc_trust_free(trust)` | Frees and zeroes the trust policy |

## 3. Endpoints and sessions

| Function | Purpose |
| --- | --- |
| `nrq_ipc_server_create(name, trust, max_sessions, timeout_ms, max_payload, &server)` | Creates a local-only endpoint with copied trust policy |
| `nrq_cap_ipc_server_create(authority, name, trust, max_sessions, timeout_ms, max_payload, &server)` | Capability-mediated endpoint creation (`ipc.listen`) |
| `nrq_ipc_server_accept(server, timeout_ms, &session)` | Accepts and authenticates one peer |
| `nrq_ipc_server_close(server)` | Stops accepting; existing sessions stay valid |
| `nrq_ipc_server_free(server)` | Frees the server wrapper |
| `nrq_ipc_connect(name, trust, timeout_ms, &session)` | Connects and authenticates the server |
| `nrq_cap_ipc_connect(authority, name, trust, timeout_ms, &session)` | Capability-mediated connect (`ipc.connect`) |
| `nrq_ipc_session_send(session, data, len, timeout_ms)` | Sends one authenticated DATA frame |
| `nrq_ipc_session_receive(session, &data, &len, timeout_ms)` | Receives one authenticated DATA frame; handles control frames internally |
| `nrq_ipc_session_rotate_keys(session, timeout_ms)` | Client-initiated session key rotation |
| `nrq_ipc_session_revoke(session)` | Immediately revokes and releases session resources |
| `nrq_ipc_session_close(session)` | Authenticated graceful close |
| `nrq_ipc_session_free(session)` | Closes if needed and frees the wrapper |
| `nrq_ipc_session_status(session, &flags, &send_seq, &recv_seq, &epoch, &last_error)` | Status snapshot; output pointers may be null |
| `nrq_ipc_session_peer_identity(session, &pid, user_buf, user_cap, hash_buf, hash_cap)` | Copies OS-verified peer identity |
| `nrq_ipc_session_id(session, out16)` | Copies the 16-byte public session identifier |
| `nrq_ipc_free(pointer)` | Frees a runtime-allocated message buffer |

## 4. Delegated capabilities

| Function | Purpose |
| --- | --- |
| `nrq_ipc_session_delegate(session, parent, operation, resource, ttl_ms, &id)` | Server-only attenuation of `fs.read_text` / `fs.write_text`; binds child to session |
| `nrq_ipc_session_delegation_status(session, id)` | `0` while active, otherwise negative status |
| `nrq_ipc_session_delegated_read(session, id, path, &data, &len, timeout_ms)` | Peer read through a session-bound delegation |
| `nrq_ipc_session_delegated_write(session, id, path, data, len, timeout_ms)` | Peer write through a session-bound delegation |

## 5. Capability-mediated operations

`runtime/src/capability_runtime.cpp` registers two operations:

| Operation | Capability | Request resource | Wrappers |
| --- | --- | --- | --- |
| `ipc.listen` | `ipc.listen` | Exact endpoint name | `nrq_cap_ipc_server_create` |
| `ipc.connect` | `ipc.connect` | Exact endpoint name | `nrq_cap_ipc_connect` |

The S2 allow-list configuration (`NIRQOBA_NVE_CAPABILITIES`) must include the
operation's capability for runtime binding to succeed; binding also requires
the matching static capability annotation and exact resource. The authority
lease stays live while the endpoint or connect operation runs. Authorization is
recorded through the existing capability audit events.

## 6. Audit

The catalog adds fifteen `runtime.ipc_*` events:
`runtime.ipc_listen`, `runtime.ipc_connect_attempt`,
`runtime.ipc_auth_success`, `runtime.ipc_auth_failed`,
`runtime.ipc_session_established`, `runtime.ipc_integrity_failure`,
`runtime.ipc_replay_rejected`, `runtime.ipc_message_rejected`,
`runtime.ipc_key_rotated`, `runtime.ipc_delegation_granted`,
`runtime.ipc_delegation_denied`, `runtime.ipc_delegation_used`,
`runtime.ipc_session_revoked`, `runtime.ipc_session_closed` and
`runtime.ipc_session_expired`.

Events use the trusted runtime emitter, hash resource values and never include
channel keys, session keys, nonces, credentials or payload contents. In
required audit mode a delivery failure fails the operation closed with
`-NRQ_IPC_ERR_AUDIT`; no security-sensitive success is reported when required
audit delivery fails.

## 7. Build integration

`runtime/CMakeLists.txt` adds `ipc_protocol.cpp`, `ipc_runtime.cpp` and the
platform transport (`ipc_transport_windows.cpp` or
`ipc_transport_linux.cpp`) to the runtime target. Windows links
`advapi32` for token/SID and security-descriptor APIs; the compiler driver
adds `advapi32.lib` to the default link set for compiled programs that use the
runtime. Linux links only the source mirror and is not qualified.

## 8. S12 hardening (`1.289-beta`)

- Zero nonces and zero session identifiers are rejected at protocol and runtime
  boundaries; trust material handling, HMAC key lifetime and connection close
  are hardened. Session integrity and authenticity remain distinct from
  confidentiality: S8 does not claim encryption or confidentiality.
- The Linux transport mirror validates endpoint names (`nirqoba-` prefix,
  96-byte limit, `[A-Za-z0-9._-]`) as defense in depth. This mirror is
  source-only and unqualified on the Windows host; the runtime endpoint
  validator remains authoritative on qualified Windows behavior.
- Required audit delivery failures continue to fail closed; audit records are
  evidence, not authorization or prevention.
