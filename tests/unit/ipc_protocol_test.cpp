// S8 IPC protocol tests: canonical big-endian framing, bounded handshake and
// delegation codecs, transcript proofs, HKDF session material and replay guard.
#include "test_harness.h"

#include <array>
#include <cstring>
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

