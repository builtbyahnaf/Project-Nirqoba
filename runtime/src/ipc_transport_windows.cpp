// runtime/src/ipc_transport_windows.cpp
// Windows local-only named-pipe transport for S8 IPC, qualified on Windows x64.
// Every pipe instance rejects remote clients and carries a DACL granting full
// access only to the creating user's SID and LocalSystem. All I/O is overlapped
// so timeouts cancel cleanly without leaving a partially blocked worker thread.
#include "ipc_transport.h"

#include <windows.h>
#include <sddl.h>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "win32_utf.h"
#include "nirqoba/runtime/crypto.h"

namespace nirq::ipc::transport {
namespace {

using Clock = std::chrono::steady_clock;

struct Listener {
  std::wstring pipe_path;
  std::string endpoint;
  PSECURITY_DESCRIPTOR sd = nullptr;
  SECURITY_ATTRIBUTES sa{};
  std::mutex mutex;
  std::condition_variable idle;
  HANDLE pending = nullptr;
  HANDLE connecting = nullptr;
  bool ever_created = false;
  bool closing = false;
  size_t active = 0;
};

struct Connection {
  std::mutex mutex;
  std::condition_variable idle;
  HANDLE pipe = INVALID_HANDLE_VALUE;
  size_t active = 0;
  bool closing = false;
  bool closed = false;
};

// Tracks an in-flight connection operation so close waits for it before
// releasing the pipe handle, and new operations fail once closing starts.
struct ConnectionOp {
  Connection* conn = nullptr;
  HANDLE pipe = INVALID_HANDLE_VALUE;
  int32_t status = -NRQ_IPC_ERR_CLOSED;
  explicit ConnectionOp(Connection* c) : conn(c) {
    if (conn == nullptr) {
      status = -NRQ_IPC_ERR_INVALID;
      return;
    }
    std::lock_guard<std::mutex> lock(conn->mutex);
    if (conn->closing || conn->closed ||
        conn->pipe == INVALID_HANDLE_VALUE || conn->pipe == nullptr) {
      status = -NRQ_IPC_ERR_CLOSED;
      return;
    }
    ++conn->active;
    pipe = conn->pipe;
    status = 0;
  }
  ~ConnectionOp() {
    if (conn == nullptr || status != 0) return;
    std::lock_guard<std::mutex> lock(conn->mutex);
    if (conn->active > 0) --conn->active;
    if (conn->active == 0) conn->idle.notify_all();
  }
  bool ok() const { return status == 0; }
};

struct ListenerActiveGuard {
  Listener* listener = nullptr;
  ~ListenerActiveGuard() {
    if (listener == nullptr) return;
    std::lock_guard<std::mutex> lock(listener->mutex);
    if (listener->active > 0) --listener->active;
    if (listener->active == 0) listener->idle.notify_all();
  }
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

bool query_process_identity(DWORD pid, PeerIdentity& out) {
  if (pid == 0) return false;
  HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  bool close_process = true;
  if (process == nullptr && pid == GetCurrentProcessId()) {
    process = GetCurrentProcess();
    close_process = false;
  }
  if (process == nullptr) return false;

  // Executable path, normalized to lower case (Windows paths are
  // case-insensitive) and hashed with SHA-256.
  std::vector<wchar_t> path(32768);
  DWORD path_len = static_cast<DWORD>(path.size());
  bool ok = false;
  std::string image_hash;
  if (QueryFullProcessImageNameW(process, 0, path.data(), &path_len) &&
      path_len > 0) {
    for (DWORD i = 0; i < path_len; ++i) {
      if (path[i] >= L'A' && path[i] <= L'Z') path[i] = path[i] + 32;
    }
    std::string utf8 = win32::wide_to_utf8(path.data(), static_cast<int>(path_len));
    uint8_t digest[32];
    if (!utf8.empty() &&
        nrq_crypto_hash_sha256(reinterpret_cast<const uint8_t*>(utf8.data()),
                               utf8.size(), digest) == NRQ_CRYPTO_OK) {
      static const char hex[] = "0123456789abcdef";
      image_hash.resize(64);
      for (size_t i = 0; i < 32; ++i) {
        image_hash[2 * i] = hex[digest[i] >> 4];
        image_hash[2 * i + 1] = hex[digest[i] & 0x0f];
      }
    }
  }

  std::string user_id;
  HANDLE token = nullptr;
  if (OpenProcessToken(process, TOKEN_QUERY, &token)) {
    DWORD needed = 0;
    GetTokenInformation(token, TokenUser, nullptr, 0, &needed);
    if (needed > 0) {
      std::vector<uint8_t> buffer(needed);
      if (GetTokenInformation(token, TokenUser, buffer.data(), needed, &needed)) {
        auto* user = reinterpret_cast<TOKEN_USER*>(buffer.data());
        LPWSTR sid_text = nullptr;
        if (ConvertSidToStringSidW(user->User.Sid, &sid_text) && sid_text) {
          user_id = win32::wide_to_utf8(sid_text);
          LocalFree(sid_text);
        }
      }
    }
    CloseHandle(token);
  }
  if (close_process) CloseHandle(process);
  if (!image_hash.empty() && !user_id.empty()) {
    out.pid = pid;
    out.user_id = user_id;
    out.image_hash = image_hash;
    ok = true;
  }
  return ok;
}

int32_t create_pending_locked(Listener* listener) {
  if (listener->pending != nullptr) return 0;
  if (listener->closing) return -NRQ_IPC_ERR_CLOSED;
  DWORD open_mode = PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED;
  if (!listener->ever_created) open_mode |= FILE_FLAG_FIRST_PIPE_INSTANCE;
  HANDLE h = CreateNamedPipeW(
      listener->pipe_path.c_str(), open_mode,
      PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT |
          PIPE_REJECT_REMOTE_CLIENTS,
      PIPE_UNLIMITED_INSTANCES, NRQ_IPC_MAX_PAYLOAD_BYTES,
      NRQ_IPC_MAX_PAYLOAD_BYTES, 0, &listener->sa);
  if (h == INVALID_HANDLE_VALUE || h == nullptr) {
    return -NRQ_IPC_ERR_STORAGE;
  }
  listener->pending = h;
  listener->ever_created = true;
  return 0;
}

int32_t overlapped_transfer(HANDLE pipe, bool write_op, uint8_t* buffer,
                            size_t length, int64_t timeout_ms,
                            size_t* out_transferred) {
  if (out_transferred) *out_transferred = 0;
  if (pipe == INVALID_HANDLE_VALUE || pipe == nullptr)
    return -NRQ_IPC_ERR_CLOSED;
  if (length == 0) return 0;
  if (length > 0xffffffffu) return -NRQ_IPC_ERR_OVERSIZED;
  HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (event == nullptr) return -NRQ_IPC_ERR_STORAGE;
  OVERLAPPED ov{};
  ov.hEvent = event;
  DWORD transferred = 0;
  BOOL ok = write_op
                ? WriteFile(pipe, buffer, static_cast<DWORD>(length),
                            &transferred, &ov)
                : ReadFile(pipe, buffer, static_cast<DWORD>(length),
                           &transferred, &ov);
  if (!ok) {
    DWORD err = GetLastError();
    if (err == ERROR_IO_PENDING) {
      DWORD wait = INFINITE;
      if (timeout_ms == 0)
        wait = 0;
      else if (timeout_ms > 0)
        wait = static_cast<DWORD>(std::min<int64_t>(timeout_ms, 2147483647LL));
      DWORD w = WaitForSingleObject(event, wait);
      if (w != WAIT_OBJECT_0) {
        CancelIoEx(pipe, &ov);
        WaitForSingleObject(event, INFINITE);
        DWORD ignored = 0;
        GetOverlappedResult(pipe, &ov, &ignored, TRUE);
        CloseHandle(event);
        return -NRQ_IPC_ERR_TIMEOUT;
      }
      if (GetOverlappedResult(pipe, &ov, &transferred, TRUE)) {
        CloseHandle(event);
        if (out_transferred) *out_transferred = transferred;
        return transferred == 0 && !write_op ? -NRQ_IPC_ERR_CLOSED : 0;
      }
      err = GetLastError();
    }
    CloseHandle(event);
    if (err == ERROR_BROKEN_PIPE || err == ERROR_PIPE_NOT_CONNECTED ||
        err == ERROR_NO_DATA || err == ERROR_HANDLE_EOF ||
        err == ERROR_OPERATION_ABORTED || err == ERROR_INVALID_HANDLE) {
      return -NRQ_IPC_ERR_CLOSED;
    }
    return -NRQ_IPC_ERR_STORAGE;
  }
  CloseHandle(event);
  if (out_transferred) *out_transferred = transferred;
  if (transferred == 0 && !write_op) return -NRQ_IPC_ERR_CLOSED;
  return 0;
}

}  // namespace

int32_t listen_endpoint(const std::string& endpoint_name, uint32_t max_instances,
                        void** out_listener) {
  (void)max_instances;
  if (out_listener == nullptr) return -NRQ_IPC_ERR_INVALID;
  *out_listener = nullptr;
  auto* listener = new (std::nothrow) Listener();
  if (listener == nullptr) return -NRQ_IPC_ERR_STORAGE;
  try {
    listener->endpoint = endpoint_name;
    listener->pipe_path = L"\\\\.\\pipe\\" + win32::utf8_to_wide(endpoint_name.c_str());
  } catch (...) {
    delete listener;
    return -NRQ_IPC_ERR_STORAGE;
  }

  // Build an explicit DACL for the current user's SID plus LocalSystem.
  PeerIdentity self;
  if (self_identity(self) != 0) {
    delete listener;
    return -NRQ_IPC_ERR_IDENTITY;
  }
  std::string sddl = "D:P(A;;GA;;;SY)(A;;GA;;;" + self.user_id + ")";
  std::wstring wide_sddl = win32::utf8_to_wide(sddl.c_str());
  if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(
          wide_sddl.c_str(), SDDL_REVISION_1, &listener->sd, nullptr) ||
      listener->sd == nullptr) {
    delete listener;
    return -NRQ_IPC_ERR_STORAGE;
  }
  listener->sa.nLength = sizeof(SECURITY_ATTRIBUTES);
  listener->sa.lpSecurityDescriptor = listener->sd;
  listener->sa.bInheritHandle = FALSE;

  std::lock_guard<std::mutex> lock(listener->mutex);
  int32_t rc = create_pending_locked(listener);
  if (rc != 0) {
    LocalFree(listener->sd);
    delete listener;
    return rc;
  }
  *out_listener = listener;
  return 0;
}

int32_t accept_connection(void* listener_handle, int64_t timeout_ms,
                          void** out_conn) {
  if (out_conn == nullptr) return -NRQ_IPC_ERR_INVALID;
  *out_conn = nullptr;
  auto* listener = static_cast<Listener*>(listener_handle);
  if (listener == nullptr) return -NRQ_IPC_ERR_INVALID;
  {
    std::lock_guard<std::mutex> lock(listener->mutex);
    if (listener->closing) return -NRQ_IPC_ERR_CLOSED;
    ++listener->active;
  }
  ListenerActiveGuard active_guard{listener};
  HANDLE pipe = nullptr;
  {
    std::lock_guard<std::mutex> lock(listener->mutex);
    if (listener->closing) return -NRQ_IPC_ERR_CLOSED;
    int32_t rc = create_pending_locked(listener);
    if (rc != 0) return rc;
    pipe = listener->pending;
    listener->pending = nullptr;
    listener->connecting = pipe;
  }

  HANDLE event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  if (event == nullptr) {
    std::lock_guard<std::mutex> lock(listener->mutex);
    if (listener->connecting == pipe) listener->connecting = nullptr;
    CloseHandle(pipe);
    return -NRQ_IPC_ERR_STORAGE;
  }
  OVERLAPPED ov{};
  ov.hEvent = event;
  BOOL ok = ConnectNamedPipe(pipe, &ov);
  DWORD error = ok ? ERROR_SUCCESS : GetLastError();
  bool connected = false;
  bool timed_out = false;
  if (ok) {
    connected = true;
  } else if (error == ERROR_PIPE_CONNECTED) {
    connected = true;
  } else if (error == ERROR_IO_PENDING) {
    DWORD wait = INFINITE;
    if (timeout_ms == 0)
      wait = 0;
    else if (timeout_ms > 0)
      wait = static_cast<DWORD>(std::min<int64_t>(timeout_ms, 2147483647LL));
    DWORD w = WaitForSingleObject(event, wait);
    if (w == WAIT_OBJECT_0) {
      DWORD ignored = 0;
      connected = GetOverlappedResult(pipe, &ov, &ignored, TRUE) != FALSE;
    } else {
      CancelIoEx(pipe, &ov);
      WaitForSingleObject(event, INFINITE);
      DWORD ignored = 0;
      GetOverlappedResult(pipe, &ov, &ignored, TRUE);
      timed_out = true;
    }
  }
  CloseHandle(event);

  if (!connected) {
    std::lock_guard<std::mutex> lock(listener->mutex);
    if (listener->connecting == pipe) listener->connecting = nullptr;
    CloseHandle(pipe);
    if (timed_out) return -NRQ_IPC_ERR_TIMEOUT;
    return listener->closing ? -NRQ_IPC_ERR_CLOSED : -NRQ_IPC_ERR_STORAGE;
  }

  auto* conn = new (std::nothrow) Connection();
  if (conn == nullptr) {
    std::lock_guard<std::mutex> lock(listener->mutex);
    if (listener->connecting == pipe) listener->connecting = nullptr;
    DisconnectNamedPipe(pipe);
    CloseHandle(pipe);
    return -NRQ_IPC_ERR_STORAGE;
  }
  conn->pipe = pipe;
  {
    std::lock_guard<std::mutex> lock(listener->mutex);
    if (listener->connecting == pipe) listener->connecting = nullptr;
    // Pre-create the next listening instance so another client can connect
    // while this connection is being authenticated.
    if (!listener->closing) (void)create_pending_locked(listener);
  }
  *out_conn = conn;
  return 0;
}

int32_t connect_endpoint(const std::string& endpoint_name, int64_t timeout_ms,
                         void** out_conn) {
  if (out_conn == nullptr) return -NRQ_IPC_ERR_INVALID;
  *out_conn = nullptr;
  std::wstring path = L"\\\\.\\pipe\\" + win32::utf8_to_wide(endpoint_name.c_str());
  const bool infinite = timeout_ms < 0;
  Clock::time_point deadline = Clock::now();
  if (timeout_ms > 0) deadline += std::chrono::milliseconds(timeout_ms);
  for (;;) {
    HANDLE pipe = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0,
                              nullptr, OPEN_EXISTING,
                              FILE_FLAG_OVERLAPPED, nullptr);
    if (pipe != INVALID_HANDLE_VALUE && pipe != nullptr) {
      auto* conn = new (std::nothrow) Connection();
      if (conn == nullptr) {
        CloseHandle(pipe);
        return -NRQ_IPC_ERR_STORAGE;
      }
      conn->pipe = pipe;
      *out_conn = conn;
      return 0;
    }
    DWORD err = GetLastError();
    if (err == ERROR_ACCESS_DENIED) return -NRQ_IPC_ERR_AUTH;
    int64_t remain = infinite ? -1 : remaining_ms(deadline);
    if (!infinite && remain <= 0) return -NRQ_IPC_ERR_TIMEOUT;
    if (err == ERROR_PIPE_BUSY) {
      DWORD wait = infinite ? NMPWAIT_WAIT_FOREVER
                            : static_cast<DWORD>(std::min<int64_t>(remain, 2147483647LL));
      if (!WaitNamedPipeW(path.c_str(), wait)) {
        DWORD werr = GetLastError();
        if (werr == ERROR_SEM_TIMEOUT || werr == ERROR_PIPE_BUSY)
          return -NRQ_IPC_ERR_TIMEOUT;
        if (werr == ERROR_FILE_NOT_FOUND) {
          if (!infinite && remaining_ms(deadline) <= 0)
            return -NRQ_IPC_ERR_TIMEOUT;
          Sleep(5);
          continue;
        }
        return -NRQ_IPC_ERR_STORAGE;
      }
      continue;
    }
    if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PIPE_NOT_CONNECTED) {
      if (!infinite && remaining_ms(deadline) <= 0)
        return -NRQ_IPC_ERR_TIMEOUT;
      Sleep(5);
      continue;
    }
    return -NRQ_IPC_ERR_STORAGE;
  }
}

int32_t read_some(void* conn_handle, uint8_t* buffer, size_t capacity,
                  int64_t timeout_ms, size_t* out_read) {
  auto* conn = static_cast<Connection*>(conn_handle);
  if (conn == nullptr || buffer == nullptr || out_read == nullptr)
    return -NRQ_IPC_ERR_INVALID;
  ConnectionOp op(conn);
  if (!op.ok()) return op.status;
  return overlapped_transfer(op.pipe, false, buffer, capacity, timeout_ms,
                             out_read);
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
    if (got == 0) return -NRQ_IPC_ERR_CLOSED;
  }
  return 0;
}

int32_t write_all(void* conn_handle, const uint8_t* buffer, size_t length,
                  int64_t timeout_ms) {
  if (conn_handle == nullptr || (length != 0 && buffer == nullptr))
    return -NRQ_IPC_ERR_INVALID;
  if (length == 0) return 0;
  auto* conn = static_cast<Connection*>(conn_handle);
  ConnectionOp op(conn);
  if (!op.ok()) return op.status;
  const bool infinite = timeout_ms < 0;
  Clock::time_point deadline = Clock::now();
  if (timeout_ms > 0) deadline += std::chrono::milliseconds(timeout_ms);
  size_t total = 0;
  while (total < length) {
    int64_t remain = infinite ? -1 : remaining_ms(deadline);
    if (!infinite && remain <= 0) return -NRQ_IPC_ERR_TIMEOUT;
    size_t put = 0;
    int32_t rc = overlapped_transfer(
        op.pipe, true, const_cast<uint8_t*>(buffer + total), length - total,
        remain, &put);
    total += put;
    if (rc != 0) return rc;
    if (put == 0) return -NRQ_IPC_ERR_CLOSED;
  }
  return 0;
}

void close_connection(void* conn_handle) {
  auto* conn = static_cast<Connection*>(conn_handle);
  if (conn == nullptr) return;
  HANDLE pipe = INVALID_HANDLE_VALUE;
  {
    std::unique_lock<std::mutex> lock(conn->mutex);
    if (conn->closed) return;
    conn->closing = true;
    pipe = conn->pipe;
    if (pipe != INVALID_HANDLE_VALUE && pipe != nullptr)
      CancelIoEx(pipe, nullptr);
    conn->idle.wait(lock, [conn] { return conn->active == 0; });
    if (conn->closed) return;
    conn->closed = true;
    conn->pipe = INVALID_HANDLE_VALUE;
  }
  if (pipe != INVALID_HANDLE_VALUE && pipe != nullptr) {
    DisconnectNamedPipe(pipe);
    CloseHandle(pipe);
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
  listener->closing = true;
  if (listener->pending != nullptr) {
    CloseHandle(listener->pending);
    listener->pending = nullptr;
  }
  if (listener->connecting != nullptr) {
    CancelIoEx(listener->connecting, nullptr);
  }
}

void free_listener(void* listener_handle) {
  auto* listener = static_cast<Listener*>(listener_handle);
  if (listener == nullptr) return;
  close_listener(listener);
  HANDLE pending = nullptr;
  PSECURITY_DESCRIPTOR sd = nullptr;
  {
    std::unique_lock<std::mutex> lock(listener->mutex);
    listener->idle.wait(lock, [listener] { return listener->active == 0; });
    if (listener->pending != nullptr) {
      pending = listener->pending;
      listener->pending = nullptr;
    }
    if (listener->connecting != nullptr)
      CancelIoEx(listener->connecting, nullptr);
    sd = listener->sd;
    listener->sd = nullptr;
  }
  if (pending != nullptr) CloseHandle(pending);
  if (sd != nullptr) LocalFree(sd);
  delete listener;
}

int32_t peer_identity(void* conn_handle, bool server_side, PeerIdentity& out) {
  auto* conn = static_cast<Connection*>(conn_handle);
  if (conn == nullptr) return -NRQ_IPC_ERR_INVALID;
  ConnectionOp op(conn);
  if (!op.ok()) return op.status;
  DWORD pid = 0;
  BOOL ok = server_side ? GetNamedPipeClientProcessId(op.pipe, &pid)
                        : GetNamedPipeServerProcessId(op.pipe, &pid);
  if (!ok || pid == 0) return -NRQ_IPC_ERR_IDENTITY;
  if (!query_process_identity(pid, out)) return -NRQ_IPC_ERR_IDENTITY;
  return 0;
}

int32_t self_identity(PeerIdentity& out) {
  if (!query_process_identity(GetCurrentProcessId(), out))
    return -NRQ_IPC_ERR_IDENTITY;
  return 0;
}

}  // namespace nirq::ipc::transport
