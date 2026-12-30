// runtime/src/ipc_runtime.cpp
// S8 secure local IPC runtime: trust policy, authenticated handshake, explicit
// session lifecycle, sequence/replay enforcement, key rotation, session-bound
// S2 capability delegation, S5 audit integration and S7 compatible endpoints.
#include "nirqoba/runtime/ipc.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <unordered_map>
#include <vector>

#include "ipc_protocol.h"
#include "ipc_transport.h"
#include "nirqoba/runtime/audit.h"
#include "nirqoba/runtime/capability.h"
#include "nirqoba/runtime/crypto.h"
#include "nirqoba/runtime/fs_ops.h"
#include "audit_internal.h"

namespace {

using Clock = std::chrono::steady_clock;
using namespace nirq::ipc;

constexpr uint32_t kTrustMagic = 0x4e495154u;    // NIQU trust
constexpr uint32_t kServerMagic = 0x4e495153u;   // NIQS server
constexpr uint32_t kSessionMagic = 0x4e495353u;  // NISS session

std::atomic<uint64_t> g_label_counter{1};
std::atomic<uint64_t> g_deleg_label_counter{1};

uint64_t next_label() {
  return g_label_counter.fetch_add(1, std::memory_order_relaxed);
}
std::string session_label(uint64_t label) {
  return "sess-" + std::to_string(label);
}
std::string delegation_label(uint64_t label) {
  return session_label(label) + "-deleg-" +
         std::to_string(g_deleg_label_counter.fetch_add(1, std::memory_order_relaxed));
}

int32_t emit_ipc_event(const char* event, const char* outcome,
                       const char* reason, const char* operation,
                       const std::string& resource,
                       const std::string& authority, int64_t detail = 0) {
  return nirq::audit::emit_trusted(nirq::audit::Component::Runtime, event,
                                   outcome, reason, operation,
                                   resource.c_str(), authority.c_str(), nullptr,
                                   detail);
}
bool audit_blocks(int32_t emit_status) {
  return nirq::audit::delivery_required_failure(emit_status);
}

bool valid_endpoint_name(const char* name, std::string& out) {
  if (name == nullptr) return false;
  const size_t len = std::strlen(name);
  if (len < 8 || len > NRQ_IPC_MAX_ENDPOINT_NAME_BYTES) return false;
  if (std::memcmp(name, "nirqoba-", 8) != 0) return false;
  for (size_t i = 8; i < len; ++i) {
    const unsigned char c = static_cast<unsigned char>(name[i]);
    const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                    (c >= '0' && c <= '9') || c == '-' || c == '_' ||
                    c == '.';
    if (!ok) return false;
  }
  out.assign(name, len);
  return true;
}

bool valid_identity_pin(const char* text, size_t max_len) {
  if (text == nullptr) return true;  // empty pin
  const size_t len = std::strlen(text);
  if (len == 0) return true;
  if (len > max_len) return false;
  for (size_t i = 0; i < len; ++i) {
    const unsigned char c = static_cast<unsigned char>(text[i]);
    if (c < 0x21 || c > 0x7e) return false;
  }
  return true;
}

bool valid_image_hash_pin(const char* text) {
  if (text == nullptr) return true;
  const size_t len = std::strlen(text);
  if (len == 0) return true;
  if (len != 64) return false;
  for (size_t i = 0; i < len; ++i) {
    const char c = text[i];
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
  }
  return true;
}

struct TrustPolicy {
  uint32_t magic = kTrustMagic;
  uint8_t key[NRQ_IPC_CHANNEL_KEY_BYTES] = {};
  uint32_t flags = 0;
  uint64_t expected_peer_pid = 0;
  std::string expected_user_id;
  std::string expected_image_hash;
  ~TrustPolicy() {
    volatile uint8_t* p = key;
    for (size_t i = 0; i < sizeof(key); ++i) p[i] = 0;
  }
};

bool policy_matches(const TrustPolicy& trust,
                    const transport::PeerIdentity& self,
                    const transport::PeerIdentity& peer) {
  if ((trust.flags & NRQ_IPC_TRUST_SAME_USER) != 0 &&
      self.user_id != peer.user_id)
    return false;
  if (trust.expected_peer_pid != 0 &&
      peer.pid != trust.expected_peer_pid)
    return false;
  if (!trust.expected_user_id.empty() &&
      peer.user_id != trust.expected_user_id)
    return false;
  if (!trust.expected_image_hash.empty() &&
      peer.image_hash != trust.expected_image_hash)
    return false;
  return true;
}

struct ServerCore {
  uint32_t magic = kServerMagic;
  std::string endpoint;
  TrustPolicy trust;
  uint32_t max_sessions = NRQ_IPC_DEFAULT_MAX_SESSIONS;
  uint64_t timeout_ms = NRQ_IPC_DEFAULT_SESSION_TIMEOUT_MS;
  uint32_t max_payload = NRQ_IPC_DEFAULT_MAX_PAYLOAD_BYTES;
  void* listener = nullptr;
  std::mutex mutex;
  uint32_t reserved = 0;
  bool closed = false;
  ~ServerCore() {
    if (listener != nullptr) {
      transport::close_listener(listener);
      transport::free_listener(listener);
      listener = nullptr;
    }
  }
};

struct ServerHandle {
  uint32_t magic = kServerMagic;
  std::shared_ptr<ServerCore> core;
};

struct Delegation {
  void* child = nullptr;
  std::string operation;
  std::string label;
};

struct Session {
  uint32_t magic = kSessionMagic;
  uint64_t label = 0;
  std::shared_ptr<ServerCore> core;
  bool reservation_held = false;
  bool is_server = false;
  std::string endpoint;
  transport::PeerIdentity peer;
  uint64_t timeout_ms = NRQ_IPC_DEFAULT_SESSION_TIMEOUT_MS;
  uint32_t max_payload = NRQ_IPC_DEFAULT_MAX_PAYLOAD_BYTES;
  Clock::time_point expires_at{};
  uint8_t session_id[NRQ_IPC_SESSION_ID_BYTES] = {};
  void* conn = nullptr;
  void* c2s_key = nullptr;
  void* s2c_key = nullptr;
  std::atomic<uint16_t> epoch{1};
  std::atomic<uint64_t> send_seq{0};
  std::atomic<uint64_t> recv_seq{0};
  ReplayGuard recv_guard;

  std::mutex send_mutex;
  std::mutex recv_mutex;
  std::mutex state_mutex;
  std::mutex delegate_mutex;
  std::unordered_map<uint64_t, Delegation> delegations;

  bool terminated = false;
  bool closed = false;
  bool revoked = false;
  bool expired = false;
  bool peer_closed = false;
  bool failed = false;
  bool transport_closed = false;
  int32_t terminal_error = 0;
  int32_t last_error = 0;
};

TrustPolicy* trust_from_handle(const void* handle) {
  if (handle == nullptr) return nullptr;
  auto* trust = static_cast<TrustPolicy*>(const_cast<void*>(handle));
  return trust->magic == kTrustMagic ? trust : nullptr;
}
ServerHandle* server_from_handle(void* handle) {
  if (handle == nullptr) return nullptr;
  auto* server = static_cast<ServerHandle*>(handle);
  return server->magic == kServerMagic ? server : nullptr;
}
Session* session_from_handle(void* handle) {
  if (handle == nullptr) return nullptr;
  auto* session = static_cast<Session*>(handle);
  if (session->magic != kSessionMagic) return nullptr;
  return session;
}

int32_t import_hmac_key(const uint8_t raw[32], void** out_key) {
  if (out_key == nullptr) return -NRQ_IPC_ERR_INVALID;
  *out_key = nullptr;
  void* key = nullptr;
  int32_t rc = nrq_crypto_key_import(NRQ_CRYPTO_KEY_HMAC_SHA256,
                                     NRQ_CRYPTO_KEY_FLAG_NONE, -1, raw, 32,
                                     &key);
  if (rc != NRQ_CRYPTO_OK || key == nullptr) return -NRQ_IPC_ERR_CRYPTO;
  *out_key = key;
  return 0;
}
void destroy_key(void*& key) {
  if (key != nullptr) {
    (void)nrq_crypto_key_destroy(key);
    key = nullptr;
  }
}

void release_reservation(ServerCore* core, bool& reservation_held) {
  if (core == nullptr || !reservation_held) return;
  reservation_held = false;
  std::lock_guard<std::mutex> lock(core->mutex);
  if (core->reserved > 0) --core->reserved;
}

int32_t terminal_error_locked(const Session* s) {
  if (!s->terminated) return 0;
  return s->terminal_error != 0 ? s->terminal_error : -NRQ_IPC_ERR_CLOSED;
}
int32_t terminal_error(Session* s) {
  std::lock_guard<std::mutex> lock(s->state_mutex);
  return terminal_error_locked(s);
}

void release_delegations(Session* s) {
  std::unordered_map<uint64_t, Delegation> local;
  {
    std::lock_guard<std::mutex> lock(s->delegate_mutex);
    local.swap(s->delegations);
  }
  for (auto& entry : local) {
    if (entry.second.child != nullptr) {
      (void)nrq_cap_release(entry.second.child);
      entry.second.child = nullptr;
    }
  }
}

enum class TermKind { PeerClosed, LocalClose, Revoked, Expired, Failure };

void terminate_session(Session* s, TermKind kind, int32_t error,
                       const char* audit_event, const char* reason,
                       bool emit_audit, int32_t* out_audit_status = nullptr) {
  if (out_audit_status != nullptr) *out_audit_status = 0;
  void* conn = nullptr;
  void* c2s = nullptr;
  void* s2c = nullptr;
  std::shared_ptr<ServerCore> core;
  bool release_res = false;
  bool first = false;
  std::string endpoint;
  std::string label;
  {
    std::lock_guard<std::mutex> lock(s->state_mutex);
    if (!s->terminated) {
      first = true;
      s->terminated = true;
      switch (kind) {
        case TermKind::PeerClosed:
          s->peer_closed = true;
          s->closed = true;
          break;
        case TermKind::LocalClose:
          s->closed = true;
          break;
        case TermKind::Revoked:
          s->revoked = true;
          s->closed = true;
          break;
        case TermKind::Expired:
          s->expired = true;
          s->closed = true;
          break;
        case TermKind::Failure:
          s->failed = true;
          s->closed = true;
          break;
      }
      s->terminal_error = error;
      s->last_error = error;
      endpoint = s->endpoint;
      label = session_label(s->label);
      if (!s->transport_closed) {
        conn = s->conn;
        s->transport_closed = true;
      }
      c2s = s->c2s_key;
      s2c = s->s2c_key;
      s->c2s_key = nullptr;
      s->s2c_key = nullptr;
      if (s->reservation_held) {
        core = s->core;
        release_res = true;
        s->reservation_held = false;
      }
    }
  }
  if (!first) return;
  if (conn != nullptr) transport::close_connection(conn);
  destroy_key(c2s);
  destroy_key(s2c);
  release_delegations(s);
  if (release_res && core != nullptr) {
    bool held = true;
    release_reservation(core.get(), held);
  }
  if (emit_audit && audit_event != nullptr) {
    int32_t status = emit_ipc_event(audit_event,
                                    kind == TermKind::Revoked ? "success" : "failure",
                                    reason, "ipc.session",
                                    endpoint, label);
    if (out_audit_status != nullptr) *out_audit_status = status;
  }
}

void expire_if_due(Session* s) {
  bool due = false;
  {
    std::lock_guard<std::mutex> lock(s->state_mutex);
    if (!s->terminated && s->timeout_ms > 0 &&
        Clock::now() >= s->expires_at)
      due = true;
  }
  if (due) {
    terminate_session(s, TermKind::Expired, -NRQ_IPC_ERR_EXPIRED,
                      "runtime.ipc_session_expired", "session_timeout", true);
  }
}

// Computes the effective I/O timeout bounded by session expiry. Returns 0 and
// fills out_timeout (>= 0, finite) or a negative terminal error.
int32_t bounded_timeout(Session* s, int64_t requested, int64_t& out_timeout) {
  bool due = false;
  int64_t exp_ms = 0;
  {
    std::lock_guard<std::mutex> lock(s->state_mutex);
    if (s->terminated) return terminal_error_locked(s);
    auto now = Clock::now();
    if (now >= s->expires_at) {
      due = true;
    } else {
      exp_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                   s->expires_at - now)
                   .count();
      if (exp_ms <= 0) due = true;
    }
  }
  if (due) {
    terminate_session(s, TermKind::Expired, -NRQ_IPC_ERR_EXPIRED,
                      "runtime.ipc_session_expired", "session_timeout", true);
    return -NRQ_IPC_ERR_EXPIRED;
  }
  if (requested < 0) {
    out_timeout = exp_ms;
  } else if (requested == 0) {
    out_timeout = 0;
  } else {
    out_timeout = std::min(requested, exp_ms);
  }
  if (out_timeout < 0) out_timeout = 0;
  return 0;
}

int64_t remaining_deadline_ms(Clock::time_point deadline) {
  auto now = Clock::now();
  if (now >= deadline) return 0;
  int64_t ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                   deadline - now)
                   .count();
  if (ms <= 0) return 1;
  if (ms > 2147483647LL) return 2147483647LL;
  return ms;
}

int32_t session_hmac(Session* s, bool sending, const uint8_t* data,
                     size_t len, uint8_t out[32]) {
  void* key = nullptr;
  {
    std::lock_guard<std::mutex> lock(s->state_mutex);
    key = sending ? (s->is_server ? s->s2c_key : s->c2s_key)
                  : (s->is_server ? s->c2s_key : s->s2c_key);
  }
  if (key == nullptr) {
    int32_t te = terminal_error(s);
    return te != 0 ? te : -NRQ_IPC_ERR_INTEGRITY;
  }
  int32_t rc = nrq_crypto_key_hmac_sha256(key, data, len, out);
  if (rc != NRQ_CRYPTO_OK) {
    int32_t te = terminal_error(s);
    return te != 0 ? te : -NRQ_IPC_ERR_INTEGRITY;
  }
  return 0;
}

}  // namespace
