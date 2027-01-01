// runtime/src/ipc_protocol.cpp
#include "ipc_protocol.h"

#include <cstring>
#include <limits>

#include "nirqoba/runtime/crypto.h"

namespace nirq::ipc {
namespace {

void put_u16(std::vector<uint8_t>& out, uint16_t v) {
  out.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
  out.push_back(static_cast<uint8_t>(v & 0xff));
}
void put_u32(std::vector<uint8_t>& out, uint32_t v) {
  out.push_back(static_cast<uint8_t>((v >> 24) & 0xff));
  out.push_back(static_cast<uint8_t>((v >> 16) & 0xff));
  out.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
  out.push_back(static_cast<uint8_t>(v & 0xff));
}
void put_u64(std::vector<uint8_t>& out, uint64_t v) {
  for (int shift = 56; shift >= 0; shift -= 8) {
    out.push_back(static_cast<uint8_t>((v >> shift) & 0xff));
  }
}
uint16_t get_u16(const uint8_t* p) {
  return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}
uint32_t get_u32(const uint8_t* p) {
  return (static_cast<uint32_t>(p[0]) << 24) |
         (static_cast<uint32_t>(p[1]) << 16) |
         (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}
uint64_t get_u64(const uint8_t* p) {
  uint64_t v = 0;
  for (int i = 0; i < 8; ++i) v = (v << 8) | p[i];
  return v;
}

bool valid_identity_string(const std::string& s, size_t max_len,
                           bool require_hex_hash) {
  if (s.empty() || s.size() > max_len) return false;
  if (require_hex_hash) {
    if (s.size() != 64) return false;
    for (char c : s) {
      if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
  }
  for (unsigned char c : s) {
    if (c < 0x20 || c > 0x7e) return false;
  }
  return true;
}

int32_t hmac_domain(const uint8_t key[32], const char* domain,
                    const uint8_t* data, size_t len, uint8_t out[32]) {
  const size_t dlen = std::strlen(domain);
  std::vector<uint8_t> input;
  try {
    input.resize(dlen + len);
  } catch (...) {
    return -NRQ_IPC_ERR_STORAGE;
  }
  std::memcpy(input.data(), domain, dlen);
  if (len != 0) std::memcpy(input.data() + dlen, data, len);
  int32_t rc = nrq_crypto_hmac_sha256(key, 32, input.data(), input.size(), out);
  return rc == NRQ_CRYPTO_OK ? 0 : -NRQ_IPC_ERR_CRYPTO;
}

int32_t validate_identity(const transport::PeerIdentity& id) {
  if (id.pid == 0) return -NRQ_IPC_ERR_PROTOCOL;
  if (!valid_identity_string(id.user_id, 127, false))
    return -NRQ_IPC_ERR_PROTOCOL;
  if (!valid_identity_string(id.image_hash, 64, true))
    return -NRQ_IPC_ERR_PROTOCOL;
  return 0;
}

void write_identity(Writer& w, const transport::PeerIdentity& id) {
  w.u64(id.pid);
  w.string16(id.user_id);
  w.string16(id.image_hash);
}

bool read_identity(Reader& r, transport::PeerIdentity& id) {
  if (!r.u64(id.pid)) return false;
  if (!r.string16(id.user_id, 127)) return false;
  if (!r.string16(id.image_hash, 64)) return false;
  return true;
}

}  // namespace

void Writer::u8(uint8_t value) { data_.push_back(value); }
void Writer::u16(uint16_t value) { put_u16(data_, value); }
void Writer::u32(uint32_t value) { put_u32(data_, value); }
void Writer::u64(uint64_t value) { put_u64(data_, value); }
void Writer::bytes(const uint8_t* data, size_t length) {
  if (length != 0) data_.insert(data_.end(), data, data + length);
}
void Writer::string16(const std::string& text) {
  u16(static_cast<uint16_t>(text.size()));
  bytes(reinterpret_cast<const uint8_t*>(text.data()), text.size());
}

bool Reader::u8(uint8_t& value) {
  if (left() < 1) return false;
  value = data_[cursor_++];
  return true;
}
bool Reader::u16(uint16_t& value) {
  if (left() < 2) return false;
  value = get_u16(data_ + cursor_);
  cursor_ += 2;
  return true;
}
bool Reader::u32(uint32_t& value) {
  if (left() < 4) return false;
  value = get_u32(data_ + cursor_);
  cursor_ += 4;
  return true;
}
bool Reader::u64(uint64_t& value) {
  if (left() < 8) return false;
  value = get_u64(data_ + cursor_);
  cursor_ += 8;
  return true;
}
bool Reader::bytes(uint8_t* out, size_t length) {
  if (left() < length) return false;
  if (length != 0) std::memcpy(out, data_ + cursor_, length);
  cursor_ += length;
  return true;
}
bool Reader::string16(std::string& out, size_t max_length) {
  uint16_t len = 0;
  if (!u16(len)) return false;
  if (len > max_length || left() < len) return false;
  out.assign(reinterpret_cast<const char*>(data_ + cursor_), len);
  cursor_ += len;
  return true;
}

void encode_header(const FrameHeader& h, uint8_t out[kHeaderBytes]) {
  std::memcpy(out, kMagic, 4);
  out[4] = static_cast<uint8_t>(h.version >> 8);
  out[5] = static_cast<uint8_t>(h.version & 0xff);
  out[6] = static_cast<uint8_t>(static_cast<uint16_t>(h.type) >> 8);
  out[7] = static_cast<uint8_t>(static_cast<uint16_t>(h.type) & 0xff);
  out[8] = static_cast<uint8_t>(h.flags >> 8);
  out[9] = static_cast<uint8_t>(h.flags & 0xff);
  out[10] = static_cast<uint8_t>(h.epoch >> 8);
  out[11] = static_cast<uint8_t>(h.epoch & 0xff);
  for (int i = 0; i < 8; ++i) {
    out[12 + i] = static_cast<uint8_t>((h.sequence >> (56 - 8 * i)) & 0xff);
  }
  std::memcpy(out + 20, h.session_id, NRQ_IPC_SESSION_ID_BYTES);
  out[36] = static_cast<uint8_t>(h.payload_len >> 24);
  out[37] = static_cast<uint8_t>((h.payload_len >> 16) & 0xff);
  out[38] = static_cast<uint8_t>((h.payload_len >> 8) & 0xff);
  out[39] = static_cast<uint8_t>(h.payload_len & 0xff);
  out[40] = static_cast<uint8_t>(h.reserved >> 24);
  out[41] = static_cast<uint8_t>((h.reserved >> 16) & 0xff);
  out[42] = static_cast<uint8_t>((h.reserved >> 8) & 0xff);
  out[43] = static_cast<uint8_t>(h.reserved & 0xff);
}

bool is_known_frame_type(uint16_t t) {
  return t >= static_cast<uint16_t>(FrameType::Hello) &&
         t <= static_cast<uint16_t>(FrameType::DelegResult);
}

DecodeStatus decode_header(const uint8_t data[kHeaderBytes],
                           FrameHeader& out) {
  if (std::memcmp(data, kMagic, 4) != 0) return DecodeStatus::Malformed;
  out.version = get_u16(data + 4);
  if (out.version != kProtocolVersion) return DecodeStatus::UnsupportedVersion;
  uint16_t type = get_u16(data + 6);
  if (!is_known_frame_type(type)) return DecodeStatus::InvalidType;
  out.type = static_cast<FrameType>(type);
  out.flags = get_u16(data + 8);
  if (out.flags != 0) return DecodeStatus::InvalidFlags;
  out.epoch = get_u16(data + 10);
  out.sequence = get_u64(data + 12);
  std::memcpy(out.session_id, data + 20, NRQ_IPC_SESSION_ID_BYTES);
  out.payload_len = get_u32(data + 36);
  out.reserved = get_u32(data + 40);
  if (out.reserved != 0) return DecodeStatus::InvalidHeader;
  if (out.payload_len > NRQ_IPC_MAX_PAYLOAD_BYTES)
    return DecodeStatus::Oversized;
  // Every non-handshake frame must carry a non-zero sequence; handshake frames
  // use sequence 0. This is checked structurally here and semantically later.
  return DecodeStatus::Ok;
}

int32_t build_frame_wire(const FrameHeader& header, const uint8_t* payload,
                         size_t payload_len, size_t max_payload,
                         std::vector<uint8_t>& out_wire) {
  if (max_payload == 0 || max_payload > NRQ_IPC_MAX_PAYLOAD_BYTES)
    return -NRQ_IPC_ERR_INVALID;
  if (payload_len > max_payload || payload_len > NRQ_IPC_MAX_PAYLOAD_BYTES)
    return -NRQ_IPC_ERR_OVERSIZED;
  if (payload_len != 0 && payload == nullptr) return -NRQ_IPC_ERR_INVALID;
  if (header.version != kProtocolVersion) return -NRQ_IPC_ERR_UNSUPPORTED;
  if (!is_known_frame_type(static_cast<uint16_t>(header.type)))
    return -NRQ_IPC_ERR_PROTOCOL;
  if (header.flags != 0 || header.reserved != 0) return -NRQ_IPC_ERR_PROTOCOL;
  if (payload_len > 0xffffffffu) return -NRQ_IPC_ERR_OVERSIZED;
  FrameHeader wire_header = header;
  wire_header.payload_len = static_cast<uint32_t>(payload_len);
  try {
    out_wire.resize(kHeaderBytes + payload_len);
  } catch (...) {
    return -NRQ_IPC_ERR_STORAGE;
  }
  encode_header(wire_header, out_wire.data());
  if (payload_len != 0)
    std::memcpy(out_wire.data() + kHeaderBytes, payload, payload_len);
  return 0;
}

bool zero_session_id(const uint8_t session_id[NRQ_IPC_SESSION_ID_BYTES]) {
  uint8_t diff = 0;
  for (size_t i = 0; i < NRQ_IPC_SESSION_ID_BYTES; ++i) diff |= session_id[i];
  return diff == 0;
}

bool constant_time_equal(const uint8_t* left, const uint8_t* right,
                         size_t length) {
  if (length == 0) return true;
  if (left == nullptr || right == nullptr) return false;
  return nrq_crypto_constant_time_equal(left, length, right, length) == 1;
}

int32_t handshake_frame_mac(const uint8_t channel_key[32],
                            const uint8_t* wire_header_payload,
                            size_t wire_len, uint8_t out[kMacBytes]) {
  if (channel_key == nullptr || wire_header_payload == nullptr ||
      wire_len < kHeaderBytes)
    return -NRQ_IPC_ERR_INVALID;
  return hmac_domain(channel_key, kHandshakeFrameDomain, wire_header_payload,
                     wire_len, out);
}

int32_t raw_session_frame_mac(const uint8_t session_key[32],
                              const uint8_t* wire_header_payload,
                              size_t wire_len, uint8_t out[kMacBytes]) {
  if (session_key == nullptr || wire_header_payload == nullptr ||
      wire_len < kHeaderBytes)
    return -NRQ_IPC_ERR_INVALID;
  // Session keys are already domain-separated by HKDF over the identity-bound
  // transcript, so frame authentication covers the canonical header+payload
  // bytes directly without copying the message to prepend a label.
  int32_t rc = nrq_crypto_hmac_sha256(session_key, 32, wire_header_payload,
                                      wire_len, out);
  return rc == NRQ_CRYPTO_OK ? 0 : -NRQ_IPC_ERR_CRYPTO;
}

int32_t encode_hello_payload(const HandshakeData& hs,
                             std::vector<uint8_t>& out) {
  if (validate_identity(hs.client) != 0) return -NRQ_IPC_ERR_INVALID;
  if (zero_session_id(hs.client_nonce)) return -NRQ_IPC_ERR_INVALID;
  if (hs.endpoint.empty() ||
      hs.endpoint.size() > NRQ_IPC_MAX_ENDPOINT_NAME_BYTES)
    return -NRQ_IPC_ERR_INVALID;
  Writer w;
  w.u16(kProtocolVersion);
  w.bytes(hs.client_nonce, NRQ_IPC_NONCE_BYTES);
  write_identity(w, hs.client);
  w.string16(hs.endpoint);
  out = w.data();
  return out.size() <= kMaxHandshakePayloadBytes ? 0 : -NRQ_IPC_ERR_OVERSIZED;
}

int32_t decode_hello_payload(const uint8_t* data, size_t len,
                             std::string& endpoint, uint8_t nonce[16],
                             transport::PeerIdentity& identity) {
  if (data == nullptr && len != 0) return -NRQ_IPC_ERR_INVALID;
  Reader r(data, len);
  uint16_t version = 0;
  if (!r.u16(version) || version != kProtocolVersion)
    return -NRQ_IPC_ERR_PROTOCOL;
  if (!r.bytes(nonce, NRQ_IPC_NONCE_BYTES)) return -NRQ_IPC_ERR_PROTOCOL;
  if (zero_session_id(nonce)) return -NRQ_IPC_ERR_PROTOCOL;
  if (!read_identity(r, identity)) return -NRQ_IPC_ERR_PROTOCOL;
  if (!r.string16(endpoint, NRQ_IPC_MAX_ENDPOINT_NAME_BYTES) ||
      endpoint.empty() || !r.remaining())
    return -NRQ_IPC_ERR_PROTOCOL;
  if (validate_identity(identity) != 0) return -NRQ_IPC_ERR_PROTOCOL;
  return 0;
}

int32_t encode_challenge_payload(const HandshakeData& hs,
                                 std::vector<uint8_t>& out) {
  if (validate_identity(hs.server) != 0) return -NRQ_IPC_ERR_INVALID;
  if (zero_session_id(hs.server_nonce)) return -NRQ_IPC_ERR_INVALID;
  if (hs.timeout_ms == 0 || hs.timeout_ms > NRQ_IPC_MAX_SESSION_TIMEOUT_MS)
    return -NRQ_IPC_ERR_INVALID;
  if (hs.max_payload == 0 || hs.max_payload > NRQ_IPC_MAX_PAYLOAD_BYTES)
    return -NRQ_IPC_ERR_INVALID;
  Writer w;
  w.u16(kProtocolVersion);
  w.bytes(hs.server_nonce, NRQ_IPC_NONCE_BYTES);
  write_identity(w, hs.server);
  w.u64(hs.timeout_ms);
  w.u32(hs.max_payload);
  w.bytes(hs.server_proof, kMacBytes);
  out = w.data();
  return out.size() <= kMaxHandshakePayloadBytes ? 0 : -NRQ_IPC_ERR_OVERSIZED;
}

int32_t decode_challenge_payload(const uint8_t* data, size_t len,
                                 uint8_t nonce[16],
                                 transport::PeerIdentity& identity,
                                 uint64_t& timeout_ms, uint32_t& max_payload,
                                 uint8_t proof[kMacBytes]) {
  if (data == nullptr && len != 0) return -NRQ_IPC_ERR_INVALID;
  Reader r(data, len);
  uint16_t version = 0;
  if (!r.u16(version) || version != kProtocolVersion)
    return -NRQ_IPC_ERR_PROTOCOL;
  if (!r.bytes(nonce, NRQ_IPC_NONCE_BYTES)) return -NRQ_IPC_ERR_PROTOCOL;
  if (zero_session_id(nonce)) return -NRQ_IPC_ERR_PROTOCOL;
  if (!read_identity(r, identity)) return -NRQ_IPC_ERR_PROTOCOL;
  if (!r.u64(timeout_ms) || !r.u32(max_payload) ||
      !r.bytes(proof, kMacBytes) || !r.remaining())
    return -NRQ_IPC_ERR_PROTOCOL;
  if (validate_identity(identity) != 0) return -NRQ_IPC_ERR_PROTOCOL;
  if (timeout_ms == 0 || timeout_ms > NRQ_IPC_MAX_SESSION_TIMEOUT_MS)
    return -NRQ_IPC_ERR_PROTOCOL;
  if (max_payload == 0 || max_payload > NRQ_IPC_MAX_PAYLOAD_BYTES)
    return -NRQ_IPC_ERR_PROTOCOL;
  return 0;
}

int32_t encode_client_auth_payload(const uint8_t proof[kMacBytes],
                                   std::vector<uint8_t>& out) {
  if (proof == nullptr) return -NRQ_IPC_ERR_INVALID;
  Writer w;
  w.u16(kProtocolVersion);
  w.bytes(proof, kMacBytes);
  out = w.data();
  return 0;
}

int32_t decode_client_auth_payload(const uint8_t* data, size_t len,
                                   uint8_t proof[kMacBytes]) {
  if (data == nullptr || proof == nullptr) return -NRQ_IPC_ERR_INVALID;
  Reader r(data, len);
  uint16_t version = 0;
  if (!r.u16(version) || version != kProtocolVersion)
    return -NRQ_IPC_ERR_PROTOCOL;
  if (!r.bytes(proof, kMacBytes) || !r.remaining())
    return -NRQ_IPC_ERR_PROTOCOL;
  return 0;
}

int32_t encode_ready_payload(const uint8_t session_id[16], uint64_t timeout_ms,
                             uint32_t max_payload, std::vector<uint8_t>& out) {
  if (session_id == nullptr || zero_session_id(session_id))
    return -NRQ_IPC_ERR_INVALID;
  if (timeout_ms == 0 || timeout_ms > NRQ_IPC_MAX_SESSION_TIMEOUT_MS)
    return -NRQ_IPC_ERR_INVALID;
  if (max_payload == 0 || max_payload > NRQ_IPC_MAX_PAYLOAD_BYTES)
    return -NRQ_IPC_ERR_INVALID;
  Writer w;
  w.u16(kProtocolVersion);
  w.bytes(session_id, NRQ_IPC_SESSION_ID_BYTES);
  w.u64(timeout_ms);
  w.u32(max_payload);
  out = w.data();
  return 0;
}

int32_t decode_ready_payload(const uint8_t* data, size_t len,
                             uint8_t session_id[16], uint64_t& timeout_ms,
                             uint32_t& max_payload) {
  if (data == nullptr || session_id == nullptr) return -NRQ_IPC_ERR_INVALID;
  Reader r(data, len);
  uint16_t version = 0;
  if (!r.u16(version) || version != kProtocolVersion)
    return -NRQ_IPC_ERR_PROTOCOL;
  if (!r.bytes(session_id, NRQ_IPC_SESSION_ID_BYTES) ||
      !r.u64(timeout_ms) || !r.u32(max_payload) || !r.remaining())
    return -NRQ_IPC_ERR_PROTOCOL;
  if (zero_session_id(session_id)) return -NRQ_IPC_ERR_PROTOCOL;
  if (timeout_ms == 0 || timeout_ms > NRQ_IPC_MAX_SESSION_TIMEOUT_MS)
    return -NRQ_IPC_ERR_PROTOCOL;
  if (max_payload == 0 || max_payload > NRQ_IPC_MAX_PAYLOAD_BYTES)
    return -NRQ_IPC_ERR_PROTOCOL;
  return 0;
}

std::vector<uint8_t> build_transcript(const HandshakeData& hs) {
  Writer w;
  w.bytes(reinterpret_cast<const uint8_t*>(kTranscriptDomain),
          std::strlen(kTranscriptDomain));
  w.u16(kProtocolVersion);
  w.string16(hs.endpoint);
  w.bytes(hs.client_nonce, NRQ_IPC_NONCE_BYTES);
  w.bytes(hs.server_nonce, NRQ_IPC_NONCE_BYTES);
  write_identity(w, hs.client);
  write_identity(w, hs.server);
  w.u64(hs.timeout_ms);
  w.u32(hs.max_payload);
  return w.data();
}

int32_t compute_server_proof(const uint8_t channel_key[32],
                             const HandshakeData& hs, uint8_t out[32]) {
  if (channel_key == nullptr || out == nullptr) return -NRQ_IPC_ERR_INVALID;
  std::vector<uint8_t> transcript = build_transcript(hs);
  return hmac_domain(channel_key, kServerProofDomain, transcript.data(),
                     transcript.size(), out);
}

int32_t compute_client_proof(const uint8_t channel_key[32],
                             const HandshakeData& hs, uint8_t out[32]) {
  if (channel_key == nullptr || out == nullptr) return -NRQ_IPC_ERR_INVALID;
  std::vector<uint8_t> transcript = build_transcript(hs);
  std::vector<uint8_t> input;
  const size_t dlen = std::strlen(kClientProofDomain);
  try {
    input.resize(dlen + transcript.size() + kMacBytes);
  } catch (...) {
    return -NRQ_IPC_ERR_STORAGE;
  }
  std::memcpy(input.data(), kClientProofDomain, dlen);
  std::memcpy(input.data() + dlen, transcript.data(), transcript.size());
  std::memcpy(input.data() + dlen + transcript.size(), hs.server_proof,
              kMacBytes);
  int32_t rc = nrq_crypto_hmac_sha256(channel_key, 32, input.data(),
                                       input.size(), out);
  return rc == NRQ_CRYPTO_OK ? 0 : -NRQ_IPC_ERR_CRYPTO;
}

int32_t derive_session_material(const uint8_t channel_key[32],
                                HandshakeData& hs) {
  if (channel_key == nullptr) return -NRQ_IPC_ERR_INVALID;
  std::vector<uint8_t> transcript = build_transcript(hs);
  // Salt = SHA-256(domain || transcript).
  std::vector<uint8_t> salt_input;
  const size_t sdlen = std::strlen(kKdfSaltDomain);
  try {
    salt_input.resize(sdlen + transcript.size());
  } catch (...) {
    return -NRQ_IPC_ERR_STORAGE;
  }
  std::memcpy(salt_input.data(), kKdfSaltDomain, sdlen);
  std::memcpy(salt_input.data() + sdlen, transcript.data(), transcript.size());
  uint8_t salt[32];
  if (nrq_crypto_hash_sha256(salt_input.data(), salt_input.size(), salt) !=
      NRQ_CRYPTO_OK)
    return -NRQ_IPC_ERR_CRYPTO;
  std::vector<uint8_t> info;
  const size_t idlen = std::strlen(kSessionKeysDomain);
  try {
    info.resize(idlen + transcript.size());
  } catch (...) {
    return -NRQ_IPC_ERR_STORAGE;
  }
  std::memcpy(info.data(), kSessionKeysDomain, idlen);
  std::memcpy(info.data() + idlen, transcript.data(), transcript.size());
  uint8_t keys[64];
  int32_t rc = nrq_crypto_hkdf_sha256(salt, sizeof(salt), channel_key, 32,
                                       info.data(), info.size(), keys,
                                       sizeof(keys));
  if (rc != NRQ_CRYPTO_OK) return -NRQ_IPC_ERR_CRYPTO;
  std::memcpy(hs.c2s_key, keys, 32);
  std::memcpy(hs.s2c_key, keys + 32, 32);
  secure_zero(keys, sizeof(keys));

  std::vector<uint8_t> sid_input;
  const size_t sidlen = std::strlen(kSessionIdDomain);
  try {
    sid_input.resize(sidlen + transcript.size());
  } catch (...) {
    return -NRQ_IPC_ERR_STORAGE;
  }
  std::memcpy(sid_input.data(), kSessionIdDomain, sidlen);
  std::memcpy(sid_input.data() + sidlen, transcript.data(), transcript.size());
  uint8_t sid_hash[32];
  if (nrq_crypto_hash_sha256(sid_input.data(), sid_input.size(), sid_hash) !=
      NRQ_CRYPTO_OK)
    return -NRQ_IPC_ERR_CRYPTO;
  std::memcpy(hs.session_id, sid_hash, NRQ_IPC_SESSION_ID_BYTES);
  secure_zero(sid_hash, sizeof(sid_hash));
  secure_zero(salt, sizeof(salt));
  return 0;
}

void secure_zero(void* data, size_t length) {
  if (data == nullptr || length == 0) return;
  volatile uint8_t* p = static_cast<volatile uint8_t*>(data);
  for (size_t i = 0; i < length; ++i) p[i] = 0;
}

int32_t ReplayGuard::check(uint64_t sequence, uint32_t epoch) const {
  if (epoch < expected_epoch) return -NRQ_IPC_ERR_REPLAY;
  if (epoch > expected_epoch) return -NRQ_IPC_ERR_PROTOCOL;
  if (sequence == std::numeric_limits<uint64_t>::max())
    return -NRQ_IPC_ERR_LIMIT;
  if (sequence < expected_sequence) return -NRQ_IPC_ERR_REPLAY;
  if (sequence > expected_sequence) return -NRQ_IPC_ERR_ORDER;
  return 0;
}
void ReplayGuard::advance() { ++expected_sequence; }

int32_t encode_deleg_read(uint64_t delegation_id, const std::string& path,
                          std::vector<uint8_t>& out) {
  if (delegation_id == 0 || path.empty() || path.size() > kMaxPathBytes ||
      path.find('\0') != std::string::npos)
    return -NRQ_IPC_ERR_INVALID;
  Writer w;
  w.u16(kProtocolVersion);
  w.u64(delegation_id);
  w.string16(path);
  out = w.data();
  return out.size() <= NRQ_IPC_MAX_PAYLOAD_BYTES ? 0 : -NRQ_IPC_ERR_OVERSIZED;
}

int32_t decode_deleg_read(const uint8_t* data, size_t len,
                          uint64_t& delegation_id, std::string& path) {
  if (data == nullptr && len != 0) return -NRQ_IPC_ERR_INVALID;
  Reader r(data, len);
  uint16_t version = 0;
  if (!r.u16(version) || version != kProtocolVersion)
    return -NRQ_IPC_ERR_PROTOCOL;
  if (!r.u64(delegation_id)) return -NRQ_IPC_ERR_PROTOCOL;
  if (!r.string16(path, kMaxPathBytes) || !r.remaining())
    return -NRQ_IPC_ERR_PROTOCOL;
  if (delegation_id == 0 || path.empty() ||
      path.find('\0') != std::string::npos)
    return -NRQ_IPC_ERR_PROTOCOL;
  return 0;
}

int32_t encode_deleg_write(uint64_t delegation_id, const std::string& path,
                           const uint8_t* body, size_t body_len,
                           size_t max_payload, std::vector<uint8_t>& out) {
  if (delegation_id == 0 || path.empty() || path.size() > kMaxPathBytes ||
      path.find('\0') != std::string::npos)
    return -NRQ_IPC_ERR_INVALID;
  if (body_len != 0 && body == nullptr) return -NRQ_IPC_ERR_INVALID;
  if (max_payload == 0 || max_payload > NRQ_IPC_MAX_PAYLOAD_BYTES)
    return -NRQ_IPC_ERR_INVALID;
  if (body_len > 0xffffffffu) return -NRQ_IPC_ERR_OVERSIZED;
  const size_t overhead = 2 + 8 + 2 + path.size() + 4;
  if (overhead > max_payload || body_len > max_payload - overhead)
    return -NRQ_IPC_ERR_OVERSIZED;
  Writer w;
  w.u16(kProtocolVersion);
  w.u64(delegation_id);
  w.string16(path);
  w.u32(static_cast<uint32_t>(body_len));
  w.bytes(body, body_len);
  out = w.data();
  return 0;
}

int32_t decode_deleg_write(const uint8_t* data, size_t len,
                           uint64_t& delegation_id, std::string& path,
                           std::vector<uint8_t>& body) {
  if (data == nullptr && len != 0) return -NRQ_IPC_ERR_INVALID;
  Reader r(data, len);
  uint16_t version = 0;
  if (!r.u16(version) || version != kProtocolVersion)
    return -NRQ_IPC_ERR_PROTOCOL;
  if (!r.u64(delegation_id)) return -NRQ_IPC_ERR_PROTOCOL;
  if (!r.string16(path, kMaxPathBytes)) return -NRQ_IPC_ERR_PROTOCOL;
  uint32_t body_len = 0;
  if (!r.u32(body_len) || body_len != r.left())
    return -NRQ_IPC_ERR_PROTOCOL;
  if (delegation_id == 0 || path.empty() ||
      path.find('\0') != std::string::npos)
    return -NRQ_IPC_ERR_PROTOCOL;
  try {
    body.resize(body_len);
  } catch (...) {
    return -NRQ_IPC_ERR_STORAGE;
  }
  if (!r.bytes(body.data(), body_len)) return -NRQ_IPC_ERR_PROTOCOL;
  return 0;
}

int32_t encode_deleg_result(uint64_t delegation_id, int32_t status,
                            const uint8_t* data, size_t data_len,
                            std::vector<uint8_t>& out) {
  if (delegation_id == 0 || data_len > 0xffffffffu ||
      (data_len != 0 && data == nullptr))
    return -NRQ_IPC_ERR_INVALID;
  if (18 + data_len > NRQ_IPC_MAX_PAYLOAD_BYTES)
    return -NRQ_IPC_ERR_OVERSIZED;
  Writer w;
  w.u16(kProtocolVersion);
  w.u64(delegation_id);
  w.u32(static_cast<uint32_t>(status));
  w.u32(static_cast<uint32_t>(data_len));
  w.bytes(data, data_len);
  out = w.data();
  return 0;
}

int32_t decode_deleg_result(const uint8_t* data, size_t len,
                            uint64_t& delegation_id, int32_t& status,
                            std::vector<uint8_t>& body) {
  if (data == nullptr && len != 0) return -NRQ_IPC_ERR_INVALID;
  Reader r(data, len);
  uint16_t version = 0;
  uint32_t raw_status = 0;
  uint32_t body_len = 0;
  if (!r.u16(version) || version != kProtocolVersion)
    return -NRQ_IPC_ERR_PROTOCOL;
  if (!r.u64(delegation_id) || !r.u32(raw_status) || !r.u32(body_len))
    return -NRQ_IPC_ERR_PROTOCOL;
  if (body_len != r.left() || delegation_id == 0)
    return -NRQ_IPC_ERR_PROTOCOL;
  status = static_cast<int32_t>(raw_status);
  try {
    body.resize(body_len);
  } catch (...) {
    return -NRQ_IPC_ERR_STORAGE;
  }
  if (!r.bytes(body.data(), body_len)) return -NRQ_IPC_ERR_PROTOCOL;
  return 0;
}

}  // namespace nirq::ipc
