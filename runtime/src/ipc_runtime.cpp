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

bool all_zero_bytes(const uint8_t* data, size_t length) {
  uint8_t diff = 0;
  for (size_t i = 0; i < length; ++i) diff |= data[i];
  return diff == 0;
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
  // Keep the session state lock held across key use so key rotation or session
  // teardown cannot destroy the key between selection and HMAC computation.
  std::lock_guard<std::mutex> lock(s->state_mutex);
  void* key = sending ? (s->is_server ? s->s2c_key : s->c2s_key)
                      : (s->is_server ? s->c2s_key : s->s2c_key);
  if (key == nullptr) {
    int32_t te = terminal_error_locked(s);
    return te != 0 ? te : -NRQ_IPC_ERR_INTEGRITY;
  }
  int32_t rc = nrq_crypto_key_hmac_sha256(key, data, len, out);
  if (rc != NRQ_CRYPTO_OK) {
    int32_t te = terminal_error_locked(s);
    return te != 0 ? te : -NRQ_IPC_ERR_INTEGRITY;
  }
  return 0;
}

// ---------------------------------------------------------------------------
// Handshake
// ---------------------------------------------------------------------------

struct HandshakeResult {
  uint8_t session_id[NRQ_IPC_SESSION_ID_BYTES] = {};
  void* c2s_key = nullptr;
  void* s2c_key = nullptr;
  uint64_t timeout_ms = 0;
  uint32_t max_payload = 0;
};

const char* hs_reason(int32_t rc) {
  switch (rc) {
    case -NRQ_IPC_ERR_TIMEOUT:
      return "handshake_timeout";
    case -NRQ_IPC_ERR_AUTH:
      return "authentication_failed";
    case -NRQ_IPC_ERR_UNSUPPORTED:
      return "unsupported_protocol";
    case -NRQ_IPC_ERR_OVERSIZED:
      return "oversized_handshake";
    case -NRQ_IPC_ERR_PROTOCOL:
      return "malformed_handshake";
    case -NRQ_IPC_ERR_STORAGE:
      return "transport_error";
    case -NRQ_IPC_ERR_CRYPTO:
      return "crypto_error";
    default:
      return "handshake_failed";
  }
}

int32_t hs_fail(const TrustPolicy& trust, const std::string& endpoint,
                uint64_t label, const char* reason, int32_t status) {
  (void)trust;
  int32_t emit = emit_ipc_event("runtime.ipc_auth_failed", "denied", reason,
                                "ipc.authenticate", endpoint,
                                session_label(label));
  if (audit_blocks(emit)) return -NRQ_IPC_ERR_AUDIT;
  return status;
}

int32_t send_hs_frame(void* conn, const uint8_t key[32], FrameType type,
                      const std::vector<uint8_t>& payload,
                      Clock::time_point deadline) {
  int64_t timeout = remaining_deadline_ms(deadline);
  if (timeout <= 0) return -NRQ_IPC_ERR_TIMEOUT;
  FrameHeader header;
  header.version = kProtocolVersion;
  header.type = type;
  header.flags = 0;
  header.epoch = 0;
  header.sequence = 0;
  std::memset(header.session_id, 0, sizeof(header.session_id));
  header.reserved = 0;
  std::vector<uint8_t> wire;
  int32_t rc = build_frame_wire(header, payload.data(), payload.size(),
                                kMaxHandshakePayloadBytes, wire);
  if (rc != 0) return rc;
  uint8_t mac[kMacBytes];
  rc = handshake_frame_mac(key, wire.data(), wire.size(), mac);
  if (rc != 0) return rc;
  wire.insert(wire.end(), mac, mac + kMacBytes);
  return transport::write_all(conn, wire.data(), wire.size(), timeout);
}

int32_t recv_hs_frame(void* conn, const uint8_t key[32],
                      FrameType expected_type,
                      Clock::time_point deadline,
                      std::vector<uint8_t>& out_payload) {
  out_payload.clear();
  uint8_t header_bytes[kHeaderBytes];
  int64_t timeout = remaining_deadline_ms(deadline);
  if (timeout <= 0) return -NRQ_IPC_ERR_TIMEOUT;
  size_t got = 0;
  int32_t rc = transport::read_exact(conn, header_bytes, kHeaderBytes,
                                     timeout, &got);
  if (rc != 0) {
    if (rc == -NRQ_IPC_ERR_TIMEOUT) {
      if (got > 0) return -NRQ_IPC_ERR_PROTOCOL;
      return -NRQ_IPC_ERR_TIMEOUT;
    }
    if (rc == -NRQ_IPC_ERR_CLOSED) return -NRQ_IPC_ERR_AUTH;
    return rc == -NRQ_IPC_ERR_STORAGE ? -NRQ_IPC_ERR_STORAGE
                                      : -NRQ_IPC_ERR_PROTOCOL;
  }
  FrameHeader header;
  DecodeStatus status = decode_header(header_bytes, header);
  if (status != DecodeStatus::Ok) {
    if (status == DecodeStatus::UnsupportedVersion)
      return -NRQ_IPC_ERR_UNSUPPORTED;
    if (status == DecodeStatus::Oversized) return -NRQ_IPC_ERR_OVERSIZED;
    return -NRQ_IPC_ERR_PROTOCOL;
  }
  if (header.type != expected_type) return -NRQ_IPC_ERR_PROTOCOL;
  if (header.epoch != 0 || header.sequence != 0 ||
      !zero_session_id(header.session_id) || header.flags != 0 ||
      header.reserved != 0)
    return -NRQ_IPC_ERR_PROTOCOL;
  if (header.payload_len > kMaxHandshakePayloadBytes)
    return -NRQ_IPC_ERR_OVERSIZED;
  std::vector<uint8_t> wire;
  try {
    wire.resize(kHeaderBytes + header.payload_len + kMacBytes);
  } catch (...) {
    return -NRQ_IPC_ERR_STORAGE;
  }
  std::memcpy(wire.data(), header_bytes, kHeaderBytes);
  timeout = remaining_deadline_ms(deadline);
  if (timeout <= 0) return -NRQ_IPC_ERR_TIMEOUT;
  rc = transport::read_exact(conn, wire.data() + kHeaderBytes,
                             header.payload_len + kMacBytes, timeout, &got);
  if (rc != 0) {
    if (rc == -NRQ_IPC_ERR_TIMEOUT) return -NRQ_IPC_ERR_TIMEOUT;
    if (rc == -NRQ_IPC_ERR_CLOSED) return -NRQ_IPC_ERR_AUTH;
    return rc;
  }
  uint8_t expected_mac[kMacBytes];
  rc = handshake_frame_mac(key, wire.data(),
                           kHeaderBytes + header.payload_len, expected_mac);
  if (rc != 0) return rc;
  if (!constant_time_equal(expected_mac,
                           wire.data() + kHeaderBytes + header.payload_len,
                           kMacBytes))
    return -NRQ_IPC_ERR_AUTH;
  out_payload.assign(wire.begin() + kHeaderBytes,
                     wire.begin() + kHeaderBytes + header.payload_len);
  return 0;
}

int32_t perform_handshake(void* conn, bool is_server, const TrustPolicy& trust,
                          const std::string& endpoint,
                          uint64_t server_timeout_ms,
                          uint32_t server_max_payload,
                          const transport::PeerIdentity& peer,
                          const transport::PeerIdentity& self,
                          uint64_t label, int64_t budget_ms,
                          HandshakeResult& out) {
  uint64_t budget = budget_ms < 0 ? NRQ_IPC_HANDSHAKE_TIMEOUT_MS
                                  : static_cast<uint64_t>(budget_ms);
  if (budget > NRQ_IPC_HANDSHAKE_TIMEOUT_MS)
    budget = NRQ_IPC_HANDSHAKE_TIMEOUT_MS;
  if (budget == 0)
    return hs_fail(trust, endpoint, label, "handshake_timeout",
                   -NRQ_IPC_ERR_TIMEOUT);
  Clock::time_point deadline = Clock::now() + std::chrono::milliseconds(budget);

  HandshakeData hs;
  hs.endpoint = endpoint;
  if (is_server) {
    hs.client = peer;
    hs.server = self;
    hs.timeout_ms = server_timeout_ms;
    hs.max_payload = server_max_payload;
  } else {
    hs.client = self;
    hs.server = peer;
  }
  struct SecretGuard {
    HandshakeData* hs;
    ~SecretGuard() {
      secure_zero(hs->c2s_key, sizeof(hs->c2s_key));
      secure_zero(hs->s2c_key, sizeof(hs->s2c_key));
      secure_zero(hs->server_proof, sizeof(hs->server_proof));
      secure_zero(hs->client_proof, sizeof(hs->client_proof));
    }
  } guard{&hs};

  int32_t rc = 0;
  if (is_server) {
    std::vector<uint8_t> payload;
    rc = recv_hs_frame(conn, trust.key, FrameType::Hello, deadline, payload);
    if (rc != 0)
      return hs_fail(trust, endpoint, label, hs_reason(rc), rc);
    uint8_t client_nonce[NRQ_IPC_NONCE_BYTES];
    std::string hello_endpoint;
    transport::PeerIdentity claimed;
    rc = decode_hello_payload(payload.data(), payload.size(), hello_endpoint,
                              client_nonce, claimed);
    if (rc != 0)
      return hs_fail(trust, endpoint, label, "malformed_handshake", rc);
    if (hello_endpoint != endpoint)
      return hs_fail(trust, endpoint, label, "endpoint_mismatch",
                     -NRQ_IPC_ERR_AUTH);
    if (claimed.pid != peer.pid || claimed.user_id != peer.user_id ||
        claimed.image_hash != peer.image_hash)
      return hs_fail(trust, endpoint, label, "identity_mismatch",
                     -NRQ_IPC_ERR_AUTH);
    std::memcpy(hs.client_nonce, client_nonce, NRQ_IPC_NONCE_BYTES);
    if (nrq_crypto_random_bytes(hs.server_nonce, NRQ_IPC_NONCE_BYTES) !=
        NRQ_CRYPTO_OK)
      return hs_fail(trust, endpoint, label, "crypto_entropy_failure",
                     -NRQ_IPC_ERR_CRYPTO);
    rc = compute_server_proof(trust.key, hs, hs.server_proof);
    if (rc != 0)
      return hs_fail(trust, endpoint, label, "crypto_error", rc);
    std::vector<uint8_t> challenge;
    rc = encode_challenge_payload(hs, challenge);
    if (rc != 0)
      return hs_fail(trust, endpoint, label, "challenge_encode_failed", rc);
    rc = send_hs_frame(conn, trust.key, FrameType::Challenge, challenge,
                       deadline);
    if (rc != 0)
      return hs_fail(trust, endpoint, label, hs_reason(rc), rc);

    payload.clear();
    rc = recv_hs_frame(conn, trust.key, FrameType::ClientAuth, deadline,
                       payload);
    if (rc != 0)
      return hs_fail(trust, endpoint, label, hs_reason(rc), rc);
    uint8_t received_proof[kMacBytes];
    rc = decode_client_auth_payload(payload.data(), payload.size(),
                                    received_proof);
    if (rc != 0)
      return hs_fail(trust, endpoint, label, "malformed_handshake", rc);
    uint8_t expected_proof[kMacBytes];
    rc = compute_client_proof(trust.key, hs, expected_proof);
    if (rc != 0)
      return hs_fail(trust, endpoint, label, "crypto_error", rc);
    if (!constant_time_equal(expected_proof, received_proof, kMacBytes))
      return hs_fail(trust, endpoint, label, "client_proof_invalid",
                     -NRQ_IPC_ERR_AUTH);
    rc = derive_session_material(trust.key, hs);
    if (rc != 0)
      return hs_fail(trust, endpoint, label, "crypto_error", rc);
    void* c2s = nullptr;
    void* s2c = nullptr;
    rc = import_hmac_key(hs.c2s_key, &c2s);
    if (rc == 0) rc = import_hmac_key(hs.s2c_key, &s2c);
    if (rc != 0) {
      destroy_key(c2s);
      destroy_key(s2c);
      return hs_fail(trust, endpoint, label, "key_import_failed", rc);
    }
    std::vector<uint8_t> ready;
    rc = encode_ready_payload(hs.session_id, hs.timeout_ms, hs.max_payload,
                              ready);
    if (rc == 0)
      rc = send_hs_frame(conn, trust.key, FrameType::Ready, ready, deadline);
    if (rc != 0) {
      destroy_key(c2s);
      destroy_key(s2c);
      return hs_fail(trust, endpoint, label, "ready_send_failed", rc);
    }
    int32_t emit = emit_ipc_event("runtime.ipc_auth_success", "success",
                                  "mutual_handshake", "ipc.authenticate",
                                  endpoint, session_label(label));
    if (audit_blocks(emit)) {
      destroy_key(c2s);
      destroy_key(s2c);
      return -NRQ_IPC_ERR_AUDIT;
    }
    std::memcpy(out.session_id, hs.session_id, NRQ_IPC_SESSION_ID_BYTES);
    out.c2s_key = c2s;
    out.s2c_key = s2c;
    out.timeout_ms = hs.timeout_ms;
    out.max_payload = hs.max_payload;
    return 0;
  }

  // Client side.
  if (nrq_crypto_random_bytes(hs.client_nonce, NRQ_IPC_NONCE_BYTES) !=
      NRQ_CRYPTO_OK)
    return hs_fail(trust, endpoint, label, "crypto_entropy_failure",
                   -NRQ_IPC_ERR_CRYPTO);
  std::vector<uint8_t> hello;
  rc = encode_hello_payload(hs, hello);
  if (rc != 0)
    return hs_fail(trust, endpoint, label, "hello_encode_failed", rc);
  rc = send_hs_frame(conn, trust.key, FrameType::Hello, hello, deadline);
  if (rc != 0)
    return hs_fail(trust, endpoint, label, hs_reason(rc), rc);

  std::vector<uint8_t> challenge_payload;
  rc = recv_hs_frame(conn, trust.key, FrameType::Challenge, deadline,
                     challenge_payload);
  if (rc != 0)
    return hs_fail(trust, endpoint, label, hs_reason(rc), rc);
  uint8_t server_nonce[NRQ_IPC_NONCE_BYTES];
  transport::PeerIdentity claimed;
  uint64_t timeout_ms = 0;
  uint32_t max_payload = 0;
  uint8_t server_proof[kMacBytes];
  rc = decode_challenge_payload(challenge_payload.data(),
                                challenge_payload.size(), server_nonce,
                                claimed, timeout_ms, max_payload,
                                server_proof);
  if (rc != 0)
    return hs_fail(trust, endpoint, label, "malformed_handshake", rc);
  if (claimed.pid != peer.pid || claimed.user_id != peer.user_id ||
      claimed.image_hash != peer.image_hash)
    return hs_fail(trust, endpoint, label, "identity_mismatch",
                   -NRQ_IPC_ERR_AUTH);
  if (claimed.pid != hs.server.pid || claimed.user_id != hs.server.user_id ||
      claimed.image_hash != hs.server.image_hash)
    return hs_fail(trust, endpoint, label, "identity_mismatch",
                   -NRQ_IPC_ERR_AUTH);
  std::memcpy(hs.server_nonce, server_nonce, NRQ_IPC_NONCE_BYTES);
  hs.timeout_ms = timeout_ms;
  hs.max_payload = max_payload;
  std::memcpy(hs.server_proof, server_proof, kMacBytes);
  uint8_t expected_server_proof[kMacBytes];
  rc = compute_server_proof(trust.key, hs, expected_server_proof);
  if (rc != 0)
    return hs_fail(trust, endpoint, label, "crypto_error", rc);
  if (!constant_time_equal(expected_server_proof, server_proof, kMacBytes))
    return hs_fail(trust, endpoint, label, "server_proof_invalid",
                   -NRQ_IPC_ERR_AUTH);
  rc = compute_client_proof(trust.key, hs, hs.client_proof);
  if (rc != 0)
    return hs_fail(trust, endpoint, label, "crypto_error", rc);
  rc = derive_session_material(trust.key, hs);
  if (rc != 0)
    return hs_fail(trust, endpoint, label, "crypto_error", rc);
  std::vector<uint8_t> auth_payload;
  rc = encode_client_auth_payload(hs.client_proof, auth_payload);
  if (rc == 0)
    rc = send_hs_frame(conn, trust.key, FrameType::ClientAuth, auth_payload,
                       deadline);
  if (rc != 0)
    return hs_fail(trust, endpoint, label, "client_auth_send_failed", rc);

  std::vector<uint8_t> ready_payload;
  rc = recv_hs_frame(conn, trust.key, FrameType::Ready, deadline,
                     ready_payload);
  if (rc != 0)
    return hs_fail(trust, endpoint, label, hs_reason(rc), rc);
  uint8_t ready_session_id[NRQ_IPC_SESSION_ID_BYTES];
  uint64_t ready_timeout = 0;
  uint32_t ready_max_payload = 0;
  rc = decode_ready_payload(ready_payload.data(), ready_payload.size(),
                            ready_session_id, ready_timeout,
                            ready_max_payload);
  if (rc != 0)
    return hs_fail(trust, endpoint, label, "malformed_handshake", rc);
  if (!constant_time_equal(ready_session_id, hs.session_id,
                           NRQ_IPC_SESSION_ID_BYTES) ||
      ready_timeout != timeout_ms || ready_max_payload != max_payload)
    return hs_fail(trust, endpoint, label, "ready_mismatch",
                   -NRQ_IPC_ERR_AUTH);

  void* c2s = nullptr;
  void* s2c = nullptr;
  rc = import_hmac_key(hs.c2s_key, &c2s);
  if (rc == 0) rc = import_hmac_key(hs.s2c_key, &s2c);
  if (rc != 0) {
    destroy_key(c2s);
    destroy_key(s2c);
    return hs_fail(trust, endpoint, label, "key_import_failed", rc);
  }
  int32_t emit = emit_ipc_event("runtime.ipc_auth_success", "success",
                                "mutual_handshake", "ipc.authenticate",
                                endpoint, session_label(label));
  if (audit_blocks(emit)) {
    destroy_key(c2s);
    destroy_key(s2c);
    return -NRQ_IPC_ERR_AUDIT;
  }
  std::memcpy(out.session_id, hs.session_id, NRQ_IPC_SESSION_ID_BYTES);
  out.c2s_key = c2s;
  out.s2c_key = s2c;
  out.timeout_ms = hs.timeout_ms;
  out.max_payload = hs.max_payload;
  return 0;
}

Session* create_session(void* conn, bool is_server,
                        std::shared_ptr<ServerCore> core, bool reservation,
                        const std::string& endpoint,
                        const transport::PeerIdentity& peer, uint64_t label,
                        const HandshakeResult& hr) {
  auto* s = new (std::nothrow) Session();
  if (s == nullptr) return nullptr;
  s->conn = conn;
  s->is_server = is_server;
  s->core = std::move(core);
  s->reservation_held = reservation;
  s->endpoint = endpoint;
  s->peer = peer;
  s->label = label;
  s->timeout_ms = hr.timeout_ms;
  s->max_payload = hr.max_payload;
  s->expires_at = Clock::now() + std::chrono::milliseconds(hr.timeout_ms);
  std::memcpy(s->session_id, hr.session_id, NRQ_IPC_SESSION_ID_BYTES);
  s->c2s_key = hr.c2s_key;
  s->s2c_key = hr.s2c_key;
  s->recv_guard.expected_sequence = 1;
  s->recv_guard.expected_epoch = 1;
  s->epoch.store(1);
  return s;
}

void discard_session_creation(Session* s) {
  if (s == nullptr) return;
  if (s->conn != nullptr) {
    transport::close_connection(s->conn);
    transport::free_connection(s->conn);
    s->conn = nullptr;
  }
  destroy_key(s->c2s_key);
  destroy_key(s->s2c_key);
  if (s->core != nullptr && s->reservation_held) {
    bool held = true;
    release_reservation(s->core.get(), held);
  }
  s->magic = 0;
  delete s;
}

int32_t session_established_audit(Session* s) {
  int32_t emit = emit_ipc_event("runtime.ipc_session_established", "success",
                                "authenticated", "ipc.session",
                                s->endpoint, session_label(s->label));
  if (audit_blocks(emit)) return -NRQ_IPC_ERR_AUDIT;
  return 0;
}

void fail_rejected_frame(Session* s, const char* reason, int32_t error,
                         const char* event_name) {
  if (event_name != nullptr) {
    (void)emit_ipc_event(event_name, "denied", reason, "ipc.receive",
                         s->endpoint, session_label(s->label));
  }
  terminate_session(s, TermKind::Failure, error, "runtime.ipc_session_closed",
                    reason, true);
}

// Reads one full authenticated frame and enforces structural checks, MAC,
// epoch and strict sequence ordering. Caller holds s->recv_mutex.
int32_t read_verified_frame_locked(Session* s, int64_t timeout_ms, Frame& out) {
  int64_t eff = 0;
  int32_t rc = bounded_timeout(s, timeout_ms, eff);
  if (rc != 0) return rc;
  void* conn = s->conn;
  if (conn == nullptr) {
    int32_t te = terminal_error(s);
    return te != 0 ? te : -NRQ_IPC_ERR_CLOSED;
  }
  Clock::time_point deadline =
      Clock::now() + std::chrono::milliseconds(eff);
  uint8_t header_bytes[kHeaderBytes];
  size_t got = 0;
  int64_t wait_ms = eff == 0 ? 0 : remaining_deadline_ms(deadline);
  rc = transport::read_exact(conn, header_bytes, kHeaderBytes, wait_ms, &got);
  if (rc != 0) {
    if (rc == -NRQ_IPC_ERR_TIMEOUT) {
      if (got == 0) return -NRQ_IPC_ERR_TIMEOUT;
      fail_rejected_frame(s, "partial_header_timeout", -NRQ_IPC_ERR_TIMEOUT,
                          "runtime.ipc_message_rejected");
      return -NRQ_IPC_ERR_TIMEOUT;
    }
    if (rc == -NRQ_IPC_ERR_CLOSED) {
      if (got == 0) {
        terminate_session(s, TermKind::PeerClosed, -NRQ_IPC_ERR_CLOSED,
                          "runtime.ipc_session_closed", "peer_disconnected",
                          true);
      } else {
        fail_rejected_frame(s, "truncated_header", -NRQ_IPC_ERR_CLOSED,
                            "runtime.ipc_message_rejected");
      }
      return -NRQ_IPC_ERR_CLOSED;
    }
    terminate_session(s, TermKind::Failure, -NRQ_IPC_ERR_STORAGE,
                      "runtime.ipc_session_closed", "transport_error", true);
    return -NRQ_IPC_ERR_STORAGE;
  }
  FrameHeader header;
  DecodeStatus status = decode_header(header_bytes, header);
  if (status != DecodeStatus::Ok) {
    int32_t mapped = -NRQ_IPC_ERR_PROTOCOL;
    const char* reason = "malformed_header";
    if (status == DecodeStatus::UnsupportedVersion) {
      mapped = -NRQ_IPC_ERR_UNSUPPORTED;
      reason = "unsupported_version";
    } else if (status == DecodeStatus::Oversized) {
      mapped = -NRQ_IPC_ERR_OVERSIZED;
      reason = "oversized_header";
    } else if (status == DecodeStatus::InvalidType) {
      reason = "unknown_frame_type";
    } else if (status == DecodeStatus::InvalidFlags) {
      reason = "invalid_flags";
    }
    fail_rejected_frame(s, reason, mapped, "runtime.ipc_message_rejected");
    return mapped;
  }
  const uint16_t type_value = static_cast<uint16_t>(header.type);
  if (type_value < static_cast<uint16_t>(FrameType::Data)) {
    fail_rejected_frame(s, "handshake_frame_after_auth",
                        -NRQ_IPC_ERR_PROTOCOL,
                        "runtime.ipc_message_rejected");
    return -NRQ_IPC_ERR_PROTOCOL;
  }
  if (header.payload_len > s->max_payload) {
    fail_rejected_frame(s, "payload_limit_exceeded",
                        -NRQ_IPC_ERR_OVERSIZED,
                        "runtime.ipc_message_rejected");
    return -NRQ_IPC_ERR_OVERSIZED;
  }
  if (!constant_time_equal(header.session_id, s->session_id,
                           NRQ_IPC_SESSION_ID_BYTES)) {
    fail_rejected_frame(s, "session_mismatch", -NRQ_IPC_ERR_PROTOCOL,
                        "runtime.ipc_message_rejected");
    return -NRQ_IPC_ERR_PROTOCOL;
  }
  std::vector<uint8_t> wire;
  try {
    wire.resize(kHeaderBytes + header.payload_len + kMacBytes);
  } catch (...) {
    fail_rejected_frame(s, "allocation_failed", -NRQ_IPC_ERR_STORAGE,
                        "runtime.ipc_message_rejected");
    return -NRQ_IPC_ERR_STORAGE;
  }
  std::memcpy(wire.data(), header_bytes, kHeaderBytes);
  wait_ms = eff == 0 ? 0 : remaining_deadline_ms(deadline);
  got = 0;
  rc = transport::read_exact(conn, wire.data() + kHeaderBytes,
                             header.payload_len + kMacBytes, wait_ms, &got);
  if (rc != 0) {
    if (rc == -NRQ_IPC_ERR_TIMEOUT) {
      fail_rejected_frame(s, "partial_payload_timeout",
                          -NRQ_IPC_ERR_TIMEOUT,
                          "runtime.ipc_message_rejected");
      return -NRQ_IPC_ERR_TIMEOUT;
    }
    if (rc == -NRQ_IPC_ERR_CLOSED) {
      fail_rejected_frame(s, "truncated_frame", -NRQ_IPC_ERR_CLOSED,
                          "runtime.ipc_message_rejected");
      return -NRQ_IPC_ERR_CLOSED;
    }
    terminate_session(s, TermKind::Failure, -NRQ_IPC_ERR_STORAGE,
                      "runtime.ipc_session_closed", "transport_error", true);
    return -NRQ_IPC_ERR_STORAGE;
  }
  uint8_t expected_mac[kMacBytes];
  rc = session_hmac(s, false, wire.data(),
                    kHeaderBytes + header.payload_len, expected_mac);
  if (rc != 0) {
    int32_t te = terminal_error(s);
    if (te != 0) return te;
    fail_rejected_frame(s, "frame_mac", -NRQ_IPC_ERR_INTEGRITY,
                        "runtime.ipc_integrity_failure");
    return -NRQ_IPC_ERR_INTEGRITY;
  }
  if (!constant_time_equal(expected_mac,
                           wire.data() + kHeaderBytes + header.payload_len,
                           kMacBytes)) {
    fail_rejected_frame(s, "frame_mac", -NRQ_IPC_ERR_INTEGRITY,
                        "runtime.ipc_integrity_failure");
    return -NRQ_IPC_ERR_INTEGRITY;
  }
  rc = s->recv_guard.check(header.sequence, header.epoch);
  if (rc != 0) {
    if (rc == -NRQ_IPC_ERR_REPLAY) {
      const char* reason = header.epoch < s->recv_guard.expected_epoch
                               ? "stale_key_epoch"
                               : "duplicate_or_old_sequence";
      (void)emit_ipc_event("runtime.ipc_replay_rejected", "denied", reason,
                           "ipc.receive", s->endpoint,
                           session_label(s->label),
                           static_cast<int64_t>(header.sequence));
      terminate_session(s, TermKind::Failure, -NRQ_IPC_ERR_REPLAY,
                        "runtime.ipc_session_closed", reason, true);
      return -NRQ_IPC_ERR_REPLAY;
    }
    if (rc == -NRQ_IPC_ERR_ORDER) {
      fail_rejected_frame(s, "out_of_order_sequence", -NRQ_IPC_ERR_ORDER,
                          "runtime.ipc_message_rejected");
      return -NRQ_IPC_ERR_ORDER;
    }
    if (rc == -NRQ_IPC_ERR_LIMIT) {
      fail_rejected_frame(s, "sequence_exhausted", -NRQ_IPC_ERR_LIMIT,
                          "runtime.ipc_message_rejected");
      return -NRQ_IPC_ERR_LIMIT;
    }
    fail_rejected_frame(s, "unexpected_key_epoch", -NRQ_IPC_ERR_PROTOCOL,
                        "runtime.ipc_message_rejected");
    return -NRQ_IPC_ERR_PROTOCOL;
  }
  s->recv_guard.advance();
  s->recv_seq.store(header.sequence, std::memory_order_relaxed);
  out.header = header;
  out.payload.assign(wire.begin() + kHeaderBytes,
                     wire.begin() + kHeaderBytes + header.payload_len);
  std::memcpy(out.mac, wire.data() + kHeaderBytes + header.payload_len,
              kMacBytes);
  out.wire = std::move(wire);
  return 0;
}

// Sends one frame. Caller holds s->send_mutex and passes an effective timeout.
int32_t send_frame_locked(Session* s, FrameType type, const uint8_t* payload,
                          size_t payload_len, int64_t timeout_ms,
                          bool fail_on_error = true) {
  if (s->terminated) return terminal_error(s);
  uint64_t seq = s->send_seq.load(std::memory_order_relaxed) + 1;
  if (seq == 0) return -NRQ_IPC_ERR_LIMIT;
  uint16_t epoch = s->epoch.load(std::memory_order_relaxed);
  FrameHeader header;
  header.version = kProtocolVersion;
  header.type = type;
  header.flags = 0;
  header.epoch = epoch;
  header.sequence = seq;
  std::memcpy(header.session_id, s->session_id, NRQ_IPC_SESSION_ID_BYTES);
  header.reserved = 0;
  std::vector<uint8_t> wire;
  int32_t rc = build_frame_wire(header, payload, payload_len,
                                s->max_payload, wire);
  if (rc != 0) {
    if (fail_on_error)
      fail_rejected_frame(s, "frame_encode_failed", rc, nullptr);
    return rc;
  }
  uint8_t mac[kMacBytes];
  rc = session_hmac(s, true, wire.data(), wire.size(), mac);
  if (rc != 0) {
    if (fail_on_error)
      fail_rejected_frame(s, "frame_mac_failed", rc, nullptr);
    return rc;
  }
  wire.insert(wire.end(), mac, mac + kMacBytes);
  void* conn = s->conn;
  if (conn == nullptr) {
    int32_t te = terminal_error(s);
    return te != 0 ? te : -NRQ_IPC_ERR_CLOSED;
  }
  rc = transport::write_all(conn, wire.data(), wire.size(), timeout_ms);
  if (rc != 0) {
    if (fail_on_error) {
      const char* reason = rc == -NRQ_IPC_ERR_TIMEOUT ? "write_timeout"
                                                      : "write_failed";
      terminate_session(s, TermKind::Failure, rc,
                        "runtime.ipc_session_closed", reason, true);
    }
    return rc;
  }
  s->send_seq.store(seq, std::memory_order_relaxed);
  return 0;
}

int32_t send_close_frame(Session* s) {
  int64_t eff = 0;
  int32_t rc = bounded_timeout(s, 1000, eff);
  if (rc != 0) return rc;
  std::lock_guard<std::mutex> lock(s->send_mutex);
  if (s->terminated) return 0;
  return send_frame_locked(s, FrameType::Close, nullptr, 0, eff, false);
}

// ---------------------------------------------------------------------------
// Session key rotation
// ---------------------------------------------------------------------------

int32_t derive_rekey_keys(Session* s, const uint8_t client_nonce[16],
                          const uint8_t server_nonce[16], uint16_t new_epoch,
                          void** out_c2s, void** out_s2c) {
  *out_c2s = nullptr;
  *out_s2c = nullptr;
  void* old_c2s = nullptr;
  void* old_s2c = nullptr;
  {
    std::lock_guard<std::mutex> lock(s->state_mutex);
    if (s->terminated) return terminal_error_locked(s);
    old_c2s = s->c2s_key;
    old_s2c = s->s2c_key;
  }
  if (old_c2s == nullptr || old_s2c == nullptr) return -NRQ_IPC_ERR_CLOSED;
  uint8_t salt[NRQ_IPC_NONCE_BYTES * 2];
  std::memcpy(salt, client_nonce, NRQ_IPC_NONCE_BYTES);
  std::memcpy(salt + NRQ_IPC_NONCE_BYTES, server_nonce, NRQ_IPC_NONCE_BYTES);
  auto make_info = [&](const char* domain, std::vector<uint8_t>& info) {
    const size_t dlen = std::strlen(domain);
    info.resize(dlen + NRQ_IPC_SESSION_ID_BYTES + 2);
    std::memcpy(info.data(), domain, dlen);
    std::memcpy(info.data() + dlen, s->session_id,
                NRQ_IPC_SESSION_ID_BYTES);
    info[dlen + NRQ_IPC_SESSION_ID_BYTES] =
        static_cast<uint8_t>((new_epoch >> 8) & 0xff);
    info[dlen + NRQ_IPC_SESSION_ID_BYTES + 1] =
        static_cast<uint8_t>(new_epoch & 0xff);
  };
  std::vector<uint8_t> info_c2s;
  std::vector<uint8_t> info_s2c;
  try {
    make_info(kRekeyC2sDomain, info_c2s);
    make_info(kRekeyS2cDomain, info_s2c);
  } catch (...) {
    return -NRQ_IPC_ERR_STORAGE;
  }
  void* new_c2s = nullptr;
  void* new_s2c = nullptr;
  int32_t rc = nrq_crypto_key_derive_hkdf(
      old_c2s, salt, sizeof(salt), info_c2s.data(), info_c2s.size(),
      NRQ_CRYPTO_KEY_HMAC_SHA256, NRQ_CRYPTO_KEY_FLAG_NONE, -1, &new_c2s);
  if (rc != NRQ_CRYPTO_OK || new_c2s == nullptr) {
    destroy_key(new_c2s);
    return -NRQ_IPC_ERR_CRYPTO;
  }
  rc = nrq_crypto_key_derive_hkdf(
      old_s2c, salt, sizeof(salt), info_s2c.data(), info_s2c.size(),
      NRQ_CRYPTO_KEY_HMAC_SHA256, NRQ_CRYPTO_KEY_FLAG_NONE, -1, &new_s2c);
  if (rc != NRQ_CRYPTO_OK || new_s2c == nullptr) {
    destroy_key(new_c2s);
    destroy_key(new_s2c);
    return -NRQ_IPC_ERR_CRYPTO;
  }
  *out_c2s = new_c2s;
  *out_s2c = new_s2c;
  return 0;
}

int32_t encode_rekey_nonce(FrameType type, const uint8_t nonce[16],
                           std::vector<uint8_t>& out) {
  (void)type;
  if (nonce == nullptr || all_zero_bytes(nonce, 16))
    return -NRQ_IPC_ERR_INVALID;
  Writer w;
  w.u16(kProtocolVersion);
  w.bytes(nonce, 16);
  out = w.data();
  return 0;
}
int32_t decode_rekey_nonce(const std::vector<uint8_t>& payload,
                           uint8_t nonce[16]) {
  if (payload.size() != 18) return -NRQ_IPC_ERR_PROTOCOL;
  Reader r(payload.data(), payload.size());
  uint16_t version = 0;
  if (!r.u16(version) || version != kProtocolVersion ||
      !r.bytes(nonce, 16) || !r.remaining())
    return -NRQ_IPC_ERR_PROTOCOL;
  if (all_zero_bytes(nonce, 16)) return -NRQ_IPC_ERR_PROTOCOL;
  return 0;
}

int32_t handle_server_rekey_locked(Session* s, const Frame& f) {
  // recv_mutex held.
  uint8_t client_nonce[16];
  int32_t rc = decode_rekey_nonce(f.payload, client_nonce);
  if (rc != 0) {
    fail_rejected_frame(s, "malformed_rekey", rc,
                        "runtime.ipc_message_rejected");
    return rc;
  }
  uint16_t current = s->epoch.load(std::memory_order_relaxed);
  if (current == 0xffff) {
    fail_rejected_frame(s, "rekey_epoch_limit", -NRQ_IPC_ERR_LIMIT,
                        "runtime.ipc_message_rejected");
    return -NRQ_IPC_ERR_LIMIT;
  }
  uint16_t next = static_cast<uint16_t>(current + 1);
  uint8_t server_nonce[16];
  if (nrq_crypto_random_bytes(server_nonce, sizeof(server_nonce)) !=
      NRQ_CRYPTO_OK) {
    terminate_session(s, TermKind::Failure, -NRQ_IPC_ERR_CRYPTO,
                      "runtime.ipc_session_closed", "rekey_entropy_failure",
                      true);
    return -NRQ_IPC_ERR_CRYPTO;
  }
  void* new_c2s = nullptr;
  void* new_s2c = nullptr;
  rc = derive_rekey_keys(s, client_nonce, server_nonce, next, &new_c2s,
                         &new_s2c);
  if (rc != 0) {
    terminate_session(s, TermKind::Failure, rc,
                      "runtime.ipc_session_closed", "rekey_derive_failed",
                      true);
    return rc;
  }
  std::vector<uint8_t> ack;
  if (encode_rekey_nonce(FrameType::RekeyAck, server_nonce, ack) != 0) {
    destroy_key(new_c2s);
    destroy_key(new_s2c);
    return -NRQ_IPC_ERR_STORAGE;
  }
  int64_t eff = 0;
  rc = bounded_timeout(s, 5000, eff);
  if (rc != 0) {
    destroy_key(new_c2s);
    destroy_key(new_s2c);
    return rc;
  }
  void* old_c2s = nullptr;
  void* old_s2c = nullptr;
  {
    std::lock_guard<std::mutex> lock(s->send_mutex);
    if (s->terminated) {
      destroy_key(new_c2s);
      destroy_key(new_s2c);
      return terminal_error(s);
    }
    rc = send_frame_locked(s, FrameType::RekeyAck, ack.data(), ack.size(),
                           eff, true);
    if (rc == 0) {
      std::lock_guard<std::mutex> state_lock(s->state_mutex);
      old_c2s = s->c2s_key;
      old_s2c = s->s2c_key;
      s->c2s_key = new_c2s;
      s->s2c_key = new_s2c;
      s->epoch.store(next, std::memory_order_relaxed);
      s->recv_guard.expected_epoch = next;
    }
  }
  if (rc != 0) {
    destroy_key(new_c2s);
    destroy_key(new_s2c);
    return rc;
  }
  destroy_key(old_c2s);
  destroy_key(old_s2c);
  (void)emit_ipc_event("runtime.ipc_key_rotated", "success", "rekey_complete",
                       "ipc.rekey", s->endpoint, session_label(s->label),
                       static_cast<int64_t>(next));
  return 0;
}

// ---------------------------------------------------------------------------
// Delegation
// ---------------------------------------------------------------------------

const char* cap_failure_reason(int32_t status) {
  switch (status) {
    case -NRQ_CAP_ERR_DENIED:
      return "capability_denied";
    case -NRQ_CAP_ERR_REVOKED:
      return "revoked";
    case -NRQ_CAP_ERR_EXPIRED:
      return "expired";
    case -NRQ_CAP_ERR_INVALID:
      return "invalid_capability";
    case -NRQ_CAP_ERR_UNSUPPORTED:
      return "unsupported";
    case -NRQ_CAP_ERR_WRONG_OPERATION:
      return "wrong_operation";
    case -NRQ_CAP_ERR_WRONG_RESOURCE:
      return "wrong_resource";
    case -NRQ_CAP_ERR_RELEASED:
      return "released";
    case -NRQ_CAP_ERR_AUDIT:
      return "audit_failure";
    default:
      return "operation_failed";
  }
}

void remove_delegation(Session* s, uint64_t id) {
  void* child = nullptr;
  {
    std::lock_guard<std::mutex> lock(s->delegate_mutex);
    auto it = s->delegations.find(id);
    if (it != s->delegations.end()) {
      child = it->second.child;
      it->second.child = nullptr;
      s->delegations.erase(it);
    }
  }
  if (child != nullptr) (void)nrq_cap_release(child);
}

int32_t handle_deleg_frame_locked(Session* s, const Frame& f) {
  uint64_t delegation_id = 0;
  std::string path;
  std::vector<uint8_t> write_body;
  const bool is_read = f.header.type == FrameType::DelegRead;
  int32_t rc = is_read
                   ? decode_deleg_read(f.payload.data(), f.payload.size(),
                                       delegation_id, path)
                   : decode_deleg_write(f.payload.data(), f.payload.size(),
                                        delegation_id, path, write_body);
  if (rc != 0) {
    fail_rejected_frame(s, "malformed_delegation_request", rc,
                        "runtime.ipc_message_rejected");
    return rc;
  }
  void* child = nullptr;
  std::string op;
  std::string label = session_label(s->label);
  bool found = false;
  {
    std::lock_guard<std::mutex> lock(s->delegate_mutex);
    auto it = s->delegations.find(delegation_id);
    if (it != s->delegations.end()) {
      found = true;
      child = it->second.child;
      op = it->second.operation;
      label = it->second.label;
    }
  }
  int32_t result_status = 0;
  std::vector<uint8_t> result_body;
  const char* deny_reason = nullptr;
  bool child_inactive = false;
  if (!found) {
    result_status = -NRQ_IPC_ERR_DELEGATION;
    deny_reason = "unknown_delegation";
  } else if ((is_read && op != "fs.read_text") ||
             (!is_read && op != "fs.write_text")) {
    result_status = -NRQ_CAP_ERR_WRONG_OPERATION;
    deny_reason = "wrong_operation";
  } else {
    int32_t child_status = nrq_cap_status(child);
    if (child_status != 0) {
      result_status = child_status;
      deny_reason = cap_failure_reason(child_status);
      child_inactive = true;
    } else if (is_read) {
      void* text = nullptr;
      int32_t cap_rc = nrq_cap_fs_read_text(child, path.c_str(), &text);
      if (cap_rc != 0) {
        result_status = cap_rc;
        deny_reason = cap_failure_reason(cap_rc);
        child_inactive = (cap_rc == -NRQ_CAP_ERR_REVOKED ||
                          cap_rc == -NRQ_CAP_ERR_EXPIRED ||
                          cap_rc == -NRQ_CAP_ERR_RELEASED);
      } else {
        const size_t text_len =
            text != nullptr ? std::strlen(static_cast<const char*>(text)) : 0;
        const size_t limit =
            s->max_payload > 18 ? s->max_payload - 18 : 0;
        if (text_len > limit) {
          result_status = -NRQ_IPC_ERR_OVERSIZED;
          deny_reason = "result_oversized";
        } else if (text_len != 0) {
          try {
            result_body.assign(static_cast<const uint8_t*>(text),
                               static_cast<const uint8_t*>(text) + text_len);
          } catch (...) {
            result_status = -NRQ_IPC_ERR_STORAGE;
            deny_reason = "allocation_failed";
          }
        }
        if (text != nullptr) nrq_fs_free_bytes(text);
      }
    } else {
      if (!write_body.empty() &&
          std::memchr(write_body.data(), 0, write_body.size()) != nullptr) {
        result_status = -NRQ_IPC_ERR_INVALID;
        deny_reason = "invalid_text";
      } else {
        std::string text(write_body.empty()
                             ? std::string()
                             : std::string(
                                   reinterpret_cast<const char*>(
                                       write_body.data()),
                                   write_body.size()));
        int32_t cap_rc =
            nrq_cap_fs_write_text(child, path.c_str(), text.c_str());
        if (cap_rc != 0) {
          result_status = cap_rc;
          deny_reason = cap_failure_reason(cap_rc);
          child_inactive = (cap_rc == -NRQ_CAP_ERR_REVOKED ||
                            cap_rc == -NRQ_CAP_ERR_EXPIRED ||
                            cap_rc == -NRQ_CAP_ERR_RELEASED);
        }
      }
    }
  }
  if (child_inactive) remove_delegation(s, delegation_id);
  if (result_status == 0) {
    int32_t emit = emit_ipc_event("runtime.ipc_delegation_used", "success",
                                  "operation_completed", "ipc.delegate.use",
                                  path, label);
    if (audit_blocks(emit)) {
      result_status = -NRQ_IPC_ERR_AUDIT;
      result_body.clear();
    }
  } else {
    int32_t emit = emit_ipc_event(
        "runtime.ipc_delegation_denied", "denied",
        deny_reason != nullptr ? deny_reason : "operation_failed",
        "ipc.delegate.use", path, label);
    if (audit_blocks(emit)) result_status = -NRQ_IPC_ERR_AUDIT;
  }
  if (18 + result_body.size() > s->max_payload) {
    result_status = -NRQ_IPC_ERR_OVERSIZED;
    result_body.clear();
  }
  std::vector<uint8_t> response;
  rc = encode_deleg_result(delegation_id, result_status,
                           result_body.empty() ? nullptr : result_body.data(),
                           result_body.size(), response);
  if (rc != 0) {
    result_status = -NRQ_IPC_ERR_OVERSIZED;
    response.clear();
    rc = encode_deleg_result(delegation_id, result_status, nullptr, 0,
                             response);
    if (rc != 0) return rc;
  }
  int64_t eff = 0;
  rc = bounded_timeout(s, 5000, eff);
  if (rc != 0) return rc;
  std::lock_guard<std::mutex> lock(s->send_mutex);
  if (s->terminated) return terminal_error(s);
  return send_frame_locked(s, FrameType::DelegResult, response.data(),
                           response.size(), eff, true);
}

int32_t delegated_request(Session* s, FrameType type,
                          const std::vector<uint8_t>& request,
                          uint64_t delegation_id, bool want_body,
                          uint8_t** out_data, size_t* out_len,
                          int64_t timeout_ms) {
  if (s->is_server) return -NRQ_IPC_ERR_UNSUPPORTED;
  expire_if_due(s);
  int32_t te = terminal_error(s);
  if (te != 0) return te;
  std::lock_guard<std::mutex> recv_lock(s->recv_mutex);
  const bool finite = timeout_ms >= 0;
  Clock::time_point deadline = Clock::now();
  if (timeout_ms > 0)
    deadline += std::chrono::milliseconds(timeout_ms);
  int64_t eff = 0;
  int32_t rc = bounded_timeout(s, timeout_ms, eff);
  if (rc != 0) return rc;
  {
    std::lock_guard<std::mutex> send_lock(s->send_mutex);
    if (s->terminated) return terminal_error(s);
    rc = send_frame_locked(s, type, request.data(), request.size(), eff, true);
    if (rc != 0) return rc;
  }
  int64_t wait_ms = -1;
  if (finite) {
    if (timeout_ms == 0) {
      wait_ms = 0;
    } else {
      wait_ms = remaining_deadline_ms(deadline);
      if (wait_ms <= 0) {
        terminate_session(s, TermKind::Failure, -NRQ_IPC_ERR_TIMEOUT,
                          "runtime.ipc_session_closed", "delegated_timeout",
                          true);
        return -NRQ_IPC_ERR_TIMEOUT;
      }
    }
  }
  Frame response;
  rc = read_verified_frame_locked(s, wait_ms, response);
  if (rc != 0) {
    if (rc == -NRQ_IPC_ERR_TIMEOUT) {
      terminate_session(s, TermKind::Failure, -NRQ_IPC_ERR_TIMEOUT,
                        "runtime.ipc_session_closed", "delegated_timeout",
                        true);
    }
    return rc;
  }
  if (response.header.type == FrameType::Close) {
    terminate_session(s, TermKind::PeerClosed, -NRQ_IPC_ERR_CLOSED,
                      "runtime.ipc_session_closed", "peer_closed", true);
    return -NRQ_IPC_ERR_CLOSED;
  }
  if (response.header.type != FrameType::DelegResult) {
    fail_rejected_frame(s, "unexpected_delegation_response",
                        -NRQ_IPC_ERR_PROTOCOL,
                        "runtime.ipc_message_rejected");
    return -NRQ_IPC_ERR_PROTOCOL;
  }
  uint64_t response_id = 0;
  int32_t result_status = 0;
  std::vector<uint8_t> body;
  rc = decode_deleg_result(response.payload.data(), response.payload.size(),
                           response_id, result_status, body);
  if (rc != 0 || response_id != delegation_id) {
    fail_rejected_frame(s, "malformed_delegation_response",
                        -NRQ_IPC_ERR_PROTOCOL,
                        "runtime.ipc_message_rejected");
    return -NRQ_IPC_ERR_PROTOCOL;
  }
  if (result_status != 0) return result_status;
  if (want_body) {
    uint8_t* buffer = static_cast<uint8_t*>(
        std::malloc(body.empty() ? 1 : body.size()));
    if (buffer == nullptr) return -NRQ_IPC_ERR_STORAGE;
    if (!body.empty()) std::memcpy(buffer, body.data(), body.size());
    *out_data = buffer;
    *out_len = body.size();
  }
  return 0;
}

}  // namespace

// ---------------------------------------------------------------------------
// Public ABI
// ---------------------------------------------------------------------------

extern "C" {

int32_t nrq_ipc_available(void) { return 1; }

uint32_t nrq_ipc_guarantees(void) {
  return NRQ_IPC_GUARANTEE_LOCAL_ONLY | NRQ_IPC_GUARANTEE_ENDPOINT_ACL |
         NRQ_IPC_GUARANTEE_PEER_CREDENTIALS |
         NRQ_IPC_GUARANTEE_HANDSHAKE_AUTH |
         NRQ_IPC_GUARANTEE_MESSAGE_INTEGRITY |
         NRQ_IPC_GUARANTEE_REPLAY_PROTECTION |
         NRQ_IPC_GUARANTEE_KEY_ROTATION |
         NRQ_IPC_GUARANTEE_CAPABILITY_DELEGATION |
         NRQ_IPC_GUARANTEE_ISOLATED_CHILD;
}

int32_t nrq_ipc_trust_create(const uint8_t channel_key[32], uint32_t flags,
                             uint64_t expected_peer_pid,
                             const char* expected_user_id,
                             const char* expected_image_hash,
                             void** out_trust) {
  if (out_trust == nullptr) return -NRQ_IPC_ERR_INVALID;
  *out_trust = nullptr;
  if (channel_key == nullptr) return -NRQ_IPC_ERR_INVALID;
  if (all_zero_bytes(channel_key, NRQ_IPC_CHANNEL_KEY_BYTES))
    return -NRQ_IPC_ERR_INVALID;
  if ((flags & ~NRQ_IPC_TRUST_SAME_USER) != 0)
    return -NRQ_IPC_ERR_INVALID;
  if (!valid_identity_pin(expected_user_id, 127))
    return -NRQ_IPC_ERR_INVALID;
  if (!valid_image_hash_pin(expected_image_hash))
    return -NRQ_IPC_ERR_INVALID;
  auto* trust = new (std::nothrow) TrustPolicy();
  if (trust == nullptr) return -NRQ_IPC_ERR_STORAGE;
  try {
    std::memcpy(trust->key, channel_key, NRQ_IPC_CHANNEL_KEY_BYTES);
    trust->flags = flags;
    trust->expected_peer_pid = expected_peer_pid;
    if (expected_user_id != nullptr) trust->expected_user_id = expected_user_id;
    if (expected_image_hash != nullptr)
      trust->expected_image_hash = expected_image_hash;
  } catch (...) {
    trust->magic = 0;
    delete trust;
    return -NRQ_IPC_ERR_STORAGE;
  }
  *out_trust = trust;
  return 0;
}

void nrq_ipc_trust_free(void* handle) {
  auto* trust = trust_from_handle(handle);
  if (trust == nullptr) return;
  trust->magic = 0;
  delete trust;
}

int32_t nrq_ipc_server_create(const char* endpoint_name, const void* trust,
                              uint32_t max_sessions,
                              uint64_t session_timeout_ms,
                              uint32_t max_payload_bytes, void** out_server) {
  if (out_server == nullptr) return -NRQ_IPC_ERR_INVALID;
  *out_server = nullptr;
  std::string endpoint;
  if (!valid_endpoint_name(endpoint_name, endpoint))
    return -NRQ_IPC_ERR_INVALID;
  TrustPolicy* policy = trust_from_handle(trust);
  if (policy == nullptr) return -NRQ_IPC_ERR_INVALID;
  if (max_sessions == 0) max_sessions = NRQ_IPC_DEFAULT_MAX_SESSIONS;
  if (max_sessions > NRQ_IPC_MAX_SESSIONS_LIMIT)
    return -NRQ_IPC_ERR_INVALID;
  if (session_timeout_ms == 0)
    session_timeout_ms = NRQ_IPC_DEFAULT_SESSION_TIMEOUT_MS;
  if (session_timeout_ms > NRQ_IPC_MAX_SESSION_TIMEOUT_MS)
    return -NRQ_IPC_ERR_INVALID;
  if (max_payload_bytes == 0)
    max_payload_bytes = NRQ_IPC_DEFAULT_MAX_PAYLOAD_BYTES;
  if (max_payload_bytes > NRQ_IPC_MAX_PAYLOAD_BYTES)
    return -NRQ_IPC_ERR_INVALID;

  auto core = std::make_shared<ServerCore>();
  uint64_t label = next_label();
  std::string authority = "ipc-server-" + std::to_string(label);
  try {
    core->endpoint = endpoint;
    std::memcpy(core->trust.key, policy->key, NRQ_IPC_CHANNEL_KEY_BYTES);
    core->trust.flags = policy->flags;
    core->trust.expected_peer_pid = policy->expected_peer_pid;
    core->trust.expected_user_id = policy->expected_user_id;
    core->trust.expected_image_hash = policy->expected_image_hash;
    core->max_sessions = max_sessions;
    core->timeout_ms = session_timeout_ms;
    core->max_payload = max_payload_bytes;
  } catch (...) {
    return -NRQ_IPC_ERR_STORAGE;
  }
  void* listener = nullptr;
  int32_t rc = transport::listen_endpoint(endpoint, max_sessions, &listener);
  if (rc != 0) {
    int32_t emit = emit_ipc_event("runtime.ipc_listen", "failure",
                                  "listen_failed", "ipc.listen", endpoint,
                                  authority);
    if (audit_blocks(emit)) return -NRQ_IPC_ERR_AUDIT;
    return rc;
  }
  core->listener = listener;
  int32_t emit = emit_ipc_event("runtime.ipc_listen", "success",
                                "endpoint_listening", "ipc.listen", endpoint,
                                authority);
  if (audit_blocks(emit)) {
    transport::close_listener(listener);
    transport::free_listener(listener);
    core->listener = nullptr;
    return -NRQ_IPC_ERR_AUDIT;
  }
  auto* handle = new (std::nothrow) ServerHandle();
  if (handle == nullptr) {
    transport::close_listener(listener);
    transport::free_listener(listener);
    core->listener = nullptr;
    return -NRQ_IPC_ERR_STORAGE;
  }
  handle->core = std::move(core);
  *out_server = handle;
  return 0;
}

int32_t nrq_ipc_server_accept(void* server_handle, int64_t timeout_ms,
                              void** out_session) {
  if (out_session == nullptr) return -NRQ_IPC_ERR_INVALID;
  *out_session = nullptr;
  ServerHandle* server = server_from_handle(server_handle);
  if (server == nullptr || server->core == nullptr)
    return -NRQ_IPC_ERR_INVALID;
  std::shared_ptr<ServerCore> core = server->core;
  void* listener = nullptr;
  {
    std::lock_guard<std::mutex> lock(core->mutex);
    if (core->closed) return -NRQ_IPC_ERR_CLOSED;
    listener = core->listener;
  }
  if (listener == nullptr) return -NRQ_IPC_ERR_CLOSED;
  void* conn = nullptr;
  int32_t rc = transport::accept_connection(listener, timeout_ms, &conn);
  if (rc != 0) return rc;

  bool reserved = false;
  bool limit_hit = false;
  {
    std::lock_guard<std::mutex> lock(core->mutex);
    if (core->closed) {
      // Listener was closed concurrently; reject this connection.
    } else if (core->reserved >= core->max_sessions) {
      limit_hit = true;
    } else {
      ++core->reserved;
      reserved = true;
    }
  }
  uint64_t label = next_label();
  std::string session_auth = session_label(label);
  if (!reserved) {
    if (limit_hit) {
      int32_t emit = emit_ipc_event("runtime.ipc_connect_attempt", "denied",
                                    "session_limit", "ipc.connect",
                                    core->endpoint, session_auth);
      transport::free_connection(conn);
      return audit_blocks(emit) ? -NRQ_IPC_ERR_AUDIT : -NRQ_IPC_ERR_LIMIT;
    }
    transport::free_connection(conn);
    return -NRQ_IPC_ERR_CLOSED;
  }
  auto release_local = [&]() {
    if (reserved) {
      bool held = true;
      release_reservation(core.get(), held);
      reserved = false;
    }
  };
  int32_t emit = emit_ipc_event("runtime.ipc_connect_attempt", "transition",
                                "transport_connected", "ipc.connect",
                                core->endpoint, session_auth);
  if (audit_blocks(emit)) {
    release_local();
    transport::free_connection(conn);
    return -NRQ_IPC_ERR_AUDIT;
  }
  transport::PeerIdentity peer;
  transport::PeerIdentity self;
  rc = transport::peer_identity(conn, true, peer);
  if (rc != 0) {
    (void)emit_ipc_event("runtime.ipc_auth_failed", "denied",
                         "identity_unavailable", "ipc.authenticate",
                         core->endpoint, session_auth);
    release_local();
    transport::free_connection(conn);
    return rc;
  }
  rc = transport::self_identity(self);
  if (rc != 0) {
    (void)emit_ipc_event("runtime.ipc_auth_failed", "denied",
                         "identity_unavailable", "ipc.authenticate",
                         core->endpoint, session_auth);
    release_local();
    transport::free_connection(conn);
    return rc;
  }
  if (!policy_matches(core->trust, self, peer)) {
    int32_t deny_emit = emit_ipc_event(
        "runtime.ipc_auth_failed", "denied", "policy_mismatch",
        "ipc.authenticate", core->endpoint, session_auth);
    release_local();
    transport::free_connection(conn);
    return audit_blocks(deny_emit) ? -NRQ_IPC_ERR_AUDIT
                                   : -NRQ_IPC_ERR_POLICY;
  }
  HandshakeResult hr;
  rc = perform_handshake(conn, true, core->trust, core->endpoint,
                         core->timeout_ms, core->max_payload, peer, self,
                         label, -1, hr);
  if (rc != 0) {
    release_local();
    transport::free_connection(conn);
    return rc;
  }
  Session* session = create_session(conn, true, core, reserved, core->endpoint,
                                    peer, label, hr);
  if (session == nullptr) {
    destroy_key(hr.c2s_key);
    destroy_key(hr.s2c_key);
    release_local();
    transport::free_connection(conn);
    return -NRQ_IPC_ERR_STORAGE;
  }
  int32_t established = session_established_audit(session);
  if (established != 0) {
    terminate_session(session, TermKind::Failure, -NRQ_IPC_ERR_AUDIT,
                      "runtime.ipc_session_closed", "audit_failure", false);
    discard_session_creation(session);
    return -NRQ_IPC_ERR_AUDIT;
  }
  *out_session = session;
  return 0;
}

int32_t nrq_ipc_server_close(void* server_handle) {
  ServerHandle* server = server_from_handle(server_handle);
  if (server == nullptr || server->core == nullptr)
    return -NRQ_IPC_ERR_INVALID;
  std::shared_ptr<ServerCore> core = server->core;
  void* listener = nullptr;
  {
    std::lock_guard<std::mutex> lock(core->mutex);
    if (!core->closed) {
      core->closed = true;
      listener = core->listener;
    }
  }
  if (listener != nullptr) transport::close_listener(listener);
  return 0;
}

void nrq_ipc_server_free(void* server_handle) {
  ServerHandle* server = server_from_handle(server_handle);
  if (server == nullptr) return;
  (void)nrq_ipc_server_close(server);
  server->magic = 0;
  delete server;
}

int32_t nrq_ipc_connect(const char* endpoint_name, const void* trust,
                        int64_t timeout_ms, void** out_session) {
  if (out_session == nullptr) return -NRQ_IPC_ERR_INVALID;
  *out_session = nullptr;
  std::string endpoint;
  if (!valid_endpoint_name(endpoint_name, endpoint))
    return -NRQ_IPC_ERR_INVALID;
  TrustPolicy* policy = trust_from_handle(trust);
  if (policy == nullptr) return -NRQ_IPC_ERR_INVALID;
  uint64_t label = next_label();
  std::string session_auth = session_label(label);
  Clock::time_point connect_deadline = Clock::now();
  if (timeout_ms > 0)
    connect_deadline += std::chrono::milliseconds(timeout_ms);
  void* conn = nullptr;
  int32_t rc = transport::connect_endpoint(endpoint, timeout_ms, &conn);
  if (rc != 0) {
    int32_t emit = emit_ipc_event("runtime.ipc_connect_attempt", "failure",
                                  rc == -NRQ_IPC_ERR_TIMEOUT
                                      ? "connect_timeout"
                                      : "transport_failed",
                                  "ipc.connect", endpoint, session_auth);
    if (audit_blocks(emit)) return -NRQ_IPC_ERR_AUDIT;
    return rc;
  }
  int32_t emit = emit_ipc_event("runtime.ipc_connect_attempt", "transition",
                                "transport_connected", "ipc.connect",
                                endpoint, session_auth);
  if (audit_blocks(emit)) {
    transport::free_connection(conn);
    return -NRQ_IPC_ERR_AUDIT;
  }
  transport::PeerIdentity peer;
  transport::PeerIdentity self;
  rc = transport::peer_identity(conn, false, peer);
  if (rc == 0) rc = transport::self_identity(self);
  if (rc != 0) {
    (void)emit_ipc_event("runtime.ipc_auth_failed", "denied",
                         "identity_unavailable", "ipc.authenticate",
                         endpoint, session_auth);
    transport::free_connection(conn);
    return rc;
  }
  if (!policy_matches(*policy, self, peer)) {
    int32_t deny_emit = emit_ipc_event(
        "runtime.ipc_auth_failed", "denied", "policy_mismatch",
        "ipc.authenticate", endpoint, session_auth);
    transport::free_connection(conn);
    return audit_blocks(deny_emit) ? -NRQ_IPC_ERR_AUDIT
                                   : -NRQ_IPC_ERR_POLICY;
  }
  int64_t budget = -1;
  if (timeout_ms >= 0) {
    budget = remaining_deadline_ms(connect_deadline);
    if (timeout_ms == 0) budget = 0;
  }
  HandshakeResult hr;
  rc = perform_handshake(conn, false, *policy, endpoint, 0, 0, peer, self,
                         label, budget, hr);
  if (rc != 0) {
    transport::free_connection(conn);
    return rc;
  }
  Session* session = create_session(conn, false, nullptr, false, endpoint,
                                    peer, label, hr);
  if (session == nullptr) {
    destroy_key(hr.c2s_key);
    destroy_key(hr.s2c_key);
    transport::free_connection(conn);
    return -NRQ_IPC_ERR_STORAGE;
  }
  int32_t established = session_established_audit(session);
  if (established != 0) {
    terminate_session(session, TermKind::Failure, -NRQ_IPC_ERR_AUDIT,
                      "runtime.ipc_session_closed", "audit_failure", false);
    discard_session_creation(session);
    return -NRQ_IPC_ERR_AUDIT;
  }
  *out_session = session;
  return 0;
}

int32_t nrq_ipc_session_send(void* session_handle, const uint8_t* data,
                             size_t len, int64_t timeout_ms) {
  Session* s = session_from_handle(session_handle);
  if (s == nullptr) return -NRQ_IPC_ERR_INVALID;
  if (len != 0 && data == nullptr) return -NRQ_IPC_ERR_INVALID;
  if (len > NRQ_IPC_MAX_PAYLOAD_BYTES) return -NRQ_IPC_ERR_OVERSIZED;
  expire_if_due(s);
  int32_t te = terminal_error(s);
  if (te != 0) return te;
  if (len > s->max_payload) return -NRQ_IPC_ERR_OVERSIZED;
  std::lock_guard<std::mutex> lock(s->send_mutex);
  if (s->terminated) return terminal_error(s);
  int64_t eff = 0;
  int32_t rc = bounded_timeout(s, timeout_ms, eff);
  if (rc != 0) return rc;
  return send_frame_locked(s, FrameType::Data, data, len, eff, true);
}

int32_t nrq_ipc_session_receive(void* session_handle, uint8_t** out_data,
                                size_t* out_len, int64_t timeout_ms) {
  if (out_data == nullptr || out_len == nullptr)
    return -NRQ_IPC_ERR_INVALID;
  *out_data = nullptr;
  *out_len = 0;
  Session* s = session_from_handle(session_handle);
  if (s == nullptr) return -NRQ_IPC_ERR_INVALID;
  expire_if_due(s);
  int32_t te = terminal_error(s);
  if (te != 0) return te;
  std::lock_guard<std::mutex> lock(s->recv_mutex);
  const bool finite = timeout_ms >= 0;
  Clock::time_point deadline = Clock::now();
  if (timeout_ms > 0)
    deadline += std::chrono::milliseconds(timeout_ms);
  bool first_attempt = true;
  for (;;) {
    if (s->terminated) return terminal_error(s);
    int64_t wait_ms = -1;
    if (finite) {
      if (timeout_ms == 0) {
        if (!first_attempt) return -NRQ_IPC_ERR_TIMEOUT;
        wait_ms = 0;
      } else {
        wait_ms = remaining_deadline_ms(deadline);
        if (wait_ms <= 0) return -NRQ_IPC_ERR_TIMEOUT;
      }
    }
    first_attempt = false;
    Frame frame;
    int32_t rc = read_verified_frame_locked(s, wait_ms, frame);
    if (rc != 0) return rc;
    switch (frame.header.type) {
      case FrameType::Data: {
        uint8_t* buffer = static_cast<uint8_t*>(
            std::malloc(frame.payload.empty() ? 1 : frame.payload.size()));
        if (buffer == nullptr) return -NRQ_IPC_ERR_STORAGE;
        if (!frame.payload.empty())
          std::memcpy(buffer, frame.payload.data(), frame.payload.size());
        *out_data = buffer;
        *out_len = frame.payload.size();
        return 0;
      }
      case FrameType::Close:
        terminate_session(s, TermKind::PeerClosed, -NRQ_IPC_ERR_CLOSED,
                          "runtime.ipc_session_closed", "peer_closed", true);
        return -NRQ_IPC_ERR_CLOSED;
      case FrameType::RekeyInit: {
        if (!s->is_server) {
          fail_rejected_frame(s, "client_received_rekey_init",
                              -NRQ_IPC_ERR_PROTOCOL,
                              "runtime.ipc_message_rejected");
          return -NRQ_IPC_ERR_PROTOCOL;
        }
        rc = handle_server_rekey_locked(s, frame);
        if (rc != 0) return rc;
        continue;
      }
      case FrameType::DelegRead:
      case FrameType::DelegWrite: {
        if (!s->is_server) {
          fail_rejected_frame(s, "client_received_delegation",
                              -NRQ_IPC_ERR_PROTOCOL,
                              "runtime.ipc_message_rejected");
          return -NRQ_IPC_ERR_PROTOCOL;
        }
        rc = handle_deleg_frame_locked(s, frame);
        if (rc != 0) return rc;
        continue;
      }
      default:
        fail_rejected_frame(s, "unexpected_frame_type",
                            -NRQ_IPC_ERR_PROTOCOL,
                            "runtime.ipc_message_rejected");
        return -NRQ_IPC_ERR_PROTOCOL;
    }
  }
}

int32_t nrq_ipc_session_rotate_keys(void* session_handle, int64_t timeout_ms) {
  Session* s = session_from_handle(session_handle);
  if (s == nullptr) return -NRQ_IPC_ERR_INVALID;
  if (s->is_server) return -NRQ_IPC_ERR_UNSUPPORTED;
  expire_if_due(s);
  int32_t te = terminal_error(s);
  if (te != 0) return te;
  std::lock_guard<std::mutex> recv_lock(s->recv_mutex);
  std::lock_guard<std::mutex> send_lock(s->send_mutex);
  if (s->terminated) return terminal_error(s);
  int64_t eff = 0;
  int32_t rc = bounded_timeout(s, timeout_ms, eff);
  if (rc != 0) return rc;
  uint16_t current = s->epoch.load(std::memory_order_relaxed);
  if (current == 0xffff) return -NRQ_IPC_ERR_LIMIT;
  uint16_t next = static_cast<uint16_t>(current + 1);
  uint8_t client_nonce[16];
  if (nrq_crypto_random_bytes(client_nonce, sizeof(client_nonce)) !=
      NRQ_CRYPTO_OK)
    return -NRQ_IPC_ERR_CRYPTO;
  std::vector<uint8_t> init;
  rc = encode_rekey_nonce(FrameType::RekeyInit, client_nonce, init);
  if (rc != 0) return rc;
  rc = send_frame_locked(s, FrameType::RekeyInit, init.data(), init.size(),
                         eff, true);
  if (rc != 0) return rc;
  const bool finite = timeout_ms >= 0;
  Clock::time_point deadline = Clock::now();
  if (timeout_ms > 0)
    deadline += std::chrono::milliseconds(timeout_ms);
  int64_t wait_ms = -1;
  if (finite) {
    if (timeout_ms == 0) {
      wait_ms = 0;
    } else {
      wait_ms = remaining_deadline_ms(deadline);
      if (wait_ms <= 0) {
        terminate_session(s, TermKind::Failure, -NRQ_IPC_ERR_TIMEOUT,
                          "runtime.ipc_session_closed", "rekey_timeout",
                          true);
        return -NRQ_IPC_ERR_TIMEOUT;
      }
    }
  }
  Frame ack;
  // Note: read_verified_frame_locked may terminate on error; it never locks
  // send_mutex, so holding send_lock here keeps other sends out.
  rc = read_verified_frame_locked(s, wait_ms, ack);
  if (rc != 0) {
    if (rc == -NRQ_IPC_ERR_TIMEOUT) {
      terminate_session(s, TermKind::Failure, -NRQ_IPC_ERR_TIMEOUT,
                        "runtime.ipc_session_closed", "rekey_timeout", true);
    }
    return rc;
  }
  if (ack.header.type != FrameType::RekeyAck) {
    fail_rejected_frame(s, "unexpected_rekey_response",
                        -NRQ_IPC_ERR_PROTOCOL,
                        "runtime.ipc_message_rejected");
    return -NRQ_IPC_ERR_PROTOCOL;
  }
  uint8_t server_nonce[16];
  rc = decode_rekey_nonce(ack.payload, server_nonce);
  if (rc != 0) {
    fail_rejected_frame(s, "malformed_rekey_ack", rc,
                        "runtime.ipc_message_rejected");
    return rc;
  }
  void* new_c2s = nullptr;
  void* new_s2c = nullptr;
  rc = derive_rekey_keys(s, client_nonce, server_nonce, next, &new_c2s,
                         &new_s2c);
  if (rc != 0) {
    terminate_session(s, TermKind::Failure, rc,
                      "runtime.ipc_session_closed", "rekey_derive_failed",
                      true);
    return rc;
  }
  void* old_c2s = nullptr;
  void* old_s2c = nullptr;
  {
    std::lock_guard<std::mutex> state_lock(s->state_mutex);
    old_c2s = s->c2s_key;
    old_s2c = s->s2c_key;
    s->c2s_key = new_c2s;
    s->s2c_key = new_s2c;
    s->epoch.store(next, std::memory_order_relaxed);
    s->recv_guard.expected_epoch = next;
  }
  destroy_key(old_c2s);
  destroy_key(old_s2c);
  (void)emit_ipc_event("runtime.ipc_key_rotated", "success", "rekey_complete",
                       "ipc.rekey", s->endpoint, session_label(s->label),
                       static_cast<int64_t>(next));
  return 0;
}

int32_t nrq_ipc_session_revoke(void* session_handle) {
  Session* s = session_from_handle(session_handle);
  if (s == nullptr) return -NRQ_IPC_ERR_INVALID;
  int32_t audit_status = 0;
  terminate_session(s, TermKind::Revoked, -NRQ_IPC_ERR_REVOKED,
                    "runtime.ipc_session_revoked", "caller_revoke", true,
                    &audit_status);
  return audit_blocks(audit_status) ? -NRQ_IPC_ERR_AUDIT : 0;
}

int32_t nrq_ipc_session_close(void* session_handle) {
  Session* s = session_from_handle(session_handle);
  if (s == nullptr) return -NRQ_IPC_ERR_INVALID;
  if (!s->terminated) {
    (void)send_close_frame(s);
  }
  int32_t audit_status = 0;
  terminate_session(s, TermKind::LocalClose, -NRQ_IPC_ERR_CLOSED,
                    "runtime.ipc_session_closed", "local_close", true,
                    &audit_status);
  return audit_blocks(audit_status) ? -NRQ_IPC_ERR_AUDIT : 0;
}

void nrq_ipc_session_free(void* session_handle) {
  Session* s = session_from_handle(session_handle);
  if (s == nullptr) return;
  if (!s->terminated) {
    terminate_session(s, TermKind::LocalClose, -NRQ_IPC_ERR_CLOSED,
                      "runtime.ipc_session_closed", "session_freed", true);
  }
  release_delegations(s);
  void* conn = nullptr;
  void* c2s = nullptr;
  void* s2c = nullptr;
  {
    std::lock_guard<std::mutex> lock(s->state_mutex);
    conn = s->conn;
    s->conn = nullptr;
    c2s = s->c2s_key;
    s2c = s->s2c_key;
    s->c2s_key = nullptr;
    s->s2c_key = nullptr;
  }
  if (conn != nullptr) {
    transport::close_connection(conn);
    transport::free_connection(conn);
  }
  destroy_key(c2s);
  destroy_key(s2c);
  s->magic = 0;
  delete s;
}

int32_t nrq_ipc_session_status(const void* session_handle, uint32_t* out_flags,
                               uint64_t* out_send_seq, uint64_t* out_recv_seq,
                               uint32_t* out_epoch, int32_t* out_last_error) {
  if (session_handle == nullptr) return -NRQ_IPC_ERR_INVALID;
  Session* s = const_cast<Session*>(
      static_cast<const Session*>(session_handle));
  if (s->magic != kSessionMagic) return -NRQ_IPC_ERR_INVALID;
  expire_if_due(s);
  uint32_t flags = 0;
  int32_t last = 0;
  {
    std::lock_guard<std::mutex> lock(s->state_mutex);
    if (!s->terminated) flags |= NRQ_IPC_STATUS_ESTABLISHED;
    if (s->closed) flags |= NRQ_IPC_STATUS_CLOSED;
    if (s->revoked) flags |= NRQ_IPC_STATUS_REVOKED;
    if (s->expired) flags |= NRQ_IPC_STATUS_EXPIRED;
    if (s->peer_closed) flags |= NRQ_IPC_STATUS_PEER_CLOSED;
    if (s->is_server) flags |= NRQ_IPC_STATUS_SERVER;
    if (s->failed) flags |= NRQ_IPC_STATUS_FAILED;
    last = s->last_error;
  }
  if (out_flags != nullptr) *out_flags = flags;
  if (out_send_seq != nullptr)
    *out_send_seq = s->send_seq.load(std::memory_order_relaxed);
  if (out_recv_seq != nullptr)
    *out_recv_seq = s->recv_seq.load(std::memory_order_relaxed);
  if (out_epoch != nullptr)
    *out_epoch = s->epoch.load(std::memory_order_relaxed);
  if (out_last_error != nullptr) *out_last_error = last;
  return 0;
}

int32_t nrq_ipc_session_peer_identity(const void* session_handle,
                                      uint64_t* out_pid, char* out_user_id,
                                      size_t user_capacity,
                                      char* out_image_hash,
                                      size_t image_capacity) {
  if (session_handle == nullptr) return -NRQ_IPC_ERR_INVALID;
  const auto* s = static_cast<const Session*>(session_handle);
  if (s->magic != kSessionMagic) return -NRQ_IPC_ERR_INVALID;
  if (out_pid != nullptr) *out_pid = s->peer.pid;
  auto copy_text = [](const std::string& text, char* out, size_t capacity) {
    if (out == nullptr || capacity == 0) return;
    const size_t n = std::min(text.size(), capacity - 1);
    if (n != 0) std::memcpy(out, text.data(), n);
    out[n] = '\0';
  };
  copy_text(s->peer.user_id, out_user_id, user_capacity);
  copy_text(s->peer.image_hash, out_image_hash, image_capacity);
  return 0;
}

int32_t nrq_ipc_session_id(const void* session_handle,
                           uint8_t out_session_id[NRQ_IPC_SESSION_ID_BYTES]) {
  if (session_handle == nullptr || out_session_id == nullptr)
    return -NRQ_IPC_ERR_INVALID;
  const auto* s = static_cast<const Session*>(session_handle);
  if (s->magic != kSessionMagic) return -NRQ_IPC_ERR_INVALID;
  std::memcpy(out_session_id, s->session_id, NRQ_IPC_SESSION_ID_BYTES);
  return 0;
}

int32_t nrq_ipc_session_delegate(void* session_handle, void* parent_capability,
                                 const char* operation, const char* resource,
                                 int64_t ttl_ms, uint64_t* out_delegation_id) {
  if (out_delegation_id == nullptr) return -NRQ_IPC_ERR_INVALID;
  *out_delegation_id = 0;
  Session* s = session_from_handle(session_handle);
  if (s == nullptr) return -NRQ_IPC_ERR_INVALID;
  if (!s->is_server) return -NRQ_IPC_ERR_UNSUPPORTED;
  if (parent_capability == nullptr || operation == nullptr ||
      resource == nullptr || resource[0] == '\0')
    return -NRQ_IPC_ERR_INVALID;
  expire_if_due(s);
  int32_t te = terminal_error(s);
  if (te != 0) return te;
  const bool valid_op = std::strcmp(operation, "fs.read_text") == 0 ||
                        std::strcmp(operation, "fs.write_text") == 0;
  if (!valid_op) {
    const char* reason = "wrong_operation";
    int32_t emit = emit_ipc_event("runtime.ipc_delegation_denied", "denied",
                                  reason, "ipc.delegate", operation,
                                  session_label(s->label));
    if (audit_blocks(emit)) return -NRQ_IPC_ERR_AUDIT;
    return -NRQ_CAP_ERR_WRONG_OPERATION;
  }
  void* child = nullptr;
  int32_t rc = nrq_cap_attenuate(parent_capability, operation, resource,
                                 ttl_ms, &child);
  if (rc != 0 || child == nullptr) {
    int32_t emit = emit_ipc_event("runtime.ipc_delegation_denied", "denied",
                                  cap_failure_reason(rc), "ipc.delegate",
                                  resource, session_label(s->label));
    if (audit_blocks(emit)) return -NRQ_IPC_ERR_AUDIT;
    return rc != 0 ? rc : -NRQ_CAP_ERR_INVALID;
  }
  uint64_t id = 0;
  std::string label = delegation_label(s->label);
  bool inserted = false;
  bool limit_hit = false;
  {
    std::lock_guard<std::mutex> lock(s->delegate_mutex);
    int32_t session_state = terminal_error(s);
    if (session_state != 0) {
      (void)nrq_cap_release(child);
      return session_state;
    }
    if (s->delegations.size() >= NRQ_IPC_MAX_DELEGATIONS_PER_SESSION) {
      limit_hit = true;
    } else {
      for (int attempt = 0; attempt < 8; ++attempt) {
        uint8_t raw[8];
        if (nrq_crypto_random_bytes(raw, sizeof(raw)) != NRQ_CRYPTO_OK)
          break;
        uint64_t candidate = 0;
        for (int i = 0; i < 8; ++i)
          candidate = (candidate << 8) | raw[i];
        if (candidate == 0 || s->delegations.find(candidate) != s->delegations.end())
          continue;
        id = candidate;
        break;
      }
      if (id != 0) {
        try {
          s->delegations.emplace(
              id, Delegation{child, std::string(operation), label});
          inserted = true;
        } catch (...) {
          inserted = false;
        }
      }
    }
  }
  if (!inserted) {
    (void)nrq_cap_release(child);
    const char* reason = limit_hit ? "delegation_limit" : "delegation_id_failed";
    int32_t emit = emit_ipc_event("runtime.ipc_delegation_denied", "denied",
                                  reason, "ipc.delegate", resource,
                                  session_label(s->label));
    if (audit_blocks(emit)) return -NRQ_IPC_ERR_AUDIT;
    return limit_hit ? -NRQ_IPC_ERR_LIMIT : -NRQ_IPC_ERR_CRYPTO;
  }
  int32_t emit = emit_ipc_event("runtime.ipc_delegation_granted", "success",
                                "attenuated_child_bound", "ipc.delegate",
                                resource, label, ttl_ms);
  if (audit_blocks(emit)) {
    remove_delegation(s, id);
    return -NRQ_IPC_ERR_AUDIT;
  }
  *out_delegation_id = id;
  return 0;
}

int32_t nrq_ipc_session_delegation_status(void* session_handle,
                                          uint64_t delegation_id) {
  Session* s = session_from_handle(session_handle);
  if (s == nullptr) return -NRQ_IPC_ERR_INVALID;
  if (delegation_id == 0) return -NRQ_IPC_ERR_INVALID;
  expire_if_due(s);
  int32_t te = terminal_error(s);
  if (te != 0) return te;
  void* child = nullptr;
  {
    std::lock_guard<std::mutex> lock(s->delegate_mutex);
    auto it = s->delegations.find(delegation_id);
    if (it == s->delegations.end()) return -NRQ_IPC_ERR_DELEGATION;
    child = it->second.child;
  }
  int32_t status = nrq_cap_status(child);
  if (status != 0) {
    remove_delegation(s, delegation_id);
    return status;
  }
  return 0;
}

int32_t nrq_ipc_session_delegated_read(void* session_handle,
                                       uint64_t delegation_id,
                                       const char* path, uint8_t** out_data,
                                       size_t* out_len, int64_t timeout_ms) {
  if (out_data == nullptr || out_len == nullptr) return -NRQ_IPC_ERR_INVALID;
  *out_data = nullptr;
  *out_len = 0;
  Session* s = session_from_handle(session_handle);
  if (s == nullptr) return -NRQ_IPC_ERR_INVALID;
  if (path == nullptr) return -NRQ_IPC_ERR_INVALID;
  const size_t path_len = std::strlen(path);
  if (path_len == 0 || path_len > kMaxPathBytes)
    return -NRQ_IPC_ERR_INVALID;
  std::vector<uint8_t> request;
  int32_t rc = encode_deleg_read(delegation_id, std::string(path, path_len),
                                 request);
  if (rc != 0) return rc;
  return delegated_request(s, FrameType::DelegRead, request, delegation_id,
                           true, out_data, out_len, timeout_ms);
}

int32_t nrq_ipc_session_delegated_write(void* session_handle,
                                        uint64_t delegation_id,
                                        const char* path, const uint8_t* data,
                                        size_t len, int64_t timeout_ms) {
  Session* s = session_from_handle(session_handle);
  if (s == nullptr) return -NRQ_IPC_ERR_INVALID;
  if (path == nullptr) return -NRQ_IPC_ERR_INVALID;
  const size_t path_len = std::strlen(path);
  if (path_len == 0 || path_len > kMaxPathBytes)
    return -NRQ_IPC_ERR_INVALID;
  if (len != 0 && data == nullptr) return -NRQ_IPC_ERR_INVALID;
  const size_t max_payload = s->max_payload;
  std::vector<uint8_t> request;
  int32_t rc = encode_deleg_write(delegation_id, std::string(path, path_len),
                                  data, len, max_payload, request);
  if (rc != 0) return rc;
  uint8_t* unused = nullptr;
  size_t unused_len = 0;
  return delegated_request(s, FrameType::DelegWrite, request, delegation_id,
                           false, &unused, &unused_len, timeout_ms);
}

void nrq_ipc_free(void* pointer) { std::free(pointer); }

}  // extern "C"
