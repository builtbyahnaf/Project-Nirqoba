// runtime/include/nirqoba/runtime/capability.h
// Explicit runtime capability enforcement ABI for Nirqoba S2 (1.234-beta).
//
// Static capability checks in the compiler remain compile-time only and add no
// runtime cost. Programs that opt into runtime mediation obtain an opaque
// authority handle from nrq_cap_bind (through capability.bind in std) and pass
// it to one of the mediated operations below. The handle is validated against
// an internal registry: it is never a caller-chosen identifier, boolean or
// constructible struct.
//
// Return convention:
//   0                         success
//   -NRQ_CAP_ERR_*            authority, binding, policy or resource failure
//   >0                        operation-specific platform/network status
//
// Mediated operations linearize authority checks at operation start under the
// authority root lock. A concurrent revoke makes later operations fail with
// -NRQ_CAP_ERR_REVOKED; an operation that already started completes normally.
// Expiry is checked at operation start. Filesystem operations capture the
// target file identity at bind time and open/verify/read/write through one
// handle, returning -NRQ_CAP_ERR_RESOURCE_CHANGED on replacement or mismatch.
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Error classes returned as negative values. Positive values are reserved for
// the underlying filesystem, environment, network or process runtime status.
#define NRQ_CAP_ERR_DENIED 1
#define NRQ_CAP_ERR_REVOKED 2
#define NRQ_CAP_ERR_EXPIRED 3
#define NRQ_CAP_ERR_INVALID 4
#define NRQ_CAP_ERR_UNSUPPORTED 5
#define NRQ_CAP_ERR_WRONG_OPERATION 6
#define NRQ_CAP_ERR_WRONG_RESOURCE 7
#define NRQ_CAP_ERR_CONFIG 8
#define NRQ_CAP_ERR_RESOURCE_CHANGED 9
#define NRQ_CAP_ERR_RELEASED 10
// Mandatory audit delivery failed while auditing is configured in required
// mode. The protected operation did not begin (or was not performed).
#define NRQ_CAP_ERR_AUDIT 11

// 1 when this runtime build has a qualified runtime capability implementation,
// 0 otherwise. Linux builds currently fail closed in this layer.
int32_t nrq_cap_runtime_supported(void);

// Creates an opaque authority handle bound to `operation` and `resource`.
// `ttl_ms` < 0 means no expiry; 0 is expired immediately; positive values are a
// monotonic millisecond lease. A handle is returned even when the grant is
// denied, invalid or unsupported, so callers can query nrq_cap_status or let
// the mediated operation return the explicit error. Returns 0 and *out_handle
// on success, or a negative NRQ_CAP_ERR_* value when the handle cannot be
// created. Release handles with nrq_cap_release.
int32_t nrq_cap_bind(const char* operation, const char* resource,
                     int64_t ttl_ms, void** out_handle);

// Returns 0 for an active grant, or a negative NRQ_CAP_ERR_* status:
// denied, revoked, expired, invalid, unsupported or released.
int32_t nrq_cap_status(void* handle);

// Encodes and decodes an opaque handle for APIs that can only transport a
// machine-word integer, such as the payload of a thread entry function. The
// token is not authority: decoding an arbitrary or stale token yields a handle
// that the registry rejects like any other forged handle.
int64_t nrq_cap_handle_to_token(void* handle);
void* nrq_cap_handle_from_token(int64_t token);

// Revokes an authority root and every attenuated child derived from it.
int32_t nrq_cap_revoke(void* handle);

// Releases one authority handle. The handle remains reserved as a tombstone so
// stale copies report RELEASED instead of aliasing a future grant.
int32_t nrq_cap_release(void* handle);

// Derives a narrower authority from `parent_handle`. The child must name the
// same operation and resource, must be active, and may not extend the parent's
// expiry. On failure *out_child is null and a negative NRQ_CAP_ERR_* value is
// returned.
int32_t nrq_cap_attenuate(void* parent_handle, const char* operation,
                          const char* resource, int64_t ttl_ms,
                          void** out_child);

// Mediated operations. Each call accepts the opaque handle and the operation's
// own inputs. Output buffers use the same allocators as the corresponding base
// runtime APIs: fs/env strings use nrq_fs_free_bytes (they are plain malloc
// buffers), process outputs use nrq_process_free_bytes, and net handles use the
// existing nrq_net_tcp_close family. On failure outputs are left null.
// nrq_cap_fs_read_text returns a NUL-terminated text buffer. A file that
// contains an embedded NUL byte cannot be represented as a text string and is
// rejected (on Windows with positive platform status ERROR_INVALID_DATA)
// instead of being silently truncated.
int32_t nrq_cap_fs_read_text(void* handle, const char* path, void** out_str);
int32_t nrq_cap_fs_write_text(void* handle, const char* path,
                              const char* text);
int32_t nrq_cap_env_read(void* handle, const char* name, void** out_value);
// Returns 1 when defined, 0 when absent, or negative NRQ_CAP_ERR_* on authority
// failure.
int32_t nrq_cap_env_exists(void* handle, const char* name);
int32_t nrq_cap_env_set(void* handle, const char* name, const char* value);
int32_t nrq_cap_env_remove(void* handle, const char* name);
int32_t nrq_cap_net_tcp_connect(void* handle, const char* host, uint16_t port,
                                int32_t timeout_ms, void** out_handle,
                                int32_t* out_detail);
// Runtime-mediated verified TLS client connection. The authority handle must
// be bound to operation "tls.connect" (capability "net.connect") for the exact
// host:port resource; verification is mandatory and cannot be disabled here.
int32_t nrq_cap_tls_connect(void* handle, const char* host, uint16_t port,
                            int32_t timeout_ms, int32_t verify_mode,
                            const char* ca_pem, int64_t ca_len,
                            void** out_handle, int32_t* out_detail);
int32_t nrq_cap_process_run(void* handle, const char* program,
                            int32_t* out_exit_code, void** out_stdout,
                            void** out_stderr);
// Capability-mediated isolated process execution. The handle must be bound to
// operation "process.run.isolated" (capability "process.exec") for the exact
// program string. The policy is copied into the spawned process. While the
// child runs, the runtime polls the authority lease and terminates the whole
// isolated process tree if the grant is revoked, released or expires. Returns
// 0 with captured output on normal exit, a negative NRQ_CAP_ERR_* authority
// code, or a negative NRQ_ISO_ERR_* / positive process runtime status.
int32_t nrq_cap_process_run_isolated(void* handle, const char* program,
                                     void* policy, int32_t* out_exit_code,
                                     void** out_stdout, void** out_stderr);
// Capability-mediated S10 secure process execution. The handle must be bound to
// operation "process.run.secure" (capability "process.exec") for the exact
// program string and a non-null S10 platform policy. When isolation_policy is
// non-null, S7 isolation is applied in the same launch (S7+S10 combined). The
// authority lease is polled while the child runs and revocation, release or
// expiry terminates the runtime-owned process tree. Returns 0 with captured
// output, a negative NRQ_CAP_ERR_* authority code, a negative
// NRQ_PLATFORM_ERR_* policy code, a negative NRQ_ISO_ERR_* code or a positive
// process runtime status.
int32_t nrq_cap_process_run_secure(void* handle, const char* program,
                                   const void* platform_policy,
                                   const void* isolation_policy,
                                   int32_t* out_exit_code, void** out_stdout,
                                   void** out_stderr);

// Capability-mediated S8 local IPC endpoint creation and connection. The
// authority handle must be bound to "ipc.listen" (capability "ipc.listen") or
// "ipc.connect" (capability "ipc.connect") for the exact endpoint name. The
// underlying nrq_ipc_* runtime API applies authentication, framing, replay,
// audit and delegation enforcement; these wrappers add the S2 authority gate
// before any endpoint or connection is created. Returns 0, a negative
// NRQ_CAP_ERR_* code, or a negative NRQ_IPC_ERR_* code.
int32_t nrq_cap_ipc_server_create(void* handle, const char* endpoint_name,
                                  const void* trust, uint32_t max_sessions,
                                  uint64_t session_timeout_ms,
                                  uint32_t max_payload_bytes,
                                  void** out_server);
int32_t nrq_cap_ipc_connect(void* handle, const char* endpoint_name,
                            const void* trust, int64_t timeout_ms,
                            void** out_session);

// Capability-mediated S5 audit administration and reading. These calls require
// an authority handle bound to the exact operation/resource below; raw
// nrq_audit_* ABI symbols are reserved for the queue standard library in
// language code.
//   audit.configure -> capability "audit.admin", resource = exact log_path
//   audit.read      -> capability "audit.read",  resource = exact log_path
//   audit.status    -> capability "audit.read",  resource = "status"
// Keys are passed as hexadecimal text (16..64 decoded bytes) and are copied by
// the audit runtime without being logged. Returns 0 on success, a negative
// NRQ_CAP_ERR_* authority code, or a negative NRQ_AUDIT_ERR_* runtime code.
int32_t nrq_cap_audit_configure(void* handle, const char* log_path,
                                const char* record_key_hex,
                                const char* anchor_path,
                                const char* anchor_key_hex,
                                int64_t max_records, int32_t max_archives,
                                int32_t sync_mode, int32_t required_mode);

// Reads the mediated raw log file into a malloc buffer owned by the caller and
// released with nrq_fs_free_bytes. `out_len` receives the byte length.
int32_t nrq_cap_audit_read(void* handle, const char* log_path,
                           void** out_text, size_t* out_len);

// Reads scalar status fields through the capability boundary. All output
// pointers are optional. Requires a handle bound to "audit.status" with
// resource "status".
int32_t nrq_cap_audit_status(void* handle, uint32_t* flags, uint64_t* records,
                             uint64_t* dropped_mandatory,
                             uint64_t* dropped_optional, int32_t* last_error,
                             uint64_t* anchor_seq, uint32_t* rotation_count);

#ifdef __cplusplus
}
#endif
