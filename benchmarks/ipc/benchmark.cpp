// Reproducible benchmark for NVE S8 secure IPC (1.276-beta, Windows x64).
// Build target: nirqoba_ipc_bench (RelWithDebInfo).
//
// Scenarios cover only material S8 paths: canonical header codec, HMAC over a
// frame, handshake proof derivation and HKDF session key derivation, replay
// guard checks, delegation payload codecs, authenticated named-pipe handshake
// latency, and authenticated message round trips. The benchmark writes JSON to
// stdout and returns non-zero if any round trip fails verification.

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#else
#  include <unistd.h>
#endif

#include "ipc_protocol.h"
#include "nirqoba/runtime/ipc.h"

namespace {

using Clock = std::chrono::steady_clock;

double elapsed_ms(Clock::time_point start, Clock::time_point end) {
  return std::chrono::duration<double, std::milli>(end - start).count();
}

double percentile(std::vector<double> values, int percent) {
  std::sort(values.begin(), values.end());
  const std::size_t n = values.size();
  if (n == 0) return 0.0;
  if (percent <= 0) return values.front();
  if (percent >= 100) return values.back();
  const std::size_t rank =
      (static_cast<std::size_t>(percent) * n + 99u) / 100u;
  const std::size_t index = rank <= 1 ? 0 : rank - 1;
  return values[std::min(index, n - 1)];
}

double median(const std::vector<double>& values) {
  if (values.empty()) return 0.0;
  return percentile(values, 50);
}

uint64_t process_id() {
#ifdef _WIN32
  return static_cast<uint64_t>(GetCurrentProcessId());
#else
  return static_cast<uint64_t>(getpid());
#endif
}

std::string make_identity(const char* user, uint32_t pid) {
  std::string out(user ? user : "");
  out += ":";
  out += std::to_string(pid);
  return out;
}

nirq::ipc::transport::PeerIdentity base_identity(const char* side,
                                                 uint32_t pid) {
  nirq::ipc::transport::PeerIdentity id;
  id.pid = pid;
  id.user_id = make_identity("benchmark-user", pid);
  id.image_hash = std::string(64, 'a');
  (void)side;
  return id;
}

void bench_framing_and_crypto(std::FILE* out) {
  using namespace nirq::ipc;
  constexpr int kHeaderIters = 1000000;
  FrameHeader header;
  header.type = FrameType::Data;
  header.flags = 0;
  header.epoch = 1;
  header.sequence = 123456789ull;
  for (std::size_t i = 0; i < NRQ_IPC_SESSION_ID_BYTES; ++i) {
    header.session_id[i] = static_cast<uint8_t>(i + 1);
  }
  header.payload_len = 1024;
  uint8_t encoded[kHeaderBytes] = {};
  encode_header(header, encoded);
  FrameHeader decoded;
  DecodeStatus status = DecodeStatus::Ok;
  const Clock::time_point h_start = Clock::now();
  for (int i = 0; i < kHeaderIters; ++i) {
    header.sequence = static_cast<uint64_t>(i + 1);
    encode_header(header, encoded);
    status = decode_header(encoded, decoded);
  }
  const Clock::time_point h_end = Clock::now();
  const double header_ns =
      elapsed_ms(h_start, h_end) * 1000000.0 / kHeaderIters;

  std::vector<uint8_t> payload(1024, 0x5a);
  uint8_t header_bytes[kHeaderBytes] = {};
  encode_header(header, header_bytes);
  std::vector<uint8_t> wire(header_bytes, header_bytes + kHeaderBytes);
  wire.insert(wire.end(), payload.begin(), payload.end());
  uint8_t key[kMacBytes];
  for (std::size_t i = 0; i < kMacBytes; ++i) key[i] = static_cast<uint8_t>(i);
  uint8_t mac[kMacBytes] = {};
  constexpr int kMacIters = 20000;
  const Clock::time_point m_start = Clock::now();
  int32_t mac_rc = 0;
  for (int i = 0; i < kMacIters; ++i) {
    wire[8] = static_cast<uint8_t>(i & 0xff);
    mac_rc = raw_session_frame_mac(key, wire.data(), wire.size(), mac);
  }
  const Clock::time_point m_end = Clock::now();
  const double mac_ns = elapsed_ms(m_start, m_end) * 1000000.0 / kMacIters;

  HandshakeData hs;
  hs.endpoint = "nirqoba-ipc-benchmark";
  for (std::size_t i = 0; i < NRQ_IPC_NONCE_BYTES; ++i) {
    hs.client_nonce[i] = static_cast<uint8_t>(i + 1);
    hs.server_nonce[i] = static_cast<uint8_t>(i + 17);
  }
  hs.client = base_identity("client", 101);
  hs.server = base_identity("server", 202);
  hs.timeout_ms = 60000;
  hs.max_payload = NRQ_IPC_MAX_PAYLOAD_BYTES;
  uint8_t channel_key[NRQ_IPC_CHANNEL_KEY_BYTES];
  for (std::size_t i = 0; i < NRQ_IPC_CHANNEL_KEY_BYTES; ++i) {
    channel_key[i] = static_cast<uint8_t>(0xa0 + i);
  }
  uint8_t proof[kMacBytes] = {};
  constexpr int kProofIters = 2000;
  const Clock::time_point p_start = Clock::now();
  int32_t proof_rc = 0;
  for (int i = 0; i < kProofIters; ++i) {
    hs.server_nonce[0] = static_cast<uint8_t>(i & 0xff);
    proof_rc = compute_server_proof(channel_key, hs, proof);
    hs.server_proof[0] = proof[0];
  }
  const Clock::time_point p_end = Clock::now();
  const double proof_ns =
      elapsed_ms(p_start, p_end) * 1000000.0 / kProofIters;

  constexpr int kKdfIters = 1000;
  const Clock::time_point k_start = Clock::now();
  int32_t kdf_rc = 0;
  for (int i = 0; i < kKdfIters; ++i) {
    hs.client_nonce[0] = static_cast<uint8_t>(i & 0xff);
    kdf_rc = derive_session_material(channel_key, hs);
  }
  const Clock::time_point k_end = Clock::now();
  const double kdf_ns = elapsed_ms(k_start, k_end) * 1000000.0 / kKdfIters;

  ReplayGuard guard;
  constexpr int kReplayIters = 1000000;
  const Clock::time_point r_start = Clock::now();
  int32_t replay_rc = 0;
  for (int i = 0; i < kReplayIters; ++i) {
    replay_rc = guard.check(guard.expected_sequence, guard.expected_epoch);
    guard.advance();
  }
  const Clock::time_point r_end = Clock::now();
  const double replay_ns =
      elapsed_ms(r_start, r_end) * 1000000.0 / kReplayIters;

  std::vector<uint8_t> body(1024, 0x33);
  const std::string path = "benchmarks/ipc/delegation/path.txt";
  std::vector<uint8_t> deleg_wire;
  uint64_t deleg_id = 0;
  std::string decoded_path;
  std::vector<uint8_t> decoded_body;
  constexpr int kDelegIters = 10000;
  int32_t deleg_rc = 0;
  const Clock::time_point d_start = Clock::now();
  for (int i = 0; i < kDelegIters; ++i) {
    deleg_wire.clear();
    deleg_rc = encode_deleg_write(static_cast<uint64_t>(i + 1), path,
                                  body.data(), body.size(),
                                  NRQ_IPC_MAX_PAYLOAD_BYTES, deleg_wire);
    if (deleg_rc == 0) {
      deleg_rc = decode_deleg_write(deleg_wire.data(), deleg_wire.size(),
                                    deleg_id, decoded_path, decoded_body);
    }
  }
  const Clock::time_point d_end = Clock::now();
  const double deleg_ns =
      elapsed_ms(d_start, d_end) * 1000000.0 / kDelegIters;

  const bool ok = status == DecodeStatus::Ok && mac_rc == 0 && proof_rc == 0 &&
                  kdf_rc == 0 && replay_rc == 0 && deleg_rc == 0 &&
                  decoded_body.size() == body.size();
  std::fprintf(
      out,
      "  \"protocol_crypto\": {\n"
      "    \"header_encode_decode\": {\"iterations\": %d, \"ns_per_op\": %.3f},\n"
      "    \"frame_hmac_sha256\": {\"payload_bytes\": 1024, \"iterations\": %d, "
      "\"ns_per_op\": %.3f},\n"
      "    \"handshake_server_proof\": {\"iterations\": %d, \"ns_per_op\": %.3f},\n"
      "    \"session_key_derivation_hkdf\": {\"iterations\": %d, \"ns_per_op\": %.3f},\n"
      "    \"replay_guard_check_advance\": {\"iterations\": %d, \"ns_per_op\": %.3f},\n"
      "    \"delegation_write_codec\": {\"iterations\": %d, \"ns_per_op\": %.3f},\n"
      "    \"ok\": %s\n"
      "  },\n",
      kHeaderIters, header_ns, kMacIters, mac_ns, kProofIters, proof_ns,
      kKdfIters, kdf_ns, kReplayIters, replay_ns, kDelegIters, deleg_ns,
      ok ? "true" : "false");
}

void bench_session_paths(std::FILE* out, bool& ok) {
  const uint8_t channel_key[NRQ_IPC_CHANNEL_KEY_BYTES] = {
      0x10, 0x32, 0x54, 0x76, 0x98, 0xba, 0xdc, 0xfe,
      0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef,
      0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88,
      0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 0x0f};
  void* trust = nullptr;
  if (nrq_ipc_trust_create(channel_key, NRQ_IPC_TRUST_SAME_USER, 0, nullptr,
                           nullptr, &trust) != 0) {
    ok = false;
    return;
  }
  const std::string endpoint =
      "nirqoba-ipc-bench-" + std::to_string(process_id());
  void* server = nullptr;
  if (nrq_ipc_server_create(endpoint.c_str(), trust, 16, 600000, 65536,
                            &server) != 0) {
    nrq_ipc_trust_free(trust);
    ok = false;
    return;
  }

  // Handshake latency: a fresh authenticated session per sample over the same
  // listening endpoint. The timer covers the full connect/accept handshake.
  constexpr int kHandshakeSamples = 80;
  std::vector<double> handshake_samples;
  handshake_samples.reserve(kHandshakeSamples);
  for (int i = 0; i < kHandshakeSamples; ++i) {
    std::atomic<bool> go{false};
    void* client_session = nullptr;
    int32_t client_rc = 0;
    std::thread client([&]() {
      while (!go.load(std::memory_order_acquire)) {
        std::this_thread::yield();
      }
      client_rc =
          nrq_ipc_connect(endpoint.c_str(), trust, 5000, &client_session);
    });
    const Clock::time_point start = Clock::now();
    go.store(true, std::memory_order_release);
    void* server_session = nullptr;
    const int32_t accept_rc =
        nrq_ipc_server_accept(server, 5000, &server_session);
    const Clock::time_point end = Clock::now();
    client.join();
    if (accept_rc != 0 || client_rc != 0 || server_session == nullptr ||
        client_session == nullptr) {
      ok = false;
      break;
    }
    handshake_samples.push_back(elapsed_ms(start, end));
    nrq_ipc_session_close(client_session);
    nrq_ipc_session_close(server_session);
    nrq_ipc_session_free(client_session);
    nrq_ipc_session_free(server_session);
  }
  nrq_ipc_server_close(server);
  void* warmup_server = nullptr;
  if (nrq_ipc_server_create(endpoint.c_str(), trust, 16, 600000, 65536,
                            &warmup_server) != 0) {
    nrq_ipc_trust_free(trust);
    ok = false;
    return;
  }
  nrq_ipc_server_close(warmup_server);
  nrq_ipc_server_free(warmup_server);

  // Message round trips: establish one session per payload size, handshake
  // outside the timed region, then measure N authenticated DATA frames from
  // client send to server receive.
  auto run_messages = [&](std::size_t payload_bytes, int messages,
                          const char* label) {
    void* msg_server = nullptr;
    const std::string msg_endpoint =
        endpoint + "-" + std::to_string(payload_bytes);
    if (nrq_ipc_server_create(msg_endpoint.c_str(), trust, 4, 600000,
                              NRQ_IPC_MAX_PAYLOAD_BYTES, &msg_server) != 0) {
      ok = false;
      return;
    }
    void* client_session = nullptr;
    void* server_session = nullptr;
    std::atomic<bool> go{false};
    int32_t connect_rc = 0;
    std::thread connector([&]() {
      while (!go.load(std::memory_order_acquire)) {
        std::this_thread::yield();
      }
      connect_rc = nrq_ipc_connect(msg_endpoint.c_str(), trust, 5000,
                                   &client_session);
    });
    go.store(true, std::memory_order_release);
    const int32_t accept_rc =
        nrq_ipc_server_accept(msg_server, 5000, &server_session);
    connector.join();
    if (accept_rc != 0 || connect_rc != 0 || client_session == nullptr ||
        server_session == nullptr) {
      ok = false;
      nrq_ipc_server_close(msg_server);
      nrq_ipc_server_free(msg_server);
      return;
    }
    std::vector<uint8_t> payload(payload_bytes, 0x7c);
    if (!payload.empty()) payload[0] = 0x42;
    int32_t receive_rc = 0;
    std::atomic<bool> receiver_started{false};
    std::atomic<bool> receiver_done{false};
    std::thread receiver([&]() {
      receiver_started.store(true, std::memory_order_release);
      for (int i = 0; i < messages; ++i) {
        uint8_t* raw = nullptr;
        size_t length = 0;
        const int32_t rc = nrq_ipc_session_receive(server_session, &raw,
                                                   &length, 5000);
        if (rc != 0 || raw == nullptr) {
          receive_rc = rc != 0 ? rc : -NRQ_IPC_ERR_STORAGE;
          break;
        }
        if (static_cast<std::size_t>(length) != payload.size() ||
            (length > 0 && raw[0] != payload[0])) {
          receive_rc = -NRQ_IPC_ERR_INTEGRITY;
        }
        nrq_ipc_free(raw);
        if (receive_rc != 0) break;
      }
      receiver_done.store(true, std::memory_order_release);
    });
    while (!receiver_started.load(std::memory_order_acquire)) {
      std::this_thread::yield();
    }
    int32_t send_rc = 0;
    const Clock::time_point start = Clock::now();
    for (int i = 0; i < messages; ++i) {
      send_rc = nrq_ipc_session_send(
          client_session, payload.empty() ? nullptr : payload.data(),
          payload.size(), 5000);
      if (send_rc != 0) break;
    }
    receiver.join();
    const Clock::time_point end = Clock::now();
    const double ms = elapsed_ms(start, end);
    const bool messages_ok =
        send_rc == 0 && receive_rc == 0 && receiver_done.load();
    if (!messages_ok) ok = false;
    std::fprintf(
        out,
        "  \"messages_%s\": {\"payload_bytes\": %zu, \"messages\": %d, "
        "\"median_ms\": %.3f, \"us_per_message\": %.3f, "
        "\"messages_per_second\": %.1f, \"ok\": %s},\n",
        label, payload_bytes, messages, ms,
        ms * 1000.0 / static_cast<double>(messages),
        static_cast<double>(messages) / (ms / 1000.0 > 0.0 ? ms / 1000.0 : 1.0),
        messages_ok ? "true" : "false");
    nrq_ipc_session_close(client_session);
    nrq_ipc_session_close(server_session);
    nrq_ipc_session_free(client_session);
    nrq_ipc_session_free(server_session);
    nrq_ipc_server_close(msg_server);
    nrq_ipc_server_free(msg_server);
  };

  std::fprintf(out, "  \"session_handshake\": {\"samples\": %d, "
                    "\"p50_ms\": %.3f, \"p95_ms\": %.3f, \"p99_ms\": %.3f, "
                    "\"ok\": %s},\n",
               kHandshakeSamples, median(handshake_samples),
               percentile(handshake_samples, 95),
               percentile(handshake_samples, 99), ok ? "true" : "false");
  run_messages(1024, 4096, "1k");
  run_messages(65536, 512, "64k");
  nrq_ipc_server_close(server);
  nrq_ipc_server_free(server);
  nrq_ipc_trust_free(trust);
}

}  // namespace

int main() {
  if (nrq_ipc_available() != 1) {
    std::fprintf(stderr, "ipc runtime unavailable\n");
    return 1;
  }
  bool ok = true;
  std::FILE* out = stdout;
  std::fprintf(
      out,
      "{\n"
      "  \"benchmark\": \"secure_ipc_s8\",\n"
      "  \"milestone\": \"1.276-beta\",\n"
      "  \"platform\": \"Windows x64 RelWithDebInfo\",\n"
      "  \"guarantees\": %u,\n",
      nrq_ipc_guarantees());
  bench_framing_and_crypto(out);
  bench_session_paths(out, ok);
  std::fprintf(out, "  \"ok\": %s\n}\n", ok ? "true" : "false");
  return ok ? 0 : 1;
}
