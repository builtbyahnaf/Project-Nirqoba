// Linux POSIX network runtime for Nirqoba standard modules.
//
// Implements DNS resolution, TCP clients/listeners, UDP sockets and the legacy
// `nrq_socket_*` resource ABI from `nirqoba/runtime/net.h` with POSIX sockets.
// Verified TLS lives in `tls_openssl.cpp`; macOS is not implemented.

#ifndef _WIN32
#  ifndef _POSIX_C_SOURCE
#    define _POSIX_C_SOURCE 200809L
#  endif

#include <algorithm>
#include <arpa/inet.h>
#include <atomic>
#include <cerrno>
#include <climits>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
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
#include <unordered_set>
#include <vector>

#include "dns_deadline.h"
#include "nirqoba/runtime/net.h"
#include "nirqoba/runtime/socket.h"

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
    d.at_ms = 0;
  } else {
    d.infinite = false;
    d.at_ms = now_ms() + static_cast<int64_t>(timeout_ms);
  }
  return d;
}

int32_t remaining_ms(const Deadline& deadline) {
  if (deadline.infinite) return -1;
  const int64_t diff = deadline.at_ms - now_ms();
  if (diff <= 0) return 0;
  if (diff > INT_MAX) return INT_MAX;
  return static_cast<int32_t>(diff);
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
  int flags = fcntl(fd, F_GETFL, 0);
  if (flags >= 0) fcntl(fd, F_SETFL, flags | O_NONBLOCK);
  int fd_flags = fcntl(fd, F_GETFD, 0);
  if (fd_flags >= 0) fcntl(fd, F_SETFD, fd_flags | FD_CLOEXEC);
}

void close_fd(int fd) {
  if (fd >= 0) ::close(fd);
}

// Maximum poll slice used when a cancellation flag is supplied. Short slices
// let close() observe the closed flag and finish even if the peer never sends
// anything and the platform does not wake poll() on shutdown().
constexpr int32_t kPollSliceMs = 50;

// Waits for `events` on a non-blocking descriptor. Returns OK when ready,
// TIMEOUT on deadline expiry, CLOSED when `cancelled` is set, or IO on poll
// failure. POLLNVAL is reported as CLOSED so a stale descriptor cannot spin
// the callers in an EAGAIN retry loop.
int32_t wait_fd(int fd, short events, const Deadline& deadline,
                int32_t* detail, const std::atomic<bool>* cancelled = nullptr) {
  while (true) {
    if (cancelled && cancelled->load(std::memory_order_acquire)) {
      return NRQ_NET_ERR_CLOSED;
    }
    int32_t timeout = remaining_ms(deadline);
    bool sliced = false;
    if (cancelled && (timeout < 0 || timeout > kPollSliceMs)) {
      timeout = kPollSliceMs;
      sliced = true;
    }
    pollfd entry{};
    entry.fd = fd;
    entry.events = events;
    const int result = ::poll(&entry, 1, timeout);
    if (result > 0) {
      if (entry.revents & POLLNVAL) {
        if (detail) *detail = EBADF;
        return NRQ_NET_ERR_CLOSED;
      }
      if (cancelled && cancelled->load(std::memory_order_acquire)) {
        return NRQ_NET_ERR_CLOSED;
      }
      return NRQ_NET_OK;
    }
    if (result == 0) {
      // A bounded slice expiring is not the operation deadline expiring.
      if (sliced) continue;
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
  int result = ::connect(fd, address, length);
  if (result == 0) return NRQ_NET_OK;
  if (errno != EINPROGRESS && errno != EALREADY && errno != EINTR) {
    if (errno == EAGAIN) {
      // Some Unix domains return EAGAIN while connect is in progress.
    } else {
      if (detail) *detail = errno;
      return status_from_errno(errno, true);
    }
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

int32_t send_all_fd(int fd, const uint8_t* data, size_t length,
                    const Deadline& deadline, int32_t* out_sent,
                    int32_t* detail,
                    const std::atomic<bool>* cancelled = nullptr) {
#ifdef MSG_NOSIGNAL
  const int send_flags = MSG_NOSIGNAL;
#else
  const int send_flags = 0;
#endif
  size_t sent = 0;
  while (sent < length) {
    const int32_t wait_status =
        wait_fd(fd, POLLOUT, deadline, detail, cancelled);
    if (wait_status != NRQ_NET_OK) {
      if (out_sent) *out_sent = static_cast<int32_t>(sent);
      return wait_status;
    }
    const ssize_t result =
        ::send(fd, data + sent, length - sent, send_flags);
    if (result < 0) {
      if (cancelled && cancelled->load(std::memory_order_acquire)) {
        if (out_sent) *out_sent = static_cast<int32_t>(sent);
        return NRQ_NET_ERR_CLOSED;
      }
      if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) continue;
      if (detail) *detail = errno;
      if (out_sent) *out_sent = static_cast<int32_t>(sent);
      return status_from_errno(errno, false);
    }
    if (result == 0) {
      if (detail) *detail = ECONNRESET;
      if (out_sent) *out_sent = static_cast<int32_t>(sent);
      return NRQ_NET_ERR_RESET;
    }
    sent += static_cast<size_t>(result);
  }
  if (out_sent) *out_sent = static_cast<int32_t>(sent);
  return NRQ_NET_OK;
}

struct StreamResource {
  explicit StreamResource(int value) : fd(value) {}
  std::atomic<int> fd{-1};
  std::atomic<bool> closed{false};
  std::mutex send_mutex;
  std::mutex receive_mutex;
};

struct ListenerResource {
  explicit ListenerResource(int value) : fd(value) {}
  std::atomic<int> fd{-1};
  std::atomic<bool> closed{false};
  std::mutex accept_mutex;
};

struct UdpResource {
  explicit UdpResource(int value, int32_t net_family)
      : fd(value), family(net_family) {}
  std::atomic<int> fd{-1};
  int32_t family = 4;
  std::atomic<bool> closed{false};
  std::mutex send_mutex;
  std::mutex receive_mutex;
};

std::mutex registry_mutex;
std::unordered_map<void*, std::shared_ptr<StreamResource>> streams;
std::unordered_map<void*, std::shared_ptr<ListenerResource>> listeners;
std::unordered_map<void*, std::shared_ptr<UdpResource>> udp_sockets;
uintptr_t next_token = 1;

void* allocate_token() {
  if (next_token == 0 || next_token == UINTPTR_MAX) return nullptr;
  return reinterpret_cast<void*>(next_token++);
}

std::shared_ptr<StreamResource> find_stream(void* token) {
  std::lock_guard<std::mutex> lock(registry_mutex);
  auto found = streams.find(token);
  return found == streams.end() ? nullptr : found->second;
}

std::shared_ptr<UdpResource> find_udp(void* token) {
  std::lock_guard<std::mutex> lock(registry_mutex);
  auto found = udp_sockets.find(token);
  return found == udp_sockets.end() ? nullptr : found->second;
}

void close_stream_shared(const std::shared_ptr<StreamResource>& resource) {
  if (!resource) return;
  if (resource->closed.exchange(true)) return;
  const int fd = resource->fd.load();
  // Wake a thread blocked in poll() before waiting for the I/O locks so close
  // cannot deadlock against an infinite-timeout read or write.
  if (fd >= 0) ::shutdown(fd, SHUT_RDWR);
  std::scoped_lock lock(resource->send_mutex, resource->receive_mutex);
  const int current = resource->fd.exchange(-1);
  close_fd(current);
}

void close_listener_shared(const std::shared_ptr<ListenerResource>& resource) {
  if (!resource) return;
  if (resource->closed.exchange(true)) return;
  const int fd = resource->fd.load();
  if (fd >= 0) ::shutdown(fd, SHUT_RDWR);
  std::lock_guard<std::mutex> lock(resource->accept_mutex);
  const int current = resource->fd.exchange(-1);
  close_fd(current);
}

void close_udp_shared(const std::shared_ptr<UdpResource>& resource) {
  if (!resource) return;
  if (resource->closed.exchange(true)) return;
  const int fd = resource->fd.load();
  // Wake a thread blocked in poll() before waiting for the I/O locks so close
  // cannot deadlock against an infinite-timeout receive or send.
  if (fd >= 0) ::shutdown(fd, SHUT_RDWR);
  std::scoped_lock lock(resource->send_mutex, resource->receive_mutex);
  const int current = resource->fd.exchange(-1);
  close_fd(current);
}

std::string service_text(uint16_t port) {
  char buffer[16]{};
  std::snprintf(buffer, sizeof(buffer), "%u", static_cast<unsigned>(port));
  return std::string(buffer);
}

std::string numeric_host(const sockaddr* address, socklen_t length) {
  char host[NI_MAXHOST]{};
  if (::getnameinfo(address, length, host, sizeof(host), nullptr, 0,
                    NI_NUMERICHOST) != 0) {
    return std::string();
  }
  return std::string(host);
}

void* copy_text(const std::string& text) {
  void* memory = std::malloc(text.size() + 1);
  if (!memory) return nullptr;
  std::memcpy(memory, text.data(), text.size());
  static_cast<char*>(memory)[text.size()] = '\0';
  return memory;
}

}  // namespace

extern "C" {

int32_t nrq_net_resolve(const char* host, int32_t family, void** out_text,
                        int32_t* out_detail) {
  if (out_detail) *out_detail = 0;
  if (out_text) *out_text = nullptr;
  if (!out_text || !host || !*host) return NRQ_NET_ERR_INVALID;
  if (family != 0 && family != 4 && family != 6) return NRQ_NET_ERR_INVALID;
  addrinfo hints{};
  hints.ai_family = family == 4 ? AF_INET : (family == 6 ? AF_INET6 : AF_UNSPEC);
  hints.ai_socktype = SOCK_STREAM;
  addrinfo* results = nullptr;
  const int lookup = ::getaddrinfo(host, nullptr, &hints, &results);
  if (lookup != 0 || results == nullptr) {
    if (out_detail) *out_detail = lookup != 0 ? lookup : EAI_NONAME;
    return NRQ_NET_ERR_DNS;
  }
  std::string output;
  std::unordered_set<std::string> seen;
  for (addrinfo* item = results; item != nullptr; item = item->ai_next) {
    const std::string line =
        numeric_host(item->ai_addr, item->ai_addrlen);
    if (line.empty()) continue;
    const std::string key = std::to_string(item->ai_family) + "|" + line;
    if (!seen.insert(key).second) continue;
    output += item->ai_family == AF_INET6 ? "6|" : "4|";
    output += line;
    output += "\n";
  }
  ::freeaddrinfo(results);
  if (output.empty()) {
    if (out_detail) *out_detail = EAI_NONAME;
    return NRQ_NET_ERR_DNS;
  }
  void* memory = copy_text(output);
  if (!memory) return NRQ_NET_ERR_IO;
  *out_text = memory;
  return NRQ_NET_OK;
}

const char* nrq_net_cstr_view(const void* buffer) {
  return buffer ? static_cast<const char*>(buffer) : "";
}

void nrq_net_free_text(void* buffer) { std::free(buffer); }

int32_t nrq_net_tcp_connect(const char* host, uint16_t port, int32_t timeout_ms,
                            void** out_handle, int32_t* out_detail) {
  if (out_detail) *out_detail = 0;
  if (out_handle) *out_handle = nullptr;
  if (!out_handle || !host || !*host || port == 0)
    return NRQ_NET_ERR_INVALID;
  const Deadline deadline = make_deadline(timeout_ms);
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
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
    const int32_t status = connect_fd(
        candidate, item->ai_addr, item->ai_addrlen, deadline, &detail);
    if (status == NRQ_NET_OK) {
      connected = candidate;
      break;
    }
    last_status = status;
    last_detail = detail;
    close_fd(candidate);
    if (status == NRQ_NET_ERR_TIMEOUT) break;
  }
  ::freeaddrinfo(results);
  if (connected < 0) {
    if (out_detail) *out_detail = last_detail;
    return last_status;
  }
  auto resource = std::make_shared<StreamResource>(connected);
  std::lock_guard<std::mutex> lock(registry_mutex);
  void* token = allocate_token();
  if (!token || !streams.emplace(token, resource).second) {
    close_fd(connected);
    return NRQ_NET_ERR_IO;
  }
  *out_handle = token;
  return NRQ_NET_OK;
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
  if (resource->closed.load() || resource->fd < 0) return NRQ_NET_ERR_CLOSED;
  if (capacity == 0) return NRQ_NET_OK;
  const Deadline deadline = make_deadline(timeout_ms);
  while (true) {
    const int32_t wait_status =
        wait_fd(resource->fd, POLLIN, deadline, out_detail, &resource->closed);
    if (wait_status != NRQ_NET_OK) return wait_status;
    if (resource->closed.load()) return NRQ_NET_ERR_CLOSED;
    const ssize_t received = ::recv(
        resource->fd, buffer,
        static_cast<size_t>(std::min<int32_t>(capacity, INT_MAX)), 0);
    if (received < 0) {
      if (resource->closed.load()) return NRQ_NET_ERR_CLOSED;
      if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) continue;
      if (out_detail) *out_detail = errno;
      return status_from_errno(errno, false);
    }
    if (received == 0) {
      if (resource->closed.load()) return NRQ_NET_ERR_CLOSED;
      return NRQ_NET_OK;
    }
    if (out_count) *out_count = static_cast<int32_t>(received);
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
  if (resource->closed.load() || resource->fd < 0) return NRQ_NET_ERR_CLOSED;
  if (length == 0) return NRQ_NET_OK;
  const Deadline deadline = make_deadline(timeout_ms);
  int32_t sent = 0;
  const int32_t status = send_all_fd(
      resource->fd, static_cast<const uint8_t*>(data),
      static_cast<size_t>(length), deadline, &sent, out_detail,
      &resource->closed);
  if (out_count) *out_count = sent;
  return status;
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
  if (!out_listener) return NRQ_NET_ERR_INVALID;
  const std::string host_text = host ? host : "";
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_flags = AI_PASSIVE;
  const std::string service = service_text(port);
  const char* node = host_text.empty() ? nullptr : host_text.c_str();
  addrinfo* results = nullptr;
  const int lookup =
      ::getaddrinfo(node, service.c_str(), &hints, &results);
  if (lookup != 0 || results == nullptr) {
    if (out_detail) *out_detail = lookup != 0 ? lookup : EAI_NONAME;
    return NRQ_NET_ERR_DNS;
  }
  int bound = -1;
  int32_t bind_detail = 0;
  for (addrinfo* item = results; item != nullptr; item = item->ai_next) {
    const int candidate =
        ::socket(item->ai_family, item->ai_socktype, item->ai_protocol);
    if (candidate < 0) {
      bind_detail = errno;
      continue;
    }
    set_nonblocking_cloexec(candidate);
    int one = 1;
    ::setsockopt(candidate, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
    if (::bind(candidate, item->ai_addr, item->ai_addrlen) == 0 &&
        ::listen(candidate, backlog > 0 ? backlog : 16) == 0) {
      bound = candidate;
      break;
    }
    bind_detail = errno;
    close_fd(candidate);
  }
  ::freeaddrinfo(results);
  if (bound < 0) {
    if (out_detail) *out_detail = bind_detail;
    return NRQ_NET_ERR_BIND;
  }
  uint16_t bound_port = 0;
  sockaddr_storage local{};
  socklen_t local_length = sizeof(local);
  if (::getsockname(bound, reinterpret_cast<sockaddr*>(&local),
                    &local_length) == 0) {
    if (local.ss_family == AF_INET) {
      bound_port = ntohs(reinterpret_cast<sockaddr_in*>(&local)->sin_port);
    } else if (local.ss_family == AF_INET6) {
      bound_port = ntohs(reinterpret_cast<sockaddr_in6*>(&local)->sin6_port);
    }
  }
  auto resource = std::make_shared<ListenerResource>(bound);
  std::lock_guard<std::mutex> lock(registry_mutex);
  void* token = allocate_token();
  if (!token || !listeners.emplace(token, resource).second) {
    close_fd(bound);
    return NRQ_NET_ERR_IO;
  }
  *out_listener = token;
  if (out_port) *out_port = bound_port;
  return NRQ_NET_OK;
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
  if (resource->closed.load() || resource->fd < 0) return NRQ_NET_ERR_CLOSED;
  const Deadline deadline = make_deadline(timeout_ms);
  while (true) {
    const int32_t wait_status =
        wait_fd(resource->fd, POLLIN, deadline, out_detail, &resource->closed);
    if (wait_status != NRQ_NET_OK) return wait_status;
    if (resource->closed.load()) return NRQ_NET_ERR_CLOSED;
    const int accepted = ::accept(resource->fd, nullptr, nullptr);
    if (accepted < 0) {
      if (resource->closed.load()) return NRQ_NET_ERR_CLOSED;
      if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
        continue;
      }
      if (resource->closed.load()) return NRQ_NET_ERR_CLOSED;
      if (out_detail) *out_detail = errno;
      return NRQ_NET_ERR_ACCEPT;
    }
    set_nonblocking_cloexec(accepted);
    int one = 1;
    ::setsockopt(accepted, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    auto stream = std::make_shared<StreamResource>(accepted);
    std::lock_guard<std::mutex> registry_lock(registry_mutex);
    if (resource->closed.load()) {
      close_fd(accepted);
      return NRQ_NET_ERR_CLOSED;
    }
    void* token = allocate_token();
    if (!token || !streams.emplace(token, stream).second) {
      close_fd(accepted);
      return NRQ_NET_ERR_IO;
    }
    *out_handle = token;
    return NRQ_NET_OK;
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
  if (!out_handle) return NRQ_NET_ERR_INVALID;
  if (family == 0) family = 4;
  if (family != 4 && family != 6) return NRQ_NET_ERR_INVALID;
  const int fd = ::socket(family == 6 ? AF_INET6 : AF_INET, SOCK_DGRAM, 0);
  if (fd < 0) {
    if (out_detail) *out_detail = errno;
    return NRQ_NET_ERR_IO;
  }
  set_nonblocking_cloexec(fd);
  auto resource = std::make_shared<UdpResource>(fd, family);
  std::lock_guard<std::mutex> lock(registry_mutex);
  void* token = allocate_token();
  if (!token || !udp_sockets.emplace(token, resource).second) {
    close_fd(fd);
    return NRQ_NET_ERR_IO;
  }
  *out_handle = token;
  return NRQ_NET_OK;
}

int32_t nrq_net_udp_bind(void* handle, const char* host, uint16_t port,
                         uint16_t* out_port, int32_t* out_detail) {
  if (out_detail) *out_detail = 0;
  if (out_port) *out_port = 0;
  if (!handle) return NRQ_NET_ERR_INVALID;
  auto resource = find_udp(handle);
  if (!resource) return NRQ_NET_ERR_CLOSED;
  std::lock_guard<std::mutex> lock(resource->send_mutex);
  if (resource->closed.load() || resource->fd < 0) return NRQ_NET_ERR_CLOSED;
  const std::string host_text = host ? host : "";
  addrinfo hints{};
  hints.ai_family = resource->family == 6 ? AF_INET6 : AF_INET;
  hints.ai_socktype = SOCK_DGRAM;
  hints.ai_flags = AI_PASSIVE;
  const std::string service = service_text(port);
  const char* node = host_text.empty() ? nullptr : host_text.c_str();
  addrinfo* results = nullptr;
  const int lookup =
      ::getaddrinfo(node, service.c_str(), &hints, &results);
  if (lookup != 0 || results == nullptr) {
    if (out_detail) *out_detail = lookup != 0 ? lookup : EAI_NONAME;
    return NRQ_NET_ERR_DNS;
  }
  int bind_result = -1;
  for (addrinfo* item = results; item != nullptr; item = item->ai_next) {
    bind_result = ::bind(resource->fd, item->ai_addr, item->ai_addrlen);
    if (bind_result == 0) break;
  }
  if (bind_result != 0 && out_detail) *out_detail = errno;
  ::freeaddrinfo(results);
  if (bind_result != 0) return NRQ_NET_ERR_BIND;
  sockaddr_storage local{};
  socklen_t local_length = sizeof(local);
  if (::getsockname(resource->fd, reinterpret_cast<sockaddr*>(&local),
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
  auto resource = find_udp(handle);
  if (!resource) return NRQ_NET_ERR_CLOSED;
  std::lock_guard<std::mutex> lock(resource->send_mutex);
  if (resource->closed.load() || resource->fd < 0) return NRQ_NET_ERR_CLOSED;
  const Deadline deadline = make_deadline(timeout_ms);
  addrinfo hints{};
  hints.ai_family = resource->family == 6 ? AF_INET6 : AF_INET;
  hints.ai_socktype = SOCK_DGRAM;
  hints.ai_protocol = IPPROTO_UDP;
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
#ifdef MSG_NOSIGNAL
  const int send_flags = MSG_NOSIGNAL;
#else
  const int send_flags = 0;
#endif
  int32_t status = NRQ_NET_OK;
  while (true) {
    const int32_t wait_status = wait_fd(resource->fd, POLLOUT, deadline,
                                        out_detail, &resource->closed);
    if (wait_status != NRQ_NET_OK) {
      status = wait_status;
      break;
    }
    if (resource->closed.load()) {
      status = NRQ_NET_ERR_CLOSED;
      break;
    }
    const ssize_t sent =
        ::sendto(resource->fd, data, static_cast<size_t>(length),
                 send_flags, results->ai_addr, results->ai_addrlen);
    if (sent < 0) {
      if (resource->closed.load()) {
        status = NRQ_NET_ERR_CLOSED;
        break;
      }
      if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) continue;
      if (out_detail) *out_detail = errno;
      status = status_from_errno(errno, false);
      break;
    }
    if (out_sent) *out_sent = static_cast<int32_t>(sent);
    break;
  }
  ::freeaddrinfo(results);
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
  auto resource = find_udp(handle);
  if (!resource) return NRQ_NET_ERR_CLOSED;
  std::lock_guard<std::mutex> lock(resource->receive_mutex);
  if (resource->closed.load() || resource->fd < 0) return NRQ_NET_ERR_CLOSED;
  const Deadline deadline = make_deadline(timeout_ms);
  while (true) {
    const int32_t wait_status =
        wait_fd(resource->fd, POLLIN, deadline, out_detail, &resource->closed);
    if (wait_status != NRQ_NET_OK) return wait_status;
    if (resource->closed.load()) return NRQ_NET_ERR_CLOSED;
    sockaddr_storage source{};
    socklen_t source_length = sizeof(source);
    char scratch = 0;
    void* destination = buffer ? buffer : static_cast<void*>(&scratch);
    const ssize_t received = ::recvfrom(
        resource->fd, destination, static_cast<size_t>(capacity), 0,
        reinterpret_cast<sockaddr*>(&source), &source_length);
    if (received < 0) {
      if (resource->closed.load()) return NRQ_NET_ERR_CLOSED;
      if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK) continue;
      if (out_detail) *out_detail = errno;
      return status_from_errno(errno, false);
    }
    const std::string address = numeric_host(
        reinterpret_cast<const sockaddr*>(&source), source_length);
    void* text = copy_text(address);
    if (!text) return NRQ_NET_ERR_IO;
    *out_address = text;
    *out_length = static_cast<int32_t>(received);
    if (source.ss_family == AF_INET) {
      *out_port = ntohs(reinterpret_cast<sockaddr_in*>(&source)->sin_port);
    } else if (source.ss_family == AF_INET6) {
      *out_port = ntohs(reinterpret_cast<sockaddr_in6*>(&source)->sin6_port);
    }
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

// Verified TLS is implemented in `tls_openssl.cpp` on Linux.

// Legacy compiler `socket.*` resource ABI, backed by the same registry.
void* nrq_socket_connect(const char* host, uint32_t port) {
  if (!host || !*host || port == 0 || port > 65535) return nullptr;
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
    return -EINVAL;
  int32_t sent = 0;
  int32_t detail = 0;
  const int32_t status = nrq_net_tcp_write(
      handle, data, static_cast<int32_t>(length), -1, &sent, &detail);
  if (status != NRQ_NET_OK) return -(detail != 0 ? detail : status);
  return sent;
}

int64_t nrq_socket_send_text(void* handle, const char* text) {
  if (!text) text = "";
  return nrq_socket_send(handle, text, std::strlen(text));
}

int64_t nrq_socket_receive(void* handle, void* destination, size_t capacity) {
  if (!handle || (!destination && capacity != 0) ||
      capacity > static_cast<size_t>(INT32_MAX))
    return -EINVAL;
  if (capacity == 0) return 0;
  int32_t received = 0;
  int32_t detail = 0;
  const int32_t status = nrq_net_tcp_read(
      handle, destination, static_cast<int32_t>(capacity), -1, &received,
      &detail);
  if (status != NRQ_NET_OK) return -(detail != 0 ? detail : status);
  return received;
}

int32_t nrq_socket_close_handle(void* handle) {
  if (!handle) return ENOTSOCK;
  const int32_t status = nrq_net_tcp_close(handle);
  return status == NRQ_NET_OK ? 0 : ENOTSOCK;
}

}  // extern "C"

#endif  // !_WIN32
