# S8 Capability Delegation Across Authenticated IPC (`1.276-beta`)

This document describes how S2 runtime capabilities cross an authenticated
S8 session without becoming bearer authority. The general S2 model is in
`docs/nve/CAPABILITY_SECURITY_DESIGN.md` and the runtime API is in
`runtime/include/nirqoba/runtime/capability.h`.

## 1. Model

A serialized token or identifier must not become authority merely because it
crosses a trusted channel. S8 therefore uses explicit, host-owned delegation:

1. The server (host) session holds an existing S2 runtime capability handle for
   an operation and exact resource, including its lease and parent chain.
2. `nrq_ipc_session_delegate` requires a server session. It accepts only
   `fs.read_text` or `fs.write_text` and calls `nrq_cap_attenuate` for the same
   operation, same resource and a non-extending TTL. The child capability is
   stored in the session's own delegation table under a fresh random 64-bit
   identifier.
3. Only that identifier is returned to the caller for out-of-band delivery to
   the peer session. The capability handle never crosses the channel and is
   never serialized.
4. The peer sends replay-protected `DelegRead`/`DelegWrite` frames with the
   identifier and path. The owning server session looks up the identifier in
   its local table, checks the session is still active and executes the
   operation through the stored child capability from inside its receive loop.
5. The result returns as a `DelegResult` frame bounded by the negotiated
   payload size.

The peer cannot use an identifier in another session or process, and a forged
identifier is rejected. Parent revocation, parent expiry, operation scope and
resource path checks remain enforced by S2 when the child capability is used;
the IPC layer does not maintain a second permission system.

## 2. Supported operations and limits

| Item | Rule |
| --- | --- |
| Operations | `fs.read_text`, `fs.write_text` only |
| Role | Server/host session only; client `nrq_ipc_session_delegate` returns `-NRQ_IPC_ERR_UNSUPPORTED` |
| Parent | Active S2 runtime capability for the same operation and exact resource |
| Attenuation | Same operation, same resource, non-extending TTL; invalid or broadened requests are rejected |
| Per-session table | Maximum 64 delegations |
| Identifier | Non-zero random 64-bit value from the S4 CSPRNG |
| Request path | Non-empty, at most 4096 bytes, no NUL; exact path is enforced by the stored child capability |
| Response size | Fits the session maximum payload (65536 default); larger results fail with `-NRQ_IPC_ERR_OVERSIZED` |
| Concurrency | One delegated request/response outstanding; ordinary concurrent receive during a delegated request is not supported |

## 3. Status, expiry and cleanup

`nrq_ipc_session_delegation_status` returns 0 only while the stored child
capability is active for that session. It returns a negative S2 or IPC status
when the identifier is missing, the child expired or was revoked, or the
session is closed/revoked/expired.

- If the parent authority is revoked, released or expires, the attenuated
  child stops being valid through the S2 registry; later delegated operations
  fail closed with the corresponding negative authority code and a
  `runtime.ipc_delegation_denied` audit event.
- Delegation requests for an unknown, inactive, exfiltrated or expired
  identifier are rejected and produce `runtime.ipc_delegation_denied`; allowed
  executions produce `runtime.ipc_delegation_used`.
- Closing, revoking, expiring or freeing the session releases every child
  capability handle and clears the table. A later session cannot resolve an
  old identifier.
- Failed grant attempts (wrong operation, parent denied, table full, random
  identifier failure, required audit failure) release any temporary child
  immediately and do not leave an entry.
- Audit records include operation, outcome, reason, hashed resource and
  session/delegation labels; paths and file contents are hashed resources and
  are never written as raw log values. Required-mode audit failure rolls back a
  grant or fails the operation closed with `-NRQ_IPC_ERR_AUDIT`.

## 4. Standard-library surface

`lib/std/ipc.nrqba` exposes:

- `Session.delegate(parent_authority, operation, resource, ttl_ms)` returning a
  `Result<uint64, int>` identifier.
- `Session.delegation_status(identifier)`.
- `Session.delegated_read(identifier, path, timeout_ms)` returning received
  bytes as an owned list.
- `Session.delegated_write(identifier, path, data, timeout_ms)` and
  `delegated_write_text(...)`.

The parent authority must be an S2 `capability.RuntimeCapability` handle that
the caller already holds. No authority is created by passing a token string or
identifier; the runtime validates the handle against the S2 registry.

## 5. Limitations and non-claims

- Only the exact filesystem read/write operations above are supported; there
  is no arbitrary capability forwarding, serialization or sub-delegation chain
  beyond the S2 parent-child relationship.
- Delegation is bound to one authenticated session and one host process. It
  is not transferable between processes, sessions or reconnections.
- The host receive loop must run for delegated requests to be served.
- S8 does not claim confidentiality for delegated file contents; protection is
  integrity, authenticity and S2 authorization.
- Linux behavior is source-mirrored and unqualified for `1.276-beta`.
