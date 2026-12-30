# S8 IPC Authentication, Session Lifecycle and Replay Protection (`1.276-beta`)

This document covers endpoint identity, the authentication handshake, session
lifetime, key rotation, revocation, reconnection and replay behavior for S8.
Wire layouts are in `docs/nve/IPC_PROTOCOL.md`.

## 1. Explicit trust policy

Every endpoint and client connection uses a `Trust` created by
`nrq_ipc_trust_create` (stdlib `Trust.create`):

- A caller-supplied 32-byte channel key is mandatory. A missing/wrong length
  key is rejected. The runtime copies the key and zeroes its copy on
  `nrq_ipc_trust_free`.
- `NRQ_IPC_TRUST_SAME_USER` requires the peer's OS-verified user identity to
  match the current process user identity.
- Optional pins restrict the peer process ID (`expected_peer_pid` non-zero),
  user identity (`expected_user_id` non-empty printable ASCII) and executable
  image hash (`expected_image_hash`, 64 lowercase hex characters). The
  relevant `mp` syntax is ordinary C/string input; no pin means "accept any
  OS-observed value that satisfies the same-user flag".
- Unknown flags and malformed pins are rejected.

The policy is copied when a server is created. Checking happens on both sides:
the server applies its policy to the accepted peer, and the client applies its
own policy to the server identity in CHALLENGE before it sends CLIENT_AUTH.
This is why a successful connection is not evidence of peer identity by
itself: the identity must satisfy the configured trust policy, and both peers
must prove channel-key possession in the transcript-bound handshake.

## 2. OS identity sources

| Platform | Process ID | User identity | Image hash |
| --- | --- | --- | --- |
| Windows x64 (qualified) | `GetCurrentProcessId` / peer process ID from the pipe connection | String user SID from the process token | SHA-256 of the lower-cased full executable path (UTF-8) |
| Linux mirror (unqualified) | `SO_PEERCRED` PID | uid string from `SO_PEERCRED` | SHA-256 of the `/proc/<pid>/exe` target |

If the runtime cannot obtain a complete identity (PID, user and image hash),
accept/connect fails closed with `-NRQ_IPC_ERR_IDENTITY` or an authentication
error. A claimed identifier in HELLO/CHALLENGE is compared with the
OS-observed value; a mismatch fails the handshake.

## 3. Handshake and session establishment

The handshake is HELLO, CHALLENGE, CLIENT_AUTH, READY, as defined in
`docs/nve/IPC_PROTOCOL.md`:

1. The client generates a fresh 16-byte CSPRNG nonce, obtains its own OS
   identity and sends HELLO containing the endpoint name and its identity.
2. The server validates endpoint/identity, checks its trust policy against
   the accepted peer, generates a fresh server nonce, computes the server proof
   over the transcript and returns CHALLENGE with the negotiated session
   timeout and maximum payload.
3. The client checks the server policy/identity and server proof, then sends
   CLIENT_AUTH with its proof over the transcript and server proof.
4. The server verifies the client proof and returns READY. Both sides derive
   the session ID and direction keys and import non-exportable S4 key handles.

Any error, policy rejection, malformed payload, unexpected frame type or
timeout closes the transport and returns no session. A partially completed
handshake never yields an authenticated session.

## 4. Session state and lifetime

- Session timeout is negotiated in the handshake, default 60000 ms, maximum
  86400000 ms. `expires_at` is set at establishment; expiry is checked before
  operations and during receive accepts. An expired session returns
  `-NRQ_IPC_ERR_EXPIRED`, closes its transport, releases delegated child
  capabilities, destroys key handles and reports `runtime.ipc_session_expired`.
- Status flags include established, closed, revoked, expired, peer-closed,
  server role and failed. `nrq_ipc_session_status` reports flags, send/receive
  sequence counters, key epoch and last error.
- Peer identity and the 16-byte session ID stay readable for diagnostics after
  close until the handle is freed; the session ID is an identifier, not a
  credential.
- Keys are S4 provider handles for HMAC-SHA256 and are never exported or
  included in audit records. Closing, revocation, expiry and free destroy the
  session key handles. Raw temporary bytes used during handshake/rekey are
  zeroed.
- `nrq_ipc_session_send`/`receive` accept `< 0` (wait), `0` (poll) or positive
  timeout values. A timeout with no frame progress leaves the session usable;
  a timeout or partial I/O failure after a write starts fails the session
  closed because framing would be desynchronized.

## 5. Concurrent sessions and concurrency rules

- A server accepts up to `max_sessions` established sessions (default 16,
  maximum 256); additional simultaneous sessions are rejected with
  `-NRQ_IPC_ERR_LIMIT` until existing sessions close.
- Each session has its own direction keys, sequence counters, replay state,
  delegation table and status. Keys and replay state are never shared between
  sessions.
- Send and receive may run concurrently on one session. Concurrent sends are
  serialized internally. Concurrent receives on one session are serialized by
  the runtime; callers should not assume independent receive ordering across
  threads.
- A server can continue accepting new sessions while existing sessions are
  active. Server close stops accepting but does not close established sessions.

## 6. Key rotation

`nrq_ipc_session_rotate_keys` is client-initiated:

1. The client sends an authenticated `RekeyInit` with a fresh CSPRNG nonce in
   the current epoch.
2. The server, while inside receive, verifies the frame, generates its nonce,
   derives new direction keys from the current keys and HKDF-SHA256 with the
   session ID and new epoch in the info field, switches its keys, and sends
   an authenticated `RekeyAck` in the old epoch.
3. The client verifies the ack, derives matching keys and switches. Sequence
   numbers continue; the epoch increments by one.

Rotation is rejected on a server session (`-NRQ_IPC_ERR_UNSUPPORTED`). Timeout,
malformed ack, unexpected rekey direction, key-derivation failure or epoch
overflow fails the session closed. A late frame from an old epoch is rejected
as replay (`-NRQ_IPC_ERR_REPLAY`) rather than accepted under the new keys.

## 7. Revocation, closure and abrupt disconnection

- `nrq_ipc_session_revoke` immediately closes the transport, refuses later
  operations with `-NRQ_IPC_ERR_REVOKED`, releases session-bound delegated
  child capabilities and destroys key handles. It is idempotent and emits
  `runtime.ipc_session_revoked`.
- `nrq_ipc_session_close` attempts an authenticated CLOSE frame, then closes
  the transport and releases keys/delegations. It is idempotent.
- `nrq_ipc_session_free` closes if needed and frees the wrapper.
- On abrupt peer termination the OS closes the transport; the next receive or
  send reports a closed/terminal error and releases session resources.
  Audit records the closure when auditing is configured.
- There is no silent reconnection and no reuse of a stale session ID or key.
  After closure or failure the owner creates a new connection and completes a
  fresh handshake with fresh nonces, so old frames cannot be accepted in a new
  session. Replay state is bounded by the session lifetime and discarded with
  it.

## 8. Replay and ordering protection

Each direction has a strict `ReplayGuard` with expected sequence starting at 1
and expected epoch starting at 1. Sequence numbers cover every frame in that
direction, including control frames. Duplicate or stale-epoch frames return
`-NRQ_IPC_ERR_REPLAY`; a gap returns `-NRQ_IPC_ERR_ORDER`; a future epoch or
malformed state returns a protocol error; sequence exhaustion fails with a
limit error. A violation fails the session closed. This is independent of
transport ordering.

## 9. Audit integration

The runtime emits the fifteen `runtime.ipc_*` events listed in
`docs/nve/IPC_ARCHITECTURE.md` through the S5 trusted path. Events carry
operation names, reason/outcome strings and hashed resources; payload bytes,
channel keys, session keys, nonces, credentials and file contents are not
logged. In required audit mode, delivery failure of a required pre-operation
or post-operation event makes that operation fail closed with
`-NRQ_IPC_ERR_AUDIT`; this is covered by the runtime tests and the dedicated
fail-closed audit executable.
