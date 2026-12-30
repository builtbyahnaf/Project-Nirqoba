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

