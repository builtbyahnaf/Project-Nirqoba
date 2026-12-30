// runtime/src/ipc_protocol.h
// Canonical framing, bounded payload codecs and S4-based handshake/session
// cryptographic helpers for S8 IPC. All multi-byte integers are big-endian.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "ipc_transport.h"
#include "nirqoba/runtime/ipc.h"

namespace nirq::ipc {

constexpr uint8_t kMagic[4] = {'N', 'R', 'Q', 'I'};
constexpr uint16_t kProtocolVersion = 1;
constexpr std::size_t kHeaderBytes = NRQ_IPC_HEADER_BYTES;
constexpr std::size_t kMacBytes = NRQ_IPC_MAC_BYTES;
constexpr std::size_t kMaxHandshakePayloadBytes = 2048;
constexpr std::size_t kMaxPathBytes = 4096;
constexpr const char* kHandshakeFrameDomain = "nirqoba-ipc-handshake-frame-v1\n";
constexpr const char* kStraightFrameDomain = "nirqoba-ipc-frame-v1\n";
constexpr const char* kTranscriptDomain = "nirqoba-ipc-transcript-v1\n";
constexpr const char* kServerProofDomain = "nirqoba-ipc-server-proof-v1\n";
constexpr const char* kClientProofDomain = "nirqoba-ipc-client-proof-v1\n";
constexpr const char* kKdfSaltDomain = "nirqoba-ipc-kdf-salt-v1\n";
constexpr const char* kSessionKeysDomain = "nirqoba-ipc-session-keys-v1\n";
constexpr const char* kSessionIdDomain = "nirqoba-ipc-session-id-v1\n";
constexpr const char* kRekeyC2sDomain = "nirqoba-ipc-rekey-c2s-v1\n";
constexpr const char* kRekeyS2cDomain = "nirqoba-ipc-rekey-s2c-v1\n";

enum class FrameType : uint16_t {
  Hello = 1,
  Challenge = 2,
  ClientAuth = 3,
  Ready = 4,
  Data = 5,
  Close = 6,
  RekeyInit = 7,
  RekeyAck = 8,
  DelegRead = 9,
  DelegWrite = 10,
  DelegResult = 11,
};

struct FrameHeader {
  uint16_t version = kProtocolVersion;
  FrameType type = FrameType::Hello;
  uint16_t flags = 0;
  uint16_t epoch = 0;
  uint64_t sequence = 0;
  uint8_t session_id[NRQ_IPC_SESSION_ID_BYTES] = {};
  uint32_t payload_len = 0;
  uint32_t reserved = 0;
};

struct Frame {
  FrameHeader header;
  std::vector<uint8_t> payload;
  std::vector<uint8_t> wire;  // header + payload + MAC as received/sent
  uint8_t mac[kMacBytes] = {};
};

enum class DecodeStatus {
  Ok,
  Truncated,
  Malformed,
  UnsupportedVersion,
  InvalidType,
  InvalidFlags,
  Oversized,
  InvalidHeader,
};

// Header codec. `encode_header` requires validated fields and writes exactly
// 44 bytes. `decode_header` validates magic, version, type, flags, reserved
// and payload length against NRQ_IPC_MAX_PAYLOAD_BYTES.
void encode_header(const FrameHeader& header, uint8_t out[kHeaderBytes]);
DecodeStatus decode_header(const uint8_t data[kHeaderBytes],
                           FrameHeader& out);

// Builds header+payload wire bytes (without MAC) and validates limits. Returns
// 0 or -NRQ_IPC_ERR_OVERSIZED / -NRQ_IPC_ERR_INVALID / -NRQ_IPC_ERR_PROTOCOL.
int32_t build_frame_wire(const FrameHeader& header, const uint8_t* payload,
                         size_t payload_len, size_t max_payload,
                         std::vector<uint8_t>& out_wire);

// Immediately preceding encode/decode helper for handshake frames.
bool zero_session_id(const uint8_t session_id[NRQ_IPC_SESSION_ID_BYTES]);
bool constant_time_equal(const uint8_t* left, const uint8_t* right,
                         size_t length);

// MAC helpers. Input is the canonical 44-byte header plus payload; the domain
// prefix is prepended. Handshake frames use the channel key directly; session
// frames use provider key handles in the runtime and raw-key helpers in tests.
int32_t handshake_frame_mac(const uint8_t channel_key[NRQ_IPC_CHANNEL_KEY_BYTES],
                            const uint8_t* wire_header_payload,
                            size_t wire_len, uint8_t out[kMacBytes]);
int32_t raw_session_frame_mac(const uint8_t session_key[32],
                              const uint8_t* wire_header_payload,
                              size_t wire_len, uint8_t out[kMacBytes]);

// Big-endian bounded writer/reader for handshake and delegated payloads.
class Writer {
 public:
  void u8(uint8_t value);
  void u16(uint16_t value);
  void u32(uint32_t value);
  void u64(uint64_t value);
  void bytes(const uint8_t* data, size_t length);
  void string16(const std::string& text);
  const std::vector<uint8_t>& data() const { return data_; }

 private:
  std::vector<uint8_t> data_;
};

class Reader {
 public:
  explicit Reader(const uint8_t* data, size_t length)
      : data_(data), length_(length) {}
  bool u8(uint8_t& value);
  bool u16(uint16_t& value);
  bool u32(uint32_t& value);
  bool u64(uint64_t& value);
  bool bytes(uint8_t* out, size_t length);
  bool string16(std::string& out, size_t max_length);
  bool remaining() const { return cursor_ == length_; }
  size_t left() const { return length_ - cursor_; }

 private:
  const uint8_t* data_;
  size_t length_;
  size_t cursor_ = 0;
};

struct HandshakeData {
  std::string endpoint;
  uint8_t client_nonce[NRQ_IPC_NONCE_BYTES] = {};
  uint8_t server_nonce[NRQ_IPC_NONCE_BYTES] = {};
  transport::PeerIdentity client;
  transport::PeerIdentity server;
  uint64_t timeout_ms = 0;
  uint32_t max_payload = 0;
  uint8_t server_proof[kMacBytes] = {};
  uint8_t client_proof[kMacBytes] = {};
  uint8_t session_id[NRQ_IPC_SESSION_ID_BYTES] = {};
  uint8_t c2s_key[32] = {};
  uint8_t s2c_key[32] = {};
};

int32_t encode_hello_payload(const HandshakeData& hs, std::vector<uint8_t>& out);
int32_t decode_hello_payload(const uint8_t* data, size_t len,
                             std::string& endpoint, uint8_t nonce[16],
                             transport::PeerIdentity& identity);
int32_t encode_challenge_payload(const HandshakeData& hs,
                                 std::vector<uint8_t>& out);
int32_t decode_challenge_payload(const uint8_t* data, size_t len,
                                 uint8_t nonce[16],
                                 transport::PeerIdentity& identity,
                                 uint64_t& timeout_ms, uint32_t& max_payload,
                                 uint8_t proof[kMacBytes]);
int32_t encode_client_auth_payload(const uint8_t proof[kMacBytes],
                                   std::vector<uint8_t>& out);
int32_t decode_client_auth_payload(const uint8_t* data, size_t len,
                                   uint8_t proof[kMacBytes]);
int32_t encode_ready_payload(const uint8_t session_id[16],
                             uint64_t timeout_ms, uint32_t max_payload,
                             std::vector<uint8_t>& out);
int32_t decode_ready_payload(const uint8_t* data, size_t len,
                             uint8_t session_id[16], uint64_t& timeout_ms,
                             uint32_t& max_payload);

// Transcript and proof derivation. Both sides must call these with identical
// identities, nonces, endpoint, timeout and max payload.
std::vector<uint8_t> build_transcript(const HandshakeData& hs);
int32_t compute_server_proof(const uint8_t channel_key[32],
                             const HandshakeData& hs,
                             uint8_t out[kMacBytes]);
int32_t compute_client_proof(const uint8_t channel_key[32],
                             const HandshakeData& hs,
                             uint8_t out[kMacBytes]);
int32_t derive_session_material(const uint8_t channel_key[32],
                                HandshakeData& hs);
void secure_zero(void* data, size_t length);

// Strict bounded replay/order guard. Frames carry monotonically increasing
// sequence numbers starting at 1 in each direction; control and data frames
// share that sequence space. The key epoch is tracked separately.
struct ReplayGuard {
  uint64_t expected_sequence = 1;
  uint32_t expected_epoch = 1;
  int32_t check(uint64_t sequence, uint32_t epoch) const;
  void advance();
};

// Delegated operation payloads.
enum class DelegOp : uint8_t { Read = 1, Write = 2 };
int32_t encode_deleg_read(uint64_t delegation_id, const std::string& path,
                          std::vector<uint8_t>& out);
int32_t decode_deleg_read(const uint8_t* data, size_t len,
                          uint64_t& delegation_id, std::string& path);
int32_t encode_deleg_write(uint64_t delegation_id, const std::string& path,
                           const uint8_t* body, size_t body_len,
                           size_t max_payload, std::vector<uint8_t>& out);
int32_t decode_deleg_write(const uint8_t* data, size_t len,
                           uint64_t& delegation_id, std::string& path,
                           std::vector<uint8_t>& body);
int32_t encode_deleg_result(uint64_t delegation_id, int32_t status,
                            const uint8_t* data, size_t data_len,
                            std::vector<uint8_t>& out);
int32_t decode_deleg_result(const uint8_t* data, size_t len,
                            uint64_t& delegation_id, int32_t& status,
                            std::vector<uint8_t>& body);

}  // namespace nirq::ipc
