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
int32_t nrq_net_resolve(const char* host, int32_t family, void** out_text,
                        int32_t* out_detail);
const char* nrq_net_cstr_view(const void* buffer);
void nrq_net_free_text(void* buffer);

// TCP client stream. timeout_ms < 0 means no deadline; >= 0 is a timeout in
// milliseconds (0 is an immediate poll). Handles are opaque tokens.
int32_t nrq_net_tcp_connect(const char* host, uint16_t port, int32_t timeout_ms,
                            void** out_handle, int32_t* out_detail);
int32_t nrq_net_tcp_read(void* handle, void* buffer, int32_t capacity,
                         int32_t timeout_ms, int32_t* out_count,
                         int32_t* out_detail);
int32_t nrq_net_tcp_write(void* handle, const void* data, int32_t length,
                          int32_t timeout_ms, int32_t* out_count,
                          int32_t* out_detail);
int32_t nrq_net_tcp_close(void* handle);

// TCP listener. `host` may be null or empty for a wildcard bind.
int32_t nrq_net_tcp_listen(const char* host, uint16_t port, int32_t backlog,
                           void** out_listener, uint16_t* out_port,
                           int32_t* out_detail);
int32_t nrq_net_tcp_accept(void* listener, int32_t timeout_ms,
                           void** out_handle, int32_t* out_detail);
int32_t nrq_net_tcp_listener_close(void* listener);

// UDP socket. `family` is 4 or 6 (0 selects 4). `nrq_net_udp_bind` binds and
// reports the chosen port (use port 0 for an ephemeral port).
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
// always enabled and includes hostname verification.
int32_t nrq_tls_connect(const char* host, uint16_t port, int32_t timeout_ms,
                        int32_t verify_mode, const char* ca_pem,
                        int64_t ca_len, void** out_handle,
                        int32_t* out_detail);
int32_t nrq_tls_supported();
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
