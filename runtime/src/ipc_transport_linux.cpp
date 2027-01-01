// runtime/src/ipc_transport_linux.cpp
// Linux Unix-domain socket source mirror for S8 IPC. This file is intended for
// the Linux build and is not compiled or qualified on the Windows host.
// Sockets live in /tmp/nirqoba-ipc-<uid>/ (mode 0700, owner checked) with
// socket mode 0600. Peer credentials come from SO_PEERCRED; the executable
// path hash comes from /proc/<pid>/exe. Unavailable credentials fail closed.
#include "ipc_transport.h"

#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "nirqoba/runtime/crypto.h"

namespace nirq::ipc::transport {
namespace {

using Clock = std::chrono::steady_clock;

struct Listener {
  int fd = -1;
  std::string socket_path;
  std::mutex mutex;
  bool closing = false;
};

struct Connection {
  int fd = -1;
};

int64_t remaining_ms(Clock::time_point deadline) {
  auto now = Clock::now();
  if (now >= deadline) return 0;
  auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now)
                .count();
  if (ms <= 0) return 1;
  if (ms > 2147483647LL) return 2147483647LL;
  return ms;
}

int poll_timeout_value(int64_t ms) {
  if (ms < 0) return -1;
  if (ms > 2147483647LL) return 2147483647;
  return static_cast<int>(ms);
}

bool valid_endpoint_name_local(const std::string& endpoint_name) {
  if (endpoint_name.size() < 8 ||
      endpoint_name.size() > NRQ_IPC_MAX_ENDPOINT_NAME_BYTES) {
    return false;
  }
  if (endpoint_name.compare(0, 8, "nirqoba-") != 0) return false;
  for (size_t i = 8; i < endpoint_name.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(endpoint_name[i]);
    const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '-' || c == '_' ||
                    c == '.';
    if (!ok) return false;
  }
  return true;
}

std::string socket_path_for(const std::string& endpoint_name) {
  if (!valid_endpoint_name_local(endpoint_name)) return std::string();
  uid_t uid = getuid();
  std::string dir = "/tmp/nirqoba-ipc-" + std::to_string(static_cast<unsigned long>(uid));
  struct stat st {};
  if (lstat(dir.c_str(), &st) != 0) {
    if (mkdir(dir.c_str(), 0700) != 0 && errno != EEXIST) return std::string();
    if (lstat(dir.c_str(), &st) != 0) return std::string();
  }
  if (!S_ISDIR(st.st_mode) || st.st_uid != uid || (st.st_mode & 077) != 0)
    return std::string();
  return dir + "/" + endpoint_name + ".sock";
}

bool hash_image_path(const std::string& path, std::string& out_hash) {
  if (path.empty()) return false;
  uint8_t digest[32];
  if (nrq_crypto_hash_sha256(reinterpret_cast<const uint8_t*>(path.data()),
                             path.size(), digest) != NRQ_CRYPTO_OK)
    return false;
  static const char hex[] = "0123456789abcdef";
  out_hash.resize(64);
  for (size_t i = 0; i < 32; ++i) {
    out_hash[2 * i] = hex[digest[i] >> 4];
    out_hash[2 * i + 1] = hex[digest[i] & 0x0f];
  }
  return true;
}

bool image_path_for_pid(pid_t pid, std::string& out_path) {
  std::string link = "/proc/" + std::to_string(static_cast<long long>(pid)) + "/exe";
  std::vector<char> buffer(4096);
  ssize_t n = readlink(link.c_str(), buffer.data(), buffer.size() - 1);
  if (n <= 0 || static_cast<size_t>(n) >= buffer.size() - 1) return false;
  out_path.assign(buffer.data(), static_cast<size_t>(n));
  return true;
}

int32_t wait_fd(int fd, short events, int64_t timeout_ms) {
  struct pollfd pfd {};
  pfd.fd = fd;
  pfd.events = events;
  for (;;) {
    int rc = poll(&pfd, 1, poll_timeout_value(timeout_ms));
    if (rc > 0) {
      if (pfd.revents & (POLLERR | POLLNVAL)) return -NRQ_IPC_ERR_CLOSED;
      if (pfd.revents & (events | POLLHUP)) return 0;
      continue;
    }
    if (rc == 0) return -NRQ_IPC_ERR_TIMEOUT;
    if (errno == EINTR) continue;
    return -NRQ_IPC_ERR_STORAGE;
  }
}

int32_t read_some_impl(int fd, uint8_t* buffer, size_t capacity,
                       int64_t timeout_ms, size_t* out_read) {
  *out_read = 0;
  if (fd < 0) return -NRQ_IPC_ERR_CLOSED;
  if (capacity == 0) return 0;
  int32_t rc = wait_fd(fd, POLLIN, timeout_ms);
  if (rc != 0) return rc;
  for (;;) {
    ssize_t n = recv(fd, buffer, capacity, 0);
    if (n > 0) {
      *out_read = static_cast<size_t>(n);
      return 0;
    }
    if (n == 0) return -NRQ_IPC_ERR_CLOSED;
    if (errno == EINTR) continue;
    if (errno == EAGAIN || errno == EWOULDBLOCK) return -NRQ_IPC_ERR_TIMEOUT;
    if (errno == ECONNRESET || errno == EPIPE || errno == EBADF || errno == ENOTCONN)
      return -NRQ_IPC_ERR_CLOSED;
    return -NRQ_IPC_ERR_STORAGE;
  }
}

int32_t write_some_impl(int fd, const uint8_t* buffer, size_t length,
                        int64_t timeout_ms, size_t* out_written) {
  *out_written = 0;
  if (fd < 0) return -NRQ_IPC_ERR_CLOSED;
  if (length == 0) return 0;
  int32_t rc = wait_fd(fd, POLLOUT, timeout_ms);
  if (rc != 0) return rc;
  for (;;) {
    ssize_t n = send(fd, buffer, length, MSG_NOSIGNAL);
    if (n > 0) {
      *out_written = static_cast<size_t>(n);
      return 0;
    }
    if (n == 0) return -NRQ_IPC_ERR_CLOSED;
    if (errno == EINTR) continue;
    if (errno == EAGAIN || errno == EWOULDBLOCK) return -NRQ_IPC_ERR_TIMEOUT;
    if (errno == EPIPE || errno == ECONNRESET || errno == EBADF || errno == ENOTCONN)
      return -NRQ_IPC_ERR_CLOSED;
    return -NRQ_IPC_ERR_STORAGE;
  }
}

}  // namespace

int32_t listen_endpoint(const std::string& endpoint_name, uint32_t max_instances,
                        void** out_listener) {
  (void)max_instances;
  if (out_listener == nullptr) return -NRQ_IPC_ERR_INVALID;
  *out_listener = nullptr;
  if (!valid_endpoint_name_local(endpoint_name)) {
    return -NRQ_IPC_ERR_INVALID;
  }
  std::string path = socket_path_for(endpoint_name);
  if (path.empty() || path.size() + 1 > sizeof(sockaddr_un::sun_path))
    return -NRQ_IPC_ERR_STORAGE;
  struct stat prev {};
  if (lstat(path.c_str(), &prev) == 0) {
    if (!S_ISSOCK(prev.st_mode)) return -NRQ_IPC_ERR_STORAGE;
    if (unlink(path.c_str()) != 0) return -NRQ_IPC_ERR_STORAGE;
  } else if (errno != ENOENT) {
    return -NRQ_IPC_ERR_STORAGE;
  }
  int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
  if (fd < 0) return -NRQ_IPC_ERR_STORAGE;
  sockaddr_un addr {};
  addr.sun_family = AF_UNIX;
  std::memcpy(addr.sun_path, path.c_str(), path.size());
  if (bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
    close(fd);
    return -NRQ_IPC_ERR_STORAGE;
  }
  if (chmod(path.c_str(), 0600) != 0 || listen(fd, 16) != 0) {
    close(fd);
    unlink(path.c_str());
    return -NRQ_IPC_ERR_STORAGE;
  }
  auto* listener = new (std::nothrow) Listener();
  if (listener == nullptr) {
    close(fd);
    unlink(path.c_str());
    return -NRQ_IPC_ERR_STORAGE;
  }
  listener->fd = fd;
  listener->socket_path = path;
  *out_listener = listener;
  return 0;
}

int32_t accept_connection(void* listener_handle, int64_t timeout_ms,
                          void** out_conn) {
  if (out_conn == nullptr) return -NRQ_IPC_ERR_INVALID;
  *out_conn = nullptr;
  auto* listener = static_cast<Listener*>(listener_handle);
  if (listener == nullptr) return -NRQ_IPC_ERR_INVALID;
  int fd = -1;
  {
    std::lock_guard<std::mutex> lock(listener->mutex);
    if (listener->closing || listener->fd < 0) return -NRQ_IPC_ERR_CLOSED;
    fd = listener->fd;
  }
  const bool infinite = timeout_ms < 0;
  Clock::time_point deadline = Clock::now();
  if (timeout_ms > 0) deadline += std::chrono::milliseconds(timeout_ms);
  for (;;) {
    int64_t remain = infinite ? -1 : remaining_ms(deadline);
    int32_t rc = wait_fd(fd, POLLIN, remain);
    if (rc == -NRQ_IPC_ERR_TIMEOUT) {
      if (!infinite && remain == 0) return -NRQ_IPC_ERR_TIMEOUT;
      if (remaining_ms(deadline) <= 0) return -NRQ_IPC_ERR_TIMEOUT;
      continue;
    }
    if (rc != 0) return rc;
    int client = accept4(fd, nullptr, nullptr, SOCK_CLOEXEC);
    if (client >= 0) {
      auto* conn = new (std::nothrow) Connection();
      if (conn == nullptr) {
        close(client);
        return -NRQ_IPC_ERR_STORAGE;
      }
      conn->fd = client;
      *out_conn = conn;
      return 0;
    }
    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) {
      if (!infinite && remaining_ms(deadline) <= 0)
        return -NRQ_IPC_ERR_TIMEOUT;
      continue;
    }
    return -NRQ_IPC_ERR_STORAGE;
  }
}

int32_t connect_endpoint(const std::string& endpoint_name, int64_t timeout_ms,
                         void** out_conn) {
  if (out_conn == nullptr) return -NRQ_IPC_ERR_INVALID;
  *out_conn = nullptr;
  if (!valid_endpoint_name_local(endpoint_name)) {
    return -NRQ_IPC_ERR_INVALID;
  }
  std::string path = socket_path_for(endpoint_name);
  if (path.empty() || path.size() + 1 > sizeof(sockaddr_un::sun_path))
    return -NRQ_IPC_ERR_STORAGE;
  int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
  if (fd < 0) return -NRQ_IPC_ERR_STORAGE;
  sockaddr_un addr {};
  addr.sun_family = AF_UNIX;
  std::memcpy(addr.sun_path, path.c_str(), path.size());
  int rc = connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
  if (rc != 0) {
    if (errno == EACCES || errno == EPERM) {
      close(fd);
      return -NRQ_IPC_ERR_AUTH;
    }
    if (errno != EINPROGRESS) {
      close(fd);
      return -NRQ_IPC_ERR_STORAGE;
    }
    int64_t wait_ms = timeout_ms;
    if (wait_ms > 0) {
      Clock::time_point deadline =
          Clock::now() + std::chrono::milliseconds(timeout_ms);
      wait_ms = remaining_ms(deadline);
    }
    int32_t wr = wait_fd(fd, POLLOUT, wait_ms);
    if (wr != 0) {
      close(fd);
      return wr == -NRQ_IPC_ERR_TIMEOUT ? -NRQ_IPC_ERR_TIMEOUT
                                       : -NRQ_IPC_ERR_STORAGE;
    }
    int so_error = 0;
    socklen_t len = sizeof(so_error);
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &so_error, &len) != 0 ||
        so_error != 0) {
      close(fd);
      return so_error == EACCES ? -NRQ_IPC_ERR_AUTH : -NRQ_IPC_ERR_STORAGE;
    }
  }
  int flags = fcntl(fd, F_GETFL, 0);
  if (flags >= 0) fcntl(fd, F_SETFL, flags & ~O_NONBLOCK);
  auto* conn = new (std::nothrow) Connection();
  if (conn == nullptr) {
    close(fd);
    return -NRQ_IPC_ERR_STORAGE;
  }
  conn->fd = fd;
  *out_conn = conn;
  return 0;
}

int32_t read_some(void* conn_handle, uint8_t* buffer, size_t capacity,
                  int64_t timeout_ms, size_t* out_read) {
  auto* conn = static_cast<Connection*>(conn_handle);
  if (conn == nullptr || buffer == nullptr || out_read == nullptr)
    return -NRQ_IPC_ERR_INVALID;
  return read_some_impl(conn->fd, buffer, capacity, timeout_ms, out_read);
}

int32_t read_exact(void* conn_handle, uint8_t* buffer, size_t length,
                   int64_t timeout_ms, size_t* out_read) {
  if (out_read) *out_read = 0;
  if (conn_handle == nullptr || (length != 0 && buffer == nullptr))
    return -NRQ_IPC_ERR_INVALID;
  if (length == 0) return 0;
  const bool infinite = timeout_ms < 0;
  Clock::time_point deadline = Clock::now();
  if (timeout_ms > 0) deadline += std::chrono::milliseconds(timeout_ms);
  size_t total = 0;
  while (total < length) {
    int64_t remain = infinite ? -1 : remaining_ms(deadline);
    if (!infinite && remain <= 0) {
      if (out_read) *out_read = total;
      return -NRQ_IPC_ERR_TIMEOUT;
    }
    size_t got = 0;
    int32_t rc = read_some(conn_handle, buffer + total, length - total, remain,
                           &got);
    total += got;
    if (out_read) *out_read = total;
    if (rc != 0) return rc;
  }
  return 0;
}

int32_t write_all(void* conn_handle, const uint8_t* buffer, size_t length,
                  int64_t timeout_ms) {
  auto* conn = static_cast<Connection*>(conn_handle);
  if (conn == nullptr || (length != 0 && buffer == nullptr))
    return -NRQ_IPC_ERR_INVALID;
  if (length == 0) return 0;
  const bool infinite = timeout_ms < 0;
  Clock::time_point deadline = Clock::now();
  if (timeout_ms > 0) deadline += std::chrono::milliseconds(timeout_ms);
  size_t total = 0;
  while (total < length) {
    int64_t remain = infinite ? -1 : remaining_ms(deadline);
    if (!infinite && remain <= 0) return -NRQ_IPC_ERR_TIMEOUT;
    size_t put = 0;
    int32_t rc = write_some_impl(conn->fd, buffer + total, length - total,
                                 remain, &put);
    total += put;
    if (rc != 0) return rc;
  }
  return 0;
}

void close_connection(void* conn_handle) {
  auto* conn = static_cast<Connection*>(conn_handle);
  if (conn == nullptr) return;
  if (conn->fd >= 0) {
    shutdown(conn->fd, SHUT_RDWR);
    close(conn->fd);
    conn->fd = -1;
  }
}

void free_connection(void* conn_handle) {
  auto* conn = static_cast<Connection*>(conn_handle);
  if (conn == nullptr) return;
  close_connection(conn);
  delete conn;
}

void close_listener(void* listener_handle) {
  auto* listener = static_cast<Listener*>(listener_handle);
  if (listener == nullptr) return;
  std::lock_guard<std::mutex> lock(listener->mutex);
  if (listener->closing) return;
  listener->closing = true;
  if (listener->fd >= 0) {
    close(listener->fd);
    listener->fd = -1;
  }
  if (!listener->socket_path.empty()) {
    unlink(listener->socket_path.c_str());
    listener->socket_path.clear();
  }
}

void free_listener(void* listener_handle) {
  auto* listener = static_cast<Listener*>(listener_handle);
  if (listener == nullptr) return;
  close_listener(listener);
  delete listener;
}

int32_t peer_identity(void* conn_handle, bool server_side, PeerIdentity& out) {
  auto* conn = static_cast<Connection*>(conn_handle);
  if (conn == nullptr || conn->fd < 0) return -NRQ_IPC_ERR_INVALID;
  if (!server_side) {
    // SO_PEERCRED on a client socket reports the listening server's
    // credentials on Linux, so both directions use the same call.
  }
  struct ucred cred {};
  socklen_t len = sizeof(cred);
  if (getsockopt(conn->fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 ||
      len != sizeof(cred) || cred.pid <= 0)
    return -NRQ_IPC_ERR_IDENTITY;
  std::string path;
  std::string hash;
  if (!image_path_for_pid(cred.pid, path) || !hash_image_path(path, hash))
    return -NRQ_IPC_ERR_IDENTITY;
  out.pid = static_cast<uint64_t>(cred.pid);
  out.user_id = std::to_string(static_cast<unsigned long>(cred.uid));
  out.image_hash = hash;
  return 0;
}

int32_t self_identity(PeerIdentity& out) {
  std::string path;
  std::string hash;
  if (!image_path_for_pid(getpid(), path) || !hash_image_path(path, hash))
    return -NRQ_IPC_ERR_IDENTITY;
  out.pid = static_cast<uint64_t>(getpid());
  out.user_id = std::to_string(static_cast<unsigned long>(getuid()));
  out.image_hash = hash;
  return 0;
}

}  // namespace nirq::ipc::transport
