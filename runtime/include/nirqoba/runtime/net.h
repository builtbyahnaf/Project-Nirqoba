// Portable network and TLS runtime ABI for Nirqoba standard modules.
#pragma once

#include <stddef.h>
#include <stdint.h>

// Status values returned by the network runtime. Native platform error codes
// are reported separately through `detail` out-parameters.
#define NRQ_NET_OK 0
#define NRQ_NET_ERR_INVALID 1
#define NRQ_NET_ERR_DNS 2
#define NRQ_NET_ERR_CONNECT 3
#define NRQ_NET_ERR_TIMEOUT 4
#define NRQ_NET_ERR_CLOSED 5
#define NRQ_NET_ERR_RESET 6
#define NRQ_NET_ERR_IO 7
#define NRQ_NET_ERR_UNSUPPORTED 8
#define NRQ_NET_ERR_TLS_HANDSHAKE 9
#define NRQ_NET_ERR_TLS_VERIFY 10
#define NRQ_NET_ERR_TLS_IO 11
#define NRQ_NET_ERR_BIND 12
#define NRQ_NET_ERR_ACCEPT 13
#define NRQ_NET_ERR_BUSY 14

// TLS trust modes. Mode 0 uses the platform system trust store. Mode 1 trusts
// only the supplied PEM/DER CA certificates and requires hostname and chain
// verification against them.
#define NRQ_TLS_TRUST_SYSTEM 0
#define NRQ_TLS_TRUST_CUSTOM_ONLY 1

#ifdef __cplusplus
extern "C" {
#endif

// Hostname resolution. `family` is 0 (any), 4 (IPv4) or 6 (IPv6). Success
// returns allocated UTF-8 text lines in the form `4|1.2.3.4\n` or
// `6|2001:db8::1\n`. Free the result with nrq_net_free_text.
// This entry point has no deadline and performs the platform lookup
// synchronously; callers that need a bound use the deadline-bearing connect or
// send APIs below.
int32_t nrq_net_resolve(const char* host, int32_t family, void** out_text,
                        int32_t* out_detail);
const char* nrq_net_cstr_view(const void* buffer);
void nrq_net_free_text(void* buffer);

// TCP client stream. timeout_ms < 0 means no deadline; >= 0 bounds the whole
// connect operation in milliseconds, including hostname resolution and all
// address attempts (0 is an immediate timeout). A bounded lookup runs on a
// fixed internal worker pool; the platform resolver itself cannot be
// interrupted, so a stuck lookup may keep one worker occupied after the caller
// has already received NRQ_NET_ERR_TIMEOUT. The waiting queue is bounded; when
// the worker set is exhausted and that queue is full, admission fails
// immediately with NRQ_NET_ERR_BUSY (detail 0) instead of waiting until the
// deadline. With timeout_ms < 0 resolution is synchronous and may block.
// Handles are opaque tokens.
int32_t nrq_net_tcp_connect(const char* host, uint16_t port, int32_t timeout_ms,
                            void** out_handle, int32_t* out_detail);
int32_t nrq_net_tcp_read(void* handle, void* buffer, int32_t capacity,
                         int32_t timeout_ms, int32_t* out_count,
                         int32_t* out_detail);
int32_t nrq_net_tcp_write(void* handle, const void* data, int32_t length,
                          int32_t timeout_ms, int32_t* out_count,
                          int32_t* out_detail);
int32_t nrq_net_tcp_close(void* handle);

// TCP listener. `host` may be null or empty for a wildcard bind. This API has
// no deadline and resolves `host` synchronously; wildcard or numeric binds do
// not depend on remote DNS.
int32_t nrq_net_tcp_listen(const char* host, uint16_t port, int32_t backlog,
                           void** out_listener, uint16_t* out_port,
                           int32_t* out_detail);
int32_t nrq_net_tcp_accept(void* listener, int32_t timeout_ms,
                           void** out_handle, int32_t* out_detail);
int32_t nrq_net_tcp_listener_close(void* listener);

// UDP socket. `family` is 4 or 6 (0 selects 4). `nrq_net_udp_bind` binds and
// reports the chosen port (use port 0 for an ephemeral port); it has no
// deadline and resolves `host` synchronously. `nrq_net_udp_send_to` applies
// timeout_ms (negative means no deadline) to both hostname resolution and the
// send wait, with the same uninterruptible-platform-lookup limit as TCP.
int32_t nrq_net_udp_open(int32_t family, void** out_handle, int32_t* out_detail);
int32_t nrq_net_udp_bind(void* handle, const char* host, uint16_t port,
                         uint16_t* out_port, int32_t* out_detail);
int32_t nrq_net_udp_send_to(void* handle, const char* host, uint16_t port,
                            const void* data, int32_t length,
                            int32_t timeout_ms, int32_t* out_sent,
                            int32_t* out_detail);
int32_t nrq_net_udp_receive_from(void* handle, void* buffer, int32_t capacity,
                                 int32_t timeout_ms, int32_t* out_length,
                                 void** out_address, uint16_t* out_port,
                                 int32_t* out_detail);
int32_t nrq_net_udp_close(void* handle);

// TLS client stream over a new TCP connection. `verify_mode` is
// NRQ_TLS_TRUST_SYSTEM or NRQ_TLS_TRUST_CUSTOM_ONLY; `ca_pem` is required for
// custom-only mode and may be null otherwise. Certificate verification is
// always enabled and includes hostname verification. A non-negative timeout_ms
// bounds hostname resolution, TCP connect, and the TLS handshake together;
// timeout_ms < 0 means no deadline and resolves synchronously.
int32_t nrq_tls_connect(const char* host, uint16_t port, int32_t timeout_ms,
                        int32_t verify_mode, const char* ca_pem,
                        int64_t ca_len, void** out_handle,
                        int32_t* out_detail);
int32_t nrq_tls_supported();
// Stable, read-only policy metadata for diagnostics and tests. The protocol
// policy accepts TLS 1.2 and TLS 1.3 only; legacy SSL/TLS versions are refused
// by both platform providers. Cipher policy descriptors identify the
// provider-side strong-suite selection (Schannel SCH_USE_STRONG_CRYPTO or
// OpenSSL security level 2 with explicit TLS 1.2/1.3 strong suites).
const char* nrq_tls_min_protocol_version();
const char* nrq_tls_max_protocol_version();
const char* nrq_tls_cipher_policy();
int32_t nrq_tls_read(void* handle, void* buffer, int32_t capacity,
                     int32_t timeout_ms, int32_t* out_count,
                     int32_t* out_detail);
int32_t nrq_tls_write(void* handle, const void* data, int32_t length,
                      int32_t timeout_ms, int32_t* out_count,
                      int32_t* out_detail);
int32_t nrq_tls_close(void* handle);

#ifdef __cplusplus
}
#endif
