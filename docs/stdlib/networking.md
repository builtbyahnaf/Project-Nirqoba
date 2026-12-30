# Nirqoba Networking, TLS, URL and HTTP Guide

**Author:** Muhammad Tahmid Ahnaf (@builtbyahnaf)

This guide documents the networking foundation added in Nirqoba V2
Micro-Phase 7 (`1.018-beta`): IPv4/IPv6 addresses, DNS resolution, TCP, UDP,
TLS client transport, URL parsing, and an HTTP/1.1 client with streaming file
transfers. Micro-Phase 8 (`1.021-beta`) adds the validated Linux POSIX backend
and an OpenSSL TLS backend with verification always enabled.

The implementation is layered:

| Layer | Public module | Runtime implementation |
|---|---|---|
| Addresses, DNS, TCP, UDP | `lib/std/net.nrqba` | `runtime/include/nirqoba/runtime/net.h`, `runtime/src/socket_windows.cpp` (Windows), `runtime/src/net_linux.cpp` (Linux POSIX) |
| TLS client | `lib/std/tls.nrqba` | Schannel in `runtime/src/socket_windows.cpp`; OpenSSL in `runtime/src/tls_openssl.cpp` (Linux) |
| URL | `lib/std/url.nrqba` | Pure Nirqoba; reuses `net.parse_ipv4`/`parse_ipv6` |
| HTTP/1.1 client | `lib/std/http.nrqba` | Built on `url`, `net`, `tls`, `fs`, and `net`/`tls` C ABI calls |
| Local test servers | `tests/tools/networking/test_servers.py`, `benchmarks/networking/server.py` | Python standard library only; bind to `127.0.0.1` |

All network APIs in this release are **blocking**. Each operation accepts an
explicit millisecond timeout or uses a documented default. A negative timeout
waits without a deadline; zero is an immediate poll where the OS primitive
supports it. There is no async or cancellation token API in Phase 7.

There is no shell involvement in DNS, socket, TLS, URL, or HTTP operations.
Native OS networking, Schannel (Windows), and OpenSSL (Linux) are used
underneath; Nirqoba owns the public types, error model, parsing rules, limits,
ownership, and cleanup.

## 1. Platform status

| Platform | DNS/TCP/UDP/listeners | TLS | Validation in this phase |
|---|---|---|---|
| Windows x64 (MSVC) | Implemented with Winsock2 | Implemented with Schannel (TLS 1.2/1.3; SSLv2/3 and TLS 1.0/1.1 disabled) | Built and tested on this host: unit, integration, security, memory-model, benchmark |
| Linux x86_64 | Implemented in `runtime/src/net_linux.cpp` using POSIX sockets/poll/getaddrinfo | Implemented with OpenSSL in `runtime/src/tls_openssl.cpp` (TLS 1.2 minimum; compression disabled; OpenSSL 3.0.13 used for validation) | Validated in `1.071-beta` on native Zorin OS 18.2 (Ubuntu 24.04 noble base), kernel 7.0.0-44, GCC 13.3.0, LLVM/MLIR 23.1.4: full unit `877/877`, full integration and memory-model `1,375/1,386` (`11` skips), focused networking/TLS/HTTP `9/9`, all networking integration fixtures, and Linux benchmark medians |
| macOS | No backend yet | Unsupported | **Not implemented or validated** |

Micro-Phase 8 first validated Linux networking and TLS in a QEMU-hosted Ubuntu
24.04 VM; the repository does not include a reproducible QEMU VM harness, so
that environment was external. Micro-Phase 17 (`1.071-beta`) revalidated
networking, TLS, URL and HTTP natively on this Zorin OS 18.2 host: the full
unit suite, full integration and memory-model suites, repeated stress runs and
both benchmark runners completed. The non-networking Linux unit failures
recorded in earlier revisions were resolved by the Linux compatibility work in
`1.061-beta` (portable unit test registration, shared 8-byte GC span alignment
and platform-specific test expectations); `TODO.md` no longer tracks them.
macOS remains unimplemented.

Phase 17 hardening fixes cover Linux close wakeups, `POLLNVAL` and zero-length
handle checks, wildcard-family validation and `UdpSocket` validation in the net
layer, plus OpenSSL initialization, error draining, partial-write progress,
clean-close EOF handling, zero-length handle checks, allocation/registry
failure detail and URL resolve character validation in the TLS/URL layers.

## 2. Network types and addressing (`import net;`)

### 2.1 Public types

```nirqoba
public enum NetError {
    InvalidAddress, InvalidPort,
    ResolveFailed(int), ConnectFailed(int),
    Timeout, Closed, ConnectionReset,
    IoError(int), BindFailed(int), AcceptFailed(int),
    Unsupported, Busy, InvalidArgument
}
public struct Ipv4 { public uint8 a; public uint8 b; public uint8 c; public uint8 d; }
public struct Ipv6 { public uint16[8] groups; }
public enum IpAddress { V4(Ipv4), V6(Ipv6) }
public struct SocketAddress { public IpAddress address; public int port; }
public struct ResolvedAddress { public IpAddress address; public int family; }
public struct UdpDatagram {
    public string_owned address;
    public int port;
    public list.List<uint8> data;
}
```

`net.error_name(error) -> string_owned` returns stable names:
`invalid_address`, `invalid_port`, `resolve_failed`, `connect_failed`,
`timeout`, `closed`, `connection_reset`, `io_error`, `bind_failed`,
`accept_failed`, `unsupported`, `busy`, `invalid_argument`.
`net.error_detail(error) -> int` returns the native platform error detail
carried by a variant, or `0`. Native details are platform-specific diagnostic
numbers, not portable error identifiers.

### 2.2 Address parsing and formatting

- `net.parse_ipv4(text)` accepts four decimal octets `0..255` separated by
  `.`. Leading zeros in multi-digit octets (`01`), empty parts, whitespace,
  signs, and non-digit characters are rejected with `InvalidAddress`.
- `net.format_ipv4(ip)` emits dotted-decimal text without leading zeros.
- `net.parse_ipv6(text)` accepts full eight-group form, `::` compression, and
  a dotted IPv4 tail in the final 32 bits. Zone identifiers (`%eth0`) and
  whitespace are rejected. A second `::`, a lone leading/trailing single `:`,
  groups longer than four hex digits, or the wrong group count are rejected
  with `InvalidAddress`.
- `net.format_ipv6(ip)` emits lowercase hexadecimal with the longest run of
  two or more zero groups compressed to `::` (ties choose the leftmost run).
- `net.parse_ip(text)` returns `IpAddress.V4` or `IpAddress.V6`;
  `net.format_ip(address)` formats either kind.
- `net.parse_socket_address(host, port)` validates both parts: the host must
  be an IPv4/IPv6 literal (DNS names are not resolved here) and the port must
  be `1..65535`. It returns `InvalidAddress` / `InvalidPort` otherwise. The
  returned `SocketAddress` stores the port as `int`.

IPv4 and IPv6 are plain value structs, so they allocate nothing and can be
stored, passed, and copied freely. `SocketAddress` and `ResolvedAddress` are
also value types.

## 3. DNS resolution

API:

```nirqoba
net.resolve(host) -> Result<list.List<ResolvedAddress>, NetError>
net.resolve_family(host, family) -> Result<list.List<ResolvedAddress>, NetError>
```

- `family` is `0` (both IPv4 and IPv6), `4`, or `6`; any other value or an
  empty host returns `InvalidAddress`.
- Resolution uses `GetAddrInfoW` on Windows and `getaddrinfo` on Linux.
  Returned addresses preserve the native resolver order, with duplicate
  formatted entries removed.
- A resolution failure returns `ResolveFailed(native_code)`; there is no
  silent fallback to a hard-coded address. An empty result is a failure.
- `TcpStream.connect`, `UdpSocket.send_to` and `TlsStream.connect` resolve a
  hostname and try the returned addresses in order until one connects/sends or
  the operation deadline is exhausted. If a timeout occurs, the attempt stops
  and returns `Timeout`. On Linux (and mirrored in Windows source), a finite
  deadline covers DNS resolution as well as connect/send/TLS handshake using
  a fixed worker pool; timeout returns `Timeout` without waiting for the
  platform resolver. The resolver call itself cannot be cancelled, so a
  permanently stuck lookup may occupy one bounded pool worker after the caller
  has timed out. The four lookup workers have a bounded waiting queue of 32
  requests; when the workers are occupied and that queue is full, admission
  fails immediately with `Busy` (detail `0`) instead of waiting until the
  operation deadline. This is a transient capacity refusal, not a DNS lookup
  failure: retry later, or use the synchronous negative-timeout path when
  blocking is acceptable.
- `net.resolve`/`net.resolve_family` and no-deadline operations (negative
  timeout, binds/listeners) remain **synchronous** and have no individual DNS
  timeout; the OS resolver controls its own timeout behavior there.
- Literal IPv4 and IPv6 hosts are accepted by the resolver and by `connect`
  through the same path.

## 4. TCP

### 4.1 API

```nirqoba
net.TcpStream.connect(host, port, timeout_ms) -> Result<TcpStream, NetError>
stream.is_open() -> bool
stream.set_read_timeout(timeout_ms)
stream.set_write_timeout(timeout_ms)
stream.read(max_bytes) -> Result<list.List<uint8>, NetError>
stream.read_with_timeout(max_bytes, timeout_ms) -> Result<list.List<uint8>, NetError>
stream.write(borrow ptr list.List<uint8> data) -> Result<int, NetError>
stream.write_with_timeout(borrow ptr list.List<uint8> data, timeout_ms) -> Result<int, NetError>
stream.write_text(string text) -> Result<int, NetError>
stream.into_raw() -> ptr void
stream.close() -> Result<bool, NetError>

net.TcpListener.bind(host, port, backlog) -> Result<TcpListener, NetError>
listener.local_port() -> int
listener.is_open() -> bool
listener.accept(timeout_ms) -> Result<TcpStream, NetError>
listener.close() -> Result<bool, NetError>
```

`net.tcp_connect(host, port)` and `net.tcp_connect_timeout(host, port, timeout_ms)`
are convenience wrappers for `TcpStream.connect`.

### 4.2 Behavior and ownership

- `TcpStream.connect` accepts ports `1..65535`. `timeout_ms < 0` waits without
  a deadline; `0` is an immediate poll. Connect uses non-blocking sockets and a
  deadline, and tries each resolved address in order.
- `write` and `write_text` complete all bytes before returning success; a
  partial native write is continued until the whole buffer is sent or the write
  timeout expires. `read(max_bytes)` returns up to `max_bytes` bytes; an empty
  list means the peer closed the connection cleanly. Callers must handle
  partial reads themselves.
- Remote closure is reported by a zero-length read when the peer sent a clean
  FIN. A reset or aborted connection maps to `ConnectionReset` or
  `IoError(detail)` depending on the native result. A read on a closed local
  stream returns `Closed`.
- Timeouts map to `Timeout`. `ConnectFailed(detail)` carries the native error
  for a failed connection (for example `WSAECONNREFUSED` or a failed
  non-blocking connect status).
- `close()` is idempotent and sets the handle to null. `Drop` closes an
  unclosed handle exactly once, including on error paths and early returns.
  `into_raw()` transfers ownership to the caller for integration with the HTTP
  transport; after it returns, the stream object no longer closes the handle.
- Optional per-stream read and write timeouts are stored on the object.
  `set_read_timeout` / `set_write_timeout` affect subsequent operations; the
  `*_with_timeout` helpers temporarily override and restore the stored value.
- `TcpListener.bind("", port, backlog)` binds a wildcard address; `port` may
  be `0` to request an ephemeral port, reported by `local_port()`. `accept`
  returns a new `TcpStream` that owns its accepted socket and inherits the
  accept timeout as its default read/write timeout.
- Large transfers do not require the whole payload to be in memory at the
  socket layer: callers choose buffer sizes and use repeated `read`/`write`
  calls. `TcpStream.write` still takes one byte list per call, so callers that
  need bounded upload memory should feed fixed-size chunks (the HTTP streaming
  layer does this from files).

## 5. UDP

### 5.1 API

```nirqoba
net.UdpSocket.open(family) -> Result<UdpSocket, NetError>       // family 4 or 6
net.UdpSocket.bind(host, port, family) -> Result<UdpSocket, NetError>
socket.local_port() -> int
socket.send_to(host, port, borrow ptr list.List<uint8> data, timeout_ms) -> Result<int, NetError>
socket.send_text_to(host, port, text, timeout_ms) -> Result<int, NetError>
socket.receive_from(max_bytes, timeout_ms) -> Result<UdpDatagram, NetError>
socket.close() -> Result<bool, NetError>
```

- `family` must be `4` or `6`. `bind` accepts port `0` for an ephemeral port
  and reports the chosen port through `local_port()`.
- Datagram boundaries are preserved. Payload validation rejects negative
  lengths and lengths above `65507` bytes (IPv4 UDP payload limit) with
  `InvalidArgument`; receive `max_bytes` is `1..65535`.
- `send_to` returns the number of bytes sent and `receive_from` returns the
  sender address as text, the source port, and the received bytes.
- **UDP does not guarantee delivery, ordering, duplicate suppression, or
  congestion control.** The module exposes datagram semantics only and does
  not claim reliable transport.
- On Windows a received datagram larger than `max_bytes` reports an I/O error
  (`WSAEMSGSIZE`); Linux may silently truncate a datagram that exceeds the
  buffer. Portable callers should size receive buffers for the expected
  payload.
- `close()` and `Drop` release the socket handle deterministically. On Linux,
  closing a socket from another thread wakes a blocked read/accept/receive
  with `Closed`.

## 6. Socket lifecycle and error mapping

Every runtime handle is stored in an opaque registry token owned by a
`TcpStream`, `TcpListener`, `UdpSocket`, or `TlsStream`. Native functions
validate handles before use; closing twice is safe and succeeds; operations on a
closed handle return `Closed` in the Nirqoba wrappers. Handles are never
exposed as Windows-only `SOCKET` values in public types.

Runtime status codes shared by `net` and `tls` (in
`runtime/include/nirqoba/runtime/net.h`):

| Code | Name | Public mapping |
|---:|---|---|
| 0 | `NRQ_NET_OK` | success |
| 1 | `NRQ_NET_ERR_INVALID` | `InvalidArgument` (net) / `InvalidConfiguration` (TLS) |
| 2 | `NRQ_NET_ERR_DNS` | `ResolveFailed(detail)` |
| 3 | `NRQ_NET_ERR_CONNECT` | `ConnectFailed(detail)` |
| 4 | `NRQ_NET_ERR_TIMEOUT` | `Timeout` |
| 5 | `NRQ_NET_ERR_CLOSED` | `Closed` |
| 6 | `NRQ_NET_ERR_RESET` | `ConnectionReset` |
| 7 | `NRQ_NET_ERR_IO` | `IoError(detail)` |
| 8 | `NRQ_NET_ERR_UNSUPPORTED` | `Unsupported` |
| 9 | `NRQ_NET_ERR_TLS_HANDSHAKE` | `HandshakeFailed(detail)` |
| 10 | `NRQ_NET_ERR_TLS_VERIFY` | `CertificateRejected(detail)` |
| 11 | `NRQ_NET_ERR_TLS_IO` | `IoError(detail)` (TLS) / `TlsIoFailed(detail)` (HTTP) |
| 12 | `NRQ_NET_ERR_BIND` | `BindFailed(detail)` |
| 13 | `NRQ_NET_ERR_ACCEPT` | `AcceptFailed(detail)` |
| 14 | `NRQ_NET_ERR_BUSY` | `Busy` (detail `0`; bounded DNS lookup queue is full) |

The HTTP layer maps these into `http.HttpError` variants:
`ResolveFailed`, `ConnectFailed`, `Timeout`, `ConnectionClosed`,
`TlsHandshakeFailed`, `TlsCertificateRejected`, `TlsIoFailed`,
`TlsUnsupported`, `Busy`, and `IoError`, preserving native detail codes.

## 7. TLS client (`import tls;`)

### 7.1 Configuration and API

```nirqoba
public enum TlsError {
    InvalidConfiguration, ResolveFailed(int), ConnectFailed(int),
    Timeout, Closed, ConnectionReset, HandshakeFailed(int),
    CertificateRejected(int), IoError(int), Unsupported, Busy
}
public struct ClientConfig {
    public int connect_timeout_ms;
    public int read_timeout_ms;
    public int write_timeout_ms;
    public int trust_mode;       // 0 = system trust store, 1 = custom CA only
    public bool has_custom_ca;
    public string_owned ca_pem;
}

tls.is_supported() -> bool
tls.default_config() -> Result<ClientConfig, TlsError>
tls.custom_ca_config(string pem) -> Result<ClientConfig, TlsError>
tls.TlsStream.connect(host, port, borrow ptr ClientConfig config) -> Result<TlsStream, TlsError>
tls.TlsStream.connect_default(host, port) -> Result<TlsStream, TlsError>
tls.connect(host, port) -> Result<TlsStream, TlsError>
tls.connect_with_config(host, port, borrow ptr ClientConfig config) -> Result<TlsStream, TlsError>
```

Instances provide the same read/write/close surface as `TcpStream`:
`is_open`, `set_read_timeout`, `set_write_timeout`, `read`,
`read_with_timeout`, `write`, `write_with_timeout`, `write_text`, `into_raw`,
`close`, and deterministic `Drop` cleanup. Timeouts use the same millisecond
convention (`< 0` no deadline, `0` immediate poll). A negative
`connect_timeout_ms` is rejected as `InvalidConfiguration`. Note that
`ClientConfig.trust_mode == 1` is accepted only with `has_custom_ca == true`;
the convenience `custom_ca_config(pem)` sets both. The read/write timeouts are
stored at connect time; changing them through a config after connecting does
not alter an existing stream.

### 7.2 Verification behavior

- **Certificate-chain verification and hostname verification are always
  enabled.** There is no insecure mode, no verification toggle, and no
  fallback to plaintext when TLS fails.
- `trust_mode == 0` uses the platform trust store: the Windows system
  certificate store through Schannel on Windows, and OpenSSL's default verify
  paths (the OS CA bundle) on Linux. `trust_mode == 1` uses an exclusive store
  built only from the supplied CA material, so only the supplied CA
  certificate(s) are trusted; hostname and chain verification still apply
  against that store.
- `custom_ca_config(pem)` accepts one or more PEM CA certificates or a single
  raw DER certificate. It copies the material into owned `ca_pem`, sets
  `trust_mode = 1` and `has_custom_ca = true`, and uses 30,000 ms default
  timeouts. Empty input returns `InvalidConfiguration`. The Linux loader
  accepts PEM certificate bundles and one raw DER certificate, and rejects
  material with trailing bytes after a DER certificate.
- Invalid configuration (empty host, port outside `1..65535`, negative connect
  timeout, trust mode other than 0/1, custom trust mode without CA material)
  returns `InvalidConfiguration`.
- Invalid/unparseable CA material fails closed during the connect attempt with
  `CertificateRejected` and a native detail (for example `ERROR_INVALID_DATA`
  on Windows or `X509_V_ERR_INVALID_CA` on Linux).
- Protocol policy disables SSLv2, SSLv3, TLS 1.0, and TLS 1.1 on Windows
  (`SP_PROT_SSL2/SSL3/TLS1_0/TLS1_1_CLIENT` disabled in `SCH_CREDENTIALS`) and
  sets `SSL_CTX_set_min_proto_version(TLS1_2_VERSION)` with
  `SSL_OP_NO_COMPRESSION` on Linux. Both backends negotiate TLS 1.2 or TLS 1.3.
  Both paths are covered by tests (TLS 1.2 test endpoint on port 19448 and
  default TLS 1.3 endpoint on port 19443).
- Certificate failures return `CertificateRejected(detail)` where detail is
  the native chain policy error (for example expired, untrusted root, or
  hostname mismatch). Handshake failures such as an old-protocol server or a
  plaintext HTTP peer return `HandshakeFailed(detail)`.
- On Windows the implementation builds the chain with `CertGetCertificateChain`
  and `CertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_SSL, ...)`. On Linux
  OpenSSL performs chain, expiry, trust-anchor, and hostname/IP verification
  during `SSL_connect` (`SSL_VERIFY_PEER`, `SSL_set1_host` /
  `X509_VERIFY_PARAM_set1_ip_asc`); SNI is sent for DNS hostnames and omitted
  for IP literals. Neither backend enables online revocation checking, so
  revoked-certificate checking is not performed in this release. Private key
  material is never used or logged by the client, and diagnostics contain
  native status/detail codes only.
- On Linux, an abrupt peer close without TLS `close_notify` is reported as
  `ConnectionReset` during reads, matching the Windows reset mapping. Closing
  a TLS stream from another thread wakes a blocked read or write with `Closed`.
  The Linux backend uses nonblocking sockets with monotonic deadlines and sends
  through a custom BIO with `MSG_NOSIGNAL` so a closed peer cannot terminate the
  process with `SIGPIPE`.
- Custom `ClientConfig` values contain an owned `ca_pem` field. Pass configs by
  `borrow ptr` (as the API requires) rather than copying them by value; copying
  an owned struct creates two owners of the same text buffer. The included
  fixtures build configs through `custom_ca_config`/`default_config` and pass
  them by borrow.

### 7.3 Platform trust-store notes

- Windows: the system trust store is the machine/user Windows certificate
  store used by Schannel (`CertGetCertificateChain` with the default engine).
- Linux: system trust is OpenSSL's default verify paths
  (`SSL_CTX_set_default_verify_paths()`), which read the distribution CA
  bundle. The Ubuntu 24.04 validation environment had the standard
  `ca-certificates` bundle installed. A system-trust connection to a
  test-CA-signed-only server is rejected as untrusted.
- Custom CA: only the supplied certificates are trusted because the chain
  engine uses an exclusive root store (`hExclusiveRoot` on Windows) or an
  otherwise-empty OpenSSL verify store. This is useful for local fixtures and
  private registries.
- macOS: no backend exists; TLS calls are unsupported on macOS.

## 8. URL parsing and manipulation (`import url;`)

### 8.1 API

```nirqoba
public enum UrlError {
    Empty, InvalidScheme, MissingHost, InvalidHost, InvalidPort,
    InvalidCharacter, InvalidEncoding, UnsupportedAuthority, Malformed
}
public struct Url {
    public string_owned scheme;
    public string_owned host;
    public int port;              // 0 means default for scheme
    public string_owned path;
    public string_owned query;
    public string_owned fragment;
    public bool has_query;
    public bool has_fragment;
    public bool is_ipv6_host;
}

url.parse(string input) -> Result<Url, UrlError>
url.format(borrow ptr Url value) -> string_owned
url.clone(borrow ptr Url value) -> Url
url.resolve(borrow ptr Url base, string reference) -> Result<Url, UrlError>
url.from_parts(scheme, host, port, path, query) -> Result<Url, UrlError>
url.error_name(error) -> string_owned
url.percent_encode(string input) -> string_owned
url.percent_encode_path(string input) -> string_owned
url.percent_encode_query(string input) -> string_owned
url.percent_decode(string input) -> Result<string_owned, UrlError>
url.is_valid_host(string host) -> bool
url.default_scheme_port(scheme) -> string_owned
url.default_port(scheme) -> int
url.effective_port(borrow ptr Url value) -> int
```

### 8.2 Rules

- Only hierarchical URLs with an authority are accepted:
  `scheme://host[:port][/path][?query][#fragment]`. The scheme is lowercased
  and must start with an ASCII letter; `http` and `https` default to ports 80
  and 443.
- User information (`user@host`) is rejected with `UnsupportedAuthority`
  instead of being silently discarded. Backslashes, control characters,
  spaces (0x20 and below), DEL, and non-ASCII bytes in the raw URL are rejected
  with `InvalidCharacter`. Percent escapes are preserved in component text by
  `parse`; `percent_decode` validates and decodes `%HH` sequences and rejects
  malformed escapes with `InvalidEncoding`.
- Hosts are validated as a hostname, dotted IPv4 literal, or bracketed IPv6
  literal. Bracketed IPv6 is validated by `net.parse_ipv6` and stored in
  canonical compressed form without brackets; `format` re-adds brackets.
  Invalid hosts and ports return `InvalidHost` / `InvalidPort`. A bracketed
  address with junk after `]` or without `:port` is rejected.
- Parsing preserves the path text as given except that an empty path becomes
  `/`; dot-segment removal is applied by `url.resolve`. Fragments are retained
  in `Url` but are never sent in HTTP request targets.
- `url.resolve(base, reference)` implements RFC 3986-style relative
  resolution: absolute URLs, scheme-relative references, absolute paths,
  relative paths merged with the base directory, query-only references, and
  fragment-only references. Relative resolution removes dot segments (`.` and
  `..`). Unsupported/non-hierarchical schemes return `InvalidScheme`.
- `percent_encode` leaves RFC 3986 unreserved characters
  (`A-Z a-z 0-9 - . _ ~`) unchanged and encodes every other byte as `%HH`.
  `percent_encode_path`/`percent_encode_query` provide the corresponding
  path/query variants with their additional allowed characters.
- `from_parts` builds and validates a URL; an IPv6 host is bracketed in the
  composed text before parsing.
- `Url` owns its text fields. Local `Url` variables in std code are released
  with `drop.in_place<url.Url>(&value)` after use; callers that bind one to a
  `var` should do the same or pass it into an owned return path.

## 9. HTTP/1.1 client (`import http;`)

### 9.1 Scope and transport

`lib/std/http.nrqba` implements a blocking HTTP/1.1 client over cleartext HTTP
and HTTPS. It supports GET, HEAD, POST, PUT, PATCH, and DELETE; headers; text
and byte-list request bodies; streaming file uploads/downloads; chunked
responses; content-length and close-delimited responses; redirects; timeouts;
and explicit header/body size limits. Every request sends `Connection: close`
and uses one connection per request; connection reuse, HTTP/2, HTTP/3,
proxying, WebSocket upgrades, and request transfer encodings are deliberately
unsupported.

### 9.2 Request API

```nirqoba
public enum HttpError {
    InvalidMethod, InvalidUrl(int), UnsupportedScheme, InvalidArgument,
    InvalidHeader, ResolveFailed(int), ConnectFailed(int), Timeout,
    TlsHandshakeFailed(int), TlsCertificateRejected(int), TlsIoFailed(int),
    TlsUnsupported, ConnectionClosed, ProtocolError(int),
    HeaderTooLarge(int), BodyTooLarge(int), Unsupported, RedirectLoop,
    RedirectScheme, Busy, IoError(int)
}

http.Request.create(method, url_text) -> Result<Request, HttpError>
http.request_create(method, url_text) -> Result<Request, HttpError>  // alias
http.is_supported_method(method) -> bool
request.set_header(name, value) / add_header(name, value) -> Result<bool, HttpError>
request.has_header(name) / header_value(name) / header_count()
request.header_name_at(index) / header_value_at(index)
request.set_body_text(text) -> Result<bool, HttpError>
request.set_body_bytes(borrow ptr list.List<uint8> data) -> Result<bool, HttpError>
request.set_body_file(path) -> Result<bool, HttpError>
request.body_size() -> int
request.copy_body() -> list.List<uint8>
request.body_file_length() -> Result<int64, HttpError>
request.open_body_file() -> Result<fs.File, HttpError>
request.clone_target() -> url.Url
request.add_query(name, value) -> Result<bool, HttpError>
request.set_follow_redirects(bool follow)
request.set_max_redirects(int max_redirects) -> Result<bool, HttpError>
request.set_limits(int max_header_bytes, int64 max_body_bytes)
request.set_timeouts(int connect_ms, int read_ms, int write_ms) -> Result<bool, HttpError>
```

- Methods are uppercased; `GET`, `HEAD`, `POST`, `PUT`, `PATCH`, and `DELETE`
  are accepted. `TRACE`, `CONNECT`, and other verbs return `InvalidMethod`.
- `Request.create` validates the URL through `url.parse`. Unsafe schemes
  return `UnsupportedScheme`; malformed URLs, invalid ports, CRLF/space/control
  injection, and other URL errors return `InvalidUrl`. (The current
  implementation reports `InvalidUrl(0)` rather than the specific
  `url.UrlError` variant.)
- Headers are stored as ordered case-insensitive name/value pairs.
  `set_header` replaces the first matching entry (extra duplicates added with
  `add_header` remain); `add_header` appends. Names must be RFC token ASCII,
  `1..256` bytes; values must be at most `16384` bytes with no CR, LF, NUL, or
  control bytes other than tab. Invalid input returns `InvalidHeader`.
  Request construction rejects `Transfer-Encoding` headers, duplicate `Host`,
  and conflicting `Content-Length` values; automatic headers supply `Host`,
  `Connection: close`, `Accept: */*`, `User-Agent: Nirqoba-HTTP/1.0`, and
  `Content-Length` when a body is present.
- `set_body_text`/`set_body_bytes` copy into an owned byte list and set
  `has_body`. `set_body_file` validates that the path exists and records
  `body_file`/`has_body_file`; the file is opened and streamed in 16 KiB
  chunks only when the request is sent. Setting one body kind clears the other.
- `add_query(name, value)` percent-encodes both name and value, appends to the
  URL query with `&` when needed, and replaces the existing query field
  through CDMM field cleanup. An empty name returns `InvalidArgument`.
- Defaults: follow redirects on, `max_redirects = 5` (valid range `0..50`;
  outside returns `InvalidArgument`), response header limit `65536` bytes,
  response body limit `67108864` bytes (64 MiB), and all timeouts `30000` ms.
  `set_limits` sets header/body limits; zero body limit means unlimited, and a
  negative body limit or non-positive header limit makes the request fail
  with `InvalidArgument` when its stream opens.
  `set_timeouts` rejects negative values with `InvalidArgument`.

### 9.3 Response API

```nirqoba
http.Client.create() -> Client
http.Client.create_with_custom_ca(pem) -> Result<Client, HttpError>
client.send(borrow ptr Request request) -> Result<Response, HttpError>

public class Response {
    public int status;
    public string_owned status_text;
    public Headers headers;
    public list.List<uint8> body;
    public string_owned final_url;
    public int redirect_count;
    public int64 content_length;   // -1 when absent (chunked/close-delimited)
    public bool was_chunked;
    response.is_success() -> bool  // 200..299
    response.is_redirect() -> bool // 301,302,303,307,308
    response.header(name) -> string_owned
    response.has_header(name) -> bool
    response.text() -> string_owned
    response.length() -> int
}

http.send(borrow ptr Request request) -> Result<Response, HttpError>
http.get(url_text) -> Result<Response, HttpError>
http.post_text(url_text, content_type, text) -> Result<Response, HttpError>
http.open(borrow ptr Request request) -> Result<HttpStream, HttpError>
http.open_with_client(borrow ptr Request request, borrow ptr Client client) -> Result<HttpStream, HttpError>
```

- `Client.create()` uses the platform trust store. `create_with_custom_ca(pem)`
  creates a TLS client trusting only the supplied CA material (empty input
  returns `InvalidArgument`); it still enforces chain and hostname verification
  through `tls`.
- HTTP 4xx and 5xx statuses are returned as `Ok(Response)` with the received
  status, headers, and body. They are not transport errors. Transport, DNS,
  TLS, protocol, timeout, and limit failures are returned as `Err(HttpError)`.
- `Response.text()` decodes the body bytes into a UTF-8 text value skipping
  NUL bytes (Nirqoba text values are NUL-terminated); use the `body` byte list
  for exact binary data. `response.length()` reports byte length.
- Response head parsing validates the status line (`HTTP/1.0` or `HTTP/1.1`,
  three-digit final status `200..599`; interim 1xx responses are rejected with
  `ProtocolError`), header names/values, CRLF line endings, and framing.
  Malformed status lines, LF-only responses, malformed headers, invalid or
  conflicting `Content-Length`, duplicate `Transfer-Encoding`, unsupported
  transfer codings, `Content-Length` plus `Transfer-Encoding`, bad chunk sizes,
  bad chunk line endings, truncated bodies, and malformed trailers fail closed
  with `ProtocolError` or `Unsupported`.
- Header bytes are bounded by `max_response_header_bytes`, individual header
  lines by 16 KiB, header count by 256, and chunk trailers by 128 entries.
  Oversized response heads return `HeaderTooLarge`; bodies exceeding
  `max_body_bytes` return `BodyTooLarge`. These limits apply before unbounded
  buffering.
- Chunked responses accept chunk extensions and consume trailers without
  merging them into response headers. `was_chunked` records the transfer
  encoding. Close-delimited bodies end at EOF; content-length bodies require
  exactly the declared byte count and report truncation as `ProtocolError`.
- Redirect policy: 301/302 switch non-GET/HEAD methods to GET, 303 switches to
  GET and drops the body, and 307/308 preserve method and body. Relative and
  absolute HTTP(S) locations resolve with `url.resolve`. A loop or exceeding
  `max_redirects` returns `RedirectLoop`; redirects to a non-HTTP(S) scheme
  (including `file://`) return `RedirectScheme`; a malformed location returns
  `ProtocolError`. Locations remain subject to URL validation and
  credentials/userinfo rejection.
- `Client` contains owned `ca_pem` text and implements `Drop` so repeated
  client creation/destruction releases its text. Construct clients through the
  static helpers and pass them by borrow.

### 9.4 HTTP error names

`http.error_name(error)` returns stable names:
`invalid_method`, `invalid_url`, `unsupported_scheme`, `invalid_argument`,
`invalid_header`, `resolve_failed`, `connect_failed`, `timeout`,
`tls_handshake_failed`, `tls_certificate_rejected`, `tls_io_failed`,
`tls_unsupported`, `connection_closed`, `protocol_error`, `header_too_large`,
`body_too_large`, `unsupported`, `redirect_loop`, `redirect_scheme`, `busy`,
`io_error`. `http.error_detail(error)` returns the carried native/protocol
number or `0`; `Busy` has detail `0`. `tls.error_name` likewise reports
`busy` for `TlsError.Busy`.

## 10. Streaming architecture

Streaming is provided both as incremental HTTP streams and as file
transfers:

```nirqoba
http.open(request) -> Result<HttpStream, HttpError>
http.open_with_client(request, client) -> Result<HttpStream, HttpError>
stream.read_chunk(max_bytes) -> Result<list.List<uint8>, HttpError>
stream.read_all() -> Result<list.List<uint8>, HttpError>
stream.status_code() / reason_phrase() / headers_copy()
stream.header_count() / header_name_at(i) / header_value_at(i) / header(name)
stream.content_length_value() / is_chunked() / bytes_received()
stream.is_complete() / final_url_text() / redirects_followed()
stream.finish()

http.download_to_file(borrow ptr Request request, borrow ptr Client client, path)
    -> Result<DownloadResult, HttpError>
http.upload_file(method, url_text, file_path, content_type)
    -> Result<Response, HttpError>

public class DownloadResult {
    public int status;
    public Headers headers;
    public string_owned final_url;
    public int redirect_count;
    public int64 bytes_written;
}
```

- `HttpStream` reads the response head eagerly, follows redirects, and then
  returns before the body is loaded. `read_chunk(max_bytes)` returns up to
  `max_bytes` bytes from content-length, chunked, or close-delimited bodies;
  an empty list means the body is complete. `is_complete()` becomes true only
  at the declared content-length count, the chunked terminator, or EOF for
  close-delimited bodies. `finish()` closes the transport and marks the stream
  complete; `Drop` on `NetChannel` also closes an unclosed handle.
- `download_to_file` streams the body through a reusable 16 KiB read buffer
  and writes each chunk to the destination file. Memory use stays bounded
  regardless of body size. On any transport, protocol, timeout, limit, or
  write failure it closes the file/stream, removes the partial destination
  file, and returns the error. Incomplete bodies are never reported as
  success. The `DownloadResult` carries status, copied headers, final URL,
  redirect count, and bytes written; HTTP 404/500 are still downloaded as
  valid responses.
- `upload_file` configures `set_body_file` and sends the request. The request
  body is read from the file in 16 KiB chunks by the request body sender; the
  file is never loaded whole into memory. `set_body_file` rejects missing
  files before a request is sent; send failures close the file and transport.
  The request body length is checked against the declared `Content-Length`.
- Buffered `Client.send` / `http.send` / `http.get` read the entire response
  into a byte list, bounded by `max_body_bytes` (default 64 MiB). Use
  `HttpStream` or `download_to_file` when the response can exceed that limit
  or when bounded memory is required.
- Buffers: `HttpStream` uses a growable 16 KiB read buffer; `download_to_file`
  uses a 16 KiB chunk buffer; `upload_file` uses 16 KiB file chunks. These are
  bounded by configuration, though the HTTP `Client.send` response body and
  the `list.List<uint8>` arguments of `net` writes are naturally proportional
  to the caller-supplied data.
- Timeouts are stored per request and applied to connects, reads, and writes.
  A slow header or slow body raises `Timeout`; `download_to_file` removes the
  partial file in that case. There is no cancellation token; callers can bound
  blocking calls with timeouts and can close streams explicitly.

## 11. Security guarantees, threat model, and limitations

**Guarantees implemented and tested on Windows and Linux:**

- TLS certificate-chain and hostname verification are on by default and
  cannot be disabled through public APIs. Wrong host, expired, untrusted, old
  protocol, and plaintext-peer cases fail closed with specific errors.
- Custom CA mode uses an exclusive trust root; supplying invalid CA material
  returns `CertificateRejected` rather than falling back to system trust or
  plaintext. Linux tests cover PEM and DER custom CAs, DNS and IP-literal
  hosts, malformed CA rejection, and system-trust rejection of a private-CA
  certificate.
- Linux close from another thread wakes a blocked infinite-timeout TCP, TLS,
  listener or UDP operation with `Closed`; zero-length operations still check
  handle state, wildcard addresses must match the socket family, and repeated
  connect/echo/reject cycles leave the process descriptor count unchanged. The
  OpenSSL backend drains its error queue, continues partial writes, and treats
  a clean peer close as EOF while still mapping abrupt close without
  `close_notify` to `ConnectionReset`.
- Request headers reject CR/LF/NUL/control injection; URL parsing rejects
  control characters, spaces, backslashes, userinfo, and malformed percent
  escapes. HTTP request targets are checked for printable ASCII and an
  absolute path prefix.
- Strict response framing rejects invalid status lines, LF-only lines,
  malformed headers, invalid/conflicting content lengths, conflicting
  content-length/transfer-encoding, duplicate transfer-encoding, unsupported
  transfer codings, bad chunk sizes/line endings, truncated bodies, and
  malformed trailers. Header/body limits bound hostile metadata and buffered
  bodies.
- Redirect policy limits loops (default 5, max 50) and rejects non-HTTP(S)
  redirect schemes.
- Socket, TLS, file, request, and response cleanup is deterministic; the new
  memory-model fixture verifies repeated net/TLS/HTTP/streaming rounds return
  `file.text_live_count()` to zero.

**Threat model and remaining limitations (not claims of comprehensive
security):**

- No HTTP/2, HTTP/3, WebSocket, proxy, authentication, cookie, or content
  decompression support; only HTTP/1.1 is implemented.
- No connection reuse, pipelining, or connection pooling; every request opens
  a new TCP/TLS connection and sends `Connection: close`.
- Interim 1xx responses (including `100 Continue`) are rejected with
  `ProtocolError`; informational responses are not skipped or handled.
- No online certificate revocation (CRL/OCSP) checking; Windows chain
  validation uses chain policy without revocation flags and Linux does not
  configure CRL/OCSP fetching. No certificate pinning API.
- No general async DNS or cancellation API; `net.resolve` is synchronous.
  Finite-deadline connect/send/TLS operations bound hostname resolution plus
  the socket/TLS work with a fixed four-worker pool (platform resolver call
  cannot be interrupted); waiting requests queue up to 32 deep and then fail
  immediately with `Busy` (detail `0`) rather than blocking until the deadline.
  Read/write/connect timeouts are deadline-based per operation and return
  `Timeout`. In the debug runtime only, `nrq_debug_set_dns_resolve_hook`,
  `nrq_debug_dns_pending_count`, and `nrq_debug_dns_queue_capacity` expose the
  pool for saturation tests; release builds do not export them. The Linux pool
  mirror in `runtime/src/dns_deadline.cpp` carries the same bounds in source but
  was not revalidated on Linux in `1.155-beta`.
- Linux networking and TLS are validated on Zorin OS 18.2 (Ubuntu 24.04
  noble base) with GCC 13.3.0 and OpenSSL 3.0.13 on a native host; an earlier
  Micro-Phase 8 validation also passed in an external QEMU-hosted Ubuntu 24.04
  VM. No reproducible QEMU harness is committed to the repository, and other
  distributions/OpenSSL versions are not yet covered by tests. Network fixtures
  and the benchmark use fixed loopback ports (`19180`, `19200`, `19201`,
  `19443` to `19448`), so networking suites and benchmarks must not run
  concurrently on the same host. macOS has no backend and is unsupported. The
  uncompiled POSIX remnants for macOS must not be treated as supported.
- UDP provides best-effort datagrams only; no reliability, ordering, retry,
  or flow control is promised. Datagram truncation behavior differs by
  platform (Windows returns an I/O error for oversized datagrams).
- HTTP request transfer encoding (client-side chunked uploads) is unsupported;
  uploads always use a known `Content-Length` from memory or a file.
- Text accessors skip NUL bytes; binary HTTP bodies must be consumed through
  the byte list/stream APIs.
- TLS configuration structs contain owned CA text. Do not copy
  `ClientConfig` by value; pass it by borrow.
- Certificates and keys under `tests/integration/fixtures/networking/certs`
  are test fixtures only and must never be used for real services.
- The header/body limits and parser are defensive but not a formal proof of
  security. Fuzzing, long-running stress testing, and macOS validation remain
  future work.

## 12. Altair integration contract

This phase does not implement Altair, registries, dependency resolution, or
package management. The pieces available for a future remote retrieval layer
are:

- `http.Client` with default or custom CA trust for HTTPS package metadata and
  artifact downloads.
- `http.download_to_file` for bounded-memory download of archives/artifacts
  into a staging path, with partial files removed on failure and explicit
  timeout/limit policy.
- `http.get`/`http.send` and `http.error_name`/`error_detail` for structured
  status and failure reporting (4xx/5xx as `Ok(Response)`, transport/TLS/protocol
  failures as `Err(HttpError)`).
- Existing `fs`, `path`, `hash`, `archive`, and `compression` modules can
  verify and unpack downloaded content. A future Altair layer should integrate
  its own error taxonomy, signature/checksum verification, resume/retry policy,
  and concurrency/cancellation on top of these blocking foundations; those
  policies are not part of Phase 7.

## 13. Testing and benchmarks

- Unit tests: `tests/unit/net_test.cpp` covers address/DNS validation, TCP
  echo/EOF/timeout, large transfer and accept timeout, refused connections and
  lifecycle, UDP (including receive-argument validation), legacy ABI, TLS
  availability/args, and handshake timeout/refused-connect handling. Linux
  adds an in-process OpenSSL test server and 5 TLS tests: PEM and DER custom CA
  round trips with DNS and IP hosts plus timeout/close semantics, verification
  failures (wrong host, expired, untrusted, system trust rejecting the test
  CA), close waking a blocked infinite read, descriptor cleanup, and malformed
  CA rejection. On Windows x64, `NetTest` adds
  `DeadlineLookupsCoverBlockedDnsResolution` (TCP connect, UDP send, and TLS
  connect time out against a hook-blocked resolver) and
  `DnsPoolBoundsQueueAndRecoversAfterSaturation` (all workers held, 32 queued
  requests admitted, the next call fails immediately with `Busy`, detail 0,
  and the pool recovers when released). On Linux the `NetTest` suite and the
  Linux-only TLS runtime tests in `tests/unit/tls_runtime_test.cpp` cover these
  cases; the new saturation tests were validated on Windows x64 in
  `1.155-beta` and remain pending Linux revalidation. Existing Windows-only
  socket and filesystem/process tests are registered conditionally in
  `tests/CMakeLists.txt`.
- Integration fixtures: `std_url_api`, `std_net_api`, `std_tls_api`,
  `std_http_api`, `std_http_security`, `std_http_streaming`, `std_http_https`.
  They use only controlled local servers and fixture certificates. All seven
  pass on Windows (last Windows validation `1.064-beta`) and on Linux (`1.071-beta`,
  Zorin OS 18.2, OpenSSL 3.0.13). The full Linux integration and memory-model
  suite ran `1,386` cases: `1,375` passed, `0` failed, `11` skipped (`10`
  `win32`-target fixtures and `1` Vulkan ICD fixture); the focused
  networking/TLS/HTTP selection passed `9/9`. The fixtures bind fixed loopback
  ports, so run them sequentially rather than in parallel.
- Memory-model fixture: `tests/memory_model/std_networking_cleanup` verifies
  repeated TCP/TLS/HTTP requests, streaming download/upload, and chunked
  reads leave zero live owned text allocations. It passes on Windows and
  Linux.
- Test tooling: `tests/run_tests.py --compiler PATH --filter REGEX
  --timeout SECONDS` runs only integration/memory-model cases whose relative
  path matches the regex and enforces a per-case wall-clock limit (default
  120 seconds; `0` disables); timed-out cases kill their process tree and
  fail. `tests/stress/run_linux_stress.py --binary PATH --filter SUBSTRING
  --repeat N --timeout SECONDS --fail-fast` repeats the unit test binary to
  expose flaky Linux behaviour.
- Benchmark: `benchmarks/networking/` contains `main.nrqba`, `server.py`,
  `run_benchmark.py`, `README.md`, and `results.json` for loopback TCP/UDP,
  TLS handshake, HTTP/HTTPS requests, streaming download/upload, and
  working-set observations. `run_benchmark.py` auto-detects the Linux compiler
  under `build/linux-dev/bin/nirqoba` when not on Windows and accepts
  `--compiler` and `--out`; it uses the same fixed ports as the integration
  servers and must not run alongside them. Recorded baseline results in
  `results.json` remain the Windows observations. Phase 17 measured three
  Linux runs on the 4-CPU native host (medians with observed ranges, recorded
  in `docs/releases/VERSION_LOG_v2.md`): `tcp_small_avg_us` `91.602` (`63.592` to
  `100.972`), `tcp_large_mib_s` `254.388` (`222.519` to `274.725`),
  `tcp_streamed_mib_s` `304.298` (`270.106` to `359.163`), `udp_mib_s`
  `12.306` (`8.875` to `13.671`), `tls_handshake_avg_us` `4425.25` (`3994.0`
  to `8403.75`), `http_avg_us` `912.49` (`712.18` to `1420.54`),
  `http_requests_per_s` `1095.902` (`703.958` to `1404.139`), `https_avg_us`
  `5424.55` (`4673.6` to `7398.75`), `https_requests_per_s` `184.347`
  (`135.158` to `213.968`), `download_mib_s` `187.935` (`119.129` to
  `208.921`), `upload_mib_s` `196.628` (`191.911` to `246.853`),
  `download_ws_delta_bytes` `65536` (`65536` each run), `upload_ws_delta_bytes`
  `0` (`0` to `16384`), and stream working-set peak/after deltas `0`. Loopback
  measurements with Python servers vary widely between runs; these are
  local single-machine observations, not universal performance claims. See the
  benchmark README for methodology, environment, and limitations.

## 14. Document and ownership rules for new code

- Public network text crosses the boundary as UTF-8; there are no
  Windows-only type names in public APIs.
- New resource types implement `Drop` and expose idempotent `close()`.
- Owned strings and lists return from functions as `string_owned` /
  `list.List<T>` and are released by CDMM lexical cleanup. Owned struct fields
  replaced by assignment are freed with `drop.in_place<T>` before storing a new
  value; local owned `Url` values in std code are explicitly dropped after
  use. Owned HTTP clients implement `Drop` to release `ca_pem`.
- All new Nirqoba source files use the `.nrqba` extension. Tests and
  benchmarks use local endpoints only; never disable TLS verification to make a
  test pass.
