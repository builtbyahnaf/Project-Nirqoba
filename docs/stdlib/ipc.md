# Secure IPC (`ipc`)

This document describes the standard-library module `lib/std/ipc.nrqba`. The
underlying C ABI is in `runtime/include/nirqoba/runtime/ipc.h`; architecture,
protocol and session details are in `docs/nve/IPC_ARCHITECTURE.md`,
`docs/nve/IPC_PROTOCOL.md`, `docs/nve/IPC_SESSIONS.md` and
`docs/nve/IPC_DELEGATION.md`.

Import the module with `import ipc;`. IPC is opt-in: importing the module or
creating a `Trust` does not change ordinary process, socket or networking
behavior. Ordinary APIs keep their historical semantics.

S8 provides authenticated local transport with message integrity. It does
**not** encrypt message contents. Peer identity is the OS-observed process
identity captured during the handshake, not a claimed name.

## 1. Constants and queries

| Function | Value / meaning |
| --- | --- |
| `available()` | `true` when this runtime build has an IPC implementation |
| `guarantees()` | Bitmask of enforced guarantees (`uint32`) |
| `trust_same_user()` | `1` — require the peer's OS user identity to match |
| `guarantee_local_only()` | `1` — local-only endpoint |
| `guarantee_endpoint_acl()` | `2` — endpoint access restricted to the current user boundary |
| `guarantee_peer_credentials()` | `4` — OS peer credentials queried |
| `guarantee_handshake_auth()` | `8` — channel-key handshake authentication |
| `guarantee_message_integrity()` | `16` — HMAC-SHA256 frame integrity |
| `guarantee_replay_protection()` | `32` — strict sequence/epoch replay guard |
| `guarantee_key_rotation()` | `64` — client-initiated rekey |
| `guarantee_capability_delegation()` | `128` — session-bound S2 delegation |
| `guarantee_isolated_child()` | `256` — S7 isolated child compatibility |
| `status_established()` / `status_closed()` / `status_revoked()` / `status_expired()` | Session status flags |
| `status_peer_closed()` / `status_server()` / `status_failed()` | Session status flags |
| `channel_key_bytes()` | `32` |
| `max_payload_bytes()` | `65536` |
| `default_session_timeout_ms()` | `60000` |

Error helper functions return negative `NRQ_IPC_ERR_*` values:
`error_invalid()`, `error_unsupported()`, `error_auth()`, `error_policy()`,
`error_protocol()`, `error_integrity()`, `error_replay()`, `error_order()`,
`error_oversized()`, `error_timeout()`, `error_closed()`, `error_revoked()`,
`error_expired()`, `error_storage()`, `error_limit()`, `error_delegation()`,
`error_audit()`, `error_state()`, `error_identity()`, `error_crypto()`.
Delegation functions may also return negative capability authority errors.
The stdlib returns `-1` for invalid stdlib arguments such as a null handle or a
channel key that is not exactly 32 bytes.

## 2. `ipc.Trust`

Opaque explicit trust policy. Create with:

```nirqoba
Trust.create(
    borrow ptr list.List<uint8> channel_key,
    bool require_same_user,
    int64 expected_peer_pid,
    string expected_user_id,
    string expected_image_hash
) -> result.Result<Trust, int>
```

`channel_key` must contain exactly 32 bytes. The runtime copies and later
zeroes its copy; `Drop` calls `nrq_ipc_trust_free`. Pass the empty string for
`expected_user_id` or `expected_image_hash` to leave that pin unset, and `0`
for `expected_peer_pid` to leave the PID unpinned. Channel-key authentication is
always mandatory; pins narrow which OS-observed peer identities are accepted.

`runtime_handle()` returns the opaque native pointer for bridging. It carries
no authority by itself.

## 3. `ipc.Server`

Local authenticated server endpoint.

```nirqoba
Server.create(
    string endpoint_name,
    borrow ptr Trust trust,
    int max_sessions,
    int64 session_timeout_ms,
    int max_payload_bytes
) -> result.Result<Server, int>

Server.create_runtime(
    capability.RuntimeCapability authority,
    string endpoint_name,
    borrow ptr Trust trust,
    int max_sessions,
    int64 session_timeout_ms,
    int max_payload_bytes
) -> result.Result<Server, int>
```

`endpoint_name` must start with `nirqoba-`, be 8 to 96 bytes and contain only
ASCII letters, digits, `-`, `_` and `.`. Zero for `max_sessions`,
`session_timeout_ms` or `max_payload_bytes` selects the default (16, 60000 ms,
65536); the server validates the upper limits.

`create` is the unmediated explicit API. `create_runtime` requires an S2
runtime authority bound to operation `ipc.listen` (capability `ipc.listen`) for
the exact endpoint resource; denied, expired, wrong-resource or
wrong-operation authorities fail closed with a negative capability error.

Methods:

- `accept(timeout_ms: int64) -> result.Result<Session, int>` accepts one
  connection and completes the authenticated handshake. `< 0` waits forever,
  `0` polls, `> 0` bounds the accept wait; the handshake has its own bounded
  timeout.
- `close() -> result.Result<bool, int>` stops accepting new connections.
  Existing sessions remain valid. Idempotent.
- `runtime_handle() -> ptr void` returns the opaque native handle.
- `Drop` closes and frees the server.

## 4. Client connect

```nirqoba
connect(
    string endpoint_name,
    borrow ptr Trust trust,
    int64 timeout_ms
) -> result.Result<Session, int>

connect_runtime(
    capability.RuntimeCapability authority,
    string endpoint_name,
    borrow ptr Trust trust,
    int64 timeout_ms
) -> result.Result<Session, int>
```

`connect` is the unmediated explicit API. `connect_runtime` requires an S2
authority bound to operation `ipc.connect` (capability `ipc.connect`) for the
exact endpoint. Both connect the local endpoint, verify the server identity
against `trust` and complete the authenticated handshake within the timeout.

## 5. `ipc.Session`

Opaque authenticated session. One handle owns transport resources, S4 provider
key handles, replay state and session-bound delegated capabilities. `Drop`
attempts a graceful close and frees the handle.

### Messaging

- `send(borrow ptr list.List<uint8> data, int64 timeout_ms) -> result.Result<bool, int>`
  sends one binary message of 0..max payload bytes.
- `send_text(string text, int64 timeout_ms) -> result.Result<bool, int>`
  sends the UTF-8 bytes of `text` as one message.
- `receive(int64 timeout_ms) -> result.Result<list.List<uint8>, int>` receives
  one authenticated DATA message into a new owned byte list. Control frames
  (close, rekey, delegated requests/results) are handled inside receive.

Send and receive may run concurrently; concurrent sends are serialized. A
malformed, oversized, tampered, replayed, out-of-order or stale-epoch frame
fails the session closed.

### Lifecycle and status

- `rotate_keys(int64 timeout_ms) -> result.Result<bool, int>` client-side key
  rotation; the peer must be inside receive to process `RekeyInit`. Server
  sessions return `-NRQ_IPC_ERR_UNSUPPORTED`.
- `revoke() -> result.Result<bool, int>` immediately revokes the session,
  closes the transport, destroys key handles and releases delegations.
- `close() -> result.Result<bool, int>` sends an authenticated CLOSE frame and
  closes; idempotent.
- `status() -> result.Result<SessionStatus, int>` returns `SessionStatus`
  (`flags`, `send_sequence`, `receive_sequence`, `key_epoch`, `last_error`).
- `peer_identity() -> result.Result<PeerIdentity, int>` returns the
  OS-verified peer identity captured during accept/connect. `PeerIdentity` has
  `pid: uint64`, `user_id: string_owned` (Windows SID string; Linux uid string)
  and `image_hash: string_owned` (64 hex characters of SHA-256 over the
  normalized executable path). It is diagnostic evidence, not a secret.
- `session_id() -> result.Result<list.List<uint8>, int>` returns the 16-byte
  public session identifier.
- `runtime_handle() -> ptr void`.

### Session-bound delegation

Requires a server/host session and an existing S2 runtime authority for
`fs.read_text` or `fs.write_text`:

- `delegate(capability.RuntimeCapability parent_authority, string operation,
  string resource, int64 ttl_ms) -> result.Result<uint64, int>` attenuates the
  parent and returns a random session-local identifier. The returned
  identifier carries no authority outside the owning session.
- `delegation_status(uint64 delegation_id) -> result.Result<bool, int>` reports
  whether the delegation is active for this session.
- `delegated_read(uint64 delegation_id, string path, int64 timeout_ms) ->
  result.Result<list.List<uint8>, int>` uses a delegation from the owning
  server session.
- `delegated_write(uint64 delegation_id, string path,
  borrow ptr list.List<uint8> data, int64 timeout_ms) -> result.Result<bool, int>`
  and `delegated_write_text(uint64 delegation_id, string path, string text,
  int64 timeout_ms) -> result.Result<bool, int>` write through a delegation.

Parent revocation, expiry, operation scope and exact resource checks remain
enforced by S2 when the stored child capability is used. There is a limit of
64 delegations per session and one outstanding delegated request/response.

## 6. Example

```nirqoba
import ipc;
import list;
import result;

int function main() {
    if (!available()) { return 2; }
    var list.List<uint8> key = list_new<uint8>(32);
    var int i = 0;
    while (i < 32) {
        if (!list_push<uint8>(&key, 0x11 as uint8)) { return 3; }
        i = i + 1;
    }
    switch (Trust.create(&key, true, 0 as int64, "", "")) {
        case Result.Ok(Trust trust): {
            switch (Server.create("nirqoba-example", &trust, 4, 60000 as int64, 65536)) {
                case Result.Ok(Server server): {
                    print("listening");
                    // Another process connects with the same channel key and
                    // trust policy, then returns accept + send/receive.
                }
                case Result.Err(int code): { print(code); return 4; }
            }
        }
        case Result.Err(int code): { return 5; }
    }
    return 0;
}
```

## 7. Limits and platform status

- Windows x86_64 is the qualified platform. The Linux Unix-domain socket
  implementation is source-only and unqualified. Ordinary sockets and process
  APIs are unchanged.
- No confidentiality: payload bytes are not encrypted. No shared memory or
  zero-copy path exists. No implicit authority: a token or delegation
  identifier alone is never authority.
- Authentication is based on a shared channel key plus OS-observed identity.
  Same-user or administrator processes that can read the key or process memory
  are inside or can bypass the boundary; IPC is not a sandbox.
- Only `fs.read_text` and `fs.write_text` delegations are supported.
- A server receive loop must run to serve rekey, delegated requests and close
  frames. Concurrent ordinary receives during one delegated request are not
  supported.
- Audit events are emitted through S5 when configured; required-mode audit
  delivery failure fails security-sensitive operations closed.
