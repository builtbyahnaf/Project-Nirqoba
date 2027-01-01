// S8 Windows x64 IPC runtime tests: authenticated handshake, identity policy,
// integrity/replay/order/framing adversarial paths, rotation, expiry/revocation,
// concurrent sessions, capability mediation, session-bound delegation, isolated
// child communication/cleanup and S5 audit event/redaction checks.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include "test_harness.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "ipc_protocol.h"
#include "ipc_transport.h"
#include "nirqoba/runtime/audit.h"
#include "nirqoba/runtime/capability.h"
#include "nirqoba/runtime/crypto.h"
#include "nirqoba/runtime/ipc.h"
#include "nirqoba/runtime/isolation.h"
#include "nirqoba/runtime/process.h"

using namespace nirq::ipc;

namespace {

constexpr const char* kAuditKeyHex =
    "112233445566778899aabbccddeeff00112233445566778899aabbccddeeff00";
constexpr const char* kSecretPayloadMarker = "IPC_SECRET_PAYLOAD_MARKER_9f3a2";
constexpr const char* kFileSecretMarker = "IPC_FILE_SECRET_MARKER_71c4";

std::string g_audit_path;

struct IpcTestEnvironment {
  IpcTestEnvironment() {
    char temp[MAX_PATH + 1];
    const DWORD n = GetTempPathA(MAX_PATH, temp);
    std::string base(temp, n);
    g_audit_path = base + "nrq_ipc_audit_" +
                   std::to_string(static_cast<unsigned long>(GetCurrentProcessId())) +
                   ".jsonl";
    DeleteFileA(g_audit_path.c_str());
    _putenv_s("NIRQOBA_NVE_CAPABILITIES",
              "fs.read,fs.write,ipc.listen,ipc.connect");
    _putenv_s("NIRQOBA_AUDIT_PATH", g_audit_path.c_str());
    _putenv_s("NIRQOBA_AUDIT_KEY", kAuditKeyHex);
    _putenv_s("NIRQOBA_AUDIT_REQUIRED", "0");
    _putenv_s("NIRQOBA_AUDIT_SYNC", "1");
  }
};
IpcTestEnvironment g_test_environment;

std::array<uint8_t, 32> make_key(uint8_t base) {
  std::array<uint8_t, 32> key{};
  for (size_t i = 0; i < key.size(); ++i)
    key[i] = static_cast<uint8_t>(base + i * 13);
  return key;
}
const std::array<uint8_t, 32>& main_key() {
  static const std::array<uint8_t, 32> key = make_key(0x41);
  return key;
}
std::string key_hex(const uint8_t key[32]) {
  static const char hex[] = "0123456789abcdef";
  std::string out(64, '0');
  for (int i = 0; i < 32; ++i) {
    out[2 * i] = hex[key[i] >> 4];
    out[2 * i + 1] = hex[key[i] & 0x0f];
  }
  return out;
}

std::string unique_endpoint(const char* tag) {
  static std::atomic<int> counter{0};
  return std::string("nirqoba-ipc-") + tag + "-" +
         std::to_string(static_cast<unsigned long>(GetCurrentProcessId())) + "-" +
         std::to_string(counter.fetch_add(1));
}

void* make_trust(const uint8_t key[32], uint32_t flags = NRQ_IPC_TRUST_SAME_USER,
                 uint64_t expected_pid = 0, const char* expected_user = nullptr,
                 const char* expected_hash = nullptr) {
  void* trust = nullptr;
  const int32_t rc = nrq_ipc_trust_create(key, flags, expected_pid,
                                          expected_user, expected_hash, &trust);
  (void)rc;
  return trust;
}

struct Pair {
  void* server = nullptr;
  void* server_session = nullptr;
  void* client_session = nullptr;
};

void login_pair(const std::string& endpoint, Pair& out,
                uint64_t timeout_ms = 60000, uint32_t max_payload = 65536,
                uint32_t max_sessions = 16,
                const std::array<uint8_t, 32>& key = main_key()) {
  void* server_trust = nullptr;
  void* client_trust = nullptr;
  ASSERT_EQ(nrq_ipc_trust_create(key.data(), NRQ_IPC_TRUST_SAME_USER, 0,
                                 nullptr, nullptr, &server_trust),
            0);
  ASSERT_EQ(nrq_ipc_trust_create(key.data(), NRQ_IPC_TRUST_SAME_USER, 0,
                                 nullptr, nullptr, &client_trust),
            0);
  ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), server_trust, max_sessions,
                                  timeout_ms, max_payload, &out.server),
            0);
  int32_t client_rc = 999;
  std::thread client_thread([&] {
    client_rc = nrq_ipc_connect(endpoint.c_str(), client_trust, 5000,
                                &out.client_session);
  });
  int32_t accept_rc = 999;
  accept_rc = nrq_ipc_server_accept(out.server, 5000, &out.server_session);
  client_thread.join();
  nrq_ipc_trust_free(server_trust);
  nrq_ipc_trust_free(client_trust);
  ASSERT_EQ(accept_rc, 0);
  ASSERT_EQ(client_rc, 0);
  ASSERT_NE(out.server_session, nullptr);
  ASSERT_NE(out.client_session, nullptr);
}

void close_pair(Pair& pair) {
  if (pair.client_session != nullptr) {
    (void)nrq_ipc_session_close(pair.client_session);
    nrq_ipc_session_free(pair.client_session);
    pair.client_session = nullptr;
  }
  if (pair.server_session != nullptr) {
    (void)nrq_ipc_session_close(pair.server_session);
    nrq_ipc_session_free(pair.server_session);
    pair.server_session = nullptr;
  }
  if (pair.server != nullptr) {
    nrq_ipc_server_free(pair.server);
    pair.server = nullptr;
  }
}

void send_bytes(void* session, const std::string& text) {
  ASSERT_EQ(nrq_ipc_session_send(session,
                                 reinterpret_cast<const uint8_t*>(text.data()),
                                 text.size(), 5000),
            0);
}
std::string receive_string(void* session, int64_t timeout_ms = 5000) {
  uint8_t* data = nullptr;
  size_t len = 0;
  ASSERT_EQ(nrq_ipc_session_receive(session, &data, &len, timeout_ms), 0);
  std::string out;
  if (len != 0) out.assign(reinterpret_cast<const char*>(data), len);
  nrq_ipc_free(data);
  return out;
}

std::string temp_file_path(const char* tag) {
  static std::atomic<int> counter{0};
  char temp[MAX_PATH + 1];
  GetTempPathA(MAX_PATH, temp);
  return std::string(temp) + "nrq_ipc_" + tag + "_" +
         std::to_string(static_cast<unsigned long>(GetCurrentProcessId())) + "_" +
         std::to_string(counter.fetch_add(1)) + ".txt";
}
void write_text_file(const std::string& path, const std::string& text) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(text.data(), static_cast<std::streamsize>(text.size()));
}
std::string read_text_file(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}

// ---------------------------------------------------------------------------
// Raw adversarial peer helpers (transport + protocol only, no runtime session)
// ---------------------------------------------------------------------------

struct RawPeer {
  void* conn = nullptr;
  uint8_t c2s[32] = {};
  uint8_t s2c[32] = {};
  uint8_t sid[16] = {};
  uint64_t timeout_ms = 0;
  uint32_t max_payload = 0;
};

int32_t raw_send_hs(void* conn, const uint8_t key[32], FrameType type,
                    const std::vector<uint8_t>& payload) {
  FrameHeader h;
  h.type = type;
  h.flags = 0;
  h.epoch = 0;
  h.sequence = 0;
  std::memset(h.session_id, 0, sizeof(h.session_id));
  h.reserved = 0;
  std::vector<uint8_t> wire;
  int32_t rc = build_frame_wire(h, payload.data(), payload.size(),
                                kMaxHandshakePayloadBytes, wire);
  if (rc != 0) return rc;
  uint8_t mac[32];
  rc = handshake_frame_mac(key, wire.data(), wire.size(), mac);
  if (rc != 0) return rc;
  wire.insert(wire.end(), mac, mac + 32);
  return transport::write_all(conn, wire.data(), wire.size(), 5000);
}

int32_t raw_recv_hs(void* conn, const uint8_t key[32], FrameType expected,
                    std::vector<uint8_t>& payload) {
  payload.clear();
  uint8_t header_bytes[kHeaderBytes];
  size_t got = 0;
  int32_t rc = transport::read_exact(conn, header_bytes, kHeaderBytes, 5000,
                                     &got);
  if (rc != 0) return rc;
  FrameHeader h;
  if (decode_header(header_bytes, h) != DecodeStatus::Ok) return -NRQ_IPC_ERR_PROTOCOL;
  if (h.type != expected || h.epoch != 0 || h.sequence != 0 ||
      !zero_session_id(h.session_id))
    return -NRQ_IPC_ERR_PROTOCOL;
  if (h.payload_len > kMaxHandshakePayloadBytes) return -NRQ_IPC_ERR_OVERSIZED;
  std::vector<uint8_t> wire(kHeaderBytes + h.payload_len + 32);
  std::memcpy(wire.data(), header_bytes, kHeaderBytes);
  rc = transport::read_exact(conn, wire.data() + kHeaderBytes,
                             h.payload_len + 32, 5000, &got);
  if (rc != 0) return rc;
  uint8_t mac[32];
  rc = handshake_frame_mac(key, wire.data(), kHeaderBytes + h.payload_len, mac);
  if (rc != 0) return rc;
  if (!constant_time_equal(mac, wire.data() + kHeaderBytes + h.payload_len, 32))
    return -NRQ_IPC_ERR_AUTH;
  payload.assign(wire.begin() + kHeaderBytes,
                 wire.begin() + kHeaderBytes + h.payload_len);
  return 0;
}

int32_t raw_client_handshake(void* conn, const char* endpoint,
                             const uint8_t key[32], RawPeer& out) {
  transport::PeerIdentity self;
  if (transport::self_identity(self) != 0) return -NRQ_IPC_ERR_IDENTITY;
  HandshakeData hs;
  hs.endpoint = endpoint;
  hs.client = self;
  if (nrq_crypto_random_bytes(hs.client_nonce, 16) != NRQ_CRYPTO_OK)
    return -NRQ_IPC_ERR_CRYPTO;
  std::vector<uint8_t> payload;
  int32_t rc = encode_hello_payload(hs, payload);
  if (rc != 0) return rc;
  rc = raw_send_hs(conn, key, FrameType::Hello, payload);
  if (rc != 0) return rc;
  rc = raw_recv_hs(conn, key, FrameType::Challenge, payload);
  if (rc != 0) return rc;
  transport::PeerIdentity server_id;
  uint64_t timeout_ms = 0;
  uint32_t max_payload = 0;
  uint8_t server_proof[32];
  rc = decode_challenge_payload(payload.data(), payload.size(),
                                hs.server_nonce, server_id, timeout_ms,
                                max_payload, server_proof);
  if (rc != 0) return rc;
  hs.server = server_id;
  hs.timeout_ms = timeout_ms;
  hs.max_payload = max_payload;
  std::memcpy(hs.server_proof, server_proof, 32);
  uint8_t expected_proof[32];
  rc = compute_server_proof(key, hs, expected_proof);
  if (rc != 0) return rc;
  if (!constant_time_equal(expected_proof, server_proof, 32))
    return -NRQ_IPC_ERR_AUTH;
  rc = compute_client_proof(key, hs, hs.client_proof);
  if (rc != 0) return rc;
  rc = derive_session_material(key, hs);
  if (rc != 0) return rc;
  payload.clear();
  rc = encode_client_auth_payload(hs.client_proof, payload);
  if (rc == 0) rc = raw_send_hs(conn, key, FrameType::ClientAuth, payload);
  if (rc != 0) return rc;
  rc = raw_recv_hs(conn, key, FrameType::Ready, payload);
  if (rc != 0) return rc;
  uint8_t ready_sid[16];
  uint64_t ready_timeout = 0;
  uint32_t ready_max = 0;
  rc = decode_ready_payload(payload.data(), payload.size(), ready_sid,
                            ready_timeout, ready_max);
  if (rc != 0) return rc;
  if (!constant_time_equal(ready_sid, hs.session_id, 16) ||
      ready_timeout != timeout_ms || ready_max != max_payload)
    return -NRQ_IPC_ERR_AUTH;
  std::memcpy(out.c2s, hs.c2s_key, 32);
  std::memcpy(out.s2c, hs.s2c_key, 32);
  std::memcpy(out.sid, hs.session_id, 16);
  out.timeout_ms = timeout_ms;
  out.max_payload = max_payload;
  return 0;
}

int32_t raw_send_frame(void* conn, const RawPeer& peer, const uint8_t key[32],
                       FrameType type, const uint8_t* payload, size_t len,
                       uint16_t epoch, uint64_t seq, int tamper_at = -1,
                       const uint8_t* sid_override = nullptr) {
  FrameHeader h;
  h.version = 1;
  h.type = type;
  h.flags = 0;
  h.epoch = epoch;
  h.sequence = seq;
  std::memcpy(h.session_id, sid_override != nullptr ? sid_override : peer.sid,
              16);
  h.reserved = 0;
  std::vector<uint8_t> wire;
  int32_t rc = build_frame_wire(h, payload, len, NRQ_IPC_MAX_PAYLOAD_BYTES,
                                wire);
  if (rc != 0) return rc;
  uint8_t mac[32];
  rc = raw_session_frame_mac(key, wire.data(), wire.size(), mac);
  if (rc != 0) return rc;
  wire.insert(wire.end(), mac, mac + 32);
  if (tamper_at >= 0 && static_cast<size_t>(tamper_at) < len)
    wire[kHeaderBytes + static_cast<size_t>(tamper_at)] ^= 0x01;
  return transport::write_all(conn, wire.data(), wire.size(), 5000);
}

int32_t raw_send_raw_header(void* conn, uint16_t version, FrameType type,
                            uint16_t flags, uint16_t epoch, uint64_t seq,
                            const uint8_t sid[16], uint32_t payload_len,
                            uint32_t reserved) {
  FrameHeader h;
  h.version = version;
  h.type = type;
  h.flags = flags;
  h.epoch = epoch;
  h.sequence = seq;
  std::memcpy(h.session_id, sid, 16);
  h.payload_len = payload_len;
  h.reserved = reserved;
  uint8_t bytes[kHeaderBytes];
  encode_header(h, bytes);
  std::vector<uint8_t> wire(bytes, bytes + kHeaderBytes);
  wire.resize(kHeaderBytes + 32, 0);
  return transport::write_all(conn, wire.data(), wire.size(), 5000);
}

int32_t raw_recv_frame(void* conn, const uint8_t key[32], FrameHeader& out_h,
                       std::vector<uint8_t>& payload) {
  uint8_t header_bytes[kHeaderBytes];
  size_t got = 0;
  int32_t rc = transport::read_exact(conn, header_bytes, kHeaderBytes, 5000,
                                     &got);
  if (rc != 0) return rc;
  FrameHeader h;
  if (decode_header(header_bytes, h) != DecodeStatus::Ok)
    return -NRQ_IPC_ERR_PROTOCOL;
  std::vector<uint8_t> wire(kHeaderBytes + h.payload_len + 32);
  std::memcpy(wire.data(), header_bytes, kHeaderBytes);
  rc = transport::read_exact(conn, wire.data() + kHeaderBytes,
                             h.payload_len + 32, 5000, &got);
  if (rc != 0) return rc;
  uint8_t mac[32];
  rc = raw_session_frame_mac(key, wire.data(), kHeaderBytes + h.payload_len, mac);
  if (rc != 0) return rc;
  if (!constant_time_equal(mac, wire.data() + kHeaderBytes + h.payload_len, 32))
    return -NRQ_IPC_ERR_AUTH;
  payload.assign(wire.begin() + kHeaderBytes,
                 wire.begin() + kHeaderBytes + h.payload_len);
  out_h = h;
  return 0;
}

struct RawOpen {
  int32_t connect_rc = 0;
  int32_t accept_rc = 0;
  int32_t handshake_rc = 0;
  void* server_session = nullptr;
  RawPeer peer;
};

RawOpen open_raw_session(void* server, const std::string& endpoint,
                         const uint8_t key[32]) {
  RawOpen r;
  r.connect_rc = transport::connect_endpoint(endpoint, 3000, &r.peer.conn);
  if (r.connect_rc != 0) return r;
  std::thread accept_thread([&] {
    r.accept_rc = nrq_ipc_server_accept(server, 5000, &r.server_session);
  });
  r.handshake_rc =
      raw_client_handshake(r.peer.conn, endpoint.c_str(), key, r.peer);
  accept_thread.join();
  return r;
}
void free_raw_session(RawOpen& r) {
  if (r.server_session != nullptr) {
    (void)nrq_ipc_session_close(r.server_session);
    nrq_ipc_session_free(r.server_session);
    r.server_session = nullptr;
  }
  if (r.peer.conn != nullptr) {
    transport::free_connection(r.peer.conn);
    r.peer.conn = nullptr;
  }
}

std::string helper_executable_path() {
  char exe[MAX_PATH + 1];
  const DWORD n = GetModuleFileNameA(nullptr, exe, MAX_PATH);
  std::string path(exe, n);
  const size_t slash = path.find_last_of('\\');
  if (slash == std::string::npos) return "nirqoba_ipc_isolated_peer.exe";
  return path.substr(0, slash + 1) + "nirqoba_ipc_isolated_peer.exe";
}

template <typename Action>
int run_delegation_client_op(void* server_session, void* client_session,
                             Action action) {
  int32_t recv_rc = 999;
  std::string received;
  std::thread server_thread([&] {
    uint8_t* data = nullptr;
    size_t len = 0;
    recv_rc = nrq_ipc_session_receive(server_session, &data, &len, 5000);
    if (recv_rc == 0 && data != nullptr)
      received.assign(reinterpret_cast<const char*>(data), len);
    nrq_ipc_free(data);
  });
  const int32_t action_rc = action();
  const int32_t sync_rc = nrq_ipc_session_send(
      client_session, reinterpret_cast<const uint8_t*>("sync"), 4, 5000);
  server_thread.join();
  ASSERT_EQ(sync_rc, 0);
  ASSERT_EQ(recv_rc, 0);
  ASSERT_EQ(received, std::string("sync"));
  return action_rc;
}

}  // namespace

TEST(ipc_runtime, abi_validation_and_closed_endpoint) {
  ASSERT_EQ(nrq_ipc_available(), 1);
  const uint32_t g = nrq_ipc_guarantees();
  ASSERT_NE(g & NRQ_IPC_GUARANTEE_LOCAL_ONLY, 0u);
  ASSERT_NE(g & NRQ_IPC_GUARANTEE_PEER_CREDENTIALS, 0u);
  ASSERT_NE(g & NRQ_IPC_GUARANTEE_HANDSHAKE_AUTH, 0u);
  ASSERT_NE(g & NRQ_IPC_GUARANTEE_MESSAGE_INTEGRITY, 0u);
  ASSERT_NE(g & NRQ_IPC_GUARANTEE_REPLAY_PROTECTION, 0u);
  ASSERT_NE(g & NRQ_IPC_GUARANTEE_KEY_ROTATION, 0u);
  ASSERT_NE(g & NRQ_IPC_GUARANTEE_CAPABILITY_DELEGATION, 0u);

  const std::array<uint8_t, 32>& key = main_key();
  void* trust = nullptr;
  ASSERT_EQ(nrq_ipc_trust_create(nullptr, 0, 0, nullptr, nullptr, &trust),
            -NRQ_IPC_ERR_INVALID);
  uint32_t bad_flags = 0x80;
  ASSERT_EQ(nrq_ipc_trust_create(key.data(), bad_flags, 0, nullptr, nullptr,
                                 &trust),
            -NRQ_IPC_ERR_INVALID);
  ASSERT_EQ(nrq_ipc_trust_create(key.data(), 0, 0, nullptr, "not-a-hash",
                                 &trust),
            -NRQ_IPC_ERR_INVALID);
  ASSERT_EQ(nrq_ipc_trust_create(key.data(), 0, 0, "bad user", nullptr, &trust),
            -NRQ_IPC_ERR_INVALID);
  ASSERT_EQ(nrq_ipc_trust_create(key.data(), 0, 0, nullptr, nullptr, &trust), 0);
  ASSERT_NE(trust, nullptr);

  const std::string endpoint = unique_endpoint("invalid");
  void* server = nullptr;
  ASSERT_EQ(nrq_ipc_server_create("bad", trust, 0, 0, 0, &server),
            -NRQ_IPC_ERR_INVALID);
  ASSERT_EQ(nrq_ipc_server_create("nirqoba-bad char", trust, 0, 0, 0, &server),
            -NRQ_IPC_ERR_INVALID);
  ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), trust, 257, 0, 0, &server),
            -NRQ_IPC_ERR_INVALID);
  ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), trust, 1,
                                  NRQ_IPC_MAX_SESSION_TIMEOUT_MS + 1, 0,
                                  &server),
            -NRQ_IPC_ERR_INVALID);
  ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), trust, 1, 0,
                                  NRQ_IPC_MAX_PAYLOAD_BYTES + 1, &server),
            -NRQ_IPC_ERR_INVALID);
  ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), nullptr, 0, 0, 0, &server),
            -NRQ_IPC_ERR_INVALID);
  ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), trust, 0, 0, 0, &server), 0);
  ASSERT_NE(server, nullptr);
  ASSERT_EQ(nrq_ipc_server_close(server), 0);
  ASSERT_EQ(nrq_ipc_server_close(server), 0);
  // Closed endpoint: accept fails closed and connect fails rather than hanging.
  void* session = nullptr;
  ASSERT_EQ(nrq_ipc_server_accept(server, 0, &session), -NRQ_IPC_ERR_CLOSED);
  const int32_t closed_connect =
      nrq_ipc_connect(endpoint.c_str(), trust, 80, &session);
  ASSERT_TRUE(closed_connect != 0);
  ASSERT_EQ(session, nullptr);
  nrq_ipc_server_free(server);
  nrq_ipc_trust_free(trust);
}

TEST(ipc_runtime, authenticated_session_binary_empty_limits_and_identity) {
  const std::string endpoint = unique_endpoint("basic");
  Pair pair;
  login_pair(endpoint, pair, 60000, 128, 2);

  uint8_t sid_server[16];
  uint8_t sid_client[16];
  ASSERT_EQ(nrq_ipc_session_id(pair.server_session, sid_server), 0);
  ASSERT_EQ(nrq_ipc_session_id(pair.client_session, sid_client), 0);
  ASSERT_EQ(std::memcmp(sid_server, sid_client, 16), 0);

  uint64_t pid = 0;
  char user[128];
  char hash[65];
  ASSERT_EQ(nrq_ipc_session_peer_identity(pair.server_session, &pid, user,
                                          sizeof(user), hash, sizeof(hash)),
            0);
  ASSERT_EQ(pid, static_cast<uint64_t>(GetCurrentProcessId()));
  ASSERT_TRUE(std::strlen(user) > 0);
  ASSERT_EQ(std::strlen(hash), size_t{64});
  for (char c : std::string(hash)) {
    ASSERT_TRUE((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'));
  }
  uint32_t server_flags = 0;
  ASSERT_EQ(nrq_ipc_session_status(pair.server_session, &server_flags, nullptr,
                                   nullptr, nullptr, nullptr),
            0);
  ASSERT_NE(server_flags & NRQ_IPC_STATUS_ESTABLISHED, 0u);
  ASSERT_NE(server_flags & NRQ_IPC_STATUS_SERVER, 0u);

  // Binary, empty, zero-length and maximum-payload messages both ways.
  const uint8_t binary[] = {0x00, 0x01, 0xff, 0x7f, 0x00, 'N', 'R', 'Q', 'I'};
  ASSERT_EQ(nrq_ipc_session_send(pair.server_session, binary,
                                 sizeof(binary), 5000),
            0);
  uint8_t* data = nullptr;
  size_t len = 0;
  ASSERT_EQ(nrq_ipc_session_receive(pair.client_session, &data, &len, 5000), 0);
  ASSERT_EQ(len, sizeof(binary));
  ASSERT_EQ(std::memcmp(data, binary, sizeof(binary)), 0);
  nrq_ipc_free(data);

  ASSERT_EQ(nrq_ipc_session_send(pair.client_session, nullptr, 0, 5000), 0);
  data = nullptr;
  len = 99;
  ASSERT_EQ(nrq_ipc_session_receive(pair.server_session, &data, &len, 5000), 0);
  ASSERT_EQ(len, size_t{0});
  nrq_ipc_free(data);

  std::vector<uint8_t> maximum(128, 0x5a);
  ASSERT_EQ(nrq_ipc_session_send(pair.client_session, maximum.data(),
                                 maximum.size(), 5000),
            0);
  data = nullptr;
  len = 0;
  ASSERT_EQ(nrq_ipc_session_receive(pair.server_session, &data, &len, 5000), 0);
  ASSERT_EQ(len, maximum.size());
  ASSERT_EQ(std::memcmp(data, maximum.data(), maximum.size()), 0);
  nrq_ipc_free(data);
  maximum.push_back(1);
  ASSERT_EQ(nrq_ipc_session_send(pair.client_session, maximum.data(),
                                 maximum.size(), 5000),
            -NRQ_IPC_ERR_OVERSIZED);
  // Poll with no data returns timeout and leaves the session alive.
  data = nullptr;
  len = 0;
  ASSERT_EQ(nrq_ipc_session_receive(pair.client_session, &data, &len, 0),
            -NRQ_IPC_ERR_TIMEOUT);

  send_bytes(pair.server_session, std::string("marker-") + kSecretPayloadMarker);
  ASSERT_EQ(receive_string(pair.client_session),
            std::string("marker-") + kSecretPayloadMarker);

  uint64_t send_seq = 0;
  uint64_t recv_seq = 0;
  uint32_t epoch = 0;
  int32_t last_error = 0;
  ASSERT_EQ(nrq_ipc_session_status(pair.server_session, nullptr, &send_seq,
                                   &recv_seq, &epoch, &last_error),
            0);
  ASSERT_EQ(send_seq, uint64_t{2});
  ASSERT_EQ(recv_seq, uint64_t{2});
  ASSERT_EQ(epoch, uint32_t{1});
  ASSERT_EQ(last_error, int32_t{0});

  // Graceful close sends an authenticated CLOSE frame.
  ASSERT_EQ(nrq_ipc_session_close(pair.server_session), 0);
  ASSERT_EQ(nrq_ipc_session_close(pair.server_session), 0);
  data = nullptr;
  len = 0;
  ASSERT_EQ(nrq_ipc_session_receive(pair.client_session, &data, &len, 5000),
            -NRQ_IPC_ERR_CLOSED);
  uint32_t flags = 0;
  ASSERT_EQ(nrq_ipc_session_status(pair.client_session, &flags, nullptr,
                                   nullptr, nullptr, &last_error),
            0);
  ASSERT_NE(flags & NRQ_IPC_STATUS_PEER_CLOSED, 0u);
  ASSERT_NE(flags & NRQ_IPC_STATUS_CLOSED, 0u);
  ASSERT_EQ(last_error, int32_t{-NRQ_IPC_ERR_CLOSED});
  nrq_ipc_session_free(pair.server_session);
  pair.server_session = nullptr;
  nrq_ipc_server_free(pair.server);
  pair.server = nullptr;
  nrq_ipc_session_free(pair.client_session);
  pair.client_session = nullptr;
}

TEST(ipc_runtime, wrong_key_policy_mismatch_and_pinned_identity) {
  const std::array<uint8_t, 32> key_a = make_key(0x10);
  const std::array<uint8_t, 32> key_b = make_key(0x70);
  // Wrong channel key: both sides fail authentication.
  {
    const std::string endpoint = unique_endpoint("wrongkey");
    void* st = make_trust(key_a.data());
    void* ct = make_trust(key_b.data());
    ASSERT_NE(st, nullptr);
    ASSERT_NE(ct, nullptr);
    void* server = nullptr;
    ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), st, 2, 5000, 1024,
                                    &server),
              0);
    int32_t accept_rc = 999;
    int32_t connect_rc = 999;
    std::thread t([&] {
      connect_rc = nrq_ipc_connect(endpoint.c_str(), ct, 3000, nullptr);
    });
    // Use a real out pointer in a second attempt below; this call validates
    // argument handling without creating a session.
    t.join();
    ASSERT_EQ(connect_rc, -NRQ_IPC_ERR_INVALID);
    void* client_session = nullptr;
    std::thread t2([&] {
      connect_rc =
          nrq_ipc_connect(endpoint.c_str(), ct, 3000, &client_session);
    });
    void* server_session = nullptr;
    accept_rc = nrq_ipc_server_accept(server, 3000, &server_session);
    t2.join();
    ASSERT_EQ(accept_rc, -NRQ_IPC_ERR_AUTH);
    ASSERT_EQ(connect_rc, -NRQ_IPC_ERR_AUTH);
    ASSERT_EQ(server_session, nullptr);
    ASSERT_EQ(client_session, nullptr);
    nrq_ipc_server_free(server);
    nrq_ipc_trust_free(st);
    nrq_ipc_trust_free(ct);
  }
  // Server identity policy mismatch (pinned PID).
  {
    const std::string endpoint = unique_endpoint("pidpin");
    void* st = make_trust(key_a.data(), NRQ_IPC_TRUST_SAME_USER,
                          static_cast<uint64_t>(GetCurrentProcessId()) + 12345u);
    void* ct = make_trust(key_a.data());
    ASSERT_NE(st, nullptr);
    ASSERT_NE(ct, nullptr);
    void* server = nullptr;
    ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), st, 2, 5000, 1024,
                                    &server),
              0);
    void* client_session = nullptr;
    int32_t connect_rc = 999;
    std::thread t([&] {
      connect_rc =
          nrq_ipc_connect(endpoint.c_str(), ct, 3000, &client_session);
    });
    void* server_session = nullptr;
    const int32_t accept_rc =
        nrq_ipc_server_accept(server, 3000, &server_session);
    t.join();
    ASSERT_EQ(accept_rc, -NRQ_IPC_ERR_POLICY);
    ASSERT_EQ(server_session, nullptr);
    ASSERT_TRUE(connect_rc != 0);
    ASSERT_EQ(client_session, nullptr);
    nrq_ipc_server_free(server);
    nrq_ipc_trust_free(st);
    nrq_ipc_trust_free(ct);
  }
  // Client identity policy mismatch (pinned wrong executable hash).
  {
    const std::string endpoint = unique_endpoint("hashpin");
    void* st = make_trust(key_a.data());
    std::string zeros(64, '0');
    void* ct = make_trust(key_a.data(), NRQ_IPC_TRUST_SAME_USER, 0, nullptr,
                          zeros.c_str());
    ASSERT_NE(st, nullptr);
    ASSERT_NE(ct, nullptr);
    void* server = nullptr;
    ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), st, 2, 5000, 1024,
                                    &server),
              0);
    int32_t connect_rc = 999;
    std::thread t([&] {
      void* s = nullptr;
      connect_rc = nrq_ipc_connect(endpoint.c_str(), ct, 3000, &s);
    });
    void* server_session = nullptr;
    const int32_t accept_rc =
        nrq_ipc_server_accept(server, 3000, &server_session);
    t.join();
    ASSERT_EQ(connect_rc, -NRQ_IPC_ERR_POLICY);
    ASSERT_TRUE(accept_rc != 0);
    ASSERT_EQ(server_session, nullptr);
    nrq_ipc_server_free(server);
    nrq_ipc_trust_free(st);
    nrq_ipc_trust_free(ct);
  }
  // Correct pinned PID succeeds.
  {
    const std::string endpoint = unique_endpoint("pinnedok");
    void* st = make_trust(key_a.data(), NRQ_IPC_TRUST_SAME_USER,
                          static_cast<uint64_t>(GetCurrentProcessId()));
    void* ct = make_trust(key_a.data(), NRQ_IPC_TRUST_SAME_USER,
                          static_cast<uint64_t>(GetCurrentProcessId()));
    ASSERT_NE(st, nullptr);
    ASSERT_NE(ct, nullptr);
    void* server = nullptr;
    ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), st, 2, 5000, 1024,
                                    &server),
              0);
    void* client_session = nullptr;
    int32_t connect_rc = 999;
    std::thread t([&] {
      connect_rc =
          nrq_ipc_connect(endpoint.c_str(), ct, 3000, &client_session);
    });
    void* server_session = nullptr;
    const int32_t accept_rc =
        nrq_ipc_server_accept(server, 3000, &server_session);
    t.join();
    ASSERT_EQ(accept_rc, 0);
    ASSERT_EQ(connect_rc, 0);
    send_bytes(client_session, "pinned");
    uint8_t* d = nullptr;
    size_t l = 0;
    ASSERT_EQ(nrq_ipc_session_receive(server_session, &d, &l, 3000), 0);
    ASSERT_EQ(std::string(reinterpret_cast<char*>(d), l), std::string("pinned"));
    nrq_ipc_free(d);
    nrq_ipc_session_free(client_session);
    nrq_ipc_session_close(server_session);
    nrq_ipc_session_free(server_session);
    nrq_ipc_server_free(server);
    nrq_ipc_trust_free(st);
    nrq_ipc_trust_free(ct);
  }
}

TEST(ipc_runtime, raw_peer_substitution_identity_and_bad_proof) {
  const std::array<uint8_t, 32>& key = main_key();
  // Forged identity payload with a valid channel-key MAC.
  {
    const std::string endpoint = unique_endpoint("rawid");
    void* trust = make_trust(key.data());
    void* server = nullptr;
    ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), trust, 2, 5000, 1024,
                                    &server),
              0);
    void* conn = nullptr;
    ASSERT_EQ(transport::connect_endpoint(endpoint, 3000, &conn), 0);
    int32_t accept_rc = 999;
    std::thread t([&] {
      void* s = nullptr;
      accept_rc = nrq_ipc_server_accept(server, 3000, &s);
    });
    transport::PeerIdentity self;
    ASSERT_EQ(transport::self_identity(self), 0);
    HandshakeData hs;
    hs.endpoint = endpoint;
    hs.client = self;
    hs.client.pid += 1;  // claimed identity differs from OS credentials
    ASSERT_EQ(nrq_crypto_random_bytes(hs.client_nonce, 16), NRQ_CRYPTO_OK);
    std::vector<uint8_t> payload;
    ASSERT_EQ(encode_hello_payload(hs, payload), 0);
    ASSERT_EQ(raw_send_hs(conn, key.data(), FrameType::Hello, payload), 0);
    t.join();
    ASSERT_EQ(accept_rc, -NRQ_IPC_ERR_AUTH);
    transport::free_connection(conn);
    nrq_ipc_server_free(server);
    nrq_ipc_trust_free(trust);
  }
  // Correct identity, wrong endpoint name in HELLO.
  {
    const std::string endpoint = unique_endpoint("rawep");
    void* trust = make_trust(key.data());
    void* server = nullptr;
    ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), trust, 2, 5000, 1024,
                                    &server),
              0);
    void* conn = nullptr;
    ASSERT_EQ(transport::connect_endpoint(endpoint, 3000, &conn), 0);
    int32_t accept_rc = 999;
    std::thread t([&] {
      void* s = nullptr;
      accept_rc = nrq_ipc_server_accept(server, 3000, &s);
    });
    transport::PeerIdentity self;
    ASSERT_EQ(transport::self_identity(self), 0);
    HandshakeData hs;
    hs.endpoint = "nirqoba-other-endpoint";
    hs.client = self;
    ASSERT_EQ(nrq_crypto_random_bytes(hs.client_nonce, 16), NRQ_CRYPTO_OK);
    std::vector<uint8_t> payload;
    ASSERT_EQ(encode_hello_payload(hs, payload), 0);
    ASSERT_EQ(raw_send_hs(conn, key.data(), FrameType::Hello, payload), 0);
    t.join();
    ASSERT_EQ(accept_rc, -NRQ_IPC_ERR_AUTH);
    transport::free_connection(conn);
    nrq_ipc_server_free(server);
    nrq_ipc_trust_free(trust);
  }
  // Valid HELLO, received CHALLENGE, forged ClientAuth proof.
  {
    const std::string endpoint = unique_endpoint("rawproof");
    void* trust = make_trust(key.data());
    void* server = nullptr;
    ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), trust, 2, 5000, 1024,
                                    &server),
              0);
    void* conn = nullptr;
    ASSERT_EQ(transport::connect_endpoint(endpoint, 3000, &conn), 0);
    int32_t accept_rc = 999;
    std::thread t([&] {
      void* s = nullptr;
      accept_rc = nrq_ipc_server_accept(server, 3000, &s);
    });
    transport::PeerIdentity self;
    ASSERT_EQ(transport::self_identity(self), 0);
    HandshakeData hs;
    hs.endpoint = endpoint;
    hs.client = self;
    ASSERT_EQ(nrq_crypto_random_bytes(hs.client_nonce, 16), NRQ_CRYPTO_OK);
    std::vector<uint8_t> payload;
    ASSERT_EQ(encode_hello_payload(hs, payload), 0);
    ASSERT_EQ(raw_send_hs(conn, key.data(), FrameType::Hello, payload), 0);
    ASSERT_EQ(raw_recv_hs(conn, key.data(), FrameType::Challenge, payload), 0);
    uint8_t proof[32];
    std::memset(proof, 0x5a, sizeof(proof));
    payload.clear();
    ASSERT_EQ(encode_client_auth_payload(proof, payload), 0);
    ASSERT_EQ(raw_send_hs(conn, key.data(), FrameType::ClientAuth, payload), 0);
    t.join();
    ASSERT_EQ(accept_rc, -NRQ_IPC_ERR_AUTH);
    transport::free_connection(conn);
    nrq_ipc_server_free(server);
    nrq_ipc_trust_free(trust);
  }
  // Unsupported handshake protocol version fails closed.
  {
    const std::string endpoint = unique_endpoint("rawver");
    void* trust = make_trust(key.data());
    void* server = nullptr;
    ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), trust, 2, 5000, 1024,
                                    &server),
              0);
    void* conn = nullptr;
    ASSERT_EQ(transport::connect_endpoint(endpoint, 3000, &conn), 0);
    int32_t accept_rc = 999;
    std::thread t([&] {
      void* s = nullptr;
      accept_rc = nrq_ipc_server_accept(server, 3000, &s);
    });
    uint8_t zeros[16] = {};
    ASSERT_EQ(raw_send_raw_header(conn, 2, FrameType::Hello, 0, 0, 0, zeros, 0,
                                  0),
              0);
    t.join();
    ASSERT_EQ(accept_rc, -NRQ_IPC_ERR_UNSUPPORTED);
    transport::free_connection(conn);
    nrq_ipc_server_free(server);
    nrq_ipc_trust_free(trust);
  }
}

TEST(ipc_runtime, raw_peer_tamper_integrity_failure) {
  const std::array<uint8_t, 32>& key = main_key();
  const std::string endpoint = unique_endpoint("tamper");
  void* trust = make_trust(key.data());
  void* server = nullptr;
  ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), trust, 2, 5000, 256,
                                  &server),
              0);
  RawOpen r = open_raw_session(server, endpoint, key.data());
  ASSERT_EQ(r.connect_rc, 0);
  ASSERT_EQ(r.handshake_rc, 0);
  ASSERT_EQ(r.accept_rc, 0);
  ASSERT_NE(r.server_session, nullptr);

  const char* good = "valid-data";
  ASSERT_EQ(raw_send_frame(r.peer.conn, r.peer, r.peer.c2s, FrameType::Data,
                           reinterpret_cast<const uint8_t*>(good),
                           std::strlen(good), 1, 1),
            0);
  uint8_t* data = nullptr;
  size_t len = 0;
  ASSERT_EQ(nrq_ipc_session_receive(r.server_session, &data, &len, 3000), 0);
  ASSERT_EQ(std::string(reinterpret_cast<char*>(data), len),
            std::string(good));
  nrq_ipc_free(data);

  const char* tampered = "secret-payload-to-tamper";
  ASSERT_EQ(raw_send_frame(r.peer.conn, r.peer, r.peer.c2s, FrameType::Data,
                           reinterpret_cast<const uint8_t*>(tampered),
                           std::strlen(tampered), 1, 2, 3),
            0);
  ASSERT_EQ(nrq_ipc_session_receive(r.server_session, &data, &len, 3000),
            -NRQ_IPC_ERR_INTEGRITY);
  uint32_t flags = 0;
  uint64_t recv_seq = 0;
  uint32_t epoch = 0;
  int32_t last_error = 0;
  ASSERT_EQ(nrq_ipc_session_status(r.server_session, &flags, nullptr,
                                   &recv_seq, &epoch, &last_error),
            0);
  ASSERT_NE(flags & NRQ_IPC_STATUS_FAILED, 0u);
  ASSERT_NE(flags & NRQ_IPC_STATUS_CLOSED, 0u);
  ASSERT_EQ(flags & NRQ_IPC_STATUS_ESTABLISHED, 0u);
  ASSERT_EQ(last_error, -NRQ_IPC_ERR_INTEGRITY);
  ASSERT_EQ(recv_seq, uint64_t{1});  // rejected frame never advanced sequence
  ASSERT_EQ(nrq_ipc_session_send(r.server_session,
                                 reinterpret_cast<const uint8_t*>("x"), 1, 1000),
            -NRQ_IPC_ERR_INTEGRITY);
  free_raw_session(r);
  nrq_ipc_server_free(server);
  nrq_ipc_trust_free(trust);
}

TEST(ipc_runtime, raw_peer_replay_duplicate_order_and_stale_epoch) {
  const std::array<uint8_t, 32>& key = main_key();
  // Duplicate sequence.
  {
    const std::string endpoint = unique_endpoint("replay");
    void* trust = make_trust(key.data());
    void* server = nullptr;
    ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), trust, 2, 5000, 1024,
                                    &server),
              0);
    RawOpen r = open_raw_session(server, endpoint, key.data());
    ASSERT_EQ(r.handshake_rc, 0);
    ASSERT_EQ(r.accept_rc, 0);
    const char* msg = "once";
    ASSERT_EQ(raw_send_frame(r.peer.conn, r.peer, r.peer.c2s, FrameType::Data,
                             reinterpret_cast<const uint8_t*>(msg), 4, 1, 1),
              0);
    uint8_t* d = nullptr;
    size_t l = 0;
    ASSERT_EQ(nrq_ipc_session_receive(r.server_session, &d, &l, 3000), 0);
    nrq_ipc_free(d);
    ASSERT_EQ(raw_send_frame(r.peer.conn, r.peer, r.peer.c2s, FrameType::Data,
                             reinterpret_cast<const uint8_t*>(msg), 4, 1, 1),
              0);
    d = nullptr;
    l = 0;
    ASSERT_EQ(nrq_ipc_session_receive(r.server_session, &d, &l, 3000),
              -NRQ_IPC_ERR_REPLAY);
    uint32_t flags = 0;
    int32_t last = 0;
    ASSERT_EQ(nrq_ipc_session_status(r.server_session, &flags, nullptr,
                                     nullptr, nullptr, &last),
              0);
    ASSERT_NE(flags & NRQ_IPC_STATUS_FAILED, 0u);
    ASSERT_EQ(last, -NRQ_IPC_ERR_REPLAY);
    free_raw_session(r);
    nrq_ipc_server_free(server);
    nrq_ipc_trust_free(trust);
  }
  // Forward gap / out-of-order.
  {
    const std::string endpoint = unique_endpoint("order");
    void* trust = make_trust(key.data());
    void* server = nullptr;
    ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), trust, 2, 5000, 1024,
                                    &server),
              0);
    RawOpen r = open_raw_session(server, endpoint, key.data());
    ASSERT_EQ(r.handshake_rc, 0);
    ASSERT_EQ(r.accept_rc, 0);
    const char* msg = "skip";
    ASSERT_EQ(raw_send_frame(r.peer.conn, r.peer, r.peer.c2s, FrameType::Data,
                             reinterpret_cast<const uint8_t*>(msg), 4, 1, 2),
              0);
    uint8_t* d = nullptr;
    size_t l = 0;
    ASSERT_EQ(nrq_ipc_session_receive(r.server_session, &d, &l, 3000),
              -NRQ_IPC_ERR_ORDER);
    uint32_t flags = 0;
    int32_t last = 0;
    ASSERT_EQ(nrq_ipc_session_status(r.server_session, &flags, nullptr,
                                     nullptr, nullptr, &last),
              0);
    ASSERT_NE(flags & NRQ_IPC_STATUS_FAILED, 0u);
    ASSERT_EQ(last, -NRQ_IPC_ERR_ORDER);
    free_raw_session(r);
    nrq_ipc_server_free(server);
    nrq_ipc_trust_free(trust);
  }
  // Stale epoch with a valid MAC under the current key is rejected as replay.
  {
    const std::string endpoint = unique_endpoint("epoch");
    void* trust = make_trust(key.data());
    void* server = nullptr;
    ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), trust, 2, 5000, 1024,
                                    &server),
              0);
    RawOpen r = open_raw_session(server, endpoint, key.data());
    ASSERT_EQ(r.handshake_rc, 0);
    ASSERT_EQ(r.accept_rc, 0);
    const char* msg = "old-epoch";
    ASSERT_EQ(raw_send_frame(r.peer.conn, r.peer, r.peer.c2s, FrameType::Data,
                             reinterpret_cast<const uint8_t*>(msg), 9, 0, 1),
              0);
    uint8_t* d = nullptr;
    size_t l = 0;
    ASSERT_EQ(nrq_ipc_session_receive(r.server_session, &d, &l, 3000),
              -NRQ_IPC_ERR_REPLAY);
    free_raw_session(r);
    nrq_ipc_server_free(server);
    nrq_ipc_trust_free(trust);
  }
}

TEST(ipc_runtime, raw_peer_malformed_oversized_and_session_mismatch) {
  const std::array<uint8_t, 32>& key = main_key();
  struct Case {
    const char* tag;
    int mode;
  };
  const Case cases[] = {
      {"ver", 0},        {"big", 1},       {"huge", 2},
      {"flags", 3},      {"reserved", 4},   {"sid", 5},
      {"handshake", 6},  {"seqmax", 7},
  };
  for (const Case& c : cases) {
    const std::string endpoint = unique_endpoint(c.tag);
    void* trust = make_trust(key.data());
    void* server = nullptr;
    ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), trust, 2, 5000, 256,
                                    &server),
              0);
    RawOpen r = open_raw_session(server, endpoint, key.data());
    ASSERT_EQ(r.handshake_rc, 0);
    ASSERT_EQ(r.accept_rc, 0);
    int32_t expected = -NRQ_IPC_ERR_PROTOCOL;
    if (c.mode == 0) {
      ASSERT_EQ(raw_send_raw_header(r.peer.conn, 2, FrameType::Data, 0, 1, 1,
                                    r.peer.sid, 0, 0),
                0);
      expected = -NRQ_IPC_ERR_UNSUPPORTED;
    } else if (c.mode == 1) {
      ASSERT_EQ(raw_send_raw_header(r.peer.conn, 1, FrameType::Data, 0, 1, 1,
                                    r.peer.sid, 300, 0),
                0);
      expected = -NRQ_IPC_ERR_OVERSIZED;
    } else if (c.mode == 2) {
      ASSERT_EQ(raw_send_raw_header(r.peer.conn, 1, FrameType::Data, 0, 1, 1,
                                    r.peer.sid, 65537, 0),
                0);
      expected = -NRQ_IPC_ERR_OVERSIZED;
    } else if (c.mode == 3) {
      ASSERT_EQ(raw_send_raw_header(r.peer.conn, 1, FrameType::Data, 1, 1, 1,
                                    r.peer.sid, 0, 0),
                0);
      expected = -NRQ_IPC_ERR_PROTOCOL;
    } else if (c.mode == 4) {
      ASSERT_EQ(raw_send_raw_header(r.peer.conn, 1, FrameType::Data, 0, 1, 1,
                                    r.peer.sid, 0, 1),
                0);
      expected = -NRQ_IPC_ERR_PROTOCOL;
    } else if (c.mode == 5) {
      uint8_t other_sid[16];
      std::memcpy(other_sid, r.peer.sid, 16);
      other_sid[0] ^= 0x80;
      ASSERT_EQ(raw_send_frame(r.peer.conn, r.peer, r.peer.c2s,
                               FrameType::Data, nullptr, 0, 1, 1, -1,
                               other_sid),
                0);
      expected = -NRQ_IPC_ERR_PROTOCOL;
    } else if (c.mode == 6) {
      ASSERT_EQ(raw_send_frame(r.peer.conn, r.peer, r.peer.c2s,
                               FrameType::Hello, nullptr, 0, 1, 1),
                0);
      expected = -NRQ_IPC_ERR_PROTOCOL;
    } else if (c.mode == 7) {
      const char* msg = "max";
      ASSERT_EQ(raw_send_frame(r.peer.conn, r.peer, r.peer.c2s,
                               FrameType::Data,
                               reinterpret_cast<const uint8_t*>(msg), 3, 1,
                               UINT64_MAX),
                0);
      expected = -NRQ_IPC_ERR_LIMIT;
    }
    uint8_t* d = nullptr;
    size_t l = 0;
    const int32_t rc = nrq_ipc_session_receive(r.server_session, &d, &l, 3000);
    ASSERT_EQ(rc, expected);
    nrq_ipc_free(d);
    uint32_t flags = 0;
    ASSERT_EQ(nrq_ipc_session_status(r.server_session, &flags, nullptr,
                                     nullptr, nullptr, nullptr),
              0);
    ASSERT_NE(flags & NRQ_IPC_STATUS_CLOSED, 0u);
    ASSERT_EQ(flags & NRQ_IPC_STATUS_ESTABLISHED, 0u);
    free_raw_session(r);
    nrq_ipc_server_free(server);
    nrq_ipc_trust_free(trust);
  }
}

TEST(ipc_runtime, raw_peer_partial_writes_truncated_headers_and_payloads) {
  const std::array<uint8_t, 32>& key = main_key();
  // Partial header then close.
  {
    const std::string endpoint = unique_endpoint("parthead");
    void* trust = make_trust(key.data());
    void* server = nullptr;
    ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), trust, 2, 5000, 256,
                                    &server),
              0);
    RawOpen r = open_raw_session(server, endpoint, key.data());
    ASSERT_EQ(r.handshake_rc, 0);
    uint8_t partial[10] = {'N', 'R', 'Q', 'I', 0, 1, 0, 5, 0, 0};
    ASSERT_EQ(transport::write_all(r.peer.conn, partial, sizeof(partial), 3000),
              0);
    transport::free_connection(r.peer.conn);
    r.peer.conn = nullptr;
    uint8_t* d = nullptr;
    size_t l = 0;
    ASSERT_EQ(nrq_ipc_session_receive(r.server_session, &d, &l, 3000),
              -NRQ_IPC_ERR_CLOSED);
    uint32_t flags = 0;
    ASSERT_EQ(nrq_ipc_session_status(r.server_session, &flags, nullptr,
                                     nullptr, nullptr, nullptr),
              0);
    ASSERT_NE(flags & NRQ_IPC_STATUS_FAILED, 0u);
    free_raw_session(r);
    nrq_ipc_server_free(server);
    nrq_ipc_trust_free(trust);
  }
  // Partial header that sits idle until receive timeout -> session fails.
  {
    const std::string endpoint = unique_endpoint("parttimeout");
    void* trust = make_trust(key.data());
    void* server = nullptr;
    ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), trust, 2, 5000, 256,
                                    &server),
              0);
    RawOpen r = open_raw_session(server, endpoint, key.data());
    ASSERT_EQ(r.handshake_rc, 0);
    uint8_t partial[10] = {'N', 'R', 'Q', 'I', 0, 1, 0, 5, 0, 0};
    ASSERT_EQ(transport::write_all(r.peer.conn, partial, sizeof(partial), 3000),
              0);
    uint8_t* d = nullptr;
    size_t l = 0;
    ASSERT_EQ(nrq_ipc_session_receive(r.server_session, &d, &l, 120),
              -NRQ_IPC_ERR_TIMEOUT);
    uint32_t flags = 0;
    ASSERT_EQ(nrq_ipc_session_status(r.server_session, &flags, nullptr,
                                     nullptr, nullptr, nullptr),
              0);
    ASSERT_NE(flags & NRQ_IPC_STATUS_FAILED, 0u);
    free_raw_session(r);
    nrq_ipc_server_free(server);
    nrq_ipc_trust_free(trust);
  }
  // Header then truncated payload/mac.
  {
    const std::string endpoint = unique_endpoint("partpayload");
    void* trust = make_trust(key.data());
    void* server = nullptr;
    ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), trust, 2, 5000, 256,
                                    &server),
              0);
    RawOpen r = open_raw_session(server, endpoint, key.data());
    ASSERT_EQ(r.handshake_rc, 0);
    FrameHeader h;
    h.type = FrameType::Data;
    h.epoch = 1;
    h.sequence = 1;
    std::memcpy(h.session_id, r.peer.sid, 16);
    h.payload_len = 10;
    uint8_t bytes[kHeaderBytes];
    encode_header(h, bytes);
    std::vector<uint8_t> partial(bytes, bytes + kHeaderBytes);
    partial.push_back('a');
    partial.push_back('b');
    partial.push_back('c');
    ASSERT_EQ(transport::write_all(r.peer.conn, partial.data(), partial.size(),
                                  3000),
              0);
    transport::free_connection(r.peer.conn);
    r.peer.conn = nullptr;
    uint8_t* d = nullptr;
    size_t l = 0;
    ASSERT_EQ(nrq_ipc_session_receive(r.server_session, &d, &l, 3000),
              -NRQ_IPC_ERR_CLOSED);
    uint32_t flags = 0;
    ASSERT_EQ(nrq_ipc_session_status(r.server_session, &flags, nullptr,
                                     nullptr, nullptr, nullptr),
              0);
    ASSERT_NE(flags & NRQ_IPC_STATUS_FAILED, 0u);
    free_raw_session(r);
    nrq_ipc_server_free(server);
    nrq_ipc_trust_free(trust);
  }
}

TEST(ipc_runtime, concurrent_sessions_senders_and_session_limit) {
  const std::string endpoint = unique_endpoint("concurrent");
  void* server_trust = make_trust(main_key().data());
  void* server = nullptr;
  ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), server_trust, 4, 60000,
                                  1024, &server),
            0);
  constexpr int kClients = 4;
  std::vector<void*> clients(kClients, nullptr);
  std::vector<int32_t> connect_rcs(kClients, 999);
  std::vector<std::thread> threads;
  for (int i = 0; i < kClients; ++i) {
    threads.emplace_back([&, i] {
      void* ct = make_trust(main_key().data());
      connect_rcs[i] =
          nrq_ipc_connect(endpoint.c_str(), ct, 5000, &clients[i]);
      nrq_ipc_trust_free(ct);
      if (connect_rcs[i] == 0) {
        const std::string hello = "client-" + std::to_string(i);
        if (nrq_ipc_session_send(clients[i],
                                 reinterpret_cast<const uint8_t*>(hello.data()),
                                 hello.size(), 5000) != 0)
          connect_rcs[i] = -1;
      }
    });
  }
  // Accept order is independent of client index; identify the pairing by the
  // initial hello message on each accepted session.
  std::vector<void*> sessions(kClients, nullptr);
  for (int i = 0; i < kClients; ++i) {
    void* accepted = nullptr;
    ASSERT_EQ(nrq_ipc_server_accept(server, 5000, &accepted), 0);
    ASSERT_NE(accepted, nullptr);
    const std::string hello = receive_string(accepted, 5000);
    ASSERT_TRUE(hello.rfind("client-", 0) == 0);
    const int index = std::atoi(hello.c_str() + 7);
    ASSERT_TRUE(index >= 0 && index < kClients);
    ASSERT_EQ(sessions[index], nullptr);
    sessions[index] = accepted;
  }
  for (auto& t : threads) t.join();
  for (int i = 0; i < kClients; ++i) {
    ASSERT_EQ(connect_rcs[i], 0);
    ASSERT_NE(sessions[i], nullptr);
  }
  // Two concurrent senders on one session are serialized; peer receives all
  // frames in strict sequence without corruption or duplicates.
  std::atomic<int> send_failures{0};
  std::thread sender_a([&] {
    for (int i = 0; i < 8; ++i) {
      if (nrq_ipc_session_send(clients[0],
                               reinterpret_cast<const uint8_t*>("A"), 1,
                               5000) != 0)
        ++send_failures;
    }
  });
  std::thread sender_b([&] {
    for (int i = 0; i < 8; ++i) {
      if (nrq_ipc_session_send(clients[0],
                               reinterpret_cast<const uint8_t*>("B"), 1,
                               5000) != 0)
        ++send_failures;
    }
  });
  int count_a = 0;
  int count_b = 0;
  for (int i = 0; i < 16; ++i) {
    const std::string msg = receive_string(sessions[0], 5000);
    ASSERT_EQ(msg.size(), size_t{1});
    if (msg == "A") ++count_a;
    else if (msg == "B") ++count_b;
    else ASSERT_TRUE(false);
  }
  sender_a.join();
  sender_b.join();
  ASSERT_EQ(send_failures.load(), 0);
  ASSERT_EQ(count_a, 8);
  ASSERT_EQ(count_b, 8);
  uint64_t send_seq = 0;
  uint64_t recv_seq = 0;
  ASSERT_EQ(nrq_ipc_session_status(clients[0], nullptr, &send_seq, &recv_seq,
                                   nullptr, nullptr),
            0);
  ASSERT_EQ(send_seq, uint64_t{17});
  uint64_t server_recv_seq = 0;
  ASSERT_EQ(nrq_ipc_session_status(sessions[0], nullptr, nullptr,
                                   &server_recv_seq, nullptr, nullptr),
            0);
  ASSERT_EQ(server_recv_seq, uint64_t{17});
  for (int i = 0; i < kClients; ++i) {
    ASSERT_EQ(nrq_ipc_session_close(clients[i]), 0);
    nrq_ipc_session_free(clients[i]);
    nrq_ipc_session_free(sessions[i]);
  }

  // Session limit: max_sessions=1 rejects the second connection.
  const std::string limit_endpoint = unique_endpoint("limit");
  Pair first;
  login_pair(limit_endpoint, first, 60000, 1024, 1);
  void* ct = make_trust(main_key().data());
  void* second_client = nullptr;
  int32_t second_connect_rc = 999;
  std::thread second_thread([&] {
    second_connect_rc = nrq_ipc_connect(limit_endpoint.c_str(), ct, 2000,
                                        &second_client);
  });
  void* second_server = nullptr;
  const int32_t second_accept_rc =
      nrq_ipc_server_accept(first.server, 2000, &second_server);
  second_thread.join();
  ASSERT_EQ(second_accept_rc, -NRQ_IPC_ERR_LIMIT);
  ASSERT_EQ(second_server, nullptr);
  ASSERT_TRUE(second_connect_rc != 0);
  ASSERT_EQ(second_client, nullptr);
  nrq_ipc_trust_free(ct);
  close_pair(first);
  nrq_ipc_server_free(server);
  nrq_ipc_trust_free(server_trust);
}

TEST(ipc_runtime, key_rotation_epoch_and_stale_epoch_adversary) {
  // Runtime client-initiated rotation.
  {
    const std::string endpoint = unique_endpoint("rotate");
    Pair pair;
    login_pair(endpoint, pair);
    send_bytes(pair.server_session, "pre-1");
    ASSERT_EQ(receive_string(pair.client_session), "pre-1");
    send_bytes(pair.client_session, "pre-2");
    ASSERT_EQ(receive_string(pair.server_session), "pre-2");
    uint64_t cseq_before = 0, crecv_before = 0;
    uint32_t cepoch_before = 0;
    ASSERT_EQ(nrq_ipc_session_status(pair.client_session, nullptr,
                                     &cseq_before, &crecv_before,
                                     &cepoch_before, nullptr),
              0);
    // REKEY_INIT is processed by the peer's receive loop.
    int32_t rx_rc = 999;
    std::string rx_text;
    std::thread server_rx([&] {
      uint8_t* d = nullptr;
      size_t l = 0;
      rx_rc = nrq_ipc_session_receive(pair.server_session, &d, &l, 5000);
      if (rx_rc == 0 && d != nullptr)
        rx_text.assign(reinterpret_cast<char*>(d), l);
      nrq_ipc_free(d);
    });
    ASSERT_EQ(nrq_ipc_session_rotate_keys(pair.client_session, 5000), 0);
    send_bytes(pair.client_session, "post-sync");
    server_rx.join();
    ASSERT_EQ(rx_rc, 0);
    ASSERT_EQ(rx_text, "post-sync");
    uint32_t cepoch = 0, sepoch = 0;
    uint64_t cseq = 0, sseq = 0;
    ASSERT_EQ(nrq_ipc_session_status(pair.client_session, nullptr, &cseq,
                                     nullptr, &cepoch, nullptr),
              0);
    ASSERT_EQ(nrq_ipc_session_status(pair.server_session, nullptr, &sseq,
                                     nullptr, &sepoch, nullptr),
              0);
    ASSERT_EQ(cepoch, uint32_t{2});
    ASSERT_EQ(sepoch, uint32_t{2});
    ASSERT_TRUE(cseq > cseq_before);
    ASSERT_EQ(nrq_ipc_session_rotate_keys(pair.server_session, 1000),
              -NRQ_IPC_ERR_UNSUPPORTED);
    send_bytes(pair.client_session, "post-1");
    ASSERT_EQ(receive_string(pair.server_session), "post-1");
    send_bytes(pair.server_session, "post-2");
    ASSERT_EQ(receive_string(pair.client_session), "post-2");
    int32_t rx2_rc = 999;
    std::string rx2_text;
    std::thread server_rx2([&] {
      uint8_t* d = nullptr;
      size_t l = 0;
      rx2_rc = nrq_ipc_session_receive(pair.server_session, &d, &l, 5000);
      if (rx2_rc == 0 && d != nullptr)
        rx2_text.assign(reinterpret_cast<char*>(d), l);
      nrq_ipc_free(d);
    });
    ASSERT_EQ(nrq_ipc_session_rotate_keys(pair.client_session, 5000), 0);
    send_bytes(pair.client_session, "post-sync-2");
    server_rx2.join();
    ASSERT_EQ(rx2_rc, 0);
    ASSERT_EQ(rx2_text, "post-sync-2");
    ASSERT_EQ(nrq_ipc_session_status(pair.client_session, nullptr, nullptr,
                                     nullptr, &cepoch, nullptr),
              0);
    ASSERT_EQ(cepoch, uint32_t{3});
    send_bytes(pair.client_session, "post-3");
    ASSERT_EQ(receive_string(pair.server_session), "post-3");
    close_pair(pair);
  }
  // Raw peer performs REKEY_INIT/REKEY_ACK, derives the new keys, sends a
  // valid epoch-2 frame, then replays an epoch-1 frame signed with the new key.
  {
    const std::array<uint8_t, 32>& key = main_key();
    const std::string endpoint = unique_endpoint("rawrekey");
    void* trust = make_trust(key.data());
    void* server = nullptr;
    ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), trust, 2, 60000, 1024,
                                    &server),
              0);
    RawOpen r = open_raw_session(server, endpoint, key.data());
    ASSERT_EQ(r.connect_rc, 0);
    ASSERT_EQ(r.handshake_rc, 0);
    ASSERT_EQ(r.accept_rc, 0);
    uint8_t server_sid[16];
    ASSERT_EQ(nrq_ipc_session_id(r.server_session, server_sid), 0);
    ASSERT_EQ(std::memcmp(server_sid, r.peer.sid, 16), 0);

    const char* first = "first";
    ASSERT_EQ(raw_send_frame(r.peer.conn, r.peer, r.peer.c2s, FrameType::Data,
                             reinterpret_cast<const uint8_t*>(first), 5, 1, 1),
              0);
    uint8_t* d = nullptr;
    size_t l = 0;
    ASSERT_EQ(nrq_ipc_session_receive(r.server_session, &d, &l, 3000), 0);
    ASSERT_EQ(std::string(reinterpret_cast<char*>(d), l), "first");
    nrq_ipc_free(d);

    uint8_t client_nonce[16];
    for (int i = 0; i < 16; ++i) client_nonce[i] = static_cast<uint8_t>(0x30 + i);
    std::vector<uint8_t> rekey_payload;
    rekey_payload.push_back(0);
    rekey_payload.push_back(1);
    rekey_payload.insert(rekey_payload.end(), client_nonce,
                         client_nonce + 16);
    ASSERT_EQ(raw_send_frame(r.peer.conn, r.peer, r.peer.c2s,
                             FrameType::RekeyInit, rekey_payload.data(),
                             rekey_payload.size(), 1, 2),
              0);
    // Drive the server receive loop in a thread; it processes REKEY_INIT and
    // waits for the next DATA frame.
    int32_t recv_rc = 999;
    std::string recv_text;
    std::thread recv_thread([&] {
      uint8_t* data = nullptr;
      size_t len = 0;
      recv_rc = nrq_ipc_session_receive(r.server_session, &data, &len, 5000);
      if (recv_rc == 0 && data != nullptr)
        recv_text.assign(reinterpret_cast<char*>(data), len);
      nrq_ipc_free(data);
    });
    FrameHeader ack_header;
    std::vector<uint8_t> ack_payload;
    // Server ACK is signed with the old s2c key, epoch 1, sequence 1.
    ASSERT_EQ(raw_recv_frame(r.peer.conn, r.peer.s2c, ack_header, ack_payload),
              0);
    ASSERT_TRUE(ack_header.type == FrameType::RekeyAck);
    ASSERT_EQ(ack_header.epoch, uint16_t{1});
    ASSERT_EQ(ack_header.sequence, uint64_t{1});
    ASSERT_EQ(ack_payload.size(), size_t{18});
    ASSERT_EQ(ack_payload[1], uint8_t{1});
    uint8_t server_nonce[16];
    std::memcpy(server_nonce, ack_payload.data() + 2, 16);
    uint8_t salt[32];
    std::memcpy(salt, client_nonce, 16);
    std::memcpy(salt + 16, server_nonce, 16);
    auto rekey_info = [&](const char* domain) {
      std::vector<uint8_t> info;
      const size_t dlen = std::strlen(domain);
      info.resize(dlen + 16 + 2);
      std::memcpy(info.data(), domain, dlen);
      std::memcpy(info.data() + dlen, r.peer.sid, 16);
      info[dlen + 16] = 0;
      info[dlen + 17] = 2;  // new epoch
      return info;
    };
    std::vector<uint8_t> info_c2s = rekey_info(kRekeyC2sDomain);
    std::vector<uint8_t> info_s2c = rekey_info(kRekeyS2cDomain);
    uint8_t new_c2s[32];
    uint8_t new_s2c[32];
    ASSERT_EQ(nrq_crypto_hkdf_sha256(salt, 32, r.peer.c2s, 32, info_c2s.data(),
                                     info_c2s.size(), new_c2s, 32),
              NRQ_CRYPTO_OK);
    ASSERT_EQ(nrq_crypto_hkdf_sha256(salt, 32, r.peer.s2c, 32, info_s2c.data(),
                                     info_s2c.size(), new_s2c, 32),
              NRQ_CRYPTO_OK);
    const char* post = "post-rekey";
    ASSERT_EQ(raw_send_frame(r.peer.conn, r.peer, new_c2s, FrameType::Data,
                             reinterpret_cast<const uint8_t*>(post), 10, 2, 3),
              0);
    recv_thread.join();
    ASSERT_EQ(recv_rc, 0);
    ASSERT_EQ(recv_text, "post-rekey");
    uint32_t epoch = 0;
    ASSERT_EQ(nrq_ipc_session_status(r.server_session, nullptr, nullptr,
                                     nullptr, &epoch, nullptr),
              0);
    ASSERT_EQ(epoch, uint32_t{2});
    // Old epoch with a valid frame MAC under the new key is stale-key replay.
    const char* stale = "stale";
    ASSERT_EQ(raw_send_frame(r.peer.conn, r.peer, new_c2s, FrameType::Data,
                             reinterpret_cast<const uint8_t*>(stale), 5, 1, 4),
              0);
    d = nullptr;
    l = 0;
    ASSERT_EQ(nrq_ipc_session_receive(r.server_session, &d, &l, 3000),
              -NRQ_IPC_ERR_REPLAY);
    uint32_t flags = 0;
    int32_t last = 0;
    ASSERT_EQ(nrq_ipc_session_status(r.server_session, &flags, nullptr,
                                     nullptr, nullptr, &last),
              0);
    ASSERT_NE(flags & NRQ_IPC_STATUS_FAILED, 0u);
    ASSERT_EQ(last, -NRQ_IPC_ERR_REPLAY);
    free_raw_session(r);
    nrq_ipc_server_free(server);
    nrq_ipc_trust_free(trust);
  }
}

TEST(ipc_runtime, expiry_revocation_and_abrupt_disconnect) {
  // Expiry closes both sides and rejects later operations.
  {
    const std::string endpoint = unique_endpoint("expire");
    Pair pair;
    login_pair(endpoint, pair, 100, 1024, 2);
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
    uint8_t* d = nullptr;
    size_t l = 0;
    ASSERT_EQ(nrq_ipc_session_receive(pair.client_session, &d, &l, 200),
              -NRQ_IPC_ERR_EXPIRED);
    uint32_t flags = 0;
    uint32_t epoch = 0;
    int32_t last = 0;
    ASSERT_EQ(nrq_ipc_session_status(pair.client_session, &flags, nullptr,
                                     nullptr, &epoch, &last),
              0);
    ASSERT_NE(flags & NRQ_IPC_STATUS_EXPIRED, 0u);
    ASSERT_NE(flags & NRQ_IPC_STATUS_CLOSED, 0u);
    ASSERT_EQ(flags & NRQ_IPC_STATUS_ESTABLISHED, 0u);
    ASSERT_EQ(last, -NRQ_IPC_ERR_EXPIRED);
    ASSERT_EQ(nrq_ipc_session_send(pair.client_session,
                                   reinterpret_cast<const uint8_t*>("x"), 1,
                                   1000),
              -NRQ_IPC_ERR_EXPIRED);
    ASSERT_EQ(nrq_ipc_session_receive(pair.server_session, &d, &l, 300),
              -NRQ_IPC_ERR_EXPIRED);
    close_pair(pair);
  }
  // Revocation takes effect immediately on both sides.
  {
    const std::string endpoint = unique_endpoint("revoke");
    Pair pair;
    login_pair(endpoint, pair);
    ASSERT_EQ(nrq_ipc_session_revoke(pair.client_session), 0);
    ASSERT_EQ(nrq_ipc_session_revoke(pair.client_session), 0);
    uint32_t flags = 0;
    int32_t last = 0;
    ASSERT_EQ(nrq_ipc_session_status(pair.client_session, &flags, nullptr,
                                     nullptr, nullptr, &last),
              0);
    ASSERT_NE(flags & NRQ_IPC_STATUS_REVOKED, 0u);
    ASSERT_NE(flags & NRQ_IPC_STATUS_CLOSED, 0u);
    ASSERT_EQ(last, -NRQ_IPC_ERR_REVOKED);
    ASSERT_EQ(nrq_ipc_session_send(pair.client_session,
                                   reinterpret_cast<const uint8_t*>("x"), 1,
                                   1000),
              -NRQ_IPC_ERR_REVOKED);
    uint8_t* d = nullptr;
    size_t l = 0;
    ASSERT_EQ(nrq_ipc_session_receive(pair.client_session, &d, &l, 1000),
              -NRQ_IPC_ERR_REVOKED);
    ASSERT_EQ(nrq_ipc_session_receive(pair.server_session, &d, &l, 2000),
              -NRQ_IPC_ERR_CLOSED);
    uint32_t server_flags = 0;
    ASSERT_EQ(nrq_ipc_session_status(pair.server_session, &server_flags,
                                     nullptr, nullptr, nullptr, nullptr),
              0);
    ASSERT_NE(server_flags & NRQ_IPC_STATUS_CLOSED, 0u);
    close_pair(pair);
  }
  // Abrupt disconnect with no CLOSE frame reports peer close.
  {
    const std::string endpoint = unique_endpoint("abrupt");
    Pair pair;
    login_pair(endpoint, pair);
    ASSERT_EQ(nrq_ipc_session_revoke(pair.server_session), 0);
    uint8_t* d = nullptr;
    size_t l = 0;
    ASSERT_EQ(nrq_ipc_session_receive(pair.client_session, &d, &l, 2000),
              -NRQ_IPC_ERR_CLOSED);
    uint32_t flags = 0;
    ASSERT_EQ(nrq_ipc_session_status(pair.client_session, &flags, nullptr,
                                     nullptr, nullptr, nullptr),
              0);
    ASSERT_NE(flags & NRQ_IPC_STATUS_CLOSED, 0u);
    close_pair(pair);
  }
}

TEST(ipc_runtime, capability_mediated_listen_and_connect) {
  const std::string endpoint = unique_endpoint("cap");
  void* listen_cap = nullptr;
  ASSERT_EQ(nrq_cap_bind("ipc.listen", endpoint.c_str(), -1, &listen_cap), 0);
  void* wrong_listen = nullptr;
  ASSERT_EQ(nrq_cap_bind("ipc.listen", "nirqoba-some-other-endpoint", -1,
                         &wrong_listen),
            0);
  void* trust = make_trust(main_key().data());
  void* server = nullptr;
  ASSERT_EQ(nrq_cap_ipc_server_create(wrong_listen, endpoint.c_str(), trust, 1,
                                      5000, 1024, &server),
            -NRQ_CAP_ERR_WRONG_RESOURCE);
  ASSERT_EQ(server, nullptr);
  ASSERT_EQ(nrq_cap_ipc_server_create(listen_cap, endpoint.c_str(), trust, 2,
                                      5000, 1024, &server),
            0);
  ASSERT_NE(server, nullptr);

  void* connect_cap = nullptr;
  ASSERT_EQ(nrq_cap_bind("ipc.connect", endpoint.c_str(), -1, &connect_cap), 0);
  void* wrong_connect = nullptr;
  ASSERT_EQ(nrq_cap_bind("ipc.connect", "nirqoba-other-endpoint", -1,
                         &wrong_connect),
            0);
  void* client_session = nullptr;
  ASSERT_EQ(nrq_cap_ipc_connect(wrong_connect, endpoint.c_str(), trust, 3000,
                                &client_session),
            -NRQ_CAP_ERR_WRONG_RESOURCE);
  ASSERT_EQ(client_session, nullptr);

  int32_t connect_rc = 999;
  std::thread t([&] {
    connect_rc = nrq_cap_ipc_connect(connect_cap, endpoint.c_str(), trust,
                                     5000, &client_session);
  });
  void* server_session = nullptr;
  const int32_t accept_rc =
      nrq_ipc_server_accept(server, 5000, &server_session);
  t.join();
  ASSERT_EQ(accept_rc, 0);
  ASSERT_EQ(connect_rc, 0);
  send_bytes(client_session, "mediated");
  ASSERT_EQ(receive_string(server_session), "mediated");
  nrq_ipc_session_close(client_session);
  nrq_ipc_session_free(client_session);
  nrq_ipc_session_free(server_session);
  nrq_ipc_server_free(server);
  nrq_ipc_trust_free(trust);
  ASSERT_EQ(nrq_cap_release(listen_cap), 0);
  ASSERT_EQ(nrq_cap_release(wrong_listen), 0);
  ASSERT_EQ(nrq_cap_release(connect_cap), 0);
  ASSERT_EQ(nrq_cap_release(wrong_connect), 0);
}

TEST(ipc_runtime, delegation_read_write_revocation_expiry_and_session_binding) {
  const std::string read_path = temp_file_path("read");
  const std::string write_path = temp_file_path("write");
  const std::string read_content =
      std::string("delegated-read-content-") + kFileSecretMarker;
  write_text_file(read_path, read_content);
  write_text_file(write_path, "initial-write-content");

  const std::string endpoint = unique_endpoint("deleg");
  Pair pair;
  login_pair(endpoint, pair);

  // Delegation read grant and use.
  void* read_cap = nullptr;
  ASSERT_EQ(nrq_cap_bind("fs.read_text", read_path.c_str(), -1, &read_cap), 0);
  uint64_t read_id = 0;
  ASSERT_EQ(nrq_ipc_session_delegate(pair.server_session, read_cap,
                                     "fs.read_text", read_path.c_str(), 5000,
                                     &read_id),
            0);
  ASSERT_NE(read_id, 0);
  ASSERT_EQ(nrq_ipc_session_delegation_status(pair.server_session, read_id), 0);
  uint8_t idbuf[8];
  for (int i = 0; i < 8; ++i)
    idbuf[7 - i] = static_cast<uint8_t>((read_id >> (8 * i)) & 0xff);
  ASSERT_EQ(nrq_ipc_session_send(pair.server_session, idbuf, 8, 5000), 0);
  uint8_t* recv = nullptr;
  size_t recv_len = 0;
  ASSERT_EQ(nrq_ipc_session_receive(pair.client_session, &recv, &recv_len, 5000),
            0);
  ASSERT_EQ(recv_len, size_t{8});
  uint64_t received_id = 0;
  for (int i = 0; i < 8; ++i)
    received_id = (received_id << 8) | recv[i];
  nrq_ipc_free(recv);
  ASSERT_EQ(received_id, read_id);

  uint8_t* out_data = nullptr;
  size_t out_len = 0;
  int rc = run_delegation_client_op(pair.server_session, pair.client_session,
                                    [&] {
                                      return nrq_ipc_session_delegated_read(
                                          pair.client_session, received_id,
                                          read_path.c_str(), &out_data,
                                          &out_len, 5000);
                                    });
  ASSERT_EQ(rc, 0);
  ASSERT_EQ(std::string(reinterpret_cast<char*>(out_data), out_len),
            read_content);
  nrq_ipc_free(out_data);
  out_data = nullptr;

  // A file with an embedded NUL cannot be returned as NUL-terminated text.
  // The delegated read fails closed instead of truncating at the first NUL.
  const std::string embedded_path = temp_file_path("embedded");
  std::string embedded_content("delegated-prefix");
  embedded_content.push_back('\0');
  embedded_content += "hidden-suffix";
  write_text_file(embedded_path, embedded_content);
  void* embedded_cap = nullptr;
  ASSERT_EQ(nrq_cap_bind("fs.read_text", embedded_path.c_str(), -1,
                         &embedded_cap),
            0);
  uint64_t embedded_id = 0;
  ASSERT_EQ(nrq_ipc_session_delegate(pair.server_session, embedded_cap,
                                     "fs.read_text", embedded_path.c_str(),
                                     5000, &embedded_id),
            0);
  out_data = nullptr;
  out_len = 0;
  rc = run_delegation_client_op(pair.server_session, pair.client_session, [&] {
    return nrq_ipc_session_delegated_read(pair.client_session, embedded_id,
                                          embedded_path.c_str(), &out_data,
                                          &out_len, 5000);
  });
  ASSERT_EQ(rc, static_cast<int32_t>(ERROR_INVALID_DATA));
  ASSERT_TRUE(out_data == nullptr);
  ASSERT_EQ(out_len, size_t{0});
  ASSERT_EQ(nrq_ipc_session_delegation_status(pair.server_session,
                                              embedded_id),
            0);

  // Wrong path is rejected by the S2 child authority.
  rc = run_delegation_client_op(pair.server_session, pair.client_session, [&] {
    return nrq_ipc_session_delegated_read(pair.client_session, received_id,
                                          write_path.c_str(), &out_data,
                                          &out_len, 5000);
  });
  ASSERT_EQ(rc, -NRQ_CAP_ERR_WRONG_RESOURCE);
  // Unsupported operation name is rejected before attenuation.
  uint64_t unused_id = 0;
  ASSERT_EQ(nrq_ipc_session_delegate(pair.server_session, read_cap,
                                     "fs.delete", read_path.c_str(), 5000,
                                     &unused_id),
            -NRQ_CAP_ERR_WRONG_OPERATION);
  // Client cannot grant delegations (server is the authority owner).
  ASSERT_EQ(nrq_ipc_session_delegate(pair.client_session, read_cap,
                                     "fs.read_text", read_path.c_str(), 5000,
                                     &unused_id),
            -NRQ_IPC_ERR_UNSUPPORTED);
  // A second session has no authority for this identifier.
  Pair pair_b;
  login_pair(unique_endpoint("delegB"), pair_b);
  uint8_t* b_data = nullptr;
  size_t b_len = 0;
  rc = run_delegation_client_op(pair_b.server_session, pair_b.client_session,
                                [&] {
                                  return nrq_ipc_session_delegated_read(
                                      pair_b.client_session, received_id,
                                      read_path.c_str(), &b_data, &b_len,
                                      5000);
                                });
  ASSERT_EQ(rc, -NRQ_IPC_ERR_DELEGATION);
  close_pair(pair_b);

  // Parent revocation propagates to the session-bound child capability.
  ASSERT_EQ(nrq_cap_revoke(read_cap), 0);
  rc = run_delegation_client_op(pair.server_session, pair.client_session, [&] {
    return nrq_ipc_session_delegated_read(pair.client_session, received_id,
                                          read_path.c_str(), &out_data,
                                          &out_len, 5000);
  });
  ASSERT_EQ(rc, -NRQ_CAP_ERR_REVOKED);
  ASSERT_EQ(nrq_ipc_session_delegation_status(pair.server_session, read_id),
            -NRQ_IPC_ERR_DELEGATION);

  // Delegation write grant and use, plus operation mismatch rejection.
  void* write_cap = nullptr;
  ASSERT_EQ(nrq_cap_bind("fs.write_text", write_path.c_str(), -1, &write_cap),
            0);
  uint64_t write_id = 0;
  ASSERT_EQ(nrq_ipc_session_delegate(pair.server_session, write_cap,
                                     "fs.write_text", write_path.c_str(), 5000,
                                     &write_id),
            0);
  ASSERT_NE(write_id, 0);
  write_text_file(write_path, "initial-write-content");
  rc = run_delegation_client_op(pair.server_session, pair.client_session, [&] {
    return nrq_ipc_session_delegated_write(
        pair.client_session, write_id, write_path.c_str(),
        reinterpret_cast<const uint8_t*>("written-through-delegation"),
        std::strlen("written-through-delegation"), 5000);
  });
  ASSERT_EQ(rc, 0);
  ASSERT_EQ(read_text_file(write_path),
            std::string("written-through-delegation"));
  rc = run_delegation_client_op(pair.server_session, pair.client_session, [&] {
    return nrq_ipc_session_delegated_write(
        pair.client_session, write_id, read_path.c_str(),
        reinterpret_cast<const uint8_t*>("x"), 1, 5000);
  });
  ASSERT_EQ(rc, -NRQ_CAP_ERR_WRONG_RESOURCE);
  rc = run_delegation_client_op(pair.server_session, pair.client_session, [&] {
    return nrq_ipc_session_delegated_read(pair.client_session, write_id,
                                          write_path.c_str(), &out_data,
                                          &out_len, 5000);
  });
  ASSERT_EQ(rc, -NRQ_CAP_ERR_WRONG_OPERATION);
  const uint8_t with_nul[] = {'a', 0, 'b'};
  rc = run_delegation_client_op(pair.server_session, pair.client_session, [&] {
    return nrq_ipc_session_delegated_write(pair.client_session, write_id,
                                           write_path.c_str(), with_nul,
                                           sizeof(with_nul), 5000);
  });
  ASSERT_TRUE(rc < 0);
  ASSERT_EQ(read_text_file(write_path),
            std::string("written-through-delegation"));

  // Attenuation cannot extend the parent lease and child expiry propagates.
  void* short_parent = nullptr;
  ASSERT_EQ(nrq_cap_bind("fs.read_text", read_path.c_str(), 4000,
                         &short_parent),
            0);
  uint64_t extend_id = 0;
  ASSERT_EQ(nrq_ipc_session_delegate(pair.server_session, short_parent,
                                     "fs.read_text", read_path.c_str(), 60000,
                                     &extend_id),
            -NRQ_CAP_ERR_INVALID);
  uint64_t short_id = 0;
  ASSERT_EQ(nrq_ipc_session_delegate(pair.server_session, read_cap,
                                     "fs.write_text", read_path.c_str(), 80,
                                     &short_id),
            -NRQ_CAP_ERR_REVOKED);
  void* read_parent = nullptr;
  ASSERT_EQ(nrq_cap_bind("fs.read_text", read_path.c_str(), 60000,
                         &read_parent),
            0);
  ASSERT_EQ(nrq_ipc_session_delegate(pair.server_session, read_parent,
                                     "fs.read_text", read_path.c_str(), 80,
                                     &short_id),
            0);
  ASSERT_NE(short_id, 0);
  rc = run_delegation_client_op(pair.server_session, pair.client_session, [&] {
    return nrq_ipc_session_delegated_read(pair.client_session, short_id,
                                          read_path.c_str(), &out_data,
                                          &out_len, 5000);
  });
  ASSERT_EQ(rc, 0);
  nrq_ipc_free(out_data);
  out_data = nullptr;
  std::this_thread::sleep_for(std::chrono::milliseconds(180));
  rc = run_delegation_client_op(pair.server_session, pair.client_session, [&] {
    return nrq_ipc_session_delegated_read(pair.client_session, short_id,
                                          read_path.c_str(), &out_data,
                                          &out_len, 5000);
  });
  ASSERT_EQ(rc, -NRQ_CAP_ERR_EXPIRED);

  // Unknown/forged identifiers and closed-session status behavior.
  rc = run_delegation_client_op(pair.server_session, pair.client_session, [&] {
    return nrq_ipc_session_delegated_read(pair.client_session, 0xdeadbeefull,
                                          read_path.c_str(), &out_data,
                                          &out_len, 5000);
  });
  ASSERT_EQ(rc, -NRQ_IPC_ERR_DELEGATION);

  ASSERT_EQ(nrq_cap_release(write_cap), 0);
  ASSERT_EQ(nrq_cap_release(read_cap), 0);
  ASSERT_EQ(nrq_cap_release(embedded_cap), 0);
  ASSERT_EQ(nrq_cap_release(short_parent), 0);
  ASSERT_EQ(nrq_cap_release(read_parent), 0);
  nrq_ipc_session_close(pair.server_session);
  ASSERT_EQ(nrq_ipc_session_delegation_status(pair.server_session, write_id),
            -NRQ_IPC_ERR_CLOSED);
  close_pair(pair);
  DeleteFileA(read_path.c_str());
  DeleteFileA(write_path.c_str());
  DeleteFileA(embedded_path.c_str());
}

TEST(ipc_runtime, isolated_child_roundtrip_and_abrupt_termination_cleanup) {
  const std::string helper = helper_executable_path();
  const std::string endpoint = unique_endpoint("isolated");
  void* trust = make_trust(main_key().data());
  void* server = nullptr;
  ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), trust, 2, 30000, 1024,
                                  &server),
            0);
  void* policy = nullptr;
  ASSERT_EQ(nrq_isolation_policy_create(&policy), 0);
  ASSERT_EQ(nrq_isolation_policy_set_limits(policy, 15000, 0, 0, 1, 1 << 20),
            0);
  const std::string stdin_payload = key_hex(main_key().data()) + "\n" +
                                    endpoint + "\n";

  // Normal isolated child roundtrip.
  {
    void* command = nullptr;
    ASSERT_EQ(nrq_process_command_create(helper.c_str(), &command), 0);
    ASSERT_EQ(nrq_process_command_set_stdio(command, 0, 1), 0);
    ASSERT_EQ(nrq_process_command_set_stdio(command, 1, 1), 0);
    ASSERT_EQ(nrq_process_command_set_stdio(command, 2, 1), 0);
    void* process = nullptr;
    ASSERT_EQ(nrq_process_spawn_isolated(command, policy, &process), 0);
    nrq_process_command_free(command);
    ASSERT_EQ(nrq_process_write_stdin(process, stdin_payload.data(),
                                      static_cast<int64_t>(stdin_payload.size())),
              0);
    ASSERT_EQ(nrq_process_close_stdin(process), 0);
    void* session = nullptr;
    ASSERT_EQ(nrq_ipc_server_accept(server, 8000, &session), 0);
    ASSERT_EQ(receive_string(session, 5000), "hello-from-isolated");
    send_bytes(session, "parent-ack");
    int32_t timed_out = 0;
    ASSERT_EQ(nrq_process_wait_timeout(process, 8000, &timed_out), 0);
    ASSERT_EQ(timed_out, 0);
    int32_t running = 0;
    int64_t exit_value = -1;
    int32_t abnormal = 0;
    ASSERT_EQ(nrq_process_status(process, &running, &exit_value, &abnormal), 0);
    ASSERT_EQ(running, 0);
    ASSERT_EQ(exit_value, int64_t{0});
    void* stdout_text = nullptr;
    ASSERT_EQ(nrq_process_stdout_text(process, &stdout_text), 0);
    ASSERT_NE(stdout_text, nullptr);
    ASSERT_EQ(std::string(static_cast<const char*>(stdout_text)), "OK");
    nrq_process_free_bytes(stdout_text);
    nrq_process_free(process);
    ASSERT_EQ(nrq_ipc_session_close(session), 0);
    nrq_ipc_session_free(session);
  }
  // Abrupt child termination must close the parent session without hanging.
  {
    void* command = nullptr;
    ASSERT_EQ(nrq_process_command_create(helper.c_str(), &command), 0);
    ASSERT_EQ(nrq_process_command_set_stdio(command, 0, 1), 0);
    ASSERT_EQ(nrq_process_command_set_stdio(command, 1, 1), 0);
    ASSERT_EQ(nrq_process_command_set_stdio(command, 2, 1), 0);
    void* process = nullptr;
    ASSERT_EQ(nrq_process_spawn_isolated(command, policy, &process), 0);
    nrq_process_command_free(command);
    ASSERT_EQ(nrq_process_write_stdin(process, stdin_payload.data(),
                                      static_cast<int64_t>(stdin_payload.size())),
              0);
    ASSERT_EQ(nrq_process_close_stdin(process), 0);
    void* session = nullptr;
    ASSERT_EQ(nrq_ipc_server_accept(server, 8000, &session), 0);
    ASSERT_EQ(receive_string(session, 5000), "hello-from-isolated");
    int32_t requested = 0;
    ASSERT_EQ(nrq_process_terminate_tree(process, &requested), 0);
    ASSERT_NE(requested, 0);
    (void)nrq_process_wait(process);
    nrq_process_free(process);
    uint8_t* data = nullptr;
    size_t len = 0;
    const auto start = std::chrono::steady_clock::now();
    ASSERT_EQ(nrq_ipc_session_receive(session, &data, &len, 3000),
              -NRQ_IPC_ERR_CLOSED);
    const auto elapsed = std::chrono::steady_clock::now() - start;
    ASSERT_TRUE(elapsed < std::chrono::milliseconds(2500));
    uint32_t flags = 0;
    ASSERT_EQ(nrq_ipc_session_status(session, &flags, nullptr, nullptr,
                                     nullptr, nullptr),
              0);
    ASSERT_NE(flags & NRQ_IPC_STATUS_CLOSED, 0u);
    nrq_ipc_session_free(session);
  }
  nrq_isolation_policy_free(policy);
  nrq_ipc_server_free(server);
  nrq_ipc_trust_free(trust);

  // After server free the endpoint no longer accepts connections.
  void* ct = make_trust(main_key().data());
  void* session = nullptr;
  const int32_t rc = nrq_ipc_connect(endpoint.c_str(), ct, 120, &session);
  ASSERT_TRUE(rc != 0);
  ASSERT_EQ(session, nullptr);
  nrq_ipc_trust_free(ct);
}

TEST(ipc_runtime, zero_trust_key_zero_rekey_nonce_and_transport_lifetime) {
  const uint8_t zero_key[32] = {};
  void* zero_trust = nullptr;
  ASSERT_EQ(nrq_ipc_trust_create(zero_key, 0, 0, nullptr, nullptr, &zero_trust),
            -NRQ_IPC_ERR_INVALID);
  ASSERT_EQ(zero_trust, static_cast<void*>(nullptr));

  const std::array<uint8_t, 32>& key = main_key();

  // A structurally valid REKEY_INIT carrying an all-zero client nonce is
  // rejected without rotating session keys.
  {
    const std::string endpoint = unique_endpoint("zerorekey");
    void* trust = make_trust(key.data());
    void* server = nullptr;
    ASSERT_EQ(nrq_ipc_server_create(endpoint.c_str(), trust, 2, 5000, 1024,
                                    &server),
              0);
    RawOpen r = open_raw_session(server, endpoint, key.data());
    ASSERT_EQ(r.connect_rc, 0);
    ASSERT_EQ(r.accept_rc, 0);
    ASSERT_EQ(r.handshake_rc, 0);
    std::vector<uint8_t> payload;
    payload.push_back(0);
    payload.push_back(1);
    payload.insert(payload.end(), 16, 0);
    ASSERT_EQ(raw_send_frame(r.peer.conn, r.peer, r.peer.c2s,
                             FrameType::RekeyInit, payload.data(),
                             payload.size(), 1, 1),
              0);
    uint8_t* data = nullptr;
    size_t len = 0;
    ASSERT_EQ(nrq_ipc_session_receive(r.server_session, &data, &len, 3000),
              -NRQ_IPC_ERR_PROTOCOL);
    ASSERT_EQ(data, static_cast<uint8_t*>(nullptr));
    free_raw_session(r);
    nrq_ipc_server_free(server);
    nrq_ipc_trust_free(trust);
  }

  // Connecting to a missing endpoint with a finite deadline reports timeout.
  {
    const std::string missing = unique_endpoint("missing");
    void* conn = nullptr;
    ASSERT_EQ(transport::connect_endpoint(missing, 40, &conn),
              -NRQ_IPC_ERR_TIMEOUT);
    ASSERT_EQ(conn, static_cast<void*>(nullptr));
  }

  // Closing a connection with an in-flight read waits safely and unblocks it.
  {
    const std::string endpoint = unique_endpoint("closerace");
    void* listener = nullptr;
    ASSERT_EQ(transport::listen_endpoint(endpoint, 4, &listener), 0);
    void* server_conn = nullptr;
    int32_t accept_rc = 999;
    std::thread accept_thread([&] {
      accept_rc = transport::accept_connection(listener, 3000, &server_conn);
    });
    void* client_conn = nullptr;
    ASSERT_EQ(transport::connect_endpoint(endpoint, 3000, &client_conn), 0);
    accept_thread.join();
    ASSERT_EQ(accept_rc, 0);
    ASSERT_NE(server_conn, nullptr);
    ASSERT_NE(client_conn, nullptr);
    uint8_t buffer[16];
    size_t got = 0;
    int32_t read_rc = 999;
    std::thread reader([&] {
      read_rc = transport::read_some(client_conn, buffer, sizeof(buffer),
                                     5000, &got);
    });
    transport::close_connection(client_conn);
    reader.join();
    ASSERT_TRUE(read_rc != 0);
    transport::free_connection(client_conn);
    transport::free_connection(server_conn);
    transport::free_listener(listener);
  }
}

TEST(ipc_runtime, huge_timeouts_saturate_and_do_not_abort_sessions) {
  const std::string endpoint = unique_endpoint("hugetimeout");
  Pair pair;
  login_pair(endpoint, pair);

  // receive() with an unrepresentably large timeout must wait for a delayed
  // message instead of wrapping into an immediate timeout.
  int32_t recv_rc = 999;
  std::string received;
  std::thread receiver([&] {
    uint8_t* data = nullptr;
    size_t len = 0;
    recv_rc = nrq_ipc_session_receive(pair.client_session, &data, &len,
                                      std::numeric_limits<int64_t>::max());
    if (recv_rc == 0 && data != nullptr) {
      received.assign(reinterpret_cast<const char*>(data), len);
    }
    nrq_ipc_free(data);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(120));
  ASSERT_EQ(nrq_ipc_session_send(
                pair.server_session,
                reinterpret_cast<const uint8_t*>("delayed-message"), 15,
                5000),
            0);
  receiver.join();
  ASSERT_EQ(recv_rc, 0);
  ASSERT_EQ(received, std::string("delayed-message"));

  // The same bound applies to delegated reads: a huge timeout keeps the
  // session alive and accepts the server response.
  const std::string path = temp_file_path("huge");
  write_text_file(path, "delegated-huge-timeout");
  void* cap = nullptr;
  ASSERT_EQ(nrq_cap_bind("fs.read_text", path.c_str(), -1, &cap), 0);
  uint64_t delegation_id = 0;
  ASSERT_EQ(nrq_ipc_session_delegate(pair.server_session, cap,
                                     "fs.read_text", path.c_str(), 5000,
                                     &delegation_id),
            0);
  uint8_t* out = nullptr;
  size_t out_len = 0;
  int rc = run_delegation_client_op(pair.server_session, pair.client_session,
                                    [&] {
                                      return nrq_ipc_session_delegated_read(
                                          pair.client_session, delegation_id,
                                          path.c_str(), &out, &out_len,
                                          std::numeric_limits<int64_t>::max());
                                    });
  ASSERT_EQ(rc, 0);
  ASSERT_EQ(std::string(reinterpret_cast<const char*>(out), out_len),
            std::string("delegated-huge-timeout"));
  nrq_ipc_free(out);
  ASSERT_EQ(nrq_cap_release(cap), 0);
  close_pair(pair);
  DeleteFileA(path.c_str());
}

TEST(ipc_runtime, s13_delegated_invalid_inputs_leave_session_and_delegation_active) {
  const std::string path = temp_file_path("s13_invalid");
  write_text_file(path, "s13-data");
  const std::string endpoint = unique_endpoint("delegS13");
  Pair pair;
  login_pair(endpoint, pair);
  void* cap = nullptr;
  ASSERT_EQ(nrq_cap_bind("fs.read_text", path.c_str(), -1, &cap), 0);
  uint64_t id = 0;
  ASSERT_EQ(nrq_ipc_session_delegate(pair.server_session, cap, "fs.read_text",
                                     path.c_str(), 5000, &id),
            0);
  ASSERT_NE(id, 0);

  uint8_t* data = nullptr;
  size_t len = 0;
  int rc = run_delegation_client_op(pair.server_session, pair.client_session,
                                    [&] {
                                      return nrq_ipc_session_delegated_read(
                                          pair.client_session, id, "", &data,
                                          &len, 5000);
                                    });
  ASSERT_EQ(rc, -NRQ_IPC_ERR_INVALID);
  ASSERT_TRUE(data == nullptr);
  ASSERT_EQ(len, size_t{0});

  std::string huge_path(4097, 'a');
  rc = run_delegation_client_op(pair.server_session, pair.client_session, [&] {
    return nrq_ipc_session_delegated_read(pair.client_session, id,
                                          huge_path.c_str(), &data, &len,
                                          5000);
  });
  ASSERT_EQ(rc, -NRQ_IPC_ERR_INVALID);

  std::vector<uint8_t> big_body(NRQ_IPC_MAX_PAYLOAD_BYTES + 1, 0x41);
  rc = run_delegation_client_op(pair.server_session, pair.client_session, [&] {
    return nrq_ipc_session_delegated_write(pair.client_session, id,
                                           path.c_str(), big_body.data(),
                                           big_body.size(), 5000);
  });
  ASSERT_EQ(rc, -NRQ_IPC_ERR_OVERSIZED);

  // None of the rejected inputs consumed the delegation or damaged the
  // session: the same identifier still performs an authorized read.
  ASSERT_EQ(nrq_ipc_session_delegation_status(pair.server_session, id), 0);
  data = nullptr;
  len = 0;
  rc = run_delegation_client_op(pair.server_session, pair.client_session, [&] {
    return nrq_ipc_session_delegated_read(pair.client_session, id,
                                          path.c_str(), &data, &len, 5000);
  });
  ASSERT_EQ(rc, 0);
  ASSERT_TRUE(std::string(reinterpret_cast<char*>(data), len) == "s13-data");
  nrq_ipc_free(data);
  ASSERT_EQ(nrq_ipc_session_delegation_status(pair.server_session, id), 0);

  ASSERT_EQ(nrq_cap_release(cap), 0);
  close_pair(pair);
  DeleteFileA(path.c_str());
}

TEST(ipc_runtime, zz_audit_events_present_and_secrets_redacted) {
  std::ifstream input(g_audit_path, std::ios::binary);
  ASSERT_TRUE(input.good());
  std::ostringstream buffer;
  buffer << input.rdbuf();
  const std::string log = buffer.str();
  ASSERT_TRUE(log.size() > 100);

  const char* required_events[] = {
      "\"event\":\"runtime.ipc_listen\"",
      "\"event\":\"runtime.ipc_connect_attempt\"",
      "\"event\":\"runtime.ipc_auth_success\"",
      "\"event\":\"runtime.ipc_auth_failed\"",
      "\"event\":\"runtime.ipc_session_established\"",
      "\"event\":\"runtime.ipc_integrity_failure\"",
      "\"event\":\"runtime.ipc_replay_rejected\"",
      "\"event\":\"runtime.ipc_message_rejected\"",
      "\"event\":\"runtime.ipc_key_rotated\"",
      "\"event\":\"runtime.ipc_delegation_granted\"",
      "\"event\":\"runtime.ipc_delegation_used\"",
      "\"event\":\"runtime.ipc_delegation_denied\"",
      "\"event\":\"runtime.ipc_session_revoked\"",
      "\"event\":\"runtime.ipc_session_closed\"",
      "\"event\":\"runtime.ipc_session_expired\"",
  };
  for (const char* event : required_events) {
    ASSERT_TRUE(log.find(event) != std::string::npos);
  }
  // Channel key bytes, audit key, payload markers and file contents must never
  // appear in audit records; resources are hashed.
  ASSERT_TRUE(log.find(key_hex(main_key().data())) == std::string::npos);
  ASSERT_TRUE(log.find(kAuditKeyHex) == std::string::npos);
  ASSERT_TRUE(log.find(kSecretPayloadMarker) == std::string::npos);
  ASSERT_TRUE(log.find(kFileSecretMarker) == std::string::npos);
  ASSERT_TRUE(log.find("secret-payload-to-tamper") == std::string::npos);
  ASSERT_TRUE(log.find("written-through-delegation") == std::string::npos);
  // Important semantic reasons are recorded.
  ASSERT_TRUE(log.find("policy_mismatch") != std::string::npos);
  ASSERT_TRUE(log.find("identity_mismatch") != std::string::npos);
  ASSERT_TRUE(log.find("client_proof_invalid") != std::string::npos);
  ASSERT_TRUE(log.find("duplicate_or_old_sequence") != std::string::npos);
  ASSERT_TRUE(log.find("out_of_order_sequence") != std::string::npos);
  ASSERT_TRUE(log.find("stale_key_epoch") != std::string::npos);
  ASSERT_TRUE(log.find("revoked") != std::string::npos);
  ASSERT_TRUE(log.find("expired") != std::string::npos);
  ASSERT_TRUE(log.find("unknown_delegation") != std::string::npos);
}
