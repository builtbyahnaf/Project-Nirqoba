# S8 Secure IPC Architecture (`1.276-beta`)

This document describes the secure local inter-process communication layer
added in NVE Phase S8. The public C ABI is in
`runtime/include/nirqoba/runtime/ipc.h`; the standard-library module is
documented in `docs/stdlib/ipc.md`; protocol formats are in
`docs/nve/IPC_PROTOCOL.md`; sessions and delegation are in
`docs/nve/IPC_SESSIONS.md` and `docs/nve/IPC_DELEGATION.md`.

## 1. Scope and opt-in boundary

S8 adds an explicit local-only authenticated channel. Existing process, pipe,
socket, networking and shared-memory APIs keep their historical behavior.
Nothing becomes authenticated merely because S8 is present: a program opts in
by creating a `Trust`, creating a `Server` or connecting a `Session`, or by
using the capability-mediated wrappers with an S2 authority handle.

The layer separates four properties that are often conflated:

| Property | S8 behavior |
| --- | --- |
| Authenticated transport | Yes. Both peers prove possession of the configured 32-byte channel key during the handshake, and every post-handshake frame is HMAC-SHA256 authenticated with a session-direction key. |
| Peer identity | Yes, as observed by the operating system at connection time. Windows reports process ID, user SID and a SHA-256 hash of the normalized executable image path. Identity is bound into the handshake transcript; a claimed identity string alone is never accepted. |
| Encrypted transport / confidentiality | **Not provided.** Message payloads are sent in clear within the local transport. S8 gives integrity and authenticity only. |
| Application authorization | Separate. S8 checks the explicit trust policy and session-bound delegated capabilities; ordinary application authorization remains the caller's responsibility. |

The build guarantees are reported by `nrq_ipc_guarantees()` and in the
standard library by `ipc.guarantees()`. There is no guarantee bit for shared
memory or zero-copy because those paths are not implemented.

## 2. Transport abstraction

`runtime/src/ipc_transport.h` defines the internal local transport contract:
listening endpoint creation, accept, connect, exact-length reads, full writes
and connection release. Two platform backends exist.

### 2.1 Windows x86_64 named pipes (qualified)

`runtime/src/ipc_transport_windows.cpp` is the qualified transport for
`1.276-beta` on Windows x64 `RelWithDebInfo`.

- Every endpoint is a local named pipe under `\\.\pipe\<endpoint_name>`.
  Endpoint names must start with `nirqoba-`, be 8 to 96 bytes, and contain only
  ASCII letters, digits, `-`, `_` and `.`.
- Pipe instances use duplex byte mode, overlapped I/O, a socket-style security
  descriptor that grants access only to the creating user's SID and
  `LocalSystem`, `PIPE_REJECT_REMOTE_CLIENTS`, and
  `FILE_FLAG_FIRST_PIPE_INSTANCE` on creation of the first instance.
- The listener keeps one pending instance ready, so a new connection can be
  accepted without a creation race after the previous accept.
- Reads and writes are overlapped. Timeouts cancel pending I/O with
  `CancelIoEx` and wait for completion before returning, so a timed-out call
  does not leave a worker blocked on the handle.
- `nrq_ipc_server_close` stops accepting new connections. Established sessions
  stay valid until they are closed, revoked or freed.

### 2.2 Linux Unix-domain sockets (source-only, unqualified)

`runtime/src/ipc_transport_linux.cpp` is a source mirror for build viability:
it uses `/tmp/nirqoba-ipc-<uid>/<endpoint>.sock`, requires the directory to be
owned by the current uid with mode `0700`, creates sockets with mode `0600`,
uses `SO_PEERCRED` for peer PID/user identity, hashes `/proc/<pid>/exe` with
SHA-256 and uses `poll` for bounded I/O. This source was **not compiled or run**
for `1.276-beta` on the Windows build host and is not a qualified guarantee.
See section 6.

### 2.3 Connection behavior and ownership

- `timeout_ms < 0` waits without a deadline, `0` polls, and a positive value
  bounds the wait. Accept/connect timeouts leave the listener usable; the
  handshake has a separate bounded timeout
  (`NRQ_IPC_HANDSHAKE_TIMEOUT_MS`, 10 s).
- Partial reads and writes are handled internally with bounded loops. A write
  timeout or failure after transmission starts marks the session failed because
  the frame boundary would be ambiguous; later operations return a terminal
  error.
- `nrq_ipc_session_send` is serialized per session; send and receive may run
  concurrently on the same session, but concurrent sends from several threads
  are serialized by the runtime.
- One delegated request/response may be outstanding; concurrent ordinary
  receives during a delegated request are not supported.
- Server, session, trust and connection objects are runtime-owned wrappers.
  `close` releases OS resources and keys but leaves the handle for `free`;
  `free` releases the wrapper. A session frees its own connection wrapper.
  Stdlib classes call close and free from `Drop`.
- When a process terminates abruptly, the operating system closes its pipe or
  socket handles. The peer sees closure on the next read or write and fails the
  session closed; the runtime emits `runtime.ipc_session_closed` where audit is
  configured. The endpoint owner must still free server objects to release the
  listening name promptly.

## 3. Trust configuration

`nrq_ipc_trust_create` copies a caller-provided 32-byte channel key and an
explicit policy. The only public trust flag is
`NRQ_IPC_TRUST_SAME_USER` (bit 0); unknown flags are rejected. Optional pins
restrict the OS-verified peer process ID, user identity string and executable
path hash. A process name is never accepted as peer identity. Channel-key
authentication is mandatory regardless of which pins are set.

On Windows the user identity is the string form of the process token's user
SID; the executable hash is the SHA-256 of the lower-cased full image path in
UTF-8. On Linux the mirror reports the peer uid string and the SHA-256 of the
`/proc/<pid>/exe` target. If the platform cannot obtain complete identity for
a peer, connection setup fails closed with an identity/authentication error
instead of treating missing identity as trusted.

Trust policy is checked on both sides before and during the handshake. The
identity payload carried in HELLO/CHALLENGE must equal the OS-observed identity
or the handshake fails. The channel key is copied into runtime memory, is never
logged, and is zeroed on policy release. Handshake and session keys are held
by the S4 crypto provider; derived session keys are imported as non-exportable
HMAC-SHA256 key handles.

## 4. Shared memory and zero-copy evaluation

Shared-memory and zero-copy IPC were evaluated and are **not implemented** in
`1.276-beta`. A shared region would add cross-process lifetime rules, access
controls, stale-data handling, synchronization, bounds validation and
revocation complexity that the current trust model cannot enforce with the
same clarity as copy-based messages. The benchmark suite does not justify
adding that complexity.

Current behavior is copy-based and explicit:

- Transports copy into bounded frame buffers.
- Received DATA payloads are returned in a runtime-allocated buffer released
  with `nrq_ipc_free`.
- The stdlib wraps received bytes in an owned `list.List<uint8>` copy, so
  callers never share mutable memory across the session boundary.

No guarantee is claimed for shared-memory ownership, zero-copy transfer or
secret-memory sharing across processes.

## 5. Integration with S2 capabilities, S5 audit and S7 isolation

### 5.1 S2 capability delegation

Delegation is explicit and session-bound. The server session attenuates an
existing S2 runtime capability with `nrq_cap_attenuate` and stores the child
handle locally under a fresh CSPRNG identifier. Only the identifier crosses
the channel; the peer cannot use it in another session or process. The runtime
executes delegated filesystem operations through the stored child handle, so
S2 enforces parent revocation, expiry, operation scope and exact resource path.
See `docs/nve/IPC_DELEGATION.md`.

Capability-mediated endpoint operations are `ipc.listen` (capability
`ipc.listen`) and `ipc.connect` (capability `ipc.connect`). The low-level
`nrq_ipc_*` ABI remains an unmediated explicit API; programs that need S2
mediation use `nrq_cap_ipc_server_create` / `nrq_cap_ipc_connect` or the
stdlib `Server.create_runtime` / `connect_runtime` wrappers.

### 5.2 S5 audit

The audit catalog includes fifteen `runtime.ipc_*` names, all emitted through
the trusted runtime audit path: `ipc_listen`, `ipc_connect_attempt`,
`ipc_auth_success`, `ipc_auth_failed`, `ipc_session_established`,
`ipc_integrity_failure`, `ipc_replay_rejected`, `ipc_message_rejected`,
`ipc_key_rotated`, `ipc_delegation_granted`, `ipc_delegation_denied`,
`ipc_delegation_used`, `ipc_session_revoked`, `ipc_session_closed` and
`ipc_session_expired`. Audit records hash resources and never include channel
keys, session keys, credentials, nonces or payload contents. In required audit
mode, a failed required event delivery fails the security-sensitive operation
closed with `-NRQ_IPC_ERR_AUDIT` (see `docs/stdlib/audit.md`).

### 5.3 S7 execution isolation

IPC authentication does not turn an unrestricted process into a sandbox, and
S7 isolation does not authenticate peers by itself. Used together:

- An isolated child can connect to a parent endpoint only by using the
  explicit trust policy and, when policy requires it, an S2 authority.
- S7 Job Object limits, environment policy, launch roots and process cleanup
  still apply to the child. S8 adds no handle inheritance and does not weaken
  handle-list restrictions: a child must establish a connection through the
  explicit endpoint API.
- When a parent terminates, the OS closes its endpoint/session handles; the
  child observes closure and fails closed. Orphaned listening names are
  released when the owner process exits.
- Per-server limits bound concurrent accepted sessions and per-message payload
  size; per-session limits bound the number of delegated capabilities.
- Channels are local-only by construction. S8 does not tunnel over the
  network, and no network-capable channel policy is added.

## 6. Platform guarantees and limitations

### Qualified

Windows x86_64 `RelWithDebInfo` is the only qualified platform for S8. The
unit, adversarial, isolated-child, fail-closed audit and benchmark runs in
`reports/nve-1.276-beta.md` were executed on this platform.

### Unqualified

Linux x86_64 is source-mirrored only: `ipc_transport_linux.cpp` is present in
the build list, but it was not compiled or run on a Linux host during
`1.276-beta`. No Linux enforcement, performance or interoperability claim is
made. Debug builds were not qualified for S8.

### Non-claims

- S8 does not provide confidentiality or encryption. Payload bytes are visible
  to any party that can observe the local pipe/socket or process memory.
- Authentication is based on a shared channel key plus OS-observed identity.
  A process with the same user identity and access to the key is inside the
  trust boundary. An administrator, `LocalSystem`, debugger or kernel attacker
  can inspect process memory or bypass OS access controls.
- The endpoint ACL and `PIPE_REJECT_REMOTE_CLIENTS` restrict access to the
  local user boundary; they are not a substitute for channel-key
  authentication or for protecting the key itself.
- S8 does not add filesystem, network, CPU or memory sandboxing. Isolation
  guarantees remain those of S7.
- The audit log is evidence, not a policy engine, and unconfigured audit
  events are not persisted.
- Benchmark numbers are single-host observations, not portable guarantees.
- The standard library and C ABI expose only the copy-based message path;
  shared memory and zero-copy are not implemented.
