// Windows Winsock + Schannel networking runtime.
//
// This file owns deterministic socket/TLS tokens for the public Nirqoba
// `net` and `tls` modules and also preserves the older `nrq_socket_*` resource
// ABI used by the compiler's built-in `socket.*` domain.

#ifndef _WIN32
#  error "socket_windows.cpp is the Windows-only network runtime."
#endif

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#ifndef SECURITY_WIN32
#  define SECURITY_WIN32
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <wincrypt.h>
#include <ntsecapi.h>
#define SCHANNEL_USE_BLACKLISTS
#include <schannel.h>
#include <sspi.h>

#include "nirqoba/runtime/net.h"
#include "nirqoba/runtime/socket.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <climits>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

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
  Deadline d;
  if (timeout_ms < 0) {
    d.infinite = true;
  } else {
    d.infinite = false;
    d.at_ms = now_ms() + timeout_ms;
  }
  return d;
}

int32_t remaining_ms(const Deadline& d) {
  if (d.infinite) return -1;
  const int64_t left = d.at_ms - now_ms();
  if (left <= 0) return 0;
  if (left > INT32_MAX) return INT32_MAX;
  return static_cast<int32_t>(left);
}

std::once_flag winsock_once;
int winsock_status = WSASYSNOTREADY;

bool initialize_winsock() {
  std::call_once(winsock_once, [] {
    WSADATA data{};
    winsock_status = WSAStartup(MAKEWORD(2, 2), &data);
  });
  return winsock_status == 0;
}

bool utf8_to_wide(const std::string& in, std::wstring& out) {
  if (in.empty()) {
    out.clear();
    return true;
  }
  const int needed = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                         in.data(), static_cast<int>(in.size()),
                                         nullptr, 0);
  if (needed <= 0) return false;
  out.resize(static_cast<size_t>(needed));
  return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, in.data(),
                             static_cast<int>(in.size()), out.data(), needed) ==
         needed;
}

bool wide_to_utf8(const std::wstring& in, std::string& out) {
  if (in.empty()) {
    out.clear();
    return true;
  }
  const int needed = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS,
                                         in.data(), static_cast<int>(in.size()),
                                         nullptr, 0, nullptr, nullptr);
  if (needed <= 0) return false;
  out.resize(static_cast<size_t>(needed));
  return WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, in.data(),
                             static_cast<int>(in.size()), out.data(), needed,
                             nullptr, nullptr) == needed;
}

// Deadline-aware wide-character DNS resolution. A fixed process-lifetime
// worker set runs GetAddrInfoW so a slow resolver cannot hold a finite-deadline
// connect/send past its deadline. Platform lookups cannot be cancelled; an
// abandoned lookup frees its result when the worker eventually returns.
constexpr int kWideResolverWorkers = 4;
// Requests allowed to wait for a worker. Beyond this, callers receive
// NRQ_NET_ERR_BUSY immediately instead of sitting behind blocked lookups that
// cannot be cancelled.
constexpr size_t kMaxQueuedWideDnsRequests = 32;

struct WideDnsRequest {
  std::wstring host;
  std::wstring service;
  ADDRINFOW hints{};
  std::mutex mutex;
  std::condition_variable changed;
  bool done = false;
  bool abandoned = false;
  int lookup_error = 0;
  ADDRINFOW* results = nullptr;
};

struct WideDnsResult {
  bool timed_out = false;
  bool busy = false;
  int lookup_error = 0;
  ADDRINFOW* results = nullptr;
};

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
std::atomic<void (*)()> debug_dns_hook{nullptr};
std::atomic<int64_t> debug_dns_pending{0};

void run_dns_hook() {
  // Persistent until a test clears it, so every worker in the pool can be
  // held for saturation coverage.
  auto hook = debug_dns_hook.load(std::memory_order_acquire);
  if (hook != nullptr) hook();
}

void note_dns_queued() {
  debug_dns_pending.fetch_add(1, std::memory_order_relaxed);
}

void note_dns_finished() {
  debug_dns_pending.fetch_sub(1, std::memory_order_relaxed);
}
#else
inline void run_dns_hook() {}
inline void note_dns_queued() {}
inline void note_dns_finished() {}
#endif

bool wide_request_abandoned(const std::shared_ptr<WideDnsRequest>& request) {
  std::lock_guard<std::mutex> lock(request->mutex);
  return request->abandoned;
}

void complete_wide_request(const std::shared_ptr<WideDnsRequest>& request,
                           int lookup_error, ADDRINFOW* results) {
  bool abandoned = false;
  {
    std::lock_guard<std::mutex> lock(request->mutex);
    abandoned = request->abandoned;
    if (!abandoned) {
      request->lookup_error = lookup_error;
      request->results = results;
      request->done = true;
    }
  }
  if (abandoned) {
    if (results != nullptr) FreeAddrInfoW(results);
  } else {
    request->changed.notify_all();
  }
  note_dns_finished();
}

class WideDnsPool {
 public:
  static WideDnsPool& instance() {
    static WideDnsPool* pool = new WideDnsPool();
    return *pool;
  }

  bool try_enqueue(const std::shared_ptr<WideDnsRequest>& request) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (queue_.size() >= kMaxQueuedWideDnsRequests) return false;
      queue_.push_back(request);
    }
    changed_.notify_one();
    return true;
  }

  bool remove_queued(const WideDnsRequest* request) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto it = queue_.begin(); it != queue_.end(); ++it) {
      if (it->get() == request) {
        queue_.erase(it);
        return true;
      }
    }
    return false;
  }

 private:
  WideDnsPool() {
    for (int i = 0; i < kWideResolverWorkers; ++i) {
      std::thread([this] { worker_loop(); }).detach();
    }
  }

  void worker_loop() {
    for (;;) {
      std::shared_ptr<WideDnsRequest> request;
      {
        std::unique_lock<std::mutex> lock(mutex_);
        changed_.wait(lock, [this] { return !queue_.empty(); });
        request = std::move(queue_.front());
        queue_.pop_front();
      }
      if (wide_request_abandoned(request)) {
        note_dns_finished();
        continue;
      }
      run_dns_hook();
      if (wide_request_abandoned(request)) {
        note_dns_finished();
        continue;
      }
      ADDRINFOW* results = nullptr;
      const int lookup = GetAddrInfoW(
          request->host.c_str(),
          request->service.empty() ? nullptr : request->service.c_str(),
          &request->hints, &results);
      complete_wide_request(request, lookup, results);
    }
  }

  std::mutex mutex_;
  std::condition_variable changed_;
  std::deque<std::shared_ptr<WideDnsRequest>> queue_;
};

int64_t steady_now_ms() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

WideDnsResult resolve_wide_with_deadline(const std::wstring& host,
                                         const wchar_t* service,
                                         const ADDRINFOW& hints,
                                         int64_t deadline_at_ms) {
  WideDnsResult result;
  if (deadline_at_ms < 0) {
    ADDRINFOW* results = nullptr;
    result.lookup_error =
        GetAddrInfoW(host.c_str(), service, &hints, &results);
    if (result.lookup_error != 0 || results == nullptr) {
      if (results != nullptr) FreeAddrInfoW(results);
      return result;
    }
    result.results = results;
    return result;
  }
  if (deadline_at_ms <= steady_now_ms()) {
    result.timed_out = true;
    return result;
  }

  auto request = std::make_shared<WideDnsRequest>();
  request->host = host;
  request->service = service ? service : L"";
  request->hints = hints;
  note_dns_queued();
  WideDnsPool& pool = WideDnsPool::instance();
  if (!pool.try_enqueue(request)) {
    note_dns_finished();
    result.busy = true;
    return result;
  }

  {
    std::unique_lock<std::mutex> lock(request->mutex);
    const std::chrono::steady_clock::time_point deadline{
        std::chrono::duration_cast<std::chrono::steady_clock::duration>(
            std::chrono::milliseconds(deadline_at_ms))};
    request->changed.wait_until(lock, deadline,
                                [&] { return request->done; });
    if (!request->done) {
      request->abandoned = true;
      lock.unlock();
      if (pool.remove_queued(request.get())) note_dns_finished();
      result.timed_out = true;
      return result;
    }
    if (request->lookup_error != 0 || request->results == nullptr) {
      result.lookup_error = request->lookup_error;
      if (request->results != nullptr) {
        FreeAddrInfoW(request->results);
        request->results = nullptr;
      }
      return result;
    }
    result.results = request->results;
    request->results = nullptr;
    return result;
  }
}

int32_t status_from_wsa(int error, bool connecting) {
  switch (error) {
    case WSAETIMEDOUT:
      return NRQ_NET_ERR_TIMEOUT;
    case WSAENOTSOCK:
    case WSAENOTCONN:
    case WSAESHUTDOWN:
    case WSAECONNABORTED:
      return NRQ_NET_ERR_CLOSED;
    case WSAECONNRESET:
    case WSAEDISCON:
      return NRQ_NET_ERR_RESET;
    case WSAECONNREFUSED:
    case WSAEHOSTUNREACH:
    case WSAENETUNREACH:
      return connecting ? NRQ_NET_ERR_CONNECT : NRQ_NET_ERR_IO;
    default:
      return connecting ? NRQ_NET_ERR_CONNECT : NRQ_NET_ERR_IO;
  }
}

// Waits for a non-blocking socket to become readable/writable. Returns
// NRQ_NET_OK when ready, NRQ_NET_ERR_TIMEOUT on timeout, or NRQ_NET_ERR_IO.
int32_t wait_socket(SOCKET sock, bool writable, int32_t timeout_ms,
                    int32_t* detail) {
  if (timeout_ms == 0 && !writable) {
    // select with zero timeout is still the correct poll.
  }
  fd_set readfds;
  fd_set writefds;
  fd_set exceptfds;
  FD_ZERO(&readfds);
  FD_ZERO(&writefds);
  FD_ZERO(&exceptfds);
  if (writable) {
    FD_SET(sock, &writefds);
  } else {
    FD_SET(sock, &readfds);
  }
  FD_SET(sock, &exceptfds);
  timeval tv{};
  timeval* tv_ptr = nullptr;
  if (timeout_ms >= 0) {
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    tv_ptr = &tv;
  }
  const int result =
      ::select(0, &readfds, &writefds, &exceptfds, tv_ptr);
  if (result > 0) {
    // A failed non-blocking connect is reported through the exception set.
    // Let the caller inspect SO_ERROR (connect) or the next send/recv so the
    // native error code is preserved instead of being reported as a reset.
    return NRQ_NET_OK;
  }
  if (result == 0) {
    if (detail) *detail = WSAETIMEDOUT;
    return NRQ_NET_ERR_TIMEOUT;
  }
  const int error = WSAGetLastError();
  if (detail) *detail = error;
  return status_from_wsa(error, false);
}

int32_t connect_socket(SOCKET sock, const sockaddr* address,
                       int address_length, const Deadline& deadline,
                       int32_t* detail) {
  int result = ::connect(sock, address, address_length);
  if (result == 0) return NRQ_NET_OK;
  int error = WSAGetLastError();
  if (error != WSAEWOULDBLOCK && error != WSAEINPROGRESS &&
      error != WSAEALREADY) {
    if (detail) *detail = error;
    return NRQ_NET_ERR_CONNECT;
  }
  const int32_t wait_status =
      wait_socket(sock, true, remaining_ms(deadline), detail);
  if (wait_status != NRQ_NET_OK) return wait_status;
  int socket_error = 0;
  int option_length = sizeof(socket_error);
  if (getsockopt(sock, SOL_SOCKET, SO_ERROR,
                 reinterpret_cast<char*>(&socket_error),
                 &option_length) != 0) {
    if (detail) *detail = WSAGetLastError();
    return NRQ_NET_ERR_CONNECT;
  }
  if (socket_error != 0) {
    if (detail) *detail = socket_error;
    return socket_error == WSAETIMEDOUT ? NRQ_NET_ERR_TIMEOUT
                                        : NRQ_NET_ERR_CONNECT;
  }
  return NRQ_NET_OK;
}

int32_t send_all_socket(SOCKET sock, const uint8_t* data, size_t length,
                        const Deadline& deadline, int32_t* out_sent,
                        int32_t* detail) {
  size_t sent = 0;
  while (sent < length) {
    const int32_t wait_status =
        wait_socket(sock, true, remaining_ms(deadline), detail);
    if (wait_status != NRQ_NET_OK) {
      if (out_sent) *out_sent = static_cast<int32_t>(sent);
      return wait_status;
    }
    const size_t remaining = length - sent;
    const int request = static_cast<int>(
        std::min<size_t>(remaining, static_cast<size_t>(INT_MAX)));
    const int result = ::send(sock, reinterpret_cast<const char*>(data + sent),
                              request, 0);
    if (result == SOCKET_ERROR) {
      const int error = WSAGetLastError();
      if (error == WSAEWOULDBLOCK) continue;
      if (detail) *detail = error;
      if (out_sent) *out_sent = static_cast<int32_t>(sent);
      return status_from_wsa(error, false);
    }
    if (result == 0) {
      if (detail) *detail = WSAECONNRESET;
      if (out_sent) *out_sent = static_cast<int32_t>(sent);
      return NRQ_NET_ERR_RESET;
    }
    sent += static_cast<size_t>(result);
  }
  if (out_sent) *out_sent = static_cast<int32_t>(sent);
  return NRQ_NET_OK;
}

struct StreamResource {
  explicit StreamResource(SOCKET value) : sock(value) {}
  SOCKET sock = INVALID_SOCKET;
  std::atomic<bool> closed{false};
  std::mutex send_mutex;
  std::mutex receive_mutex;
};

struct ListenerResource {
  explicit ListenerResource(SOCKET value) : sock(value) {}
  SOCKET sock = INVALID_SOCKET;
  std::atomic<bool> closed{false};
  std::mutex accept_mutex;
};

struct UdpResource {
  explicit UdpResource(SOCKET value, int32_t net_family)
      : sock(value), family(net_family) {}
  SOCKET sock = INVALID_SOCKET;
  int32_t family = 4;
  std::atomic<bool> closed{false};
  std::mutex send_mutex;
  std::mutex receive_mutex;
};

struct TlsResource {
  SOCKET sock = INVALID_SOCKET;
  std::wstring host_wide;
  CredHandle credential{};
  CtxtHandle context{};
  bool have_credential = false;
  bool have_context = false;
  bool handshake_done = false;
  std::atomic<bool> closed{false};
  std::mutex io_mutex;
  std::vector<uint8_t> encrypted;  // extra encrypted bytes after handshake
  std::vector<uint8_t> decrypted;  // decrypted bytes not yet returned
  bool peer_closed = false;
};

std::mutex registry_mutex;
std::unordered_map<void*, std::shared_ptr<StreamResource>> streams;
std::unordered_map<void*, std::shared_ptr<ListenerResource>> listeners;
std::unordered_map<void*, std::shared_ptr<UdpResource>> udp_sockets;
std::unordered_map<void*, std::shared_ptr<TlsResource>> tls_streams;
uintptr_t next_token = 1;

void* allocate_token() {
  if (next_token == 0 || next_token == UINTPTR_MAX) return nullptr;
  return reinterpret_cast<void*>(next_token++);
}

template <typename Map>
std::shared_ptr<typename Map::mapped_type::element_type> find_resource(
    Map& map, void* token, std::mutex& mutex) {
  std::lock_guard<std::mutex> lock(mutex);
  auto found = map.find(token);
  if (found == map.end()) return nullptr;
  return found->second;
}

std::shared_ptr<StreamResource> find_stream(void* token) {
  std::lock_guard<std::mutex> lock(registry_mutex);
  auto found = streams.find(token);
  return found == streams.end() ? nullptr : found->second;
}

std::shared_ptr<TlsResource> find_tls(void* token) {
  std::lock_guard<std::mutex> lock(registry_mutex);
  auto found = tls_streams.find(token);
  return found == tls_streams.end() ? nullptr : found->second;
}

void close_stream_shared(const std::shared_ptr<StreamResource>& resource) {
  if (!resource) return;
  resource->closed.store(true);
  if (resource->sock != INVALID_SOCKET) {
    ::shutdown(resource->sock, SD_BOTH);
  }
  std::scoped_lock lock(resource->send_mutex, resource->receive_mutex);
  if (resource->sock != INVALID_SOCKET) {
    ::closesocket(resource->sock);
    resource->sock = INVALID_SOCKET;
  }
}

void close_listener_shared(const std::shared_ptr<ListenerResource>& resource) {
  if (!resource) return;
  resource->closed.store(true);
  if (resource->sock != INVALID_SOCKET) {
    ::closesocket(resource->sock);
    resource->sock = INVALID_SOCKET;
  }
}

void close_udp_shared(const std::shared_ptr<UdpResource>& resource) {
  if (!resource) return;
  resource->closed.store(true);
  std::scoped_lock lock(resource->send_mutex, resource->receive_mutex);
  if (resource->sock != INVALID_SOCKET) {
    ::closesocket(resource->sock);
    resource->sock = INVALID_SOCKET;
  }
}

void free_tls_context(TlsResource& resource) {
  if (resource.have_context) {
    DeleteSecurityContext(&resource.context);
    resource.have_context = false;
  }
  if (resource.have_credential) {
    FreeCredentialsHandle(&resource.credential);
    resource.have_credential = false;
  }
}

void close_tls_shared(const std::shared_ptr<TlsResource>& resource) {
  if (!resource) return;
  resource->closed.store(true);
  if (resource->sock != INVALID_SOCKET) {
    ::shutdown(resource->sock, SD_BOTH);
  }
  std::lock_guard<std::mutex> lock(resource->io_mutex);
  // Best-effort TLS close_notify so the peer can distinguish an orderly close.
  if (resource->handshake_done && resource->have_context && !resource->peer_closed) {
    SecBuffer token_buffer{};
    token_buffer.BufferType = SECBUFFER_TOKEN;
    SecBufferDesc token_desc{SECBUFFER_VERSION, 1, &token_buffer};
    unsigned long shutdown_value = SCHANNEL_SHUTDOWN;
    token_buffer.pvBuffer = &shutdown_value;
    token_buffer.cbBuffer = sizeof(shutdown_value);
    if (ApplyControlToken(&resource->context, &token_desc) == SEC_E_OK) {
      SecBuffer out_buffer{};
      out_buffer.BufferType = SECBUFFER_TOKEN;
      SecBufferDesc out_desc{SECBUFFER_VERSION, 1, &out_buffer};
      DWORD out_flags = 0;
      TimeStamp expiry{};
      if (InitializeSecurityContextW(
              &resource->credential, &resource->context,
              const_cast<SEC_WCHAR*>(resource->host_wide.c_str()),
              ISC_REQ_MANUAL_CRED_VALIDATION, 0, SECURITY_NATIVE_DREP, nullptr,
              0, &resource->context, &out_desc, &out_flags, &expiry) ==
              SEC_E_OK &&
          out_buffer.pvBuffer != nullptr && out_buffer.cbBuffer > 0) {
        int32_t ignored_sent = 0;
        int32_t ignored_detail = 0;
        Deadline d = make_deadline(100);
        send_all_socket(resource->sock,
                        static_cast<const uint8_t*>(out_buffer.pvBuffer),
                        out_buffer.cbBuffer, d, &ignored_sent,
                        &ignored_detail);
      }
      if (out_buffer.pvBuffer != nullptr) FreeContextBuffer(out_buffer.pvBuffer);
    }
  }
  free_tls_context(*resource);
  if (resource->sock != INVALID_SOCKET) {
    ::closesocket(resource->sock);
    resource->sock = INVALID_SOCKET;
  }
  resource->handshake_done = false;
}

bool parse_custom_ca(const char* ca_pem, size_t ca_len, HCERTSTORE store,
                     int32_t* detail) {
  if (!ca_pem || ca_len == 0 || !store) {
    if (detail) *detail = ERROR_INVALID_DATA;
    return false;
  }
  std::string pem(ca_pem, ca_len);
  size_t added = 0;
  size_t position = 0;
  const std::string begin_marker = "-----BEGIN CERTIFICATE-----";
  const std::string end_marker = "-----END CERTIFICATE-----";
  while (true) {
    const size_t begin = pem.find(begin_marker, position);
    if (begin == std::string::npos) break;
    const size_t end = pem.find(end_marker, begin + begin_marker.size());
    if (end == std::string::npos) break;
    const size_t block_end = end + end_marker.size();
    const std::string block = pem.substr(begin, block_end - begin);
    DWORD der_size = 0;
    if (!CryptStringToBinaryA(block.c_str(), static_cast<DWORD>(block.size()),
                              CRYPT_STRING_BASE64HEADER, nullptr, &der_size,
                              nullptr, nullptr)) {
      if (detail) *detail = static_cast<int32_t>(GetLastError());
      return false;
    }
    std::vector<uint8_t> der(der_size);
    if (!CryptStringToBinaryA(block.c_str(), static_cast<DWORD>(block.size()),
                              CRYPT_STRING_BASE64HEADER, der.data(),
                              &der_size, nullptr, nullptr)) {
      if (detail) *detail = static_cast<int32_t>(GetLastError());
      return false;
    }
    if (!CertAddEncodedCertificateToStore(
            store, X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, der.data(),
            der_size, CERT_STORE_ADD_ALWAYS, nullptr)) {
      if (detail) *detail = static_cast<int32_t>(GetLastError());
      return false;
    }
    added += 1;
    position = block_end;
  }
  if (added == 0) {
    // Accept a single raw DER certificate as a convenience.
    if (CertAddEncodedCertificateToStore(
            store, X509_ASN_ENCODING | PKCS_7_ASN_ENCODING,
            reinterpret_cast<const BYTE*>(ca_pem),
            static_cast<DWORD>(ca_len), CERT_STORE_ADD_ALWAYS, nullptr)) {
      added = 1;
    }
  }
  if (added == 0) {
    if (detail) *detail = ERROR_INVALID_DATA;
    return false;
  }
  return true;
}

int32_t verify_server_certificate(const std::shared_ptr<TlsResource>& resource,
                                  const std::wstring& host_wide,
                                  int32_t verify_mode, const char* ca_pem,
                                  size_t ca_len, int32_t* detail) {
  PCCERT_CONTEXT remote_cert = nullptr;
  SECURITY_STATUS status = QueryContextAttributesW(
      &resource->context, SECPKG_ATTR_REMOTE_CERT_CONTEXT, &remote_cert);
  if (status != SEC_E_OK || remote_cert == nullptr) {
    if (detail) *detail = static_cast<int32_t>(status);
    return NRQ_NET_ERR_TLS_VERIFY;
  }

  HCERTSTORE extra_store = nullptr;
  HCERTCHAINENGINE chain_engine = nullptr;
  bool engine_created = false;
  if (verify_mode == NRQ_TLS_TRUST_CUSTOM_ONLY) {
    extra_store = CertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0,
                                CERT_STORE_CREATE_NEW_FLAG, nullptr);
    if (!extra_store ||
        !parse_custom_ca(ca_pem, ca_len, extra_store, detail)) {
      if (extra_store) CertCloseStore(extra_store, 0);
      CertFreeCertificateContext(remote_cert);
      if (detail && *detail == 0) *detail = ERROR_INVALID_DATA;
      return NRQ_NET_ERR_TLS_VERIFY;
    }
    CERT_CHAIN_ENGINE_CONFIG config{};
    config.cbSize = sizeof(config);
    config.hExclusiveRoot = extra_store;
#ifdef CERT_CHAIN_EXCLUSIVE_ENABLE_CA_FLAG
    config.dwExclusiveFlags = CERT_CHAIN_EXCLUSIVE_ENABLE_CA_FLAG;
#endif
    config.dwFlags = CERT_CHAIN_DISABLE_AUTH_ROOT_AUTO_UPDATE;
    if (!CertCreateCertificateChainEngine(&config, &chain_engine)) {
      if (detail) *detail = static_cast<int32_t>(GetLastError());
      CertCloseStore(extra_store, 0);
      CertFreeCertificateContext(remote_cert);
      return NRQ_NET_ERR_TLS_VERIFY;
    }
    engine_created = true;
  } else if (verify_mode != NRQ_TLS_TRUST_SYSTEM) {
    if (detail) *detail = ERROR_INVALID_PARAMETER;
    CertFreeCertificateContext(remote_cert);
    return NRQ_NET_ERR_TLS_VERIFY;
  }

  CERT_CHAIN_PARA chain_para{};
  chain_para.cbSize = sizeof(chain_para);
  PCCERT_CHAIN_CONTEXT chain = nullptr;
  const BOOL built = CertGetCertificateChain(
      engine_created ? chain_engine : nullptr, remote_cert, nullptr,
      extra_store, &chain_para, 0, nullptr, &chain);
  int32_t verify_status = NRQ_NET_ERR_TLS_VERIFY;
  if (built && chain != nullptr) {
    CERT_CHAIN_POLICY_PARA policy{};
    policy.cbSize = sizeof(policy);
    policy.dwFlags = 0;
    SSL_EXTRA_CERT_CHAIN_POLICY_PARA ssl_extra{};
    ssl_extra.cbSize = sizeof(ssl_extra);
    ssl_extra.dwAuthType = AUTHTYPE_SERVER;
    ssl_extra.fdwChecks = 0;
    ssl_extra.pwszServerName = const_cast<LPWSTR>(host_wide.c_str());
    policy.pvExtraPolicyPara = &ssl_extra;
    CERT_CHAIN_POLICY_STATUS policy_status{};
    policy_status.cbSize = sizeof(policy_status);
    const BOOL policy_ok = CertVerifyCertificateChainPolicy(
        CERT_CHAIN_POLICY_SSL, chain, &policy, &policy_status);
    if (policy_ok && policy_status.dwError == 0) {
      verify_status = NRQ_NET_OK;
    } else if (detail) {
      *detail = static_cast<int32_t>(policy_status.dwError);
    }
    CertFreeCertificateChain(chain);
  } else if (detail) {
    *detail = static_cast<int32_t>(GetLastError());
  }

  if (engine_created) CertFreeCertificateChainEngine(chain_engine);
  if (extra_store) CertCloseStore(extra_store, 0);
  CertFreeCertificateContext(remote_cert);
  return verify_status;
}

int32_t tls_handshake(const std::shared_ptr<TlsResource>& resource,
                      SOCKET sock, const std::wstring& host_wide,
                      const Deadline& deadline,
                      std::vector<uint8_t>& extra_encrypted,
                      int32_t* detail) {
  // Protocol and cipher policy: only TLS 1.2 or TLS 1.3 may be negotiated
  // (TLS 1.0/1.1 and SSLv2/SSLv3 are disabled), and SCH_USE_STRONG_CRYPTO asks
  // Schannel to exclude its weak cipher suites (export/NULL/DES/RC4-class
  // suites, legacy MACs and weak groups) from the handshake. The platform
  // provider selects the remaining suites; Nirqoba does not enable a custom
  // cipher list or weaken the system policy.
  TLS_PARAMETERS params{};
  params.grbitDisabledProtocols = SP_PROT_TLS1_0_CLIENT |
                                  SP_PROT_TLS1_1_CLIENT |
                                  SP_PROT_SSL3_CLIENT | SP_PROT_SSL2_CLIENT;
  SCH_CREDENTIALS credentials{};
  credentials.dwVersion = SCH_CREDENTIALS_VERSION;
  credentials.dwFlags =
      SCH_CRED_MANUAL_CRED_VALIDATION | SCH_CRED_NO_DEFAULT_CREDS;
  credentials.cTlsParameters = 1;
  credentials.pTlsParameters = &params;
  TimeStamp expiry{};
  SECURITY_STATUS status = AcquireCredentialsHandleW(
      nullptr, const_cast<wchar_t*>(UNISP_NAME_W), SECPKG_CRED_OUTBOUND,
      nullptr, &credentials, nullptr, nullptr, &resource->credential, &expiry);
  if (status != SEC_E_OK) {
    if (detail) *detail = static_cast<int32_t>(status);
    return NRQ_NET_ERR_TLS_HANDSHAKE;
  }
  resource->have_credential = true;

  const DWORD request_flags =
      ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_CONFIDENTIALITY | ISC_REQ_STREAM |
      ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT |
      ISC_REQ_EXTENDED_ERROR | ISC_REQ_MANUAL_CRED_VALIDATION |
      SCH_USE_STRONG_CRYPTO;
  bool first_call = true;
  std::vector<uint8_t> input;
  while (true) {
    SecBuffer out_buffer{};
    out_buffer.BufferType = SECBUFFER_TOKEN;
    SecBufferDesc out_desc{SECBUFFER_VERSION, 1, &out_buffer};
    SecBuffer in_buffers[2]{};
    SecBufferDesc in_desc{SECBUFFER_VERSION, 2, in_buffers};
    SecBufferDesc* in_desc_ptr = nullptr;
    if (!first_call) {
      if (input.empty()) {
        in_buffers[0].BufferType = SECBUFFER_EMPTY;
        in_buffers[1].BufferType = SECBUFFER_EMPTY;
      } else {
        in_buffers[0].BufferType = SECBUFFER_TOKEN;
        in_buffers[0].cbBuffer = static_cast<unsigned long>(input.size());
        in_buffers[0].pvBuffer = input.data();
        in_buffers[1].BufferType = SECBUFFER_EMPTY;
        in_buffers[1].cbBuffer = 0;
        in_buffers[1].pvBuffer = nullptr;
      }
      in_desc_ptr = &in_desc;
    }
    DWORD out_flags = 0;
    status = InitializeSecurityContextW(
        &resource->credential, first_call ? nullptr : &resource->context,
        const_cast<SEC_WCHAR*>(host_wide.c_str()), request_flags, 0,
        SECURITY_NATIVE_DREP, in_desc_ptr, 0,
        first_call ? &resource->context : nullptr, &out_desc, &out_flags,
        &expiry);
    const bool acceptable =
        status == SEC_E_OK || status == SEC_I_CONTINUE_NEEDED ||
        status == SEC_E_INCOMPLETE_MESSAGE ||
        status == SEC_I_INCOMPLETE_CREDENTIALS;
    if (!acceptable) {
      if (out_buffer.pvBuffer) FreeContextBuffer(out_buffer.pvBuffer);
      if (detail) *detail = static_cast<int32_t>(status);
      return NRQ_NET_ERR_TLS_HANDSHAKE;
    }
    if (status == SEC_E_OK || status == SEC_I_CONTINUE_NEEDED ||
        status == SEC_I_INCOMPLETE_CREDENTIALS) {
      resource->have_context = true;
    }

    if (out_buffer.pvBuffer != nullptr && out_buffer.cbBuffer > 0) {
      int32_t sent = 0;
      const int32_t send_status =
          send_all_socket(sock, static_cast<const uint8_t*>(out_buffer.pvBuffer),
                          out_buffer.cbBuffer, deadline, &sent, detail);
      if (out_buffer.pvBuffer) FreeContextBuffer(out_buffer.pvBuffer);
      out_buffer.pvBuffer = nullptr;
      if (send_status != NRQ_NET_OK) return send_status;
    } else if (out_buffer.pvBuffer != nullptr) {
      FreeContextBuffer(out_buffer.pvBuffer);
      out_buffer.pvBuffer = nullptr;
    }

    std::vector<uint8_t> extra;
    if (!first_call && !input.empty()) {
      for (int index = 0; index < 2; ++index) {
        if (in_buffers[index].BufferType == SECBUFFER_EXTRA &&
            in_buffers[index].cbBuffer > 0) {
          const size_t extra_size = in_buffers[index].cbBuffer;
          if (extra_size <= input.size()) {
            extra.assign(input.end() - extra_size, input.end());
          }
        }
      }
    }
    if (status == SEC_E_OK) {
      if (!extra.empty()) extra_encrypted = std::move(extra);
      resource->handshake_done = true;
      return NRQ_NET_OK;
    }

    if (status == SEC_I_CONTINUE_NEEDED && !extra.empty()) {
      input = std::move(extra);
      first_call = false;
      continue;
    }
    if (status == SEC_E_INCOMPLETE_MESSAGE) {
      // Keep the partial record and read more bytes below.
    } else if (extra.empty()) {
      input.clear();
    } else {
      input = std::move(extra);
    }
    first_call = false;

    if (input.size() > 1048576) {
      if (detail) *detail = ERROR_BUFFER_OVERFLOW;
      return NRQ_NET_ERR_TLS_HANDSHAKE;
    }
    uint8_t buffer[16384];
    const int32_t wait_status =
        wait_socket(sock, false, remaining_ms(deadline), detail);
    if (wait_status != NRQ_NET_OK) return wait_status;
    const int request = static_cast<int>(sizeof(buffer));
    const int received = ::recv(sock, reinterpret_cast<char*>(buffer), request, 0);
    if (received == SOCKET_ERROR) {
      const int error = WSAGetLastError();
      if (error == WSAEWOULDBLOCK) continue;
      if (detail) *detail = error;
      return status_from_wsa(error, false);
    }
    if (received == 0) {
      if (detail) *detail = WSAECONNRESET;
      return NRQ_NET_ERR_TLS_HANDSHAKE;
    }
    input.insert(input.end(), buffer, buffer + received);
  }
}

int32_t tls_read_locked(const std::shared_ptr<TlsResource>& resource,
                        uint8_t* destination, int32_t capacity,
                        const Deadline& deadline, int32_t* out_count,
                        int32_t* detail) {
  if (capacity <= 0) {
    if (out_count) *out_count = 0;
    return NRQ_NET_OK;
  }
  if (resource->closed.load()) return NRQ_NET_ERR_CLOSED;
  if (resource->peer_closed && resource->decrypted.empty()) {
    if (out_count) *out_count = 0;
    return NRQ_NET_OK;
  }
  while (resource->decrypted.empty()) {
    if (resource->encrypted.empty()) {
      const int32_t wait_status =
          wait_socket(resource->sock, false, remaining_ms(deadline), detail);
      if (wait_status != NRQ_NET_OK) {
        if (out_count) *out_count = 0;
        return wait_status;
      }
      uint8_t buffer[16384];
      const int received = ::recv(resource->sock, reinterpret_cast<char*>(buffer),
                                  sizeof(buffer), 0);
      if (received == SOCKET_ERROR) {
        const int error = WSAGetLastError();
        if (error == WSAEWOULDBLOCK) continue;
        if (detail) *detail = error;
        return status_from_wsa(error, false);
      }
      if (received == 0) {
        if (out_count) *out_count = 0;
        return NRQ_NET_ERR_RESET;
      }
      resource->encrypted.insert(resource->encrypted.end(), buffer,
                                 buffer + received);
    }

    SecBuffer buffers[4]{};
    buffers[0].BufferType = SECBUFFER_DATA;
    buffers[0].cbBuffer = static_cast<unsigned long>(resource->encrypted.size());
    buffers[0].pvBuffer = resource->encrypted.data();
    for (int index = 1; index < 4; ++index) {
      buffers[index].BufferType = SECBUFFER_EMPTY;
      buffers[index].cbBuffer = 0;
      buffers[index].pvBuffer = nullptr;
    }
    SecBufferDesc desc{SECBUFFER_VERSION, 4, buffers};
    SECURITY_STATUS status = DecryptMessage(&resource->context, &desc, 0, nullptr);
    if (status == SEC_E_INCOMPLETE_MESSAGE) {
      uint8_t buffer[16384];
      const int32_t wait_status =
          wait_socket(resource->sock, false, remaining_ms(deadline), detail);
      if (wait_status != NRQ_NET_OK) return wait_status;
      const int received = ::recv(resource->sock, reinterpret_cast<char*>(buffer),
                                  sizeof(buffer), 0);
      if (received == SOCKET_ERROR) {
        const int error = WSAGetLastError();
        if (error == WSAEWOULDBLOCK) continue;
        if (detail) *detail = error;
        return status_from_wsa(error, false);
      }
      if (received == 0) return NRQ_NET_ERR_RESET;
      resource->encrypted.insert(resource->encrypted.end(), buffer,
                                 buffer + received);
      continue;
    }
    if (status == SEC_I_RENEGOTIATE) {
      // Schannel uses SEC_I_RENEGOTIATE for TLS 1.3 post-handshake messages
      // (NewSessionTicket, KeyUpdate) and for TLS 1.2 renegotiation requests.
      // Feed the record back through InitializeSecurityContext so Schannel can
      // update its state, and forward any response token (for example a
      // KeyUpdate acknowledgement).
      std::vector<uint8_t> token;
      for (int index = 0; index < 4; ++index) {
        if (buffers[index].BufferType == SECBUFFER_EXTRA &&
            buffers[index].cbBuffer > 0 && buffers[index].pvBuffer != nullptr) {
          const uint8_t* begin =
              static_cast<const uint8_t*>(buffers[index].pvBuffer);
          token.assign(begin, begin + buffers[index].cbBuffer);
          break;
        }
      }
      if (token.empty()) {
        if (detail) *detail = ERROR_INVALID_DATA;
        return NRQ_NET_ERR_TLS_IO;
      }
      resource->encrypted.clear();
      SecBuffer out_buffer{};
      out_buffer.BufferType = SECBUFFER_TOKEN;
      SecBufferDesc out_desc{SECBUFFER_VERSION, 1, &out_buffer};
      SecBuffer in_buffers[2]{};
      in_buffers[0].BufferType = SECBUFFER_TOKEN;
      in_buffers[0].cbBuffer = static_cast<unsigned long>(token.size());
      in_buffers[0].pvBuffer = token.data();
      in_buffers[1].BufferType = SECBUFFER_EMPTY;
      in_buffers[1].cbBuffer = 0;
      in_buffers[1].pvBuffer = nullptr;
      SecBufferDesc in_desc{SECBUFFER_VERSION, 2, in_buffers};
      DWORD out_flags = 0;
      TimeStamp expiry{};
      const DWORD post_flags =
          ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_CONFIDENTIALITY |
          ISC_REQ_STREAM | ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT |
          ISC_REQ_EXTENDED_ERROR | ISC_REQ_MANUAL_CRED_VALIDATION |
          SCH_USE_STRONG_CRYPTO;
      const SECURITY_STATUS post_status = InitializeSecurityContextW(
          &resource->credential, &resource->context,
          const_cast<SEC_WCHAR*>(resource->host_wide.c_str()), post_flags,
          0, SECURITY_NATIVE_DREP, &in_desc, 0, nullptr, &out_desc,
          &out_flags, &expiry);
      if (post_status != SEC_E_OK &&
          post_status != SEC_I_CONTINUE_NEEDED &&
          post_status != SEC_E_INCOMPLETE_MESSAGE) {
        if (out_buffer.pvBuffer) FreeContextBuffer(out_buffer.pvBuffer);
        if (detail) *detail = static_cast<int32_t>(post_status);
        return NRQ_NET_ERR_TLS_IO;
      }
      if (out_buffer.pvBuffer != nullptr && out_buffer.cbBuffer > 0) {
        int32_t sent = 0;
        const int32_t send_status = send_all_socket(
            resource->sock,
            static_cast<const uint8_t*>(out_buffer.pvBuffer),
            static_cast<int>(out_buffer.cbBuffer), deadline, &sent, detail);
        if (out_buffer.pvBuffer) FreeContextBuffer(out_buffer.pvBuffer);
        out_buffer.pvBuffer = nullptr;
        if (send_status != NRQ_NET_OK) return send_status;
      } else if (out_buffer.pvBuffer != nullptr) {
        FreeContextBuffer(out_buffer.pvBuffer);
      }
      std::vector<uint8_t> leftover;
      for (int index = 0; index < 2; ++index) {
        if (in_buffers[index].BufferType == SECBUFFER_EXTRA &&
            in_buffers[index].cbBuffer > 0) {
          const size_t extra_size = in_buffers[index].cbBuffer;
          if (extra_size <= token.size()) {
            leftover.assign(token.end() - extra_size, token.end());
          }
        }
      }
      if (!leftover.empty()) {
        resource->encrypted.insert(resource->encrypted.begin(),
                                   leftover.begin(), leftover.end());
      }
      continue;
    }
    if (status == SEC_I_CONTEXT_EXPIRED) {
      resource->peer_closed = true;
      resource->encrypted.clear();
      if (out_count) *out_count = 0;
      return NRQ_NET_OK;
    }
    if (status != SEC_E_OK) {
      if (detail) *detail = static_cast<int32_t>(status);
      return NRQ_NET_ERR_TLS_IO;
    }
    // Schannel returns [STREAM_HEADER][DATA][STREAM_TRAILER][EXTRA/EMPTY].
    // Locate the plaintext and any unconsumed ciphertext before compacting.
    const uint8_t* plain_ptr = nullptr;
    size_t plain_length = 0;
    size_t extra_length = 0;
    for (int index = 0; index < 4; ++index) {
      if (buffers[index].BufferType == SECBUFFER_DATA) {
        plain_ptr = static_cast<const uint8_t*>(buffers[index].pvBuffer);
        plain_length = buffers[index].cbBuffer;
      } else if (buffers[index].BufferType == SECBUFFER_EXTRA) {
        extra_length = buffers[index].cbBuffer;
      }
    }
    if (plain_ptr != nullptr && plain_length > 0) {
      resource->decrypted.assign(plain_ptr, plain_ptr + plain_length);
    } else {
      resource->decrypted.clear();
    }
    if (extra_length > 0 && extra_length <= resource->encrypted.size()) {
      const size_t consumed = resource->encrypted.size() - extra_length;
      resource->encrypted.erase(resource->encrypted.begin(),
                                resource->encrypted.begin() + consumed);
    } else {
      resource->encrypted.clear();
    }
    if (resource->decrypted.empty()) {
      // An empty TLS record (for example a session ticket or alert); read more.
      continue;
    }
  }
  const size_t count = std::min<size_t>(
      resource->decrypted.size(), static_cast<size_t>(capacity));
  std::memcpy(destination, resource->decrypted.data(), count);
  resource->decrypted.erase(resource->decrypted.begin(),
                            resource->decrypted.begin() + count);
  if (out_count) *out_count = static_cast<int32_t>(count);
  return NRQ_NET_OK;
}

int32_t tls_write_locked(const std::shared_ptr<TlsResource>& resource,
                         const uint8_t* data, int32_t length,
                         const Deadline& deadline, int32_t* out_count,
                         int32_t* detail) {
  if (resource->closed.load()) return NRQ_NET_ERR_CLOSED;
  if (length == 0) {
    if (out_count) *out_count = 0;
    return NRQ_NET_OK;
  }
  SecPkgContext_StreamSizes sizes{};
  SECURITY_STATUS size_status = QueryContextAttributesW(
      &resource->context, SECPKG_ATTR_STREAM_SIZES, &sizes);
  if (size_status != SEC_E_OK) {
    if (detail) *detail = static_cast<int32_t>(size_status);
    if (out_count) *out_count = 0;
    return NRQ_NET_ERR_TLS_IO;
  }
  int32_t max_chunk = static_cast<int32_t>(
      std::min<unsigned long>(sizes.cbMaximumMessage, 16384));
  if (max_chunk <= 0) {
    if (detail) *detail = ERROR_INVALID_DATA;
    if (out_count) *out_count = 0;
    return NRQ_NET_ERR_TLS_IO;
  }
  int32_t sent_total = 0;
  while (sent_total < length) {
    const int32_t chunk =
        std::min<int32_t>(length - sent_total, max_chunk);
    const size_t header_size = sizes.cbHeader;
    const size_t trailer_size = sizes.cbTrailer;
    std::vector<uint8_t> message(header_size +
                                 static_cast<size_t>(chunk) + trailer_size);
    std::memcpy(message.data() + header_size, data + sent_total,
                static_cast<size_t>(chunk));
    SecBuffer buffers[4]{};
    buffers[0].BufferType = SECBUFFER_STREAM_HEADER;
    buffers[0].cbBuffer = static_cast<unsigned long>(header_size);
    buffers[0].pvBuffer = message.data();
    buffers[1].BufferType = SECBUFFER_DATA;
    buffers[1].cbBuffer = static_cast<unsigned long>(chunk);
    buffers[1].pvBuffer = message.data() + header_size;
    buffers[2].BufferType = SECBUFFER_STREAM_TRAILER;
    buffers[2].cbBuffer = static_cast<unsigned long>(trailer_size);
    buffers[2].pvBuffer = message.data() + header_size +
                          static_cast<size_t>(chunk);
    buffers[3].BufferType = SECBUFFER_EMPTY;
    buffers[3].cbBuffer = 0;
    buffers[3].pvBuffer = nullptr;
    SecBufferDesc desc{SECBUFFER_VERSION, 4, buffers};
    SECURITY_STATUS status = EncryptMessage(&resource->context, 0, &desc, 0);
    if (status != SEC_E_OK) {
      if (detail) *detail = static_cast<int32_t>(status);
      if (out_count) *out_count = sent_total;
      return NRQ_NET_ERR_TLS_IO;
    }
    for (int index = 0; index < 3; ++index) {
      if (buffers[index].cbBuffer == 0 || buffers[index].pvBuffer == nullptr)
        continue;
      int32_t sent = 0;
      const int32_t send_status = send_all_socket(
          resource->sock,
          static_cast<const uint8_t*>(buffers[index].pvBuffer),
          static_cast<int>(buffers[index].cbBuffer), deadline, &sent,
          detail);
      if (send_status != NRQ_NET_OK) {
        if (out_count) *out_count = sent_total;
        return send_status;
      }
    }
    sent_total += chunk;
  }
  if (out_count) *out_count = sent_total;
  return NRQ_NET_OK;
}

}  // namespace

extern "C" {

int32_t nrq_net_resolve(const char* host, int32_t family, void** out_text,
                        int32_t* out_detail) {
  if (out_detail) *out_detail = 0;
  if (out_text) *out_text = nullptr;
  if (!out_text || !host || !*host || !initialize_winsock()) {
    return NRQ_NET_ERR_INVALID;
  }
  std::wstring wide_host;
  if (!utf8_to_wide(host, wide_host)) return NRQ_NET_ERR_INVALID;
  ADDRINFOW hints{};
  hints.ai_family = family == 4 ? AF_INET : (family == 6 ? AF_INET6 : AF_UNSPEC);
  if (family != 0 && family != 4 && family != 6) return NRQ_NET_ERR_INVALID;
  hints.ai_socktype = SOCK_STREAM;
  ADDRINFOW* results = nullptr;
  const int lookup =
      GetAddrInfoW(wide_host.c_str(), nullptr, &hints, &results);
  if (lookup != 0 || results == nullptr) {
    if (out_detail) {
      *out_detail = lookup != 0 ? lookup : WSAGetLastError();
    }
    return NRQ_NET_ERR_DNS;
  }
  std::string output;
  std::unordered_set<std::string> seen;
  for (ADDRINFOW* item = results; item != nullptr; item = item->ai_next) {
    wchar_t numeric[INET6_ADDRSTRLEN * 2]{};
    const int name_status = GetNameInfoW(
        item->ai_addr, static_cast<DWORD>(item->ai_addrlen), numeric,
        static_cast<DWORD>(sizeof(numeric) / sizeof(wchar_t)), nullptr, 0,
        NI_NUMERICHOST);
    if (name_status != 0) continue;
    std::string utf8;
    if (!wide_to_utf8(numeric, utf8) || utf8.empty()) continue;
    const int32_t format = item->ai_family == AF_INET6 ? 6 : 4;
    const std::string line =
        std::string(format == 6 ? "6|" : "4|") + utf8 + "\n";
    if (!seen.insert(line).second) continue;
    output += line;
  }
  FreeAddrInfoW(results);
  if (output.empty()) {
    if (out_detail) *out_detail = WSAHOST_NOT_FOUND;
    return NRQ_NET_ERR_DNS;
  }
  char* allocated = static_cast<char*>(std::malloc(output.size() + 1));
  if (!allocated) return NRQ_NET_ERR_IO;
  std::memcpy(allocated, output.data(), output.size());
  allocated[output.size()] = '\0';
  *out_text = allocated;
  return NRQ_NET_OK;
}

const char* nrq_net_cstr_view(const void* buffer) {
  return buffer != nullptr ? static_cast<const char*>(buffer) : "";
}

void nrq_net_free_text(void* buffer) {
  if (buffer != nullptr) std::free(buffer);
}

int32_t nrq_net_tcp_connect(const char* host, uint16_t port, int32_t timeout_ms,
                            void** out_handle, int32_t* out_detail) {
  if (out_detail) *out_detail = 0;
  if (out_handle) *out_handle = nullptr;
  if (!out_handle || !host || !*host || port == 0 || !initialize_winsock()) {
    return NRQ_NET_ERR_INVALID;
  }
  std::wstring wide_host;
  if (!utf8_to_wide(host, wide_host)) return NRQ_NET_ERR_INVALID;
  char service[8]{};
  std::snprintf(service, sizeof(service), "%u", static_cast<unsigned>(port));
  wchar_t wide_service[8]{};
  for (size_t i = 0; service[i] != '\0' && i < 7; ++i) {
    wide_service[i] = static_cast<wchar_t>(service[i]);
  }
  const Deadline deadline = make_deadline(timeout_ms);
  ADDRINFOW hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_protocol = IPPROTO_TCP;
  const WideDnsResult lookup = resolve_wide_with_deadline(
      wide_host, wide_service, hints,
      deadline.infinite ? -1 : deadline.at_ms);
  if (lookup.busy) {
    if (out_detail) *out_detail = 0;
    return NRQ_NET_ERR_BUSY;
  }
  if (lookup.timed_out) {
    if (out_detail) *out_detail = WSAETIMEDOUT;
    return NRQ_NET_ERR_TIMEOUT;
  }
  if (lookup.lookup_error != 0 || lookup.results == nullptr) {
    if (out_detail) {
      *out_detail = lookup.lookup_error != 0 ? lookup.lookup_error
                                             : WSAHOST_NOT_FOUND;
    }
    return NRQ_NET_ERR_DNS;
  }
  ADDRINFOW* results = lookup.results;
  SOCKET connected = INVALID_SOCKET;
  int32_t last_detail = 0;
  int32_t last_status = NRQ_NET_ERR_CONNECT;
  for (ADDRINFOW* item = results; item != nullptr; item = item->ai_next) {
    SOCKET candidate =
        ::socket(item->ai_family, item->ai_socktype, item->ai_protocol);
    if (candidate == INVALID_SOCKET) {
      last_detail = WSAGetLastError();
      continue;
    }
    u_long nonblocking = 1;
    ioctlsocket(candidate, FIONBIO, &nonblocking);
    int32_t detail = 0;
    const int32_t status = connect_socket(
        candidate, item->ai_addr, static_cast<int>(item->ai_addrlen), deadline,
        &detail);
    if (status == NRQ_NET_OK) {
      connected = candidate;
      break;
    }
    last_status = status;
    last_detail = detail;
    closesocket(candidate);
    if (status == NRQ_NET_ERR_TIMEOUT) break;
  }
  FreeAddrInfoW(results);
  if (connected == INVALID_SOCKET) {
    if (out_detail) *out_detail = last_detail;
    return last_status;
  }
  try {
    auto resource = std::make_shared<StreamResource>(connected);
    std::lock_guard<std::mutex> lock(registry_mutex);
    void* token = allocate_token();
    if (!token || !streams.emplace(token, resource).second) {
      closesocket(connected);
      return NRQ_NET_ERR_IO;
    }
    *out_handle = token;
    return NRQ_NET_OK;
  } catch (...) {
    closesocket(connected);
    return NRQ_NET_ERR_IO;
  }
}

int32_t nrq_net_tcp_read(void* handle, void* buffer, int32_t capacity,
                         int32_t timeout_ms, int32_t* out_count,
                         int32_t* out_detail) {
  if (out_detail) *out_detail = 0;
  if (out_count) *out_count = 0;
  if (!handle || capacity < 0 || (!buffer && capacity > 0))
    return NRQ_NET_ERR_INVALID;
  auto resource = find_stream(handle);
  if (!resource) return NRQ_NET_ERR_CLOSED;
  std::lock_guard<std::mutex> lock(resource->receive_mutex);
  if (resource->closed.load() || resource->sock == INVALID_SOCKET)
    return NRQ_NET_ERR_CLOSED;
  if (capacity == 0) return NRQ_NET_OK;
  const Deadline deadline = make_deadline(timeout_ms);
  while (true) {
    const int32_t wait_status = wait_socket(
        resource->sock, false, remaining_ms(deadline), out_detail);
    if (wait_status != NRQ_NET_OK) return wait_status;
    const int request = std::min<int>(capacity, INT_MAX);
    const int result = ::recv(resource->sock,
                              static_cast<char*>(buffer), request, 0);
    if (result == SOCKET_ERROR) {
      const int error = WSAGetLastError();
      if (error == WSAEWOULDBLOCK) continue;
      if (out_detail) *out_detail = error;
      return status_from_wsa(error, false);
    }
    if (out_count) *out_count = result;
    return NRQ_NET_OK;
  }
}

int32_t nrq_net_tcp_write(void* handle, const void* data, int32_t length,
                          int32_t timeout_ms, int32_t* out_count,
                          int32_t* out_detail) {
  if (out_detail) *out_detail = 0;
  if (out_count) *out_count = 0;
  if (!handle || length < 0 || (!data && length > 0))
    return NRQ_NET_ERR_INVALID;
  auto resource = find_stream(handle);
  if (!resource) return NRQ_NET_ERR_CLOSED;
  std::lock_guard<std::mutex> lock(resource->send_mutex);
  if (resource->closed.load() || resource->sock == INVALID_SOCKET)
    return NRQ_NET_ERR_CLOSED;
  if (length == 0) return NRQ_NET_OK;
  const Deadline deadline = make_deadline(timeout_ms);
  return send_all_socket(resource->sock, static_cast<const uint8_t*>(data),
                         static_cast<size_t>(length), deadline, out_count,
                         out_detail);
}

int32_t nrq_net_tcp_close(void* handle) {
  if (!handle) return NRQ_NET_ERR_INVALID;
  std::shared_ptr<StreamResource> resource;
  {
    std::lock_guard<std::mutex> lock(registry_mutex);
    auto found = streams.find(handle);
    if (found == streams.end()) return NRQ_NET_ERR_CLOSED;
    resource = found->second;
    streams.erase(found);
  }
  close_stream_shared(resource);
  return NRQ_NET_OK;
}

int32_t nrq_net_tcp_listen(const char* host, uint16_t port, int32_t backlog,
                           void** out_listener, uint16_t* out_port,
                           int32_t* out_detail) {
  if (out_detail) *out_detail = 0;
  if (out_listener) *out_listener = nullptr;
  if (out_port) *out_port = 0;
  if (!out_listener || !initialize_winsock()) return NRQ_NET_ERR_INVALID;
  std::wstring wide_host;
  const wchar_t* host_ptr = nullptr;
  if (host && *host) {
    if (!utf8_to_wide(host, wide_host)) return NRQ_NET_ERR_INVALID;
    host_ptr = wide_host.c_str();
  }
  wchar_t wide_service[8]{};
  char service[8]{};
  std::snprintf(service, sizeof(service), "%u", static_cast<unsigned>(port));
  for (size_t i = 0; service[i] != '\0' && i < 7; ++i)
    wide_service[i] = static_cast<wchar_t>(service[i]);
  ADDRINFOW hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_protocol = IPPROTO_TCP;
  hints.ai_flags = AI_PASSIVE;
  ADDRINFOW* results = nullptr;
  const int lookup =
      GetAddrInfoW(host_ptr, wide_service, &hints, &results);
  if (lookup != 0 || results == nullptr) {
    if (out_detail) *out_detail = lookup != 0 ? lookup : WSAGetLastError();
    return NRQ_NET_ERR_DNS;
  }
  SOCKET bound = INVALID_SOCKET;
  uint16_t bound_port = 0;
  int32_t last_detail = 0;
  for (ADDRINFOW* item = results; item != nullptr; item = item->ai_next) {
    SOCKET candidate =
        ::socket(item->ai_family, item->ai_socktype, item->ai_protocol);
    if (candidate == INVALID_SOCKET) {
      last_detail = WSAGetLastError();
      continue;
    }
    BOOL reuse = TRUE;
    setsockopt(candidate, SOL_SOCKET, SO_REUSEADDR,
               reinterpret_cast<const char*>(&reuse), sizeof(reuse));
    if (::bind(candidate, item->ai_addr, static_cast<int>(item->ai_addrlen)) !=
        0) {
      last_detail = WSAGetLastError();
      closesocket(candidate);
      continue;
    }
    if (::listen(candidate, backlog > 0 ? backlog : SOMAXCONN) != 0) {
      last_detail = WSAGetLastError();
      closesocket(candidate);
      continue;
    }
    sockaddr_storage local{};
    int local_length = sizeof(local);
    if (getsockname(candidate, reinterpret_cast<sockaddr*>(&local),
                    &local_length) == 0) {
      if (local.ss_family == AF_INET) {
        bound_port = ntohs(reinterpret_cast<sockaddr_in*>(&local)->sin_port);
      } else if (local.ss_family == AF_INET6) {
        bound_port = ntohs(reinterpret_cast<sockaddr_in6*>(&local)->sin6_port);
      }
    }
    bound = candidate;
    break;
  }
  FreeAddrInfoW(results);
  if (bound == INVALID_SOCKET) {
    if (out_detail) *out_detail = last_detail;
    return NRQ_NET_ERR_BIND;
  }
  u_long nonblocking = 1;
  ioctlsocket(bound, FIONBIO, &nonblocking);
  try {
    auto resource = std::make_shared<ListenerResource>(bound);
    std::lock_guard<std::mutex> lock(registry_mutex);
    void* token = allocate_token();
    if (!token || !listeners.emplace(token, resource).second) {
      closesocket(bound);
      return NRQ_NET_ERR_IO;
    }
    *out_listener = token;
    if (out_port) *out_port = bound_port;
    return NRQ_NET_OK;
  } catch (...) {
    closesocket(bound);
    return NRQ_NET_ERR_IO;
  }
}

int32_t nrq_net_tcp_accept(void* listener, int32_t timeout_ms,
                           void** out_handle, int32_t* out_detail) {
  if (out_detail) *out_detail = 0;
  if (out_handle) *out_handle = nullptr;
  if (!listener || !out_handle) return NRQ_NET_ERR_INVALID;
  std::shared_ptr<ListenerResource> resource;
  {
    std::lock_guard<std::mutex> lock(registry_mutex);
    auto found = listeners.find(listener);
    if (found == listeners.end()) return NRQ_NET_ERR_CLOSED;
    resource = found->second;
  }
  std::lock_guard<std::mutex> lock(resource->accept_mutex);
  if (resource->closed.load() || resource->sock == INVALID_SOCKET)
    return NRQ_NET_ERR_CLOSED;
  const Deadline deadline = make_deadline(timeout_ms);
  while (true) {
    const int32_t wait_status = wait_socket(
        resource->sock, false, remaining_ms(deadline), out_detail);
    if (wait_status != NRQ_NET_OK) return wait_status;
    SOCKET accepted = ::accept(resource->sock, nullptr, nullptr);
    if (accepted == INVALID_SOCKET) {
      const int error = WSAGetLastError();
      if (error == WSAEWOULDBLOCK) continue;
      if (out_detail) *out_detail = error;
      return NRQ_NET_ERR_ACCEPT;
    }
    u_long nonblocking = 1;
    ioctlsocket(accepted, FIONBIO, &nonblocking);
    try {
      auto stream = std::make_shared<StreamResource>(accepted);
      std::lock_guard<std::mutex> registry_lock(registry_mutex);
      if (resource->closed.load()) {
        closesocket(accepted);
        return NRQ_NET_ERR_CLOSED;
      }
      void* token = allocate_token();
      if (!token || !streams.emplace(token, stream).second) {
        closesocket(accepted);
        return NRQ_NET_ERR_IO;
      }
      *out_handle = token;
      return NRQ_NET_OK;
    } catch (...) {
      closesocket(accepted);
      return NRQ_NET_ERR_IO;
    }
  }
}

int32_t nrq_net_tcp_listener_close(void* listener) {
  if (!listener) return NRQ_NET_ERR_INVALID;
  std::shared_ptr<ListenerResource> resource;
  {
    std::lock_guard<std::mutex> lock(registry_mutex);
    auto found = listeners.find(listener);
    if (found == listeners.end()) return NRQ_NET_ERR_CLOSED;
    resource = found->second;
    listeners.erase(found);
  }
  close_listener_shared(resource);
  return NRQ_NET_OK;
}

int32_t nrq_net_udp_open(int32_t family, void** out_handle,
                         int32_t* out_detail) {
  if (out_detail) *out_detail = 0;
  if (out_handle) *out_handle = nullptr;
  if (!out_handle || !initialize_winsock() || (family != 0 && family != 4 &&
                                               family != 6))
    return NRQ_NET_ERR_INVALID;
  const int32_t net_family = family == 6 ? 6 : 4;
  const int address_family = net_family == 6 ? AF_INET6 : AF_INET;
  SOCKET sock = ::socket(address_family, SOCK_DGRAM, IPPROTO_UDP);
  if (sock == INVALID_SOCKET) {
    if (out_detail) *out_detail = WSAGetLastError();
    return NRQ_NET_ERR_IO;
  }
  u_long nonblocking = 1;
  ioctlsocket(sock, FIONBIO, &nonblocking);
  try {
    auto resource = std::make_shared<UdpResource>(sock, net_family);
    std::lock_guard<std::mutex> lock(registry_mutex);
    void* token = allocate_token();
    if (!token || !udp_sockets.emplace(token, resource).second) {
      closesocket(sock);
      return NRQ_NET_ERR_IO;
    }
    *out_handle = token;
    return NRQ_NET_OK;
  } catch (...) {
    closesocket(sock);
    return NRQ_NET_ERR_IO;
  }
}

int32_t nrq_net_udp_bind(void* handle, const char* host, uint16_t port,
                         uint16_t* out_port, int32_t* out_detail) {
  if (out_detail) *out_detail = 0;
  if (out_port) *out_port = 0;
  if (!handle) return NRQ_NET_ERR_INVALID;
  std::shared_ptr<UdpResource> resource;
  {
    std::lock_guard<std::mutex> lock(registry_mutex);
    auto found = udp_sockets.find(handle);
    if (found == udp_sockets.end()) return NRQ_NET_ERR_CLOSED;
    resource = found->second;
  }
  std::lock_guard<std::mutex> lock(resource->send_mutex);
  if (resource->closed.load() || resource->sock == INVALID_SOCKET)
    return NRQ_NET_ERR_CLOSED;
  std::wstring wide_host;
  const wchar_t* host_ptr = nullptr;
  const std::string host_text = host ? host : "";
  if (!host_text.empty() && host_text != "0.0.0.0" && host_text != "::") {
    if (!utf8_to_wide(host_text, wide_host)) return NRQ_NET_ERR_INVALID;
    host_ptr = wide_host.c_str();
  }
  wchar_t wide_service[8]{};
  char service[8]{};
  std::snprintf(service, sizeof(service), "%u", static_cast<unsigned>(port));
  for (size_t i = 0; service[i] != '\0' && i < 7; ++i)
    wide_service[i] = static_cast<wchar_t>(service[i]);
  ADDRINFOW hints{};
  hints.ai_family = resource->family == 6 ? AF_INET6 : AF_INET;
  hints.ai_socktype = SOCK_DGRAM;
  hints.ai_protocol = IPPROTO_UDP;
  hints.ai_flags = AI_PASSIVE;
  ADDRINFOW* results = nullptr;
  const int lookup = GetAddrInfoW(host_ptr, wide_service, &hints, &results);
  if (lookup != 0 || results == nullptr) {
    if (out_detail) *out_detail = lookup != 0 ? lookup : WSAGetLastError();
    return NRQ_NET_ERR_DNS;
  }
  int32_t bind_status = NRQ_NET_OK;
  if (::bind(resource->sock, results->ai_addr,
             static_cast<int>(results->ai_addrlen)) != 0) {
    if (out_detail) *out_detail = WSAGetLastError();
    bind_status = NRQ_NET_ERR_BIND;
  }
  FreeAddrInfoW(results);
  if (bind_status != NRQ_NET_OK) return bind_status;
  sockaddr_storage local{};
  int local_length = sizeof(local);
  if (getsockname(resource->sock, reinterpret_cast<sockaddr*>(&local),
                  &local_length) == 0 && out_port) {
    if (local.ss_family == AF_INET) {
      *out_port = ntohs(reinterpret_cast<sockaddr_in*>(&local)->sin_port);
    } else if (local.ss_family == AF_INET6) {
      *out_port = ntohs(reinterpret_cast<sockaddr_in6*>(&local)->sin6_port);
    }
  }
  return NRQ_NET_OK;
}

int32_t nrq_net_udp_send_to(void* handle, const char* host, uint16_t port,
                            const void* data, int32_t length,
                            int32_t timeout_ms, int32_t* out_sent,
                            int32_t* out_detail) {
  if (out_detail) *out_detail = 0;
  if (out_sent) *out_sent = 0;
  if (!handle || !host || !*host || port == 0 || length < 0 ||
      (!data && length > 0) || length > 65507)
    return NRQ_NET_ERR_INVALID;
  std::shared_ptr<UdpResource> resource;
  {
    std::lock_guard<std::mutex> lock(registry_mutex);
    auto found = udp_sockets.find(handle);
    if (found == udp_sockets.end()) return NRQ_NET_ERR_CLOSED;
    resource = found->second;
  }
  std::lock_guard<std::mutex> lock(resource->send_mutex);
  if (resource->closed.load() || resource->sock == INVALID_SOCKET)
    return NRQ_NET_ERR_CLOSED;
  std::wstring wide_host;
  if (!utf8_to_wide(host, wide_host)) return NRQ_NET_ERR_INVALID;
  wchar_t wide_service[8]{};
  char service[8]{};
  std::snprintf(service, sizeof(service), "%u", static_cast<unsigned>(port));
  for (size_t i = 0; service[i] != '\0' && i < 7; ++i)
    wide_service[i] = static_cast<wchar_t>(service[i]);
  const Deadline deadline = make_deadline(timeout_ms);
  ADDRINFOW hints{};
  hints.ai_family = resource->family == 6 ? AF_INET6 : AF_INET;
  hints.ai_socktype = SOCK_DGRAM;
  hints.ai_protocol = IPPROTO_UDP;
  const WideDnsResult lookup = resolve_wide_with_deadline(
      wide_host, wide_service, hints,
      deadline.infinite ? -1 : deadline.at_ms);
  if (lookup.busy) {
    if (out_detail) *out_detail = 0;
    return NRQ_NET_ERR_BUSY;
  }
  if (lookup.timed_out) {
    if (out_detail) *out_detail = WSAETIMEDOUT;
    return NRQ_NET_ERR_TIMEOUT;
  }
  if (lookup.lookup_error != 0 || lookup.results == nullptr) {
    if (out_detail) {
      *out_detail = lookup.lookup_error != 0 ? lookup.lookup_error
                                             : WSAHOST_NOT_FOUND;
    }
    return NRQ_NET_ERR_DNS;
  }
  ADDRINFOW* results = lookup.results;
  int32_t status = NRQ_NET_OK;
  while (true) {
    const int32_t wait_status = wait_socket(
        resource->sock, true, remaining_ms(deadline), out_detail);
    if (wait_status != NRQ_NET_OK) {
      status = wait_status;
      break;
    }
    const int sent = ::sendto(
        resource->sock, static_cast<const char*>(data), length, 0,
        results->ai_addr, static_cast<int>(results->ai_addrlen));
    if (sent == SOCKET_ERROR) {
      const int error = WSAGetLastError();
      if (error == WSAEWOULDBLOCK) continue;
      if (out_detail) *out_detail = error;
      status = status_from_wsa(error, false);
      break;
    }
    if (out_sent) *out_sent = sent;
    break;
  }
  FreeAddrInfoW(results);
  return status;
}

int32_t nrq_net_udp_receive_from(void* handle, void* buffer, int32_t capacity,
                                 int32_t timeout_ms, int32_t* out_length,
                                 void** out_address, uint16_t* out_port,
                                 int32_t* out_detail) {
  if (out_detail) *out_detail = 0;
  if (out_length) *out_length = 0;
  if (out_address) *out_address = nullptr;
  if (out_port) *out_port = 0;
  if (!handle || capacity < 0 || (!buffer && capacity > 0) || !out_length ||
      !out_address || !out_port)
    return NRQ_NET_ERR_INVALID;
  std::shared_ptr<UdpResource> resource;
  {
    std::lock_guard<std::mutex> lock(registry_mutex);
    auto found = udp_sockets.find(handle);
    if (found == udp_sockets.end()) return NRQ_NET_ERR_CLOSED;
    resource = found->second;
  }
  std::lock_guard<std::mutex> lock(resource->receive_mutex);
  if (resource->closed.load() || resource->sock == INVALID_SOCKET)
    return NRQ_NET_ERR_CLOSED;
  const Deadline deadline = make_deadline(timeout_ms);
  while (true) {
    const int32_t wait_status = wait_socket(
        resource->sock, false, remaining_ms(deadline), out_detail);
    if (wait_status != NRQ_NET_OK) return wait_status;
    sockaddr_storage peer{};
    int peer_length = sizeof(peer);
    const int received = ::recvfrom(
        resource->sock, static_cast<char*>(buffer), capacity, 0,
        reinterpret_cast<sockaddr*>(&peer), &peer_length);
    if (received == SOCKET_ERROR) {
      const int error = WSAGetLastError();
      if (error == WSAEWOULDBLOCK) continue;
      if (out_detail) *out_detail = error;
      return status_from_wsa(error, false);
    }
    wchar_t numeric[INET6_ADDRSTRLEN * 2]{};
    if (peer.ss_family == AF_INET) {
      const sockaddr_in* v4 = reinterpret_cast<const sockaddr_in*>(&peer);
      InetNtopW(AF_INET, const_cast<IN_ADDR*>(&v4->sin_addr), numeric,
                static_cast<DWORD>(sizeof(numeric) / sizeof(wchar_t)));
      *out_port = ntohs(v4->sin_port);
    } else if (peer.ss_family == AF_INET6) {
      const sockaddr_in6* v6 = reinterpret_cast<const sockaddr_in6*>(&peer);
      InetNtopW(AF_INET6, const_cast<IN6_ADDR*>(&v6->sin6_addr), numeric,
                static_cast<DWORD>(sizeof(numeric) / sizeof(wchar_t)));
      *out_port = ntohs(v6->sin6_port);
    }
    std::string address_utf8;
    if (!wide_to_utf8(numeric, address_utf8)) address_utf8 = "0.0.0.0";
    char* allocated =
        static_cast<char*>(std::malloc(address_utf8.size() + 1));
    if (!allocated) {
      if (out_detail) *out_detail = ERROR_OUTOFMEMORY;
      return NRQ_NET_ERR_IO;
    }
    std::memcpy(allocated, address_utf8.data(), address_utf8.size());
    allocated[address_utf8.size()] = '\0';
    *out_address = allocated;
    *out_length = received;
    return NRQ_NET_OK;
  }
}

int32_t nrq_net_udp_close(void* handle) {
  if (!handle) return NRQ_NET_ERR_INVALID;
  std::shared_ptr<UdpResource> resource;
  {
    std::lock_guard<std::mutex> lock(registry_mutex);
    auto found = udp_sockets.find(handle);
    if (found == udp_sockets.end()) return NRQ_NET_ERR_CLOSED;
    resource = found->second;
    udp_sockets.erase(found);
  }
  close_udp_shared(resource);
  return NRQ_NET_OK;
}

int32_t nrq_tls_connect(const char* host, uint16_t port, int32_t timeout_ms,
                        int32_t verify_mode, const char* ca_pem,
                        int64_t ca_len, void** out_handle,
                        int32_t* out_detail) {
  if (out_detail) *out_detail = 0;
  if (out_handle) *out_handle = nullptr;
  if (!out_handle || !host || !*host || port == 0 || ca_len < 0 ||
      (verify_mode != NRQ_TLS_TRUST_SYSTEM &&
       verify_mode != NRQ_TLS_TRUST_CUSTOM_ONLY) ||
      (verify_mode == NRQ_TLS_TRUST_CUSTOM_ONLY && (!ca_pem || ca_len == 0)) ||
      !initialize_winsock()) {
    return NRQ_NET_ERR_INVALID;
  }
  std::wstring wide_host;
  if (!utf8_to_wide(host, wide_host)) return NRQ_NET_ERR_INVALID;

  // Reuse TCP connect by resolving and connecting directly here.
  char service_text[8]{};
  std::snprintf(service_text, sizeof(service_text), "%u",
                static_cast<unsigned>(port));
  wchar_t wide_service[8]{};
  for (size_t i = 0; service_text[i] != '\0' && i < 7; ++i)
    wide_service[i] = static_cast<wchar_t>(service_text[i]);
  const Deadline deadline = make_deadline(timeout_ms);
  ADDRINFOW hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_protocol = IPPROTO_TCP;
  const WideDnsResult lookup = resolve_wide_with_deadline(
      wide_host, wide_service, hints,
      deadline.infinite ? -1 : deadline.at_ms);
  if (lookup.busy) {
    if (out_detail) *out_detail = 0;
    return NRQ_NET_ERR_BUSY;
  }
  if (lookup.timed_out) {
    if (out_detail) *out_detail = WSAETIMEDOUT;
    return NRQ_NET_ERR_TIMEOUT;
  }
  if (lookup.lookup_error != 0 || lookup.results == nullptr) {
    if (out_detail) {
      *out_detail = lookup.lookup_error != 0 ? lookup.lookup_error
                                             : WSAHOST_NOT_FOUND;
    }
    return NRQ_NET_ERR_DNS;
  }
  ADDRINFOW* results = lookup.results;
  SOCKET connected = INVALID_SOCKET;
  int32_t last_detail = 0;
  int32_t last_status = NRQ_NET_ERR_CONNECT;
  for (ADDRINFOW* item = results; item != nullptr; item = item->ai_next) {
    SOCKET candidate =
        ::socket(item->ai_family, item->ai_socktype, item->ai_protocol);
    if (candidate == INVALID_SOCKET) {
      last_detail = WSAGetLastError();
      continue;
    }
    u_long nonblocking = 1;
    ioctlsocket(candidate, FIONBIO, &nonblocking);
    int32_t detail = 0;
    const int32_t status = connect_socket(
        candidate, item->ai_addr, static_cast<int>(item->ai_addrlen), deadline,
        &detail);
    if (status == NRQ_NET_OK) {
      connected = candidate;
      break;
    }
    last_status = status;
    last_detail = detail;
    closesocket(candidate);
    if (status == NRQ_NET_ERR_TIMEOUT) break;
  }
  FreeAddrInfoW(results);
  if (connected == INVALID_SOCKET) {
    if (out_detail) *out_detail = last_detail;
    return last_status;
  }

  auto resource = std::make_shared<TlsResource>();
  resource->sock = connected;
  resource->host_wide = wide_host;
  std::vector<uint8_t> extra;
  int32_t handshake_detail = 0;
  const int32_t handshake_status = tls_handshake(
      resource, connected, wide_host, deadline, extra, &handshake_detail);
  if (handshake_status != NRQ_NET_OK) {
    shutdown(connected, SD_BOTH);
    closesocket(connected);
    resource->sock = INVALID_SOCKET;
    free_tls_context(*resource);
    if (out_detail) *out_detail = handshake_detail;
    return handshake_status;
  }
  int32_t verify_detail = 0;
  const int32_t verify_status = verify_server_certificate(
      resource, wide_host, verify_mode, ca_pem,
      static_cast<size_t>(ca_len), &verify_detail);
  if (verify_status != NRQ_NET_OK) {
    shutdown(connected, SD_BOTH);
    closesocket(connected);
    resource->sock = INVALID_SOCKET;
    free_tls_context(*resource);
    if (out_detail) *out_detail = verify_detail;
    return NRQ_NET_ERR_TLS_VERIFY;
  }
  resource->encrypted = std::move(extra);
  try {
    std::lock_guard<std::mutex> lock(registry_mutex);
    void* token = allocate_token();
    if (!token || !tls_streams.emplace(token, resource).second) {
      free_tls_context(*resource);
      closesocket(connected);
      resource->sock = INVALID_SOCKET;
      return NRQ_NET_ERR_IO;
    }
    *out_handle = token;
    return NRQ_NET_OK;
  } catch (...) {
    free_tls_context(*resource);
    closesocket(connected);
    resource->sock = INVALID_SOCKET;
    return NRQ_NET_ERR_IO;
  }
}

int32_t nrq_tls_supported() {
  return 1;
}

const char* nrq_tls_min_protocol_version() {
  return "TLS 1.2";
}

const char* nrq_tls_max_protocol_version() {
  return "TLS 1.3";
}

const char* nrq_tls_cipher_policy() {
  return "schannel-strong-crypto";
}

int32_t nrq_tls_read(void* handle, void* buffer, int32_t capacity,
                     int32_t timeout_ms, int32_t* out_count,
                     int32_t* out_detail) {
  if (out_detail) *out_detail = 0;
  if (out_count) *out_count = 0;
  if (!handle || capacity < 0 || (!buffer && capacity > 0))
    return NRQ_NET_ERR_INVALID;
  auto resource = find_tls(handle);
  if (!resource) return NRQ_NET_ERR_CLOSED;
  std::lock_guard<std::mutex> lock(resource->io_mutex);
  if (resource->closed.load()) return NRQ_NET_ERR_CLOSED;
  return tls_read_locked(resource, static_cast<uint8_t*>(buffer), capacity,
                         make_deadline(timeout_ms), out_count, out_detail);
}

int32_t nrq_tls_write(void* handle, const void* data, int32_t length,
                      int32_t timeout_ms, int32_t* out_count,
                      int32_t* out_detail) {
  if (out_detail) *out_detail = 0;
  if (out_count) *out_count = 0;
  if (!handle || length < 0 || (!data && length > 0))
    return NRQ_NET_ERR_INVALID;
  auto resource = find_tls(handle);
  if (!resource) return NRQ_NET_ERR_CLOSED;
  std::lock_guard<std::mutex> lock(resource->io_mutex);
  if (resource->closed.load()) return NRQ_NET_ERR_CLOSED;
  return tls_write_locked(resource, static_cast<const uint8_t*>(data), length,
                          make_deadline(timeout_ms), out_count, out_detail);
}

int32_t nrq_tls_close(void* handle) {
  if (!handle) return NRQ_NET_ERR_INVALID;
  std::shared_ptr<TlsResource> resource;
  {
    std::lock_guard<std::mutex> lock(registry_mutex);
    auto found = tls_streams.find(handle);
    if (found == tls_streams.end()) return NRQ_NET_ERR_CLOSED;
    resource = found->second;
    tls_streams.erase(found);
  }
  close_tls_shared(resource);
  return NRQ_NET_OK;
}

// Legacy compiler `socket.*` resource ABI, now backed by the same registry.
void* nrq_socket_connect(const char* host, uint32_t port) {
  if (!host || !*host || port == 0 || port > UINT16_MAX) return nullptr;
  void* handle = nullptr;
  int32_t detail = 0;
  if (nrq_net_tcp_connect(host, static_cast<uint16_t>(port), -1, &handle,
                          &detail) != NRQ_NET_OK) {
    return nullptr;
  }
  return handle;
}

int64_t nrq_socket_send(void* handle, const void* data, size_t length) {
  if (!handle || (!data && length != 0) ||
      length > static_cast<size_t>(INT32_MAX))
    return -WSAEINVAL;
  int32_t sent = 0;
  int32_t detail = 0;
  const int32_t status = nrq_net_tcp_write(
      handle, data, static_cast<int32_t>(length), -1, &sent, &detail);
  if (status != NRQ_NET_OK) {
    return -(detail != 0 ? detail : status);
  }
  return sent;
}

int64_t nrq_socket_send_text(void* handle, const char* text) {
  if (!text) text = "";
  return nrq_socket_send(handle, text, std::strlen(text));
}

int64_t nrq_socket_receive(void* handle, void* destination, size_t capacity) {
  if (!handle || (!destination && capacity != 0) ||
      capacity > static_cast<size_t>(INT32_MAX))
    return -WSAEINVAL;
  if (capacity == 0) return 0;
  // For compatibility with blocking receive semantics, wait indefinitely.
  auto resource = find_stream(handle);
  if (!resource) return -WSAENOTSOCK;
  std::lock_guard<std::mutex> lock(resource->receive_mutex);
  if (resource->closed.load() || resource->sock == INVALID_SOCKET)
    return -WSAENOTSOCK;
  while (true) {
    const int result = ::recv(resource->sock,
                              static_cast<char*>(destination),
                              static_cast<int>(std::min<size_t>(
                                  capacity, static_cast<size_t>(INT_MAX))),
                              0);
    if (result == SOCKET_ERROR) {
      const int error = WSAGetLastError();
      if (error == WSAEWOULDBLOCK) {
        const int32_t wait_status =
            wait_socket(resource->sock, false, -1, nullptr);
        if (wait_status == NRQ_NET_OK) continue;
        return -WSAENOTSOCK;
      }
      return -error;
    }
    return result;
  }
}

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
void nrq_debug_set_dns_resolve_hook(void (*hook)(void)) {
  debug_dns_hook.store(hook, std::memory_order_release);
}

int64_t nrq_debug_dns_pending_count(void) {
  return debug_dns_pending.load(std::memory_order_relaxed);
}

int64_t nrq_debug_dns_queue_capacity(void) {
  return static_cast<int64_t>(kMaxQueuedWideDnsRequests);
}
#endif

int32_t nrq_socket_close_handle(void* handle) {
  if (!handle) return WSAENOTSOCK;
  const int32_t status = nrq_net_tcp_close(handle);
  return status == NRQ_NET_OK ? 0 : WSAENOTSOCK;
}

}  // extern "C"
