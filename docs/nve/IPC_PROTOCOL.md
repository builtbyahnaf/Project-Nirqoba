# S8 IPC Wire Protocol and Parsing Rules (`1.276-beta`)

This document defines the canonical wire format, handshake payloads, frame
limits and parser behavior implemented in `runtime/src/ipc_protocol.{h,cpp}`.
The implementation uses protocol version 1. Unknown versions, frame types,
flags, reserved bits and trailing bytes are rejected.

All multi-byte integers are unsigned big-endian. Strings are length-prefixed
with a big-endian `u16` byte length and contain no terminating NUL; payloads
are opaque bounded byte sequences unless a message type defines a layout.

## 1. Frame layout

Every frame is:

```
header (44 bytes) || payload (payload_len bytes) || MAC (32 bytes)
```

The maximum payload is `NRQ_IPC_MAX_PAYLOAD_BYTES` (65536). The maximum frame
is therefore 44 + 65536 + 32 = 65612 bytes. Frame lengths are validated before
allocation; lengths greater than the maximum, negative/overflowing arithmetic
and truncated headers or MACs are rejected without allocating the declared
payload.

### 1.1 Header fields

| Offset | Size | Field | Rule |
| --- | --- | --- | --- |
| 0 | 4 | Magic | Exact bytes `NRQI` (`0x4e 0x52 0x51 0x49`) |
| 4 | 2 | Version | `1`; any other value is `UnsupportedVersion` |
| 6 | 2 | Type | Known frame type (below) |
| 8 | 2 | Flags | Must be `0` |
| 10 | 2 | Epoch | Key epoch; `0` on handshake frames, `1` on first session keys |
| 12 | 8 | Sequence | `0` on handshake frames; monotonically increasing from `1` for session frames |
| 20 | 16 | Session ID | All zero during handshake; 16-byte session identifier for session frames |
| 36 | 4 | Payload length | `0..65536`; also bounded by the negotiated session maximum |
| 40 | 4 | Reserved | Must be `0` |

Header codec validation order covers truncation, bad magic, unsupported
version, unknown type, non-zero flags, non-zero reserved field, oversized
payload and invalid field combinations. `encode_header` requires validated
fields and writes exactly 44 bytes.

### 1.2 Frame types

| Value | Name | Direction | Purpose |
| --- | --- | --- | --- |
| 1 | `Hello` | Client to server | Client nonce, client OS identity, endpoint name |
| 2 | `Challenge` | Server to client | Server nonce, server OS identity, timeout, max payload, server proof |
| 3 | `ClientAuth` | Client to server | Client proof |
| 4 | `Ready` | Server to client | Session ID, timeout, max payload |
| 5 | `Data` | Both | Application payload |
| 6 | `Close` | Both | Graceful authenticated close |
| 7 | `RekeyInit` | Client to server | Client rekey nonce |
| 8 | `RekeyAck` | Server to client | Server rekey nonce |
| 9 | `DelegRead` | Both (peer request, host result) | Delegated filesystem read request |
| 10 | `DelegWrite` | Both | Delegated filesystem write request |
| 11 | `DelegResult` | Host to peer | Result of a delegated operation |

## 2. Authentication tags

- **Handshake frames:** The MAC is HMAC-SHA256 over
  `"nirqoba-ipc-handshake-frame-v1\n" || header || payload` using the 32-byte
  channel key. Handshake frames use sequence `0`, epoch `0` and an all-zero
  session ID. A bad tag fails the handshake with an authentication error before
  any trusted processing.
- **Session frames:** The MAC is HMAC-SHA256 over the exact received/transmitted
  `header || payload` bytes using the direction-specific session key
  (client-to-server for client frames, server-to-client for server frames).
  Keys are domain-separated at derivation and imported into S4 as
  non-exportable HMAC-SHA256 handles. Tags are compared in constant time, and
  the frame is rejected if its tag is invalid before any state changes.

S8 provides integrity and authenticity only. Payload bytes are not encrypted.

## 3. Handshake payloads

Identity encoding shared by HELLO and CHALLENGE:

```
u64 pid || string16 user_id || string16 image_hash
```

`user_id` is 1..127 printable ASCII bytes. `image_hash` is exactly 64
lowercase hexadecimal characters. `pid` must be non-zero.

| Payload | Layout (after the 44-byte header) |
| --- | --- |
| HELLO | `u16 version=1`, 16-byte client nonce, identity(client), `string16 endpoint` |
| CHALLENGE | `u16 version=1`, 16-byte server nonce, identity(server), `u64 timeout_ms`, `u32 max_payload`, 32-byte server proof |
| CLIENT_AUTH | `u16 version=1`, 32-byte client proof |
| READY | `u16 version=1`, 16-byte session ID, `u64 timeout_ms`, `u32 max_payload` |

Handshake payloads are capped at 2048 bytes. `timeout_ms` must be
`1..86400000`; `max_payload` must be `1..65536`. Endpoint names are 8..96
bytes, start with `nirqoba-`, and use only ASCII letters, digits, `-`, `_` and
`.`.

### 3.1 Transcript and proofs

The canonical transcript is:

```
"nirqoba-ipc-transcript-v1\n" ||
u16 version ||
string16 endpoint ||
16-byte client_nonce ||
16-byte server_nonce ||
identity(client) ||
identity(server) ||
u64 timeout_ms ||
u32 max_payload
```

Proofs use the channel key and distinct domain prefixes:

- Server proof = `HMAC-SHA256(channel_key, "nirqoba-ipc-server-proof-v1\n" || transcript)`.
- Client proof = `HMAC-SHA256(channel_key, "nirqoba-ipc-client-proof-v1\n" || transcript || server_proof)`.

The client checks the server proof in CHALLENGE before sending CLIENT_AUTH.
The server checks the client proof before sending READY. A peer identity that
does not match the OS-observed identity, a policy denial, a wrong proof, a
replayed/stale handshake nonce or an endpoint mismatch fails closed and no
session is returned.

### 3.2 Session material

Session keys use HKDF-SHA256 with the channel key as input key material:

- Salt = `SHA-256("nirqoba-ipc-kdf-salt-v1\n" || transcript)`.
- Info = `"nirqoba-ipc-session-keys-v1\n" || transcript`.
- 64 output bytes split into the 32-byte client-to-server key and the 32-byte
  server-to-client key.
- Session ID = first 16 bytes of
  `SHA-256("nirqoba-ipc-session-id-v1\n" || transcript)`.

The session ID is a public identifier, not a secret. Temporary raw key bytes
and hash buffers are zeroed after import into provider handles.

## 4. Session control payloads

- `Close`: empty payload. Processed inside receive; marks the peer as closed.
- `RekeyInit` / `RekeyAck`: `u16 version=1 || 16-byte nonce` (18 bytes).
  Rekey is client-initiated; frame sequence numbers continue across rotation
  and the epoch increments. The server processes `RekeyInit` only while it is
  inside receive. New keys are derived with HKDF-SHA256 from the current
  direction keys, with salt `client_nonce || server_nonce` and info
  `"nirqoba-ipc-rekey-c2s-v1\n" || session_id || u16 new_epoch` (and the
  corresponding `rekey-s2c` domain for the reverse direction). Epoch overflow
  at `0xffff` is rejected with a limit error.
- `DelegRead`: `u16 version=1 || u64 delegation_id || string16 path`. Path is
  non-empty, at most 4096 bytes and contains no NUL.
- `DelegWrite`: `u16 version=1 || u64 delegation_id || string16 path || u32 body_len || body`.
  `body_len` must equal the remaining payload; total length must fit the
  session maximum.
- `DelegResult`: `u16 version=1 || u64 delegation_id || u32 status || u32 data_len || data`.
  `data_len` must equal the remaining payload; total length must fit the
  session maximum (18-byte overhead plus data).

Delegation identifiers are non-zero random 64-bit values. They are valid only
in the owning server session's delegation table and carry no authority in
another session or after close/revoke/expiry.

## 5. Replay and ordering

Each direction tracks an expected sequence starting at `1` and expected epoch
starting at `1`. Control and data frames share the same sequence space.

| Condition | Result |
| --- | --- |
| Epoch below expected | `-NRQ_IPC_ERR_REPLAY` |
| Epoch above expected | `-NRQ_IPC_ERR_PROTOCOL` |
| Sequence at `UINT64_MAX` | `-NRQ_IPC_ERR_LIMIT` |
| Sequence below expected | `-NRQ_IPC_ERR_REPLAY` |
| Sequence above expected | `-NRQ_IPC_ERR_ORDER` |
| Exact expected sequence and epoch | Accepted, then advance |

A violation fails closed and closes the session. Transport ordering is never
treated as application-level replay protection; replay state is session-bound
and discarded with the session, so a reconnection requires a fresh handshake
with fresh nonces and session keys.

## 6. Size limits and parser safety

| Limit | Value |
| --- | --- |
| Protocol version | 1 |
| Header / MAC size | 44 / 32 bytes |
| Maximum payload | 65536 bytes |
| Maximum frame | 65612 bytes |
| Handshake payload | 2048 bytes |
| Endpoint name | 8..96 bytes |
| Session timeout | 1..86400000 ms (default 60000) |
| Active sessions per server | 1..256 (default 16) |
| Delegations per session | 64 |
| Delegated path | 1..4096 bytes, no NUL |

The parser uses a bounded `Reader` that checks remaining bytes before every
field, enforces per-string maximums, validates exact consumption of the
payload (no trailing bytes) and checks all lengths before allocation.
`Writer` builds canonical big-endian output. Unknown fields, unknown/unsupported
versions, malformed lengths and oversized payloads are rejected with negative
`NRQ_IPC_ERR_*` codes rather than being ignored.

## 7. Error codes

Public status values are non-negative constants in `ipc.h`; runtime functions
return `0` or the negative of one of these values (delegation helpers can also
return negative S2 `NRQ_CAP_ERR_*` values):

| Constant | Meaning |
| --- | --- |
| `NRQ_IPC_ERR_INVALID` | Invalid argument or state shape |
| `NRQ_IPC_ERR_UNSUPPORTED` | Unsupported operation for this role/platform |
| `NRQ_IPC_ERR_AUTH` | Handshake proof or authentication failure |
| `NRQ_IPC_ERR_POLICY` | Explicit trust policy rejected the peer |
| `NRQ_IPC_ERR_PROTOCOL` | Malformed or unsupported protocol input |
| `NRQ_IPC_ERR_INTEGRITY` | Session frame MAC verification failure |
| `NRQ_IPC_ERR_REPLAY` | Duplicate, stale-epoch or replayed frame |
| `NRQ_IPC_ERR_ORDER` | Sequence gap or out-of-order frame |
| `NRQ_IPC_ERR_OVERSIZED` | Length exceeds protocol or session limit |
| `NRQ_IPC_ERR_TIMEOUT` | Bounded wait expired |
| `NRQ_IPC_ERR_CLOSED` | Session or transport closed |
| `NRQ_IPC_ERR_REVOKED` | Session revoked |
| `NRQ_IPC_ERR_EXPIRED` | Session lifetime expired |
| `NRQ_IPC_ERR_STORAGE` | Allocation or OS storage failure |
| `NRQ_IPC_ERR_LIMIT` | Session/delegation/epoch limit reached |
| `NRQ_IPC_ERR_DELEGATION` | Unknown or unusable delegation |
| `NRQ_IPC_ERR_AUDIT` | Required audit delivery failed |
| `NRQ_IPC_ERR_BUSY` | Operation already in progress or busy |
| `NRQ_IPC_ERR_STATE` | Operation invalid for current session state |
| `NRQ_IPC_ERR_IDENTITY` | OS peer identity unavailable or rejected |
| `NRQ_IPC_ERR_CRYPTO` | S4 provider operation failed |
