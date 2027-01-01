// runtime/src/ipc_transport.h
// Internal local transport contract for S8 IPC. Windows uses local named pipes;
// the Linux source mirror uses Unix-domain sockets. Implementations own all
// platform handles and map failures to negative NRQ_IPC_ERR_* values.
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>

#include "nirqoba/runtime/ipc.h"

namespace nirq::ipc::transport {

// White-box clock helper for timeout handling. Positive millisecond timeouts
// are added to a monotonic clock; values beyond the representable clock range
// saturate at time_point::max() instead of overflowing into the past.
inline std::chrono::steady_clock::time_point deadline_after_ms(
    int64_t timeout_ms) {
  using Clock = std::chrono::steady_clock;
  const Clock::time_point current = Clock::now();
  if (timeout_ms <= 0) return current;
  const auto remaining =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          Clock::time_point::max() - current);
  if (timeout_ms > remaining.count()) return Clock::time_point::max();
  return current + std::chrono::milliseconds(timeout_ms);
}

struct PeerIdentity {
  uint64_t pid = 0;
  std::string user_id;
  std::string image_hash;
};

// Creates a local-only listening endpoint with access restricted to the
// current user (and SYSTEM on Windows).
int32_t listen_endpoint(const std::string& endpoint_name, uint32_t max_instances,
                        void** out_listener);

// Accepts one connection. timeout_ms < 0 waits forever, 0 polls, > 0 bounds
// the wait. On timeout returns -NRQ_IPC_ERR_TIMEOUT and leaves the listener
// usable.
int32_t accept_connection(void* listener, int64_t timeout_ms, void** out_conn);

// Connects to a local endpoint. timeout_ms has the same convention as accept.
int32_t connect_endpoint(const std::string& endpoint_name, int64_t timeout_ms,
                         void** out_conn);

// Reads exactly `length` bytes. Returns 0, -NRQ_IPC_ERR_TIMEOUT (with
// *out_read holding bytes already read), -NRQ_IPC_ERR_CLOSED on peer closure,
// or -NRQ_IPC_ERR_STORAGE.
int32_t read_exact(void* conn, uint8_t* buffer, size_t length,
                   int64_t timeout_ms, size_t* out_read);

// Writes exactly `length` bytes. A partial write followed by timeout or error
// returns -NRQ_IPC_ERR_TIMEOUT or -NRQ_IPC_ERR_CLOSED; the caller must treat
// the stream as failed. timeout_ms convention is the same as accept.
int32_t write_all(void* conn, const uint8_t* buffer, size_t length,
                  int64_t timeout_ms);

int32_t read_some(void* conn, uint8_t* buffer, size_t capacity,
                  int64_t timeout_ms, size_t* out_read);

// Closes/shuts down the OS handle without freeing the connection wrapper so a
// concurrent blocked operation fails cleanly; free_connection releases memory.
void close_connection(void* conn);
void free_connection(void* conn);
void close_listener(void* listener);
void free_listener(void* listener);

// Queries OS-verified peer credentials for a connected handle. `server_side`
// selects client vs server process lookup. Returns -NRQ_IPC_ERR_IDENTITY when
// the platform cannot provide the requested identity; the caller must fail
// closed in that case.
int32_t peer_identity(void* conn, bool server_side, PeerIdentity& out);
int32_t self_identity(PeerIdentity& out);

}  // namespace nirq::ipc::transport
