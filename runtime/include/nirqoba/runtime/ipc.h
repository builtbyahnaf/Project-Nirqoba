// runtime/include/nirqoba/runtime/ipc.h
// Secure local inter-process communication ABI for Nirqoba S8 (1.276-beta).
//
// S8 adds an explicit, local-only authenticated IPC channel. Ordinary process,
// pipe, socket and networking APIs are unchanged. A caller must opt in by
// creating a trust policy, a local server endpoint or a client session.
//
// Trust model summary:
//   - Transport: Windows named pipes (local only, remote clients rejected,
//     DACL limited to the creating user and SYSTEM) and a POSIX Unix-domain
//     socket source mirror on Linux (not qualified on the Windows host).
//   - Identity: the runtime queries the operating system for the peer process
//     ID, user identity (SID on Windows, uid on Linux) and executable path
//     hash. The trust policy can require the same user, a pinned process ID,
//     a pinned user identity and/or a pinned executable path hash. Process
//     name, PID, path or a claimed identifier by itself is never accepted as
//     authentication; both peers must also prove knowledge of the 32-byte
//     channel key in the handshake.
//   - Session: HMAC-SHA256 proofs over a canonical transcript bind both OS
//     identities, endpoint name, client/server nonces, session timeout and
//     maximum payload size. HKDF-SHA256 derives fresh direction keys; imported
//     keys are held as non-exportable S4 provider handles.
//   - Messages: canonical big-endian frames, strict size limits, HMAC-SHA256
//     over header and payload, session-bound sequence numbers, strict ordering
//     with duplicate/out-of-order rejection, and explicit key rotation.
//     Integrity and authenticity only: S8 does NOT provide confidentiality.
//   - Delegation: S2 runtime capabilities are attenuated locally and bound to
//     one authenticated session. A serialized delegation identifier is never
//     authority in another process or session. Delegated filesystem requests
//     are executed through the local child capability handle, so parent
//     revocation, expiry, operation and resource checks remain enforced by S2.
//
// Return convention: NRQ_IPC_OK (0) on success or a negative NRQ_IPC_ERR_*
// code. Delegation helpers can additionally return negative NRQ_CAP_ERR_*
// values from the S2 capability runtime.
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NRQ_IPC_OK 0
#define NRQ_IPC_ERR_INVALID 1
#define NRQ_IPC_ERR_UNSUPPORTED 2
#define NRQ_IPC_ERR_AUTH 3
#define NRQ_IPC_ERR_POLICY 4
#define NRQ_IPC_ERR_PROTOCOL 5
#define NRQ_IPC_ERR_INTEGRITY 6
#define NRQ_IPC_ERR_REPLAY 7
#define NRQ_IPC_ERR_ORDER 8
#define NRQ_IPC_ERR_OVERSIZED 9
#define NRQ_IPC_ERR_TIMEOUT 10
#define NRQ_IPC_ERR_CLOSED 11
#define NRQ_IPC_ERR_REVOKED 12
#define NRQ_IPC_ERR_EXPIRED 13
#define NRQ_IPC_ERR_STORAGE 14
#define NRQ_IPC_ERR_LIMIT 15
#define NRQ_IPC_ERR_DELEGATION 16
#define NRQ_IPC_ERR_AUDIT 17
#define NRQ_IPC_ERR_BUSY 18
#define NRQ_IPC_ERR_STATE 19
#define NRQ_IPC_ERR_IDENTITY 20
#define NRQ_IPC_ERR_CRYPTO 21

#define NRQ_IPC_PROTOCOL_VERSION 1
#define NRQ_IPC_CHANNEL_KEY_BYTES 32
#define NRQ_IPC_NONCE_BYTES 16
#define NRQ_IPC_SESSION_ID_BYTES 16
#define NRQ_IPC_MAC_BYTES 32
#define NRQ_IPC_HEADER_BYTES 44
#define NRQ_IPC_MAX_PAYLOAD_BYTES 65536u
#define NRQ_IPC_MAX_FRAME_BYTES (NRQ_IPC_HEADER_BYTES + NRQ_IPC_MAX_PAYLOAD_BYTES + NRQ_IPC_MAC_BYTES)
#define NRQ_IPC_DEFAULT_MAX_SESSIONS 16u
#define NRQ_IPC_MAX_SESSIONS_LIMIT 256u
#define NRQ_IPC_DEFAULT_SESSION_TIMEOUT_MS 60000ull
#define NRQ_IPC_MAX_SESSION_TIMEOUT_MS 86400000ull
#define NRQ_IPC_DEFAULT_MAX_PAYLOAD_BYTES NRQ_IPC_MAX_PAYLOAD_BYTES
#define NRQ_IPC_MAX_ENDPOINT_NAME_BYTES 96u
#define NRQ_IPC_MAX_DELEGATIONS_PER_SESSION 64u
#define NRQ_IPC_HANDSHAKE_TIMEOUT_MS 10000ull

// Trust policy flags. Unknown flags are rejected. When SAME_USER is set the
// peer's OS-verified user identity must match this process's user identity.
// Channel-key authentication is mandatory regardless of these flags.
#define NRQ_IPC_TRUST_SAME_USER (1u << 0)

// Build guarantees returned by nrq_ipc_guarantees().
#define NRQ_IPC_GUARANTEE_LOCAL_ONLY (1u << 0)
#define NRQ_IPC_GUARANTEE_ENDPOINT_ACL (1u << 1)
#define NRQ_IPC_GUARANTEE_PEER_CREDENTIALS (1u << 2)
#define NRQ_IPC_GUARANTEE_HANDSHAKE_AUTH (1u << 3)
#define NRQ_IPC_GUARANTEE_MESSAGE_INTEGRITY (1u << 4)
#define NRQ_IPC_GUARANTEE_REPLAY_PROTECTION (1u << 5)
#define NRQ_IPC_GUARANTEE_KEY_ROTATION (1u << 6)
#define NRQ_IPC_GUARANTEE_CAPABILITY_DELEGATION (1u << 7)
#define NRQ_IPC_GUARANTEE_ISOLATED_CHILD (1u << 8)

// Session status flags.
#define NRQ_IPC_STATUS_ESTABLISHED (1u << 0)
#define NRQ_IPC_STATUS_CLOSED (1u << 1)
#define NRQ_IPC_STATUS_REVOKED (1u << 2)
#define NRQ_IPC_STATUS_EXPIRED (1u << 3)
#define NRQ_IPC_STATUS_PEER_CLOSED (1u << 4)
#define NRQ_IPC_STATUS_SERVER (1u << 5)
#define NRQ_IPC_STATUS_FAILED (1u << 6)

// 1 when this build has an IPC implementation; query guarantees separately.
int32_t nrq_ipc_available(void);
uint32_t nrq_ipc_guarantees(void);

// Creates an explicit trust policy from a 32-byte channel key and optional
// peer identity pins. `flags` accepts NRQ_IPC_TRUST_SAME_USER only. A non-empty
// expected_user_id/user must be printable ASCII, expected_image_hash must be
// 64 lowercase hex characters, and expected_peer_pid 0 means not pinned.
// The key is copied into runtime memory and is never logged. Release with
// nrq_ipc_trust_free.
int32_t nrq_ipc_trust_create(const uint8_t channel_key[32], uint32_t flags,
                             uint64_t expected_peer_pid,
                             const char* expected_user_id,
                             const char* expected_image_hash,
                             void** out_trust);
void nrq_ipc_trust_free(void* trust);

// Creates a local-only server endpoint. `endpoint_name` must start with
// "nirqoba-" and contain only ASCII letters, digits, '-', '_' and '.' (up to
// NRQ_IPC_MAX_ENDPOINT_NAME_BYTES). `max_sessions` 0 selects the default (16),
// otherwise 1..256. `session_timeout_ms` 0 selects 60000 ms; values above
// NRQ_IPC_MAX_SESSION_TIMEOUT_MS are rejected. `max_payload_bytes` 0 selects
// 65536; otherwise 1..65536. The trust policy is copied.
int32_t nrq_ipc_server_create(const char* endpoint_name, const void* trust,
                              uint32_t max_sessions,
                              uint64_t session_timeout_ms,
                              uint32_t max_payload_bytes, void** out_server);

// Accepts one connection and completes the server side of the authenticated
// handshake. `timeout_ms` < 0 waits forever, 0 polls, > 0 bounds the accept
// wait. The handshake itself has a separate bounded timeout. On failure the
// transport is closed and no session is returned.
int32_t nrq_ipc_server_accept(void* server, int64_t timeout_ms,
                              void** out_session);

// Stops accepting new connections. Existing established sessions stay valid
// until closed, revoked or freed. Idempotent.
int32_t nrq_ipc_server_close(void* server);
void nrq_ipc_server_free(void* server);

// Connects to a local endpoint, verifies the server identity against `trust`,
// and completes the client side of the authenticated handshake. `timeout_ms`
// bounds the complete connect and handshake. Returns a session handle.
int32_t nrq_ipc_connect(const char* endpoint_name, const void* trust,
                        int64_t timeout_ms, void** out_session);

// Sends one message as an authenticated DATA frame. Data can be binary,
// including NUL; len may be 0..max_payload. `timeout_ms` < 0 waits forever,
// 0 polls, > 0 bounds the write. A write failure, partial write or timeout
// after transmission starts marks the session failed because framing would be
// desynchronized. Concurrent sends are serialized; send and receive may run
// concurrently.
int32_t nrq_ipc_session_send(void* session, const uint8_t* data, size_t len,
                             int64_t timeout_ms);

// Receives one authenticated DATA message into a malloc buffer released with
// nrq_ipc_free. `timeout_ms` < 0 waits forever, 0 polls, > 0 bounds the wait.
// Control frames (rekey, delegated operations, close) are handled internally.
// A malformed frame, protocol violation, integrity failure, replay, ordering
// violation or stale key epoch fails closed and closes the session.
int32_t nrq_ipc_session_receive(void* session, uint8_t** out_data,
                                size_t* out_len, int64_t timeout_ms);

// Client-side session key rotation. Sends REKEY_INIT, waits for the server's
// authenticated REKEY_ACK and switches both directions to fresh HKDF-derived
// provider key handles. Sequence counters continue across rotation and the
// epoch increases. A timeout or failure marks the session failed. Calling this
// on a server session returns -NRQ_IPC_ERR_UNSUPPORTED.
int32_t nrq_ipc_session_rotate_keys(void* session, int64_t timeout_ms);

// Immediately revokes a session: closes the transport, refuses further
// operations with -NRQ_IPC_ERR_REVOKED, releases session-bound delegated child
// capabilities and destroys the session key handles. Idempotent.
int32_t nrq_ipc_session_revoke(void* session);

// Graceful close: attempts to send an authenticated CLOSE frame, closes the
// transport, releases delegated child capabilities and destroys session keys.
// Idempotent. Later operations return -NRQ_IPC_ERR_CLOSED (or REVOKED).
int32_t nrq_ipc_session_close(void* session);

// Closes if needed and frees the session handle. Safe on null.
void nrq_ipc_session_free(void* session);

// Status snapshot. Output pointers may be null.
int32_t nrq_ipc_session_status(const void* session, uint32_t* out_flags,
                               uint64_t* out_send_seq,
                               uint64_t* out_recv_seq, uint32_t* out_epoch,
                               int32_t* out_last_error);

// Copies the OS-verified peer identity captured during accept/connect.
// Truncates cleanly into caller buffers; required sizes are always small
// (user <= 127 bytes, hash 64 hex bytes plus NUL).
int32_t nrq_ipc_session_peer_identity(const void* session, uint64_t* out_pid,
                                      char* out_user_id, size_t user_capacity,
                                      char* out_image_hash,
                                      size_t image_capacity);

// Copies the 16-byte session identifier.
int32_t nrq_ipc_session_id(const void* session,
                           uint8_t out_session_id[NRQ_IPC_SESSION_ID_BYTES]);

// Attenuates `parent_capability` locally and binds the child authority to this
// authenticated session. The parent must be an S2 runtime capability handle for
// operation "fs.read_text" or "fs.write_text" bound to `resource`; S2
// attenuation enforces the same operation/resource and a non-extending lease.
// A fresh CSPRNG delegation identifier is returned. The child handle is owned by
// the session and released on close/revoke/free. Returns 0, a negative S2
// capability error, or a negative NRQ_IPC_ERR_* code. Never serializes the
// capability handle; only the identifier can cross the channel and it is
// accepted solely by this session's local delegation table.
int32_t nrq_ipc_session_delegate(void* session, void* parent_capability,
                                 const char* operation, const char* resource,
                                 int64_t ttl_ms, uint64_t* out_delegation_id);

// Reports 0 when the delegation is active for this session, or a negative
// NRQ_IPC_ERR_* / NRQ_CAP_ERR_* status when missing, expired, revoked or
// released. Does not reveal permission data beyond the local status.
int32_t nrq_ipc_session_delegation_status(void* session,
                                          uint64_t delegation_id);

// Peer side of delegated filesystem execution. Sends a replay-protected
// DELEG_READ/DELEG_WRITE request carrying the identifier and path; the owning
// session processes it inside receive and executes the operation through its
// local child capability handle (exact path, operation, expiry and parent
// revocation remain enforced by S2). The response is bounded by the session
// payload limit. `path` must be non-empty, at most 4096 bytes and contain no
// NUL. Only one delegated request/response may be outstanding; concurrent
// normal receive/data during a delegated request is not supported.
int32_t nrq_ipc_session_delegated_read(void* session, uint64_t delegation_id,
                                       const char* path, uint8_t** out_data,
                                       size_t* out_len, int64_t timeout_ms);
int32_t nrq_ipc_session_delegated_write(void* session, uint64_t delegation_id,
                                        const char* path, const uint8_t* data,
                                        size_t len, int64_t timeout_ms);

// Frees buffers returned by nrq_ipc_session_receive/delegated_read.
void nrq_ipc_free(void* pointer);

#ifdef __cplusplus
}
#endif
