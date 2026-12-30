// Linux verified TLS client runtime for Nirqoba standard modules.
//
// Implements the `nrq_tls_*` ABI in `nirqoba/runtime/net.h` with OpenSSL.
// Certificate-chain and hostname verification are always enabled. System
// trust uses OpenSSL's default verify paths (the OS CA bundle); custom-only
// trust loads the supplied PEM/DER CA certificate(s) into an otherwise empty
// verify store. There is no verification bypass. TLS 1.2 is the minimum
// version. Sockets are nonblocking and every operation uses a monotonic
// millisecond deadline. A custom BIO uses send(MSG_NOSIGNAL) so a closed peer
// cannot terminate the process with SIGPIPE.

#if defined(__linux__)

#include <algorithm>
#include <arpa/inet.h>
#include <atomic>
#include <cerrno>
#include <climits>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <memory>
#include <mutex>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
#include <unordered_map>

#include <openssl/bio.h>
#include <openssl/crypto.h>
#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <openssl/x509_vfy.h>

#include "dns_deadline.h"
#include "nirqoba/runtime/net.h"

namespace {

struct Deadline {
  bool infinite = true;
  int64_t at_ms = 0;
};

int64_t now_ms() {
  using namespace std::chrono;
  return duration_cast<milliseconds>(steady_clock::now().time_since_epoch())
      .count();
}

Deadline make_deadline(int32_t timeout_ms) {
  Deadline deadline;
  if (timeout_ms < 0) {
    deadline.infinite = true;
    deadline.at_ms = 0;
  } else {
    deadline.infinite = false;
    deadline.at_ms = now_ms() + static_cast<int64_t>(timeout_ms);
  }
  return deadline;
}

int32_t remaining_ms(const Deadline& deadline) {
  if (deadline.infinite) return -1;
  const int64_t diff = deadline.at_ms - now_ms();
  if (diff <= 0) return 0;
  if (diff > INT_MAX) return INT_MAX;
  return static_cast<int32_t>(diff);
}

int32_t nonzero_detail(unsigned long code, int32_t fallback) {
  const int32_t truncated = static_cast<int32_t>(code & 0x7FFFFFFFu);
  if (truncated != 0) return truncated;
  return fallback != 0 ? fallback : 1;
}

bool ensure_openssl_initialized() {
  static std::once_flag init_once;
  static bool init_ok = false;
  std::call_once(init_once, []() {
    init_ok = OPENSSL_init_ssl(OPENSSL_INIT_LOAD_SSL_STRINGS |
                                   OPENSSL_INIT_LOAD_CRYPTO_STRINGS,
                               nullptr) == 1;
  });
  return init_ok;
}

// Returns the most recent queued OpenSSL error and drains the queue so errors
// from one failed operation cannot leak into later operations on the thread.
int32_t take_openssl_error(int32_t fallback) {
  unsigned long last = 0;
  for (unsigned long code = ERR_get_error(); code != 0;
       code = ERR_get_error()) {
    last = code;
  }
  return nonzero_detail(last, fallback);
}

int32_t status_from_errno(int error, bool connecting) {
  switch (error) {
    case ETIMEDOUT:
      return NRQ_NET_ERR_TIMEOUT;
    case ENOTCONN:
    case EBADF:
    case ESHUTDOWN:
    case EPIPE:
      return NRQ_NET_ERR_CLOSED;
    case ECONNRESET:
    case ECONNABORTED:
      return NRQ_NET_ERR_RESET;
    case ECONNREFUSED:
    case EHOSTUNREACH:
    case ENETUNREACH:
      return connecting ? NRQ_NET_ERR_CONNECT : NRQ_NET_ERR_IO;
    default:
      return connecting ? NRQ_NET_ERR_CONNECT : NRQ_NET_ERR_IO;
  }
}

void set_nonblocking_cloexec(int fd) {
  const int flags = fcntl(fd, F_GETFL, 0);
  if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
  const int fd_flags = fcntl(fd, F_GETFD, 0);
  if (fd_flags >= 0) fcntl(fd, F_SETFD, fd_flags | FD_CLOEXEC);
}

int32_t wait_fd(int fd, short events, const Deadline& deadline,
                int32_t* detail) {
  while (true) {
    pollfd entry{};
    entry.fd = fd;
    entry.events = events;
    const int result = ::poll(&entry, 1, remaining_ms(deadline));
    if (result > 0) return NRQ_NET_OK;
    if (result == 0) {
      if (detail) *detail = ETIMEDOUT;
      return NRQ_NET_ERR_TIMEOUT;
    }
    if (errno == EINTR) continue;
    if (detail) *detail = errno;
    return NRQ_NET_ERR_IO;
  }
}

int32_t connect_fd(int fd, const sockaddr* address, socklen_t length,
                   const Deadline& deadline, int32_t* detail) {
  const int result = ::connect(fd, address, length);
  if (result == 0) return NRQ_NET_OK;
  if (errno != EINPROGRESS && errno != EALREADY && errno != EINTR &&
      errno != EAGAIN) {
    if (detail) *detail = errno;
    return status_from_errno(errno, true);
  }
  const int32_t wait_status = wait_fd(fd, POLLOUT, deadline, detail);
  if (wait_status != NRQ_NET_OK) return wait_status;
  int socket_error = 0;
  socklen_t option_length = sizeof(socket_error);
  if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &socket_error,
                   &option_length) != 0) {
    if (detail) *detail = errno;
    return NRQ_NET_ERR_CONNECT;
  }
  if (socket_error != 0) {
    if (detail) *detail = socket_error;
    return socket_error == ETIMEDOUT ? NRQ_NET_ERR_TIMEOUT
                                     : NRQ_NET_ERR_CONNECT;
  }
  return NRQ_NET_OK;
}

// Custom socket BIO: nonblocking send/recv with MSG_NOSIGNAL. The fd remains
// owned by TlsResource so close order stays explicit.
int socket_bio_write(BIO* bio, const char* data, int length) {
  BIO_clear_retry_flags(bio);
  void* raw_fd = BIO_get_data(bio);
  if (!raw_fd || length <= 0) return -1;
  const int fd = static_cast<int>(reinterpret_cast<intptr_t>(raw_fd));
  ssize_t written = 0;
  do {
#ifdef MSG_NOSIGNAL
    written = ::send(fd, data, static_cast<size_t>(length), MSG_NOSIGNAL);
#else
    written = ::send(fd, data, static_cast<size_t>(length), 0);
#endif
  } while (written < 0 && errno == EINTR);
  if (written < 0) {
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
      BIO_set_retry_write(bio);
    }
    return -1;
  }
  return static_cast<int>(written);
}

int socket_bio_read(BIO* bio, char* data, int length) {
  BIO_clear_retry_flags(bio);
  void* raw_fd = BIO_get_data(bio);
  if (!raw_fd || length <= 0) return -1;
  const int fd = static_cast<int>(reinterpret_cast<intptr_t>(raw_fd));
  ssize_t received = 0;
  do {
    received = ::recv(fd, data, static_cast<size_t>(length), 0);
  } while (received < 0 && errno == EINTR);
  if (received < 0) {
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
      BIO_set_retry_read(bio);
    }
    return -1;
  }
  return static_cast<int>(received);
}

long socket_bio_ctrl(BIO* bio, int command, long number, void* pointer) {
  (void)bio;
  (void)number;
  (void)pointer;
  switch (command) {
    case BIO_CTRL_FLUSH:
      return 1;
    case BIO_CTRL_GET_CLOSE:
      return BIO_CLOSE;
    case BIO_CTRL_SET_CLOSE:
      return 1;
    case BIO_CTRL_PENDING:
    case BIO_CTRL_WPENDING:
      return 0;
    default:
      return 0;
  }
}

int socket_bio_create(BIO* bio) {
  BIO_set_init(bio, 1);
  BIO_set_data(bio, nullptr);
  BIO_set_shutdown(bio, 0);
  return 1;
}

int socket_bio_destroy(BIO* bio) {
  (void)bio;
  return 1;
}

BIO_METHOD* socket_bio_method() {
  static BIO_METHOD* method = []() -> BIO_METHOD* {
    BIO_METHOD* created =
        BIO_meth_new(BIO_TYPE_SOURCE_SINK, "nirqoba socket");
    if (!created) return nullptr;
    if (BIO_meth_set_write(created, socket_bio_write) != 1 ||
        BIO_meth_set_read(created, socket_bio_read) != 1 ||
        BIO_meth_set_ctrl(created, socket_bio_ctrl) != 1 ||
        BIO_meth_set_create(created, socket_bio_create) != 1 ||
        BIO_meth_set_destroy(created, socket_bio_destroy) != 1) {
      BIO_meth_free(created);
      return nullptr;
    }
    return created;
  }();
  return method;
}

bool is_ip_literal(const char* host) {
  in_addr v4{};
  in6_addr v6{};
  return ::inet_pton(AF_INET, host, &v4) == 1 ||
         ::inet_pton(AF_INET6, host, &v6) == 1;
}

// Loads one or more PEM certificates, or one raw DER certificate, into the
// context's verify store. The caller has not loaded system roots in custom
// mode, so the supplied CA material is the only trust anchor set.
bool load_custom_ca(SSL_CTX* context, const char* data, size_t length,
                    int32_t* detail) {
  X509_STORE* store = SSL_CTX_get_cert_store(context);
  if (!store || !data || length == 0 || length > static_cast<size_t>(INT_MAX)) {
    if (detail) *detail = X509_V_ERR_INVALID_CA;
    return false;
  }
  ERR_clear_error();
  size_t parsed = 0;
  BIO* bio = BIO_new_mem_buf(data, static_cast<int>(length));
  if (bio) {
    while (true) {
      X509* certificate = PEM_read_bio_X509_AUX(bio, nullptr, nullptr, nullptr);
      if (!certificate) break;
      parsed += 1;
      if (X509_STORE_add_cert(store, certificate) != 1) {
        // Duplicate CA entries are harmless because the store already holds
        // an equivalent certificate; other failures still fail closed later.
        ERR_clear_error();
      }
      X509_free(certificate);
    }
    ERR_clear_error();
    BIO_free(bio);
  }
  if (parsed == 0) {
    const unsigned char* cursor = reinterpret_cast<const unsigned char*>(data);
    const unsigned char* end = cursor + length;
    X509* certificate =
        d2i_X509(nullptr, &cursor, static_cast<long>(length));
    if (certificate) {
      const bool consumed_all = cursor == end;
      if (consumed_all) {
        parsed += 1;
        if (X509_STORE_add_cert(store, certificate) != 1) {
          ERR_clear_error();
        }
      }
      X509_free(certificate);
    }
    ERR_clear_error();
  }
  if (parsed == 0) {
    if (detail) *detail = X509_V_ERR_INVALID_CA;
    return false;
  }
  return true;
}

int32_t handshake_failure_detail() {
  return take_openssl_error(1);
}

bool is_unexpected_eof_error() {
#ifdef SSL_R_UNEXPECTED_EOF_WHILE_READING
  const unsigned long code = ERR_peek_last_error();
  return code != 0 && ERR_GET_LIB(code) == ERR_LIB_SSL &&
         ERR_GET_REASON(code) == SSL_R_UNEXPECTED_EOF_WHILE_READING;
#else
  return false;
#endif
}

int32_t handshake(SSL* ssl, int fd, const Deadline& deadline,
                  int32_t* detail) {
  ERR_clear_error();
  while (true) {
    errno = 0;
    const int result = SSL_connect(ssl);
    if (result == 1) {
      const long verify = SSL_get_verify_result(ssl);
      if (verify != X509_V_OK) {
        if (detail) *detail = nonzero_detail(static_cast<unsigned long>(verify), 1);
        return NRQ_NET_ERR_TLS_VERIFY;
      }
      return NRQ_NET_OK;
    }
    const int ssl_error = SSL_get_error(ssl, result);
    if (ssl_error == SSL_ERROR_WANT_READ || ssl_error == SSL_ERROR_WANT_WRITE) {
      const short events = ssl_error == SSL_ERROR_WANT_READ ? POLLIN : POLLOUT;
      const int32_t wait_status = wait_fd(fd, events, deadline, detail);
      if (wait_status == NRQ_NET_ERR_TIMEOUT) return NRQ_NET_ERR_TIMEOUT;
      if (wait_status != NRQ_NET_OK) {
        return NRQ_NET_ERR_TLS_HANDSHAKE;
      }
      continue;
    }
    if (ssl_error == SSL_ERROR_SSL) {
      const long verify = SSL_get_verify_result(ssl);
      if (verify != X509_V_OK) {
        ERR_clear_error();
        if (detail) *detail = nonzero_detail(static_cast<unsigned long>(verify), 1);
        return NRQ_NET_ERR_TLS_VERIFY;
      }
      if (detail) *detail = handshake_failure_detail();
      return NRQ_NET_ERR_TLS_HANDSHAKE;
    }
    // SSL_ERROR_SYSCALL, SSL_ERROR_ZERO_RETURN, or an unexpected EOF from a
    // plaintext or old-protocol peer is a handshake failure.
    const int saved_errno = errno;
    const int32_t openssl_detail = take_openssl_error(1);
    if (detail) {
      *detail = saved_errno != 0 ? saved_errno : openssl_detail;
      if (*detail == 0) *detail = 1;
    }
    return NRQ_NET_ERR_TLS_HANDSHAKE;
  }
}

struct TlsResource {
  SSL_CTX* context = nullptr;
  SSL* ssl = nullptr;
  std::atomic<int> fd{-1};
  std::atomic<bool> closed{false};
  bool peer_closed = false;  // guarded by io_mutex
  std::mutex io_mutex;

  ~TlsResource() {
    if (ssl) SSL_free(ssl);
    if (context) SSL_CTX_free(context);
    const int descriptor = fd.exchange(-1);
    if (descriptor >= 0) ::close(descriptor);
  }
};

std::mutex tls_registry_mutex;
std::unordered_map<void*, std::shared_ptr<TlsResource>> tls_streams;
uintptr_t next_tls_token = 0x10000;

void* allocate_tls_token() {
  if (next_tls_token == 0 || next_tls_token == UINTPTR_MAX) return nullptr;
  return reinterpret_cast<void*>(next_tls_token++);
}

std::shared_ptr<TlsResource> find_tls(void* token) {
  std::lock_guard<std::mutex> lock(tls_registry_mutex);
  auto found = tls_streams.find(token);
  return found == tls_streams.end() ? nullptr : found->second;
}

void close_tls_shared(const std::shared_ptr<TlsResource>& resource) {
  if (!resource) return;
  if (resource->closed.exchange(true)) return;
  const int descriptor = resource->fd.load();
  if (descriptor < 0) return;
  std::unique_lock<std::mutex> lock(resource->io_mutex, std::try_to_lock);
  if (lock.owns_lock()) {
    if (resource->ssl) {
      // Best-effort nonblocking close_notify; never wait for the peer.
      SSL_shutdown(resource->ssl);
      ERR_clear_error();
    }
  } else {
    // Another thread is blocked in a read or write. Wake it before waiting
    // for the I/O lock so closing cannot deadlock on an infinite timeout.
    ::shutdown(descriptor, SHUT_RDWR);
    lock.lock();
  }
  const int current = resource->fd.exchange(-1);
  if (current >= 0) {
    ::shutdown(current, SHUT_RDWR);
    ::close(current);
  }
}

std::string service_text(uint16_t port) {
  char buffer[16]{};
  std::snprintf(buffer, sizeof(buffer), "%u", static_cast<unsigned>(port));
  return std::string(buffer);
}

int32_t connect_tcp(const char* host, uint16_t port, const Deadline& deadline,
                    int* out_fd, int32_t* out_detail) {
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_protocol = IPPROTO_TCP;
  const std::string service = service_text(port);
  const nirq::net_internal::DnsLookupResult lookup =
      nirq::net_internal::resolve_with_deadline(
          host, service.c_str(), hints,
          deadline.infinite ? -1 : deadline.at_ms);
  if (lookup.busy) {
    if (out_detail) *out_detail = 0;
    return NRQ_NET_ERR_BUSY;
  }
  if (lookup.timed_out) {
    if (out_detail) *out_detail = ETIMEDOUT;
    return NRQ_NET_ERR_TIMEOUT;
  }
  if (lookup.lookup_error != 0 || lookup.results == nullptr) {
    if (out_detail) {
      *out_detail = lookup.lookup_error != 0 ? lookup.lookup_error : EAI_NONAME;
    }
    return NRQ_NET_ERR_DNS;
  }
  addrinfo* results = lookup.results;
  int connected = -1;
  int32_t last_detail = 0;
  int32_t last_status = NRQ_NET_ERR_CONNECT;
  for (addrinfo* item = results; item != nullptr; item = item->ai_next) {
    const int candidate =
        ::socket(item->ai_family, item->ai_socktype, item->ai_protocol);
    if (candidate < 0) {
      last_detail = errno;
      continue;
    }
    set_nonblocking_cloexec(candidate);
    int one = 1;
    ::setsockopt(candidate, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    int32_t detail = 0;
    const int32_t status =
        connect_fd(candidate, item->ai_addr, item->ai_addrlen, deadline, &detail);
    if (status == NRQ_NET_OK) {
      connected = candidate;
      break;
    }
    last_status = status;
    last_detail = detail;
    ::close(candidate);
    if (status == NRQ_NET_ERR_TIMEOUT) break;
  }
  ::freeaddrinfo(results);
  if (connected < 0) {
    if (out_detail) *out_detail = last_detail;
    return last_status;
  }
  *out_fd = connected;
  return NRQ_NET_OK;
}

}  // namespace

extern "C" {

int32_t nrq_tls_supported() { return 1; }

const char* nrq_tls_min_protocol_version() { return "TLS 1.2"; }

const char* nrq_tls_max_protocol_version() { return "TLS 1.3"; }

const char* nrq_tls_cipher_policy() { return "openssl-seclevel-2-strong"; }

int32_t nrq_tls_connect(const char* host, uint16_t port, int32_t timeout_ms,
                        int32_t verify_mode, const char* ca_pem,
                        int64_t ca_len, void** out_handle,
                        int32_t* out_detail) {
  if (out_detail) *out_detail = 0;
  if (out_handle) *out_handle = nullptr;
  if (!out_handle || !host || !*host || port == 0 || ca_len < 0 ||
      ca_len > INT_MAX ||
      (verify_mode != NRQ_TLS_TRUST_SYSTEM &&
       verify_mode != NRQ_TLS_TRUST_CUSTOM_ONLY) ||
      (verify_mode == NRQ_TLS_TRUST_CUSTOM_ONLY &&
       (!ca_pem || ca_len == 0))) {
    return NRQ_NET_ERR_INVALID;
  }

  if (!ensure_openssl_initialized()) {
    if (out_detail) *out_detail = 1;
    return NRQ_NET_ERR_TLS_HANDSHAKE;
  }
  using ContextPtr = std::unique_ptr<SSL_CTX, decltype(&SSL_CTX_free)>;
  ContextPtr context(SSL_CTX_new(TLS_client_method()), &SSL_CTX_free);
  if (!context) {
    if (out_detail) *out_detail = take_openssl_error(1);
    return NRQ_NET_ERR_TLS_HANDSHAKE;
  }
  if (SSL_CTX_set_min_proto_version(context.get(), TLS1_2_VERSION) != 1) {
    if (out_detail) *out_detail = take_openssl_error(1);
    return NRQ_NET_ERR_TLS_HANDSHAKE;
  }
#ifdef TLS1_3_VERSION
  // Protocol policy: TLS 1.2 through TLS 1.3 only. Do not enable future draft
  // versions implicitly through provider defaults.
  if (SSL_CTX_set_max_proto_version(context.get(), TLS1_3_VERSION) != 1) {
    if (out_detail) *out_detail = take_openssl_error(1);
    return NRQ_NET_ERR_TLS_HANDSHAKE;
  }
#endif
  // Cipher policy: OpenSSL security level 2 (at least 112-bit security),
  // strong TLS 1.2 suites only, and the three standard TLS 1.3 AEAD suites.
  SSL_CTX_set_security_level(context.get(), 2);
  if (SSL_CTX_set_cipher_list(
          context.get(),
          "HIGH:!aNULL:!eNULL:!EXPORT:!LOW:!MEDIUM:!3DES:!RC4:!DES:!MD5:!PSK:!SRP") != 1) {
    if (out_detail) *out_detail = take_openssl_error(1);
    return NRQ_NET_ERR_TLS_HANDSHAKE;
  }
#if OPENSSL_VERSION_NUMBER >= 0x10101000L
  if (SSL_CTX_set_ciphersuites(
          context.get(),
          "TLS_AES_256_GCM_SHA384:TLS_CHACHA20_POLY1305_SHA256:"
          "TLS_AES_128_GCM_SHA256") != 1) {
    if (out_detail) *out_detail = take_openssl_error(1);
    return NRQ_NET_ERR_TLS_HANDSHAKE;
  }
#endif
  SSL_CTX_set_options(context.get(), SSL_OP_NO_COMPRESSION);
#ifdef SSL_OP_NO_RENEGOTIATION
  SSL_CTX_set_options(context.get(), SSL_OP_NO_RENEGOTIATION);
#endif
  SSL_CTX_set_verify(context.get(), SSL_VERIFY_PEER, nullptr);
  // Nonblocking writes can resume after a short poll for up to a whole
  // deadline; allow partial successes and retries from a different buffer.
  SSL_CTX_set_mode(context.get(),
                   SSL_MODE_ENABLE_PARTIAL_WRITE |
                       SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER);

  if (verify_mode == NRQ_TLS_TRUST_SYSTEM) {
    if (SSL_CTX_set_default_verify_paths(context.get()) != 1) {
      if (out_detail) *out_detail = take_openssl_error(1);
      return NRQ_NET_ERR_TLS_VERIFY;
    }
  } else {
    int32_t ca_detail = 0;
    if (!load_custom_ca(context.get(), ca_pem, static_cast<size_t>(ca_len),
                        &ca_detail)) {
      if (out_detail) *out_detail = ca_detail != 0 ? ca_detail : 1;
      return NRQ_NET_ERR_TLS_VERIFY;
    }
  }

  const Deadline deadline = make_deadline(timeout_ms);
  int fd = -1;
  const int32_t connect_status =
      connect_tcp(host, port, deadline, &fd, out_detail);
  if (connect_status != NRQ_NET_OK) return connect_status;

  using SslPtr = std::unique_ptr<SSL, decltype(&SSL_free)>;
  SslPtr ssl(SSL_new(context.get()), &SSL_free);
  if (!ssl) {
    ::close(fd);
    if (out_detail) *out_detail = take_openssl_error(1);
    return NRQ_NET_ERR_TLS_HANDSHAKE;
  }
  BIO_METHOD* method = socket_bio_method();
  BIO* bio = method ? BIO_new(method) : nullptr;
  if (!bio) {
    ::close(fd);
    if (out_detail) *out_detail = take_openssl_error(1);
    return NRQ_NET_ERR_TLS_HANDSHAKE;
  }
  BIO_set_data(bio, reinterpret_cast<void*>(static_cast<intptr_t>(fd)));
  SSL_set_bio(ssl.get(), bio, bio);

  if (is_ip_literal(host)) {
    if (X509_VERIFY_PARAM_set1_ip_asc(SSL_get0_param(ssl.get()), host) != 1) {
      ::close(fd);
      if (out_detail) *out_detail = take_openssl_error(1);
      return NRQ_NET_ERR_TLS_HANDSHAKE;
    }
  } else {
    if (SSL_set_tlsext_host_name(ssl.get(), host) != 1 ||
        SSL_set1_host(ssl.get(), host) != 1) {
      ::close(fd);
      if (out_detail) *out_detail = take_openssl_error(1);
      return NRQ_NET_ERR_TLS_HANDSHAKE;
    }
  }

  const int32_t handshake_status =
      handshake(ssl.get(), fd, deadline, out_detail);
  if (handshake_status != NRQ_NET_OK) {
    ::close(fd);
    ERR_clear_error();
    return handshake_status;
  }

  std::shared_ptr<TlsResource> resource;
  try {
    resource = std::make_shared<TlsResource>();
  } catch (...) {
    ::close(fd);
    if (out_detail) *out_detail = ENOMEM;
    return NRQ_NET_ERR_IO;
  }
  resource->context = context.release();
  resource->ssl = ssl.release();
  resource->fd = fd;
  try {
    std::lock_guard<std::mutex> lock(tls_registry_mutex);
    void* token = allocate_tls_token();
    if (!token) {
      if (out_detail) *out_detail = ENOMEM;
      return NRQ_NET_ERR_IO;
    }
    if (!tls_streams.emplace(token, resource).second) {
      if (out_detail) *out_detail = EIO;
      return NRQ_NET_ERR_IO;
    }
    *out_handle = token;
    return NRQ_NET_OK;
  } catch (...) {
    if (out_detail) *out_detail = ENOMEM;
    return NRQ_NET_ERR_IO;
  }
}

int32_t nrq_tls_read(void* handle, void* buffer, int32_t capacity,
                     int32_t timeout_ms, int32_t* out_count,
                     int32_t* out_detail) {
  if (out_detail) *out_detail = 0;
  if (out_count) *out_count = 0;
  if (!handle || capacity < 0 || (!buffer && capacity > 0)) {
    return NRQ_NET_ERR_INVALID;
  }
  auto resource = find_tls(handle);
  if (!resource) return NRQ_NET_ERR_CLOSED;
  std::lock_guard<std::mutex> lock(resource->io_mutex);
  if (resource->closed.load() || resource->fd < 0 || !resource->ssl) {
    return NRQ_NET_ERR_CLOSED;
  }
  if (capacity == 0) return NRQ_NET_OK;
  if (resource->peer_closed) {
    if (out_count) *out_count = 0;
    return NRQ_NET_OK;
  }
  const Deadline deadline = make_deadline(timeout_ms);
  while (true) {
    if (resource->closed.load()) return NRQ_NET_ERR_CLOSED;
    ERR_clear_error();
    errno = 0;
    const int result =
        SSL_read(resource->ssl, buffer, static_cast<int>(capacity));
    if (result > 0) {
      if (out_count) *out_count = result;
      return NRQ_NET_OK;
    }
    const int ssl_error = SSL_get_error(resource->ssl, result);
    if (ssl_error == SSL_ERROR_WANT_READ || ssl_error == SSL_ERROR_WANT_WRITE) {
      const short events = ssl_error == SSL_ERROR_WANT_READ ? POLLIN : POLLOUT;
      const int32_t wait_status =
          wait_fd(resource->fd, events, deadline, out_detail);
      if (wait_status != NRQ_NET_OK) return wait_status;
      if (resource->closed.load()) return NRQ_NET_ERR_CLOSED;
      continue;
    }
    if (resource->closed.load()) return NRQ_NET_ERR_CLOSED;
    if (ssl_error == SSL_ERROR_ZERO_RETURN) {
      resource->peer_closed = true;
      if (out_count) *out_count = 0;
      return NRQ_NET_OK;
    }
    if (ssl_error == SSL_ERROR_SSL) {
      const long verify = SSL_get_verify_result(resource->ssl);
      if (verify != X509_V_OK) {
        ERR_clear_error();
        if (out_detail) {
          *out_detail = nonzero_detail(static_cast<unsigned long>(verify), 1);
        }
        return NRQ_NET_ERR_TLS_VERIFY;
      }
      if (is_unexpected_eof_error()) {
        ERR_clear_error();
        if (out_detail) *out_detail = ECONNRESET;
        return NRQ_NET_ERR_RESET;
      }
      if (out_detail) *out_detail = take_openssl_error(1);
      return NRQ_NET_ERR_TLS_IO;
    }
    // SSL_ERROR_SYSCALL
    const int saved_errno = errno;
    ERR_clear_error();
    if (saved_errno == 0) {
      // Premature EOF without close_notify (OpenSSL 1.1 style).
      if (out_detail) *out_detail = ECONNRESET;
      return NRQ_NET_ERR_RESET;
    }
    if (saved_errno == EINTR) continue;
    if (out_detail) *out_detail = saved_errno;
    return status_from_errno(saved_errno, false);
  }
}

int32_t nrq_tls_write(void* handle, const void* data, int32_t length,
                      int32_t timeout_ms, int32_t* out_count,
                      int32_t* out_detail) {
  if (out_detail) *out_detail = 0;
  if (out_count) *out_count = 0;
  if (!handle || length < 0 || (!data && length > 0)) {
    return NRQ_NET_ERR_INVALID;
  }
  auto resource = find_tls(handle);
  if (!resource) return NRQ_NET_ERR_CLOSED;
  std::lock_guard<std::mutex> lock(resource->io_mutex);
  if (resource->closed.load() || resource->fd < 0 || !resource->ssl) {
    return NRQ_NET_ERR_CLOSED;
  }
  if (length == 0) return NRQ_NET_OK;
  const Deadline deadline = make_deadline(timeout_ms);
  int32_t sent_total = 0;
  const uint8_t* bytes = static_cast<const uint8_t*>(data);
  while (sent_total < length) {
    if (resource->closed.load()) {
      if (out_count) *out_count = sent_total;
      return NRQ_NET_ERR_CLOSED;
    }
    const int chunk = std::min<int32_t>(length - sent_total, 16384);
    ERR_clear_error();
    errno = 0;
    const int result = SSL_write(resource->ssl, bytes + sent_total, chunk);
    if (result > 0) {
      sent_total += result;
      continue;
    }
    const int ssl_error = SSL_get_error(resource->ssl, result);
    if (ssl_error == SSL_ERROR_WANT_READ || ssl_error == SSL_ERROR_WANT_WRITE) {
      const short events = ssl_error == SSL_ERROR_WANT_READ ? POLLIN : POLLOUT;
      const int32_t wait_status =
          wait_fd(resource->fd, events, deadline, out_detail);
      if (wait_status != NRQ_NET_OK) {
        if (out_count) *out_count = sent_total;
        return wait_status;
      }
      if (resource->closed.load()) {
        if (out_count) *out_count = sent_total;
        return NRQ_NET_ERR_CLOSED;
      }
      continue;
    }
    if (resource->closed.load()) {
      if (out_count) *out_count = sent_total;
      return NRQ_NET_ERR_CLOSED;
    }
    if (ssl_error == SSL_ERROR_ZERO_RETURN) {
      if (out_count) *out_count = sent_total;
      if (out_detail) *out_detail = EPIPE;
      return NRQ_NET_ERR_CLOSED;
    }
    if (ssl_error == SSL_ERROR_SSL) {
      const long verify = SSL_get_verify_result(resource->ssl);
      if (verify != X509_V_OK) {
        ERR_clear_error();
        if (out_count) *out_count = sent_total;
        if (out_detail) {
          *out_detail = nonzero_detail(static_cast<unsigned long>(verify), 1);
        }
        return NRQ_NET_ERR_TLS_VERIFY;
      }
      if (out_count) *out_count = sent_total;
      if (out_detail) *out_detail = take_openssl_error(1);
      return NRQ_NET_ERR_TLS_IO;
    }
    // SSL_ERROR_SYSCALL
    const int saved_errno = errno;
    ERR_clear_error();
    if (saved_errno == 0) {
      if (out_count) *out_count = sent_total;
      if (out_detail) *out_detail = ECONNRESET;
      return NRQ_NET_ERR_RESET;
    }
    if (saved_errno == EINTR) continue;
    if (out_count) *out_count = sent_total;
    if (out_detail) *out_detail = saved_errno;
    return status_from_errno(saved_errno, false);
  }
  if (out_count) *out_count = sent_total;
  return NRQ_NET_OK;
}

int32_t nrq_tls_close(void* handle) {
  if (!handle) return NRQ_NET_ERR_INVALID;
  std::shared_ptr<TlsResource> resource;
  {
    std::lock_guard<std::mutex> lock(tls_registry_mutex);
    auto found = tls_streams.find(handle);
    if (found == tls_streams.end()) return NRQ_NET_ERR_CLOSED;
    resource = found->second;
    tls_streams.erase(found);
  }
  close_tls_shared(resource);
  return NRQ_NET_OK;
}

}  // extern "C"

#endif  // __linux__
