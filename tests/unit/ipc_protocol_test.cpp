// S8 IPC protocol tests: canonical big-endian framing, bounded handshake and
// delegation codecs, transcript proofs, HKDF session material and replay guard.
#include "test_harness.h"

#include <array>
#include <chrono>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "ipc_protocol.h"
#include "nirqoba/runtime/crypto.h"
#include "nirqoba/runtime/ipc.h"

using namespace nirq::ipc;

namespace {

transport::PeerIdentity identity(uint64_t pid, const char* user,
                                 uint8_t fill) {
  transport::PeerIdentity id;
  id.pid = pid;
  id.user_id = user;
  id.image_hash.assign(64, '0');
  for (int i = 0; i < 64; ++i) {
    static const char hex[] = "0123456789abcdef";
    id.image_hash[static_cast<size_t>(i)] = hex[(fill + i) & 0x0f];
  }
  return id;
}

HandshakeData sample_handshake() {
  HandshakeData hs;
  hs.endpoint = "nirqoba-test-protocol";
  for (size_t i = 0; i < sizeof(hs.client_nonce); ++i)
    hs.client_nonce[i] = static_cast<uint8_t>(0x10 + i);
  for (size_t i = 0; i < sizeof(hs.server_nonce); ++i)
    hs.server_nonce[i] = static_cast<uint8_t>(0x80 + i);
  hs.client = identity(1234, "S-1-5-21-100", 0x1);
  hs.server = identity(5678, "S-1-5-21-200", 0x7);
  hs.timeout_ms = 60000;
  hs.max_payload = 65536;
  return hs;
}

}  // namespace

TEST(ipc_protocol, deadline_after_ms_saturates_instead_of_wrapping) {
  const auto before = std::chrono::steady_clock::now();
  const auto huge = transport::deadline_after_ms(
      std::numeric_limits<int64_t>::max());
  ASSERT_TRUE(huge > before);
  const auto small = transport::deadline_after_ms(50);
  ASSERT_TRUE(small >= before);
  ASSERT_TRUE(small <= std::chrono::steady_clock::now() +
                           std::chrono::milliseconds(1000));
  const auto zero = transport::deadline_after_ms(0);
  ASSERT_TRUE(zero >= before);
  const auto negative = transport::deadline_after_ms(-1);
  ASSERT_TRUE(negative >= before);
}

TEST(ipc_protocol, header_roundtrip_and_canonical_byte_order) {
  FrameHeader h;
  h.version = 1;
  h.type = FrameType::Data;
  h.flags = 0;
  h.epoch = 0x1234;
  h.sequence = 0x0102030405060708ull;
  for (int i = 0; i < 16; ++i) h.session_id[i] = static_cast<uint8_t>(i + 1);
  h.payload_len = 0x00000103u;
  h.reserved = 0;
  uint8_t encoded[kHeaderBytes];
  encode_header(h, encoded);
  ASSERT_EQ(std::memcmp(encoded, "NRQI", 4), 0);
  ASSERT_EQ(encoded[4], uint8_t{0});
  ASSERT_EQ(encoded[5], uint8_t{1});
  ASSERT_EQ(encoded[6], uint8_t{0});
  ASSERT_EQ(encoded[7], uint8_t{5});
  ASSERT_EQ(encoded[10], uint8_t{0x12});
  ASSERT_EQ(encoded[11], uint8_t{0x34});
  ASSERT_EQ(encoded[12], uint8_t{0x01});
  ASSERT_EQ(encoded[19], uint8_t{0x08});
  ASSERT_EQ(encoded[20], uint8_t{1});
  ASSERT_EQ(encoded[35], uint8_t{16});
  ASSERT_EQ(encoded[36], uint8_t{0});
  ASSERT_EQ(encoded[37], uint8_t{0});
  ASSERT_EQ(encoded[38], uint8_t{1});
  ASSERT_EQ(encoded[39], uint8_t{3});
  FrameHeader decoded;
  ASSERT_TRUE(decode_header(encoded, decoded) == DecodeStatus::Ok);
  ASSERT_EQ(decoded.version, h.version);
  ASSERT_EQ(static_cast<uint16_t>(decoded.type),
            static_cast<uint16_t>(h.type));
  ASSERT_EQ(decoded.epoch, h.epoch);
  ASSERT_EQ(decoded.sequence, h.sequence);
  ASSERT_EQ(decoded.payload_len, h.payload_len);
  ASSERT_EQ(std::memcmp(decoded.session_id, h.session_id, 16), 0);
}

TEST(ipc_protocol, header_rejects_malformed_and_unsupported_fields) {
  FrameHeader h;
  h.type = FrameType::Data;
  h.sequence = 1;
  uint8_t encoded[kHeaderBytes];
  encode_header(h, encoded);
  FrameHeader out;
  uint8_t copy[kHeaderBytes];

  std::memcpy(copy, encoded, kHeaderBytes);
  copy[0] = 'X';
  ASSERT_TRUE(decode_header(copy, out) == DecodeStatus::Malformed);

  std::memcpy(copy, encoded, kHeaderBytes);
  copy[5] = 2;
  ASSERT_TRUE(decode_header(copy, out) == DecodeStatus::UnsupportedVersion);

  std::memcpy(copy, encoded, kHeaderBytes);
  copy[7] = 99;
  ASSERT_TRUE(decode_header(copy, out) == DecodeStatus::InvalidType);

  std::memcpy(copy, encoded, kHeaderBytes);
  copy[9] = 1;
  ASSERT_TRUE(decode_header(copy, out) == DecodeStatus::InvalidFlags);

  std::memcpy(copy, encoded, kHeaderBytes);
  copy[43] = 1;
  ASSERT_TRUE(decode_header(copy, out) == DecodeStatus::InvalidHeader);

  std::memcpy(copy, encoded, kHeaderBytes);
  copy[36] = 0x00;
  copy[37] = 0x01;
  copy[38] = 0x00;
  copy[39] = 0x01;  // 65537 > max payload
  ASSERT_TRUE(decode_header(copy, out) == DecodeStatus::Oversized);
}

TEST(ipc_protocol, build_frame_enforces_limits_before_growth) {
  FrameHeader h;
  h.type = FrameType::Data;
  h.sequence = 1;
  std::vector<uint8_t> payload(16, 0xaa);
  std::vector<uint8_t> wire;
  ASSERT_EQ(build_frame_wire(h, payload.data(), payload.size(), 16, wire), 0);
  ASSERT_EQ(wire.size(), kHeaderBytes + 16);
  ASSERT_EQ(build_frame_wire(h, payload.data(), payload.size(), 15, wire),
            -NRQ_IPC_ERR_OVERSIZED);
  ASSERT_EQ(build_frame_wire(h, payload.data(), 17, 16, wire),
            -NRQ_IPC_ERR_OVERSIZED);
  ASSERT_EQ(build_frame_wire(h, nullptr, 1, 16, wire),
            -NRQ_IPC_ERR_INVALID);
  uint8_t empty = 0;
  ASSERT_EQ(build_frame_wire(h, &empty, 0, 16, wire), 0);
  ASSERT_EQ(wire.size(), kHeaderBytes);
  h.version = 2;
  ASSERT_EQ(build_frame_wire(h, payload.data(), 0, 16, wire),
            -NRQ_IPC_ERR_UNSUPPORTED);
  h.version = 1;
  h.flags = 1;
  ASSERT_EQ(build_frame_wire(h, payload.data(), 0, 16, wire),
            -NRQ_IPC_ERR_PROTOCOL);
  h.flags = 0;
  h.reserved = 1;
  ASSERT_EQ(build_frame_wire(h, payload.data(), 0, 16, wire),
            -NRQ_IPC_ERR_PROTOCOL);
  ASSERT_EQ(build_frame_wire(h, payload.data(), 0, 0, wire),
            -NRQ_IPC_ERR_INVALID);
  ASSERT_EQ(build_frame_wire(h, payload.data(), 0,
                             NRQ_IPC_MAX_PAYLOAD_BYTES + 1, wire),
            -NRQ_IPC_ERR_INVALID);
}

TEST(ipc_protocol, handshake_payload_codecs_roundtrip_and_bounds) {
  HandshakeData hs = sample_handshake();
  std::vector<uint8_t> payload;
  ASSERT_EQ(encode_hello_payload(hs, payload), 0);
  std::string endpoint;
  uint8_t nonce[16];
  transport::PeerIdentity id;
  ASSERT_EQ(decode_hello_payload(payload.data(), payload.size(), endpoint,
                                 nonce, id),
            0);
  ASSERT_EQ(endpoint, hs.endpoint);
  ASSERT_EQ(std::memcmp(nonce, hs.client_nonce, 16), 0);
  ASSERT_EQ(id.pid, hs.client.pid);
  ASSERT_EQ(id.user_id, hs.client.user_id);
  ASSERT_EQ(id.image_hash, hs.client.image_hash);
  // Every truncated prefix must fail without reading past the input.
  for (size_t len = 0; len < payload.size(); ++len) {
    ASSERT_TRUE(decode_hello_payload(payload.data(), len, endpoint, nonce, id) !=
                0);
  }
  ASSERT_TRUE(decode_hello_payload(payload.data(), payload.size() - 1,
                                   endpoint, nonce, id) != 0);

  HandshakeData bad = sample_handshake();
  bad.endpoint = "bad name";
  bad.client.user_id.assign(128, 'a');
  ASSERT_TRUE(encode_hello_payload(bad, payload) != 0);

  hs.server_proof[0] = 0x42;
  ASSERT_EQ(encode_challenge_payload(hs, payload), 0);
  uint8_t server_nonce[16];
  uint64_t timeout = 0;
  uint32_t max_payload = 0;
  uint8_t proof[32];
  ASSERT_EQ(decode_challenge_payload(payload.data(), payload.size(),
                                     server_nonce, id, timeout, max_payload,
                                     proof),
            0);
  ASSERT_EQ(std::memcmp(server_nonce, hs.server_nonce, 16), 0);
  ASSERT_EQ(timeout, hs.timeout_ms);
  ASSERT_EQ(max_payload, hs.max_payload);
  ASSERT_EQ(std::memcmp(proof, hs.server_proof, 32), 0);
  ASSERT_TRUE(decode_challenge_payload(payload.data(), payload.size() - 1,
                                       server_nonce, id, timeout, max_payload,
                                       proof) != 0);
  HandshakeData bad_challenge = sample_handshake();
  bad_challenge.max_payload = NRQ_IPC_MAX_PAYLOAD_BYTES + 1;
  ASSERT_TRUE(encode_challenge_payload(bad_challenge, payload) != 0);

  uint8_t client_proof[32];
  for (int i = 0; i < 32; ++i) client_proof[i] = static_cast<uint8_t>(i);
  ASSERT_EQ(encode_client_auth_payload(client_proof, payload), 0);
  uint8_t decoded_proof[32];
  ASSERT_EQ(decode_client_auth_payload(payload.data(), payload.size(),
                                       decoded_proof),
            0);
  ASSERT_EQ(std::memcmp(decoded_proof, client_proof, 32), 0);
  ASSERT_TRUE(decode_client_auth_payload(payload.data(), payload.size() - 1,
                                         decoded_proof) != 0);

  uint8_t sid[16];
  for (int i = 0; i < 16; ++i) sid[i] = static_cast<uint8_t>(0xa0 + i);
  ASSERT_EQ(encode_ready_payload(sid, 1234, 4096, payload), 0);
  uint8_t decoded_sid[16];
  ASSERT_EQ(decode_ready_payload(payload.data(), payload.size(), decoded_sid,
                                 timeout, max_payload),
            0);
  ASSERT_EQ(std::memcmp(decoded_sid, sid, 16), 0);
  ASSERT_EQ(timeout, uint64_t{1234});
  ASSERT_EQ(max_payload, uint32_t{4096});
  ASSERT_TRUE(decode_ready_payload(payload.data(), payload.size() - 1,
                                   decoded_sid, timeout, max_payload) != 0);
}

TEST(ipc_protocol, zero_nonces_and_session_ids_are_rejected) {
  // All-zero nonces and session IDs are never valid handshake material.
  HandshakeData zero_client = sample_handshake();
  std::memset(zero_client.client_nonce, 0, sizeof(zero_client.client_nonce));
  std::vector<uint8_t> payload;
  ASSERT_EQ(encode_hello_payload(zero_client, payload), -NRQ_IPC_ERR_INVALID);

  HandshakeData zero_server = sample_handshake();
  std::memset(zero_server.server_nonce, 0, sizeof(zero_server.server_nonce));
  ASSERT_EQ(encode_challenge_payload(zero_server, payload),
            -NRQ_IPC_ERR_INVALID);

  uint8_t zero_sid[16] = {};
  ASSERT_EQ(encode_ready_payload(zero_sid, 1000, 4096, payload),
            -NRQ_IPC_ERR_INVALID);

  // Structurally valid wire payloads carrying zero values also fail decode.
  HandshakeData hs = sample_handshake();
  std::string endpoint;
  uint8_t nonce[16];
  transport::PeerIdentity id;
  ASSERT_EQ(encode_hello_payload(hs, payload), 0);
  std::memset(payload.data() + 2, 0, 16);
  ASSERT_EQ(decode_hello_payload(payload.data(), payload.size(), endpoint,
                                 nonce, id),
            -NRQ_IPC_ERR_PROTOCOL);

  ASSERT_EQ(encode_challenge_payload(hs, payload), 0);
  std::memset(payload.data() + 2, 0, 16);
  uint8_t server_nonce[16];
  uint64_t timeout = 0;
  uint32_t max_payload = 0;
  uint8_t proof[32];
  ASSERT_EQ(decode_challenge_payload(payload.data(), payload.size(),
                                     server_nonce, id, timeout, max_payload,
                                     proof),
            -NRQ_IPC_ERR_PROTOCOL);

  uint8_t sid[16];
  for (int i = 0; i < 16; ++i) sid[i] = static_cast<uint8_t>(0x30 + i);
  ASSERT_EQ(encode_ready_payload(sid, 1000, 4096, payload), 0);
  std::memset(payload.data() + 2, 0, 16);
  uint8_t decoded_sid[16];
  ASSERT_EQ(decode_ready_payload(payload.data(), payload.size(), decoded_sid,
                                 timeout, max_payload),
            -NRQ_IPC_ERR_PROTOCOL);
}

TEST(ipc_protocol, proofs_and_session_material_are_bound_and_deterministic) {
  uint8_t key[32];
  for (int i = 0; i < 32; ++i) key[i] = static_cast<uint8_t>(0x20 + i);
  HandshakeData a = sample_handshake();
  HandshakeData b = sample_handshake();
  uint8_t server_proof_a[32];
  uint8_t server_proof_b[32];
  ASSERT_EQ(compute_server_proof(key, a, server_proof_a), 0);
  ASSERT_EQ(compute_server_proof(key, b, server_proof_b), 0);
  ASSERT_EQ(std::memcmp(server_proof_a, server_proof_b, 32), 0);
  std::memcpy(a.server_proof, server_proof_a, 32);
  std::memcpy(b.server_proof, server_proof_b, 32);
  uint8_t client_proof_a[32];
  uint8_t client_proof_b[32];
  ASSERT_EQ(compute_client_proof(key, a, client_proof_a), 0);
  ASSERT_EQ(compute_client_proof(key, b, client_proof_b), 0);
  ASSERT_EQ(std::memcmp(client_proof_a, client_proof_b, 32), 0);
  ASSERT_TRUE(std::memcmp(client_proof_a, server_proof_a, 32) != 0);

  uint8_t other_key[32];
  for (int i = 0; i < 32; ++i) other_key[i] = static_cast<uint8_t>(0x90 + i);
  ASSERT_EQ(compute_server_proof(other_key, a, server_proof_b), 0);
  ASSERT_TRUE(std::memcmp(server_proof_a, server_proof_b, 32) != 0);

  HandshakeData changed = sample_handshake();
  changed.client.pid += 1;
  ASSERT_EQ(compute_server_proof(key, changed, server_proof_b), 0);
  ASSERT_TRUE(std::memcmp(server_proof_a, server_proof_b, 32) != 0);

  ASSERT_EQ(derive_session_material(key, a), 0);
  ASSERT_EQ(derive_session_material(key, b), 0);
  ASSERT_EQ(std::memcmp(a.c2s_key, b.c2s_key, 32), 0);
  ASSERT_EQ(std::memcmp(a.s2c_key, b.s2c_key, 32), 0);
  ASSERT_EQ(std::memcmp(a.session_id, b.session_id, 16), 0);
  ASSERT_TRUE(std::memcmp(a.c2s_key, a.s2c_key, 32) != 0);
  ASSERT_EQ(build_transcript(a).size(), build_transcript(b).size());

  HandshakeData other = sample_handshake();
  ASSERT_EQ(derive_session_material(other_key, other), 0);
  ASSERT_TRUE(std::memcmp(a.c2s_key, other.c2s_key, 32) != 0);
  // Session ID is a public transcript identifier independent of the secret
  // channel key; changing the identity/nonces changes it.
  ASSERT_EQ(std::memcmp(a.session_id, other.session_id, 16), 0);
  HandshakeData changed_nonce = sample_handshake();
  changed_nonce.server_nonce[0] ^= 1;
  ASSERT_EQ(derive_session_material(key, changed_nonce), 0);
  ASSERT_TRUE(std::memcmp(a.session_id, changed_nonce.session_id, 16) != 0);
}

TEST(ipc_protocol, frame_mac_and_replay_guard_rejects_duplicates_and_gaps) {
  uint8_t key[32];
  for (int i = 0; i < 32; ++i) key[i] = static_cast<uint8_t>(i + 3);
  FrameHeader h;
  h.type = FrameType::Data;
  h.sequence = 1;
  h.epoch = 1;
  std::vector<uint8_t> wire;
  ASSERT_EQ(build_frame_wire(h, nullptr, 0, 1024, wire), 0);
  uint8_t mac1[32];
  uint8_t mac2[32];
  ASSERT_EQ(raw_session_frame_mac(key, wire.data(), wire.size(), mac1), 0);
  ASSERT_EQ(raw_session_frame_mac(key, wire.data(), wire.size(), mac2), 0);
  ASSERT_EQ(std::memcmp(mac1, mac2, 32), 0);
  FrameHeader h2 = h;
  h2.sequence = 2;
  wire.clear();
  ASSERT_EQ(build_frame_wire(h2, nullptr, 0, 1024, wire), 0);
  ASSERT_EQ(raw_session_frame_mac(key, wire.data(), wire.size(), mac2), 0);
  ASSERT_TRUE(std::memcmp(mac1, mac2, 32) != 0);
  key[0] ^= 1;
  ASSERT_EQ(raw_session_frame_mac(key, wire.data(), wire.size(), mac2), 0);
  ASSERT_TRUE(std::memcmp(mac1, mac2, 32) != 0);

  ReplayGuard guard;
  ASSERT_EQ(guard.check(1, 1), 0);
  guard.advance();
  ASSERT_EQ(guard.check(1, 1), -NRQ_IPC_ERR_REPLAY);
  ASSERT_EQ(guard.check(3, 1), -NRQ_IPC_ERR_ORDER);
  ASSERT_EQ(guard.check(2, 1), 0);
  guard.advance();
  ASSERT_EQ(guard.check(3, 0), -NRQ_IPC_ERR_REPLAY);
  ASSERT_EQ(guard.check(3, 2), -NRQ_IPC_ERR_PROTOCOL);
  guard.expected_epoch = 2;
  ASSERT_EQ(guard.check(3, 2), 0);
  guard.expected_epoch = 1;
  guard.expected_sequence = UINT64_MAX;
  ASSERT_EQ(guard.check(UINT64_MAX, 1), -NRQ_IPC_ERR_LIMIT);
}

TEST(ipc_protocol, s13_header_and_delegation_mutation_properties) {
  FrameHeader header;
  header.version = 1;
  header.type = FrameType::Data;
  header.flags = 0;
  header.epoch = 7;
  header.sequence = 123456789;
  header.payload_len = 0;
  header.reserved = 0;
  for (int i = 0; i < 16; ++i) header.session_id[i] = 0;
  uint8_t encoded[kHeaderBytes] = {};
  encode_header(header, encoded);
  FrameHeader decoded{};
  const uint8_t values[] = {0x00, 0x01, 0x7f, 0x80, 0xff};
  for (size_t i = 0; i < kHeaderBytes; ++i) {
    for (uint8_t value : values) {
      uint8_t mutated[kHeaderBytes];
      std::memcpy(mutated, encoded, kHeaderBytes);
      mutated[i] = value;
      if (decode_header(mutated, decoded) == DecodeStatus::Ok) {
        uint8_t reencoded[kHeaderBytes] = {};
        encode_header(decoded, reencoded);
        ASSERT_EQ(std::memcmp(reencoded, mutated, kHeaderBytes), 0);
      }
    }
  }

  // Every truncated delegation request or response is rejected without
  // reading past the supplied buffer.
  const std::string path = "C:/tmp/s13-delegation.txt";
  std::vector<uint8_t> payload;
  ASSERT_EQ(encode_deleg_read(42, path, payload), 0);
  for (size_t len = 0; len < payload.size(); ++len) {
    uint64_t id = 0;
    std::string out_path;
    ASSERT_TRUE(decode_deleg_read(payload.data(), len, id, out_path) != 0);
  }
  uint64_t id = 0;
  std::string out_path;
  ASSERT_EQ(decode_deleg_read(payload.data(), payload.size(), id, out_path),
            0);
  std::vector<uint8_t> reencoded;
  ASSERT_EQ(encode_deleg_read(id, out_path, reencoded), 0);
  ASSERT_TRUE(reencoded == payload);

  const uint8_t body[] = {1, 2, 3, 0, 4};
  ASSERT_EQ(encode_deleg_write(43, path, body, sizeof(body), 1024, payload), 0);
  for (size_t len = 0; len < payload.size(); ++len) {
    uint64_t rid = 0;
    std::string rp;
    std::vector<uint8_t> rb;
    ASSERT_TRUE(decode_deleg_write(payload.data(), len, rid, rp, rb) != 0);
  }
  ASSERT_EQ(decode_deleg_write(payload.data(), payload.size(), id, out_path,
                               reencoded),
            0);
  ASSERT_EQ(reencoded.size(), sizeof(body));

  ASSERT_EQ(encode_deleg_result(44, -NRQ_IPC_ERR_INVALID, body, sizeof(body),
                                payload),
            0);
  const size_t result_len = payload.size();
  for (size_t len = 0; len < result_len; ++len) {
    uint64_t rid = 0;
    int32_t st = 0;
    std::vector<uint8_t> rb;
    ASSERT_TRUE(decode_deleg_result(payload.data(), len, rid, st, rb) != 0);
  }

  // A NUL byte inside the length-prefixed path is rejected by decode even
  // though the enclosing payload is structurally complete.
  std::vector<uint8_t> nul_payload;
  ASSERT_EQ(encode_deleg_read(1, std::string("ok"), nul_payload), 0);
  ASSERT_TRUE(nul_payload.size() > 12u);
  nul_payload[12] = 0;
  ASSERT_EQ(decode_deleg_read(nul_payload.data(), nul_payload.size(), id,
                              out_path),
            -NRQ_IPC_ERR_PROTOCOL);

  ReplayGuard guard;
  guard.expected_sequence = UINT64_MAX;
  ASSERT_EQ(guard.check(UINT64_MAX, guard.expected_epoch),
            -NRQ_IPC_ERR_LIMIT);
}

TEST(ipc_protocol, s13_handshake_transcript_mutations_change_session_material) {
  uint8_t key[32];
  for (int i = 0; i < 32; ++i) key[i] = static_cast<uint8_t>(0x40 + i);
  HandshakeData base = sample_handshake();
  ASSERT_EQ(derive_session_material(key, base), 0);
  uint8_t base_c2s[32], base_s2c[32], base_sid[16];
  std::memcpy(base_c2s, base.c2s_key, 32);
  std::memcpy(base_s2c, base.s2c_key, 32);
  std::memcpy(base_sid, base.session_id, 16);
  ASSERT_TRUE(std::memcmp(base_c2s, base_s2c, 32) != 0);

  const auto changed = [&](HandshakeData mutated) {
    ASSERT_EQ(derive_session_material(key, mutated), 0);
    ASSERT_TRUE(std::memcmp(mutated.c2s_key, base_c2s, 32) != 0);
    ASSERT_TRUE(std::memcmp(mutated.s2c_key, base_s2c, 32) != 0);
    ASSERT_TRUE(std::memcmp(mutated.session_id, base_sid, 16) != 0);
  };
  HandshakeData h = base;
  h.endpoint = "nirqoba-test-other";
  changed(h);
  h = base;
  h.client_nonce[0] ^= 1;
  changed(h);
  h = base;
  h.server_nonce[0] ^= 1;
  changed(h);
  h = base;
  h.client.pid += 1;
  changed(h);
  h = base;
  h.server.pid += 1;
  changed(h);
  h = base;
  h.client.user_id += "-x";
  changed(h);
  h = base;
  h.server.image_hash[0] = h.server.image_hash[0] == '0' ? '1' : '0';
  changed(h);
  h = base;
  h.timeout_ms += 1;
  changed(h);
  h = base;
  h.max_payload += 1;
  changed(h);

  // A different channel key changes both directions but not the public
  // transcript-derived session identifier.
  uint8_t other_key[32];
  std::memcpy(other_key, key, 32);
  other_key[0] ^= 1;
  HandshakeData other = base;
  ASSERT_EQ(derive_session_material(other_key, other), 0);
  ASSERT_TRUE(std::memcmp(other.session_id, base_sid, 16) == 0);
  ASSERT_TRUE(std::memcmp(other.c2s_key, base_c2s, 32) != 0);
  ASSERT_TRUE(std::memcmp(other.s2c_key, base_s2c, 32) != 0);
}

TEST(ipc_protocol, delegation_and_identity_codecs_enforce_bounds) {
  std::vector<uint8_t> payload;
  const std::string path = "C:/tmp/nirqoba-delegation-test.txt";
  ASSERT_EQ(encode_deleg_read(7, path, payload), 0);
  uint64_t id = 0;
  std::string decoded_path;
  ASSERT_EQ(decode_deleg_read(payload.data(), payload.size(), id,
                              decoded_path),
            0);
  ASSERT_EQ(id, uint64_t{7});
  ASSERT_EQ(decoded_path, path);
  ASSERT_EQ(decode_deleg_read(payload.data(), payload.size() - 1, id,
                              decoded_path),
            -NRQ_IPC_ERR_PROTOCOL);
  ASSERT_EQ(encode_deleg_read(0, path, payload), -NRQ_IPC_ERR_INVALID);
  ASSERT_EQ(encode_deleg_read(1, "", payload), -NRQ_IPC_ERR_INVALID);
  ASSERT_EQ(encode_deleg_read(1, std::string(4097, 'a'), payload),
            -NRQ_IPC_ERR_INVALID);
  ASSERT_TRUE(encode_deleg_read(1, std::string("a\0b", 3), payload) != 0);

  std::string body = "hello";
  ASSERT_EQ(encode_deleg_write(9, path, reinterpret_cast<const uint8_t*>(
                                            body.data()),
                               body.size(), 1024, payload),
            0);
  std::vector<uint8_t> decoded_body;
  ASSERT_EQ(decode_deleg_write(payload.data(), payload.size(), id,
                               decoded_path, decoded_body),
            0);
  ASSERT_EQ(id, uint64_t{9});
  ASSERT_EQ(decoded_body.size(), body.size());
  ASSERT_EQ(encode_deleg_write(9, path, reinterpret_cast<const uint8_t*>(
                                           body.data()),
                               body.size(), 10, payload),
            -NRQ_IPC_ERR_OVERSIZED);

  std::vector<uint8_t> result;
  ASSERT_EQ(encode_deleg_result(11, -2, reinterpret_cast<const uint8_t*>(
                                           body.data()),
                                body.size(), result),
            0);
  int32_t status = 0;
  ASSERT_EQ(decode_deleg_result(result.data(), result.size(), id, status,
                                decoded_body),
            0);
  ASSERT_EQ(id, uint64_t{11});
  ASSERT_EQ(status, int32_t{-2});
  ASSERT_EQ(decoded_body.size(), body.size());
  std::vector<uint8_t> too_big(NRQ_IPC_MAX_PAYLOAD_BYTES - 17, 0);
  ASSERT_EQ(encode_deleg_result(1, 0, too_big.data(), too_big.size(), result),
            -NRQ_IPC_ERR_OVERSIZED);
  too_big.resize(NRQ_IPC_MAX_PAYLOAD_BYTES - 18);
  ASSERT_EQ(encode_deleg_result(1, 0, too_big.data(), too_big.size(), result),
            0);
}
