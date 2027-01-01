// runtime/src/audit_runtime.cpp
// Structured security auditing runtime for Nirqoba S5.
//
// This file owns the process audit state: configuration, key rings, canonical
// chained records, append-only storage, recovery, checkpoints and verification.
// Cryptographic primitives come from the S4 platform provider (SHA-256,
// HMAC-SHA256, CSPRNG); no cipher, hash or MAC is implemented here.

#include "nirqoba/runtime/audit.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "audit_internal.h"
#include "audit_schema.h"
#include "audit_storage.h"
#include "crypto_provider.h"

#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#else
#  include <unistd.h>
#endif

namespace nirq::audit {
namespace {

constexpr int32_t kNoError = NRQ_AUDIT_OK;
constexpr std::size_t kKeyMinBytes = 16;
constexpr std::size_t kKeyMaxBytes = 64;
constexpr int kMaxArchiveScan = 4096;

std::string zeros64() { return std::string(64, '0'); }

// Best-effort zeroization for transient and retired key material. The
// compiler may not optimize away volatile stores; a process fence orders them
// before the storage is released. This is not a claim about copies made
// outside the runtime (for example caller-side key buffers or crash dumps).
void secure_zero(void* pointer, std::size_t bytes) {
  if (pointer == nullptr || bytes == 0) return;
  volatile uint8_t* out = static_cast<volatile uint8_t*>(pointer);
  for (std::size_t i = 0; i < bytes; ++i) out[i] = 0;
  std::atomic_thread_fence(std::memory_order_seq_cst);
}

void secure_zero_bytes(std::vector<uint8_t>& bytes) {
  if (!bytes.empty()) secure_zero(bytes.data(), bytes.size());
  bytes.clear();
}

void secure_zero_string(std::string& text) {
  if (!text.empty()) secure_zero(text.data(), text.size());
  text.clear();
}

void secure_zero_key_map(
    std::unordered_map<std::string, std::vector<uint8_t>>& keys) {
  for (auto& entry : keys) secure_zero_bytes(entry.second);
  keys.clear();
}

struct SecretVectorWipe {
  std::vector<uint8_t>& bytes;
  ~SecretVectorWipe() { secure_zero_bytes(bytes); }
};

std::string hex_encode(const uint8_t* data, std::size_t len) {
  static const char* digits = "0123456789abcdef";
  std::string out;
  out.resize(len * 2);
  for (std::size_t i = 0; i < len; ++i) {
    out[i * 2] = digits[(data[i] >> 4) & 0xf];
    out[i * 2 + 1] = digits[data[i] & 0xf];
  }
  return out;
}

int hex_value(char ch) {
  if (ch >= '0' && ch <= '9') return ch - '0';
  if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
  if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
  return -1;
}

bool hex_decode(const std::string& text, std::vector<uint8_t>& out) {
  out.clear();
  if (text.empty() || text.size() % 2 != 0) return false;
  try {
    out.reserve(text.size() / 2);
    for (std::size_t i = 0; i < text.size(); i += 2) {
      const int high = hex_value(text[i]);
      const int low = hex_value(text[i + 1]);
      if (high < 0 || low < 0) {
        // Wipe any decoded prefix before returning; clearing a vector does
        // not erase its capacity.
        secure_zero_bytes(out);
        return false;
      }
      out.push_back(static_cast<uint8_t>((high << 4) | low));
    }
  } catch (...) {
    secure_zero_bytes(out);
    return false;
  }
  return true;
}

bool is_hex_string(const std::string& text, std::size_t bytes) {
  if (text.size() != bytes * 2) return false;
  for (char ch : text) {
    if (hex_value(ch) < 0) return false;
  }
  return true;
}

bool keys_equal(const std::string& left, const std::string& right) {
  if (left.size() != right.size()) return false;
  volatile uint8_t diff = 0;
  for (std::size_t i = 0; i < left.size(); ++i) {
    diff = static_cast<uint8_t>(diff | (static_cast<uint8_t>(left[i]) ^
                                        static_cast<uint8_t>(right[i])));
  }
  return diff == 0;
}

uint64_t process_id() {
#ifdef _WIN32
  return static_cast<uint64_t>(GetCurrentProcessId());
#else
  return static_cast<uint64_t>(::getpid());
#endif
}

uint64_t wall_clock_ms() {
  using namespace std::chrono;
  const auto since_epoch = system_clock::now().time_since_epoch();
  const auto ms = duration_cast<milliseconds>(since_epoch).count();
  return ms < 0 ? 0 : static_cast<uint64_t>(ms);
}

struct AuditState {
  std::mutex mutex;
  bool auto_checked = false;
  bool configured = false;
  bool closed = false;
  bool required = false;
  bool degraded = false;
  bool anchored = false;
  bool unconfigured_events = false;
  bool recovered_tail = false;
  int32_t sync_mode = NRQ_AUDIT_SYNC_DURABLE;
  int64_t max_records = 0;
  int32_t max_archives = 0;
  std::string log_path;
  std::string anchor_path;
  std::vector<uint8_t> active_record_key;
  std::string active_record_key_id;
  std::vector<uint8_t> active_anchor_key;
  std::string active_anchor_key_id;
  std::string last_key_id;
  std::unordered_map<std::string, std::vector<uint8_t>> record_keys;
  std::unordered_map<std::string, std::vector<uint8_t>> anchor_keys;
  std::unordered_map<std::string, std::vector<uint8_t>> pending_record_keys;
  std::unordered_map<std::string, std::vector<uint8_t>> pending_anchor_keys;
  void* writer = nullptr;
  uint64_t seq = 0;
  std::string last_mac = zeros64();
  uint64_t session_records = 0;
  std::string log_id;
  std::string boot_nonce;
  uint32_t rotation_count = 0;
  uint64_t dropped_mandatory = 0;
  uint64_t dropped_optional = 0;
  int32_t last_error = kNoError;
  bool anchor_present = false;
  uint64_t anchor_seq = 0;
  std::string anchor_mac = zeros64();
  uint64_t recovered_tail_bytes = 0;
  std::chrono::steady_clock::time_point mono_origin;
  AuditState() : mono_origin(std::chrono::steady_clock::now()) {}
};

AuditState& state() {
  static AuditState* instance = new AuditState();
  return *instance;
}

struct PendingEvent {
  std::string origin;
  std::string component;
  std::string category;
  std::string event;
  std::string outcome;
  std::string reason;
  std::string operation;
  std::string raw_resource;
  std::string authority;
  std::string correlation;
  int64_t detail = 0;
};

int32_t resource_digest(const std::string& raw, std::string& out) {
  out.clear();
  if (raw.empty()) return kNoError;
  uint8_t digest[32];
  const int32_t status = nirq::crypto::sha256(
      reinterpret_cast<const uint8_t*>(raw.data()), raw.size(), digest);
  if (status != 0) return NRQ_AUDIT_ERR_INTEGRITY;
  out = "sha256:" + hex_encode(digest, 32);
  return kNoError;
}

std::string make_event_id(const std::string& boot_nonce, uint64_t seq) {
  static const char* digits = "0123456789abcdef";
  std::string out = boot_nonce;
  out.push_back('-');
  std::string seq_text(16, '0');
  uint64_t value = seq;
  for (int i = 15; i >= 0 && value != 0; --i) {
    seq_text[static_cast<std::size_t>(i)] = digits[value & 0xf];
    value >>= 4;
  }
  out += seq_text;
  return out;
}

int32_t build_event_locked(const AuditState& st, const PendingEvent& pending,
                           Event& out) {
  out = Event{};
  out.version = kSchemaVersion;
  out.seq = st.seq + 1;
  out.id = make_event_id(st.boot_nonce, out.seq);
  out.ts_unix_ms = static_cast<int64_t>(wall_clock_ms());
  out.clock = kClockSource;
  const auto mono = std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::steady_clock::now() - st.mono_origin)
                        .count();
  out.mono_ns = mono < 0 ? 0 : static_cast<uint64_t>(mono);
  out.pid = process_id();
  out.log_id = st.log_id;
  out.origin = pending.origin;
  out.component = pending.component;
  out.category = pending.category;
  out.event = pending.event;
  out.outcome = pending.outcome;
  out.reason = pending.reason;
  out.operation = pending.operation;
  const int32_t resource_status = resource_digest(pending.raw_resource, out.resource);
  if (resource_status != kNoError) return resource_status;
  out.authority = pending.authority;
  out.correlation = pending.correlation;
  out.detail = pending.detail;
  std::string why;
  if (!validate_event(out, &why)) return NRQ_AUDIT_ERR_INVALID;
  return kNoError;
}

void record_failure_locked(AuditState& st, int32_t status, bool trusted) {
  st.degraded = true;
  st.last_error = status;
  if (trusted) {
    ++st.dropped_mandatory;
  } else {
    ++st.dropped_optional;
  }
}

void close_writer_locked(AuditState& st) {
  if (st.writer != nullptr) {
    storage::close_file(st.writer);
    st.writer = nullptr;
  }
}

bool archive_paths_exist(const std::string& log_path, int& highest,
                         bool require_contiguous, int32_t& error) {
  highest = 0;
  bool seen_gap = false;
  for (int i = 1; i <= kMaxArchiveScan; ++i) {
    const std::string path = log_path + "." + std::to_string(i);
    bool exists = false;
    const int32_t status = storage::file_exists(path, exists);
    if (status != kNoError) {
      error = status;
      return false;
    }
    if (exists) {
      if (require_contiguous && i > highest + 1 && !seen_gap) {
        error = NRQ_AUDIT_ERR_CORRUPT;
        return false;
      }
      highest = i;
    }
  }
  return true;
}

int32_t append_pending_locked(AuditState& st, const PendingEvent& pending,
                              bool trusted, bool allow_rotation,
                              bool count_failure);
int32_t rotate_locked(AuditState& st, bool emit_event, bool trusted);

int32_t write_and_update_locked(AuditState& st, const Event& event,
                                const std::string& body, const std::string& mac,
                                bool trusted) {
  if (st.writer == nullptr) {
    record_failure_locked(st, NRQ_AUDIT_ERR_STORAGE, trusted);
    return NRQ_AUDIT_ERR_STORAGE;
  }
  Record record;
  record.body = event;
  record.integrity.scheme = kIntegrityScheme;
  record.integrity.key_id = st.active_record_key_id;
  record.integrity.prev = st.last_mac;
  record.integrity.mac = mac;
  const std::string line = serialize_record(record) + "\n";
  const int32_t write_status = storage::write_all(
      st.writer, reinterpret_cast<const uint8_t*>(line.data()), line.size());
  if (write_status != kNoError) {
    close_writer_locked(st);
    record_failure_locked(st, NRQ_AUDIT_ERR_STORAGE, trusted);
    return NRQ_AUDIT_ERR_STORAGE;
  }
  if (st.sync_mode == NRQ_AUDIT_SYNC_DURABLE) {
    const int32_t sync_status = storage::sync_file(st.writer);
    if (sync_status != kNoError) {
      close_writer_locked(st);
      record_failure_locked(st, NRQ_AUDIT_ERR_STORAGE, trusted);
      return NRQ_AUDIT_ERR_STORAGE;
    }
  }
  st.seq = event.seq;
  st.last_mac = mac;
  st.last_key_id = st.active_record_key_id;
  ++st.session_records;
  return kNoError;
}

int32_t append_pending_locked(AuditState& st, const PendingEvent& pending,
                              bool trusted, bool allow_rotation,
                              bool count_failure = true) {
  if (st.closed) {
    if (count_failure) {
      if (trusted) {
        ++st.dropped_mandatory;
      } else {
        ++st.dropped_optional;
      }
    }
    return NRQ_AUDIT_ERR_CLOSED;
  }
  if (!st.configured || st.writer == nullptr) {
    if (count_failure) {
      if (trusted) {
        ++st.dropped_mandatory;
      } else {
        ++st.dropped_optional;
      }
    }
    return st.writer == nullptr && st.configured ? NRQ_AUDIT_ERR_STORAGE
                                                  : NRQ_AUDIT_ERR_NOT_CONFIGURED;
  }
  if (allow_rotation && st.max_records > 0 &&
      st.session_records >= static_cast<uint64_t>(st.max_records)) {
    if (st.max_archives > 0) {
      const int32_t rotation_status = rotate_locked(st, true, trusted);
      if (rotation_status != kNoError) return rotation_status;
    } else {
      record_failure_locked(st, NRQ_AUDIT_ERR_BACKPRESSURE, trusted);
      return NRQ_AUDIT_ERR_BACKPRESSURE;
    }
  }
  if (st.active_record_key.empty() || st.active_record_key_id.empty()) {
    record_failure_locked(st, NRQ_AUDIT_ERR_KEY, trusted);
    return NRQ_AUDIT_ERR_KEY;
  }
  Event event;
  const int32_t build_status = build_event_locked(st, pending, event);
  if (build_status != kNoError) {
    if (trusted) record_failure_locked(st, build_status, true);
    return build_status;
  }
  const std::string body = serialize_body(event);
  std::string mac;
  if (!compute_record_mac(st.active_record_key.data(),
                          st.active_record_key.size(),
                          st.active_record_key_id, st.last_mac, body, &mac)) {
    record_failure_locked(st, NRQ_AUDIT_ERR_INTEGRITY, trusted);
    return NRQ_AUDIT_ERR_INTEGRITY;
  }
  const int32_t status =
      write_and_update_locked(st, event, body, mac, trusted);
  if (status != kNoError) return status;
  return kNoError;
}

int32_t rotate_locked(AuditState& st, bool emit_event, bool trusted) {
  close_writer_locked(st);
  int highest = 0;
  int32_t error = kNoError;
  if (!archive_paths_exist(st.log_path, highest, true, error)) {
    record_failure_locked(st, error, trusted);
    return error;
  }
  if (st.max_archives > 0) {
    for (int i = st.max_archives; i <= highest; ++i) {
      const std::string path = st.log_path + "." + std::to_string(i);
      bool exists = false;
      const int32_t exists_status = storage::file_exists(path, exists);
      if (exists_status != kNoError) {
        record_failure_locked(st, exists_status, trusted);
        return exists_status;
      }
      if (exists) {
        const int32_t remove_status = storage::remove_file(path);
        if (remove_status != kNoError) {
          record_failure_locked(st, remove_status, trusted);
          return remove_status;
        }
      }
    }
    if (highest >= st.max_archives) highest = st.max_archives - 1;
  }
  for (int i = highest; i >= 1; --i) {
    const std::string from = st.log_path + "." + std::to_string(i);
    const std::string to = st.log_path + "." + std::to_string(i + 1);
    const int32_t rename_status = storage::rename_replace(from, to);
    if (rename_status != kNoError) {
      record_failure_locked(st, rename_status, trusted);
      return rename_status;
    }
  }
  if (st.session_records > 0) {
    const int32_t rename_status =
        storage::rename_replace(st.log_path, st.log_path + ".1");
    if (rename_status != kNoError) {
      record_failure_locked(st, rename_status, trusted);
      return rename_status;
    }
  } else {
    bool exists = false;
    const int32_t exists_status = storage::file_exists(st.log_path, exists);
    if (exists_status != kNoError) {
      record_failure_locked(st, exists_status, trusted);
      return exists_status;
    }
    if (exists) storage::remove_file(st.log_path);
  }
  const int32_t open_status = storage::open_append(st.log_path, &st.writer);
  if (open_status != kNoError) {
    st.writer = nullptr;
    record_failure_locked(st, open_status, trusted);
    return open_status;
  }
  st.session_records = 0;
  ++st.rotation_count;
  if (emit_event) {
    PendingEvent rotation;
    rotation.origin = "runtime";
    rotation.component = "runtime";
    rotation.category = "runtime";
    rotation.event = "audit.rotation";
    rotation.outcome = "transition";
    rotation.reason = "log_rotated";
    rotation.operation = "audit.rotate_log";
    rotation.detail = static_cast<int64_t>(st.rotation_count);
    const int32_t status =
        append_pending_locked(st, rotation, trusted, false, false);
    if (status != kNoError) {
      record_failure_locked(st, status, trusted);
      return status;
    }
  }
  return kNoError;
}

struct CheckpointData {
  int32_t version = 1;
  std::string log_id;
  uint64_t seq = 0;
  std::string last_mac;
  std::string key_id;
  int64_t created_unix_ms = 0;
  std::string anchor_id;
  std::string mac;
};

std::string checkpoint_canonical_input(const CheckpointData& cp) {
  return "nirqoba-audit-checkpoint-v1\n" + cp.log_id + "\n" +
         std::to_string(cp.seq) + "\n" + cp.last_mac + "\n" + cp.key_id + "\n" +
         cp.anchor_id + "\n" + std::to_string(cp.created_unix_ms);
}

std::string serialize_checkpoint(const CheckpointData& cp) {
  return "{\"checkpoint\":{\"v\":1,\"log_id\":\"" + cp.log_id +
         "\",\"seq\":" + std::to_string(cp.seq) + ",\"last_mac\":\"" +
         cp.last_mac + "\",\"key_id\":\"" + cp.key_id +
         "\",\"created_unix_ms\":" + std::to_string(cp.created_unix_ms) +
         ",\"anchor_id\":\"" + cp.anchor_id + "\"},\"mac\":\"" + cp.mac +
         "\"}";
}

bool parse_checkpoint_canonical(const std::string& line, CheckpointData& cp,
                                std::string* reason) {
  auto fail = [&](const char* why) {
    if (reason != nullptr) *reason = why;
    return false;
  };
  if (line.empty() || line.size() > kMaxRecordBytes) return fail("malformed");
  if (line.find('\n') != std::string::npos ||
      line.find('\r') != std::string::npos) {
    return fail("malformed");
  }
  const std::string prefix = "{\"checkpoint\":{\"v\":1,\"log_id\":\"";
  if (line.compare(0, prefix.size(), prefix) != 0) {
    return fail("unsupported_version");
  }
  std::size_t cursor = prefix.size();
  const std::size_t log_end = line.find('"', cursor);
  if (log_end == std::string::npos) return fail("malformed");
  cp.log_id = line.substr(cursor, log_end - cursor);
  cursor = log_end + 1;
  const std::string seq_key = ",\"seq\":";
  if (line.compare(cursor, seq_key.size(), seq_key) != 0) {
    return fail("malformed");
  }
  cursor += seq_key.size();
  const std::size_t seq_end = line.find(',', cursor);
  if (seq_end == std::string::npos) return fail("malformed");
  const std::string seq_text = line.substr(cursor, seq_end - cursor);
  if (seq_text.empty() || (seq_text.size() > 1 && seq_text[0] == '0')) {
    return fail("malformed");
  }
  uint64_t seq = 0;
  for (char ch : seq_text) {
    if (ch < '0' || ch > '9') return fail("malformed");
    const uint64_t digit = static_cast<uint64_t>(ch - '0');
    if (seq > (static_cast<uint64_t>(-1) - digit) / 10) {
      return fail("malformed");
    }
    seq = seq * 10 + digit;
  }
  cp.seq = seq;
  cursor = seq_end + 1;
  const std::string mac_key = "\"last_mac\":\"";
  if (line.compare(cursor, mac_key.size(), mac_key) != 0) {
    return fail("malformed");
  }
  cursor += mac_key.size();
  const std::size_t mac_end = line.find('"', cursor);
  if (mac_end == std::string::npos) return fail("malformed");
  cp.last_mac = line.substr(cursor, mac_end - cursor);
  cursor = mac_end + 1;
  const std::string key_key = ",\"key_id\":\"";
  if (line.compare(cursor, key_key.size(), key_key) != 0) {
    return fail("malformed");
  }
  cursor += key_key.size();
  const std::size_t key_end = line.find('"', cursor);
  if (key_end == std::string::npos) return fail("malformed");
  cp.key_id = line.substr(cursor, key_end - cursor);
  cursor = key_end + 1;
  const std::string created_key = ",\"created_unix_ms\":";
  if (line.compare(cursor, created_key.size(), created_key) != 0) {
    return fail("malformed");
  }
  cursor += created_key.size();
  const std::size_t created_end = line.find(',', cursor);
  if (created_end == std::string::npos) return fail("malformed");
  const std::string created_text = line.substr(cursor, created_end - cursor);
  if (created_text.empty() || (created_text.size() > 1 && created_text[0] == '0')) {
    return fail("malformed");
  }
  int64_t created = 0;
  for (char ch : created_text) {
    if (ch < '0' || ch > '9') return fail("malformed");
    const int64_t digit = ch - '0';
    if (created > (9223372036854775807LL - digit) / 10) {
      return fail("malformed");
    }
    created = created * 10 + digit;
  }
  cp.created_unix_ms = created;
  cursor = created_end + 1;
  const std::string anchor_key = "\"anchor_id\":\"";
  if (line.compare(cursor, anchor_key.size(), anchor_key) != 0) {
    return fail("malformed");
  }
  cursor += anchor_key.size();
  const std::size_t anchor_end = line.find('"', cursor);
  if (anchor_end == std::string::npos) return fail("malformed");
  cp.anchor_id = line.substr(cursor, anchor_end - cursor);
  cursor = anchor_end + 1;
  const std::string mac_tail = "},\"mac\":\"";
  if (line.compare(cursor, mac_tail.size(), mac_tail) != 0) {
    return fail("malformed");
  }
  cursor += mac_tail.size();
  const std::size_t tail_end = line.find('"', cursor);
  if (tail_end == std::string::npos) return fail("malformed");
  cp.mac = line.substr(cursor, tail_end - cursor);
  cursor = tail_end + 1;
  if (cursor + 1 != line.size() || line[cursor] != '}') {
    return fail("malformed");
  }
  if (!safe_text(cp.log_id.c_str(), 32, false) ||
      !is_hex_string(cp.log_id, 8) ||
      !is_hex_string(cp.last_mac, 32) ||
      !safe_text(cp.key_id.c_str(), 32, false) ||
      cp.key_id.size() != 19 || cp.key_id.compare(0, 3, "rk-") != 0 ||
      !is_hex_string(cp.key_id.substr(3), 8) ||
      !safe_text(cp.anchor_id.c_str(), 32, false) ||
      cp.anchor_id.size() != 19 || cp.anchor_id.compare(0, 3, "ak-") != 0 ||
      !is_hex_string(cp.anchor_id.substr(3), 8) ||
      !is_hex_string(cp.mac, 32)) {
    return fail("invalid_field");
  }
  if (serialize_checkpoint(cp) != line) return fail("non_canonical");
  return true;
}

int32_t verify_checkpoint_text(const std::string& line, const uint8_t* key,
                               std::size_t key_len, CheckpointData& out,
                               std::string* reason) {
  if (key == nullptr || key_len < kKeyMinBytes || key_len > kKeyMaxBytes) {
    if (reason != nullptr) *reason = "key";
    return NRQ_AUDIT_ERR_KEY;
  }
  std::string parse_reason;
  if (!parse_checkpoint_canonical(line, out, &parse_reason)) {
    if (reason != nullptr) *reason = parse_reason;
    return NRQ_AUDIT_ERR_INTEGRITY;
  }
  const std::string expected_anchor_id =
      anchor_key_id(key, key_len);
  if (expected_anchor_id.empty() || out.anchor_id != expected_anchor_id) {
    if (reason != nullptr) *reason = "unknown_anchor_key";
    return NRQ_AUDIT_ERR_KEY;
  }
  if (!is_hex_string(out.log_id, 8) || !is_hex_string(out.last_mac, 32)) {
    if (reason != nullptr) *reason = "invalid_field";
    return NRQ_AUDIT_ERR_INTEGRITY;
  }
  const std::string input = checkpoint_canonical_input(out);
  uint8_t digest[32];
  if (nirq::crypto::hmac_sha256(
          key, key_len, reinterpret_cast<const uint8_t*>(input.data()),
          input.size(), digest) != 0) {
    if (reason != nullptr) *reason = "provider";
    return NRQ_AUDIT_ERR_KEY;
  }
  const std::string expected_mac = hex_encode(digest, 32);
  if (!keys_equal(expected_mac, out.mac)) {
    if (reason != nullptr) *reason = "anchor_tamper";
    return NRQ_AUDIT_ERR_INTEGRITY;
  }
  if (reason != nullptr) *reason = "";
  return kNoError;
}

int32_t read_checkpoint_with_ring_locked(const AuditState& st,
                                         const std::string& path,
                                         CheckpointData& out, bool& present,
                                         std::string* reason) {
  present = false;
  bool exists = false;
  const int32_t exists_status = storage::file_exists(path, exists);
  if (exists_status != kNoError) {
    if (reason != nullptr) *reason = "storage";
    return exists_status;
  }
  if (!exists) {
    if (reason != nullptr) *reason = "missing_anchor";
    return NRQ_AUDIT_ERR_STORAGE;
  }
  present = true;
  std::string line;
  const int32_t read_status = storage::read_file(path, line);
  if (read_status != kNoError) {
    if (reason != nullptr) *reason = "storage";
    return read_status;
  }
  if (!line.empty() && line.back() == '\n') line.pop_back();
  int32_t last_error = NRQ_AUDIT_ERR_KEY;
  std::string last_reason = "unknown_anchor_key";
  for (const auto& entry : st.anchor_keys) {
    CheckpointData candidate;
    std::string candidate_reason;
    const int32_t status = verify_checkpoint_text(
        line, entry.second.data(), entry.second.size(), candidate,
        &candidate_reason);
    if (status == kNoError) {
      out = candidate;
      if (reason != nullptr) reason->clear();
      return kNoError;
    }
    if (status == NRQ_AUDIT_ERR_INTEGRITY) {
      last_error = status;
      if (!candidate_reason.empty()) last_reason = candidate_reason;
    }
  }
  if (reason != nullptr) *reason = last_reason;
  return last_error;
}

int32_t write_checkpoint_locked(AuditState& st, const std::string& path,
                                CheckpointData* out_info) {
  if (st.active_anchor_key.empty() || st.active_anchor_key_id.empty()) {
    return NRQ_AUDIT_ERR_CONFIG;
  }
  if (st.log_id.empty()) return NRQ_AUDIT_ERR_CONFIG;
  CheckpointData cp;
  cp.version = 1;
  cp.log_id = st.log_id;
  cp.seq = st.seq;
  cp.last_mac = st.last_mac;
  cp.key_id = st.seq == 0 ? st.active_record_key_id : st.last_key_id;
  if (cp.key_id.empty()) cp.key_id = st.active_record_key_id;
  cp.created_unix_ms = static_cast<int64_t>(wall_clock_ms());
  cp.anchor_id = st.active_anchor_key_id;
  const std::string input = checkpoint_canonical_input(cp);
  uint8_t digest[32];
  if (nirq::crypto::hmac_sha256(
          st.active_anchor_key.data(), st.active_anchor_key.size(),
          reinterpret_cast<const uint8_t*>(input.data()), input.size(),
          digest) != 0) {
    return NRQ_AUDIT_ERR_KEY;
  }
  cp.mac = hex_encode(digest, 32);
  const std::string line = serialize_checkpoint(cp);
  const int32_t status = storage::atomic_write_file(
      path, line, st.sync_mode == NRQ_AUDIT_SYNC_DURABLE);
  if (status != kNoError) return status;
  if (path == st.anchor_path) {
    st.anchor_present = true;
    st.anchor_seq = cp.seq;
    st.anchor_mac = cp.last_mac;
    st.anchored = true;
  }
  if (out_info != nullptr) {
    out_info->seq = cp.seq;
    out_info->created_unix_ms = cp.created_unix_ms;
    out_info->last_mac = cp.last_mac;
    out_info->key_id = cp.key_id;
    out_info->log_id = cp.log_id;
    out_info->anchor_id = cp.anchor_id;
  }
  return kNoError;
}

struct ScanOptions {
  bool allow_tail_recovery = false;
  bool check_anchor = true;
  bool check_prefix = true;
};

struct ScanResult {
  uint64_t records = 0;
  uint64_t first_seq = 0;
  uint64_t last_seq = 0;
  std::string last_mac = zeros64();
  std::string last_key_id;
  std::string log_id;
  uint64_t active_records = 0;
  bool prefix_gap = false;
  bool recovered_tail = false;
  uint64_t truncated_bytes = 0;
  bool anchored = false;
  bool unanchored = false;
  bool anchor_present = false;
  uint64_t anchor_seq = 0;
  std::string anchor_mac = zeros64();
  bool tail_after_anchor = false;
  uint64_t failure_seq = 0;
  std::string failure_reason;
};

uint64_t parse_positive_u64_text(const std::string& text, bool& ok) {
  ok = false;
  if (text.empty()) return 0;
  if (text.size() > 1 && text[0] == '0') return 0;
  uint64_t value = 0;
  for (char ch : text) {
    if (ch < '0' || ch > '9') return 0;
    const uint64_t digit = static_cast<uint64_t>(ch - '0');
    if (value > (static_cast<uint64_t>(-1) - digit) / 10) return 0;
    value = value * 10 + digit;
  }
  ok = true;
  return value;
}

int32_t verify_segments_locked(const AuditState& st, const ScanOptions& opts,
                               ScanResult& scan) {
  CheckpointData anchor_cp;
  if (opts.check_anchor && st.anchor_path.empty()) {
    scan.unanchored = true;
  }
  if (opts.check_anchor && st.anchor_path.size() != 0) {
    bool present = false;
    std::string reason;
    const int32_t cp_status = read_checkpoint_with_ring_locked(
        st, st.anchor_path, anchor_cp, present, &reason);
    if (!present) {
      scan.anchor_present = false;
      scan.unanchored = true;
    } else {
      if (cp_status != kNoError) {
        scan.failure_reason = reason.empty() ? "anchor" : reason;
        return cp_status;
      }
      scan.anchor_present = true;
      scan.anchor_seq = anchor_cp.seq;
      scan.anchor_mac = anchor_cp.last_mac;
    }
  }
  std::vector<std::string> segments;
  int highest = 0;
  int32_t error = kNoError;
  if (!archive_paths_exist(st.log_path, highest, true, error)) {
    scan.failure_reason = "archive_gap";
    return error;
  }
  for (int i = highest; i >= 1; --i) {
    segments.push_back(st.log_path + "." + std::to_string(i));
  }
  bool active_exists = false;
  const int32_t active_status =
      storage::file_exists(st.log_path, active_exists);
  if (active_status != kNoError) {
    scan.failure_reason = "storage";
    return active_status;
  }
  const bool active_is_last = active_exists;
  if (active_exists) segments.push_back(st.log_path);

  std::unordered_set<std::string> seen_ids;
  bool first_record = true;
  uint64_t previous_seq = 0;
  std::string previous_mac = zeros64();
  std::string log_id;
  bool anchor_match = false;
  std::string anchor_match_mac;

  for (std::size_t index = 0; index < segments.size(); ++index) {
    const std::string& path = segments[index];
    const bool is_active = active_is_last && index + 1 == segments.size();
    std::string contents;
    const int32_t read_status = storage::read_file(path, contents);
    if (read_status != kNoError) {
      scan.failure_reason = "storage";
      return read_status;
    }
    if (!contents.empty() && contents.back() != '\n') {
      if (opts.allow_tail_recovery && is_active) {
        const std::size_t newline = contents.rfind('\n');
        const std::size_t keep = newline == std::string::npos ? 0 : newline + 1;
        scan.truncated_bytes = contents.size() - keep;
        const int32_t truncate_status = storage::truncate_file(path, keep);
        if (truncate_status != kNoError) {
          scan.failure_reason = "storage";
          return truncate_status;
        }
        contents.resize(keep);
        scan.recovered_tail = true;
      } else {
        scan.failure_reason = "incomplete_record";
        return NRQ_AUDIT_ERR_CORRUPT;
      }
    }
    std::size_t cursor = 0;
    while (cursor < contents.size()) {
      const std::size_t newline = contents.find('\n', cursor);
      const std::string line = contents.substr(cursor, newline - cursor);
      cursor = newline + 1;
      if (line.empty()) {
        scan.failure_reason = "malformed";
        return NRQ_AUDIT_ERR_CORRUPT;
      }
      ParseResult parsed = parse_record(line);
      if (parsed.status != ParseStatus::Ok) {
        scan.failure_reason = parse_status_reason(parsed.status);
        if (parsed.status == ParseStatus::UnsupportedVersion) {
          return NRQ_AUDIT_ERR_VERSION;
        }
        if (parsed.status == ParseStatus::Malformed ||
            parsed.status == ParseStatus::NonCanonical) {
          scan.failure_reason = parse_status_reason(parsed.status);
        }
        return NRQ_AUDIT_ERR_CORRUPT;
      }
      const Record& record = parsed.record;
      scan.failure_seq = record.body.seq;
      if (!seen_ids.insert(record.body.id).second) {
        scan.failure_reason = "duplicate_id";
        return NRQ_AUDIT_ERR_CORRUPT;
      }
      if (first_record) {
        first_record = false;
        scan.first_seq = record.body.seq;
        if (record.body.seq != 1) {
          scan.prefix_gap = true;
        }
        if (record.body.seq == 1 && record.integrity.prev != zeros64()) {
          scan.failure_reason = "chain";
          return NRQ_AUDIT_ERR_INTEGRITY;
        }
        log_id = record.body.log_id;
      } else {
        if (record.body.seq != previous_seq + 1) {
          scan.failure_reason = "chain";
          return NRQ_AUDIT_ERR_INTEGRITY;
        }
        if (!keys_equal(record.integrity.prev, previous_mac)) {
          scan.failure_reason = "chain";
          return NRQ_AUDIT_ERR_INTEGRITY;
        }
        if (record.body.log_id != log_id) {
          scan.failure_reason = "log_id";
          return NRQ_AUDIT_ERR_INTEGRITY;
        }
      }
      const auto key_it = st.record_keys.find(record.integrity.key_id);
      if (key_it == st.record_keys.end()) {
        scan.failure_reason = "unknown_key";
        return NRQ_AUDIT_ERR_KEY;
      }
      if (record.integrity.scheme != kIntegrityScheme ||
          record.integrity.prev.size() != 64 ||
          record.integrity.mac.size() != 64) {
        scan.failure_reason = "malformed_integrity";
        return NRQ_AUDIT_ERR_CORRUPT;
      }
      const std::string body = serialize_body(record.body);
      std::string expected_mac;
      if (!compute_record_mac(key_it->second.data(), key_it->second.size(),
                              record.integrity.key_id, record.integrity.prev,
                              body, &expected_mac)) {
        scan.failure_reason = "provider";
        return NRQ_AUDIT_ERR_KEY;
      }
      if (!keys_equal(expected_mac, record.integrity.mac)) {
        scan.failure_reason = "tamper";
        return NRQ_AUDIT_ERR_INTEGRITY;
      }
      if (opts.check_anchor && st.anchor_path.size() != 0 &&
          scan.anchor_present && record.body.seq == scan.anchor_seq) {
        anchor_match = true;
        anchor_match_mac = record.integrity.mac;
      }
      previous_seq = record.body.seq;
      previous_mac = record.integrity.mac;
      scan.last_seq = record.body.seq;
      scan.last_mac = record.integrity.mac;
      scan.last_key_id = record.integrity.key_id;
      ++scan.records;
      if (is_active) ++scan.active_records;
    }
  }
  scan.log_id = log_id;

  if (opts.check_anchor && st.anchor_path.size() != 0 &&
      scan.anchor_present) {
    if (scan.records > 0 && anchor_cp.log_id != scan.log_id) {
      scan.failure_reason = "anchor_log_id";
      return NRQ_AUDIT_ERR_INTEGRITY;
    }
    if (anchor_cp.seq > scan.last_seq) {
      scan.failure_reason = "rollback";
      return NRQ_AUDIT_ERR_ROLLBACK;
    }
    if (anchor_cp.seq > 0) {
      if (scan.records == 0 || anchor_cp.seq < scan.first_seq) {
        scan.failure_reason = "anchor_prefix_missing";
        return NRQ_AUDIT_ERR_TRUNCATED;
      }
      if (!anchor_match) {
        scan.failure_reason = "anchor_record_missing";
        return NRQ_AUDIT_ERR_INTEGRITY;
      }
      if (!keys_equal(anchor_match_mac, anchor_cp.last_mac)) {
        scan.failure_reason = "anchor_mismatch";
        return NRQ_AUDIT_ERR_INTEGRITY;
      }
    }
    scan.anchored = true;
    if (anchor_cp.seq < scan.last_seq) scan.tail_after_anchor = true;
  }

  if (scan.prefix_gap && opts.check_prefix) {
    scan.failure_reason = "missing_prefix";
    return NRQ_AUDIT_ERR_TRUNCATED;
  }
  return kNoError;
}

void fill_verification_from_scan(const ScanResult& scan, int32_t status,
                                 NrqAuditVerification* out) {
  if (out == nullptr) return;
  out->struct_size = sizeof(NrqAuditVerification);
  out->status = status;
  out->records = scan.records;
  out->first_seq = scan.first_seq;
  out->last_seq = scan.last_seq;
  out->failure_seq = scan.failure_seq;
  out->flags = 0;
  if (scan.anchored) out->flags |= NRQ_AUDIT_VERIFY_ANCHORED;
  if (scan.unanchored) out->flags |= NRQ_AUDIT_VERIFY_UNANCHORED;
  if (scan.tail_after_anchor) out->flags |= NRQ_AUDIT_VERIFY_TAIL_AFTER_ANCHOR;
  std::strncpy(out->last_mac, scan.last_mac.c_str(), sizeof(out->last_mac) - 1);
  out->last_mac[sizeof(out->last_mac) - 1] = '\0';
  std::strncpy(out->key_id, scan.last_key_id.c_str(), sizeof(out->key_id) - 1);
  out->key_id[sizeof(out->key_id) - 1] = '\0';
  std::strncpy(out->failure_reason, scan.failure_reason.c_str(),
               sizeof(out->failure_reason) - 1);
  out->failure_reason[sizeof(out->failure_reason) - 1] = '\0';
}

void fill_checkpoint_info(const CheckpointData& cp, int32_t status,
                          NrqAuditCheckpointInfo* out) {
  if (out == nullptr) return;
  out->struct_size = sizeof(NrqAuditCheckpointInfo);
  out->status = status;
  out->seq = cp.seq;
  out->created_unix_ms = static_cast<uint64_t>(cp.created_unix_ms < 0 ? 0 : cp.created_unix_ms);
  out->flags = cp.seq == 0 ? 0u : 1u;
  std::strncpy(out->last_mac, cp.last_mac.c_str(), sizeof(out->last_mac) - 1);
  out->last_mac[sizeof(out->last_mac) - 1] = '\0';
  std::strncpy(out->key_id, cp.key_id.c_str(), sizeof(out->key_id) - 1);
  out->key_id[sizeof(out->key_id) - 1] = '\0';
  std::strncpy(out->log_id, cp.log_id.c_str(), sizeof(out->log_id) - 1);
  out->log_id[sizeof(out->log_id) - 1] = '\0';
  std::strncpy(out->anchor_id, cp.anchor_id.c_str(), sizeof(out->anchor_id) - 1);
  out->anchor_id[sizeof(out->anchor_id) - 1] = '\0';
}

bool parse_env_i64(const char* text, int64_t& out) {
  if (text == nullptr || *text == '\0') return false;
  char* end = nullptr;
  errno = 0;
  const long long value = std::strtoll(text, &end, 10);
  if (errno != 0 || end == text || *end != '\0') return false;
  out = static_cast<int64_t>(value);
  return true;
}

bool copy_key(const uint8_t* key, std::size_t len, std::vector<uint8_t>& out) {
  if (key == nullptr || len < kKeyMinBytes || len > kKeyMaxBytes) return false;
  try {
    out.assign(key, key + len);
  } catch (...) {
    secure_zero_bytes(out);
    return false;
  }
  return true;
}

int32_t configure_locked(AuditState& st, const char* log_path,
                         const uint8_t* record_key, std::size_t record_len,
                         const uint8_t* anchor_key, std::size_t anchor_len,
                         const char* anchor_path, int64_t max_records,
                         int32_t max_archives, int32_t sync_mode,
                         int32_t required_mode, bool auto_config) {
  if (log_path == nullptr || log_path[0] == '\0') return NRQ_AUDIT_ERR_INVALID;
  if (max_records < 0 || max_archives < 0) return NRQ_AUDIT_ERR_INVALID;
  if (sync_mode != NRQ_AUDIT_SYNC_NONE && sync_mode != NRQ_AUDIT_SYNC_DURABLE) {
    return NRQ_AUDIT_ERR_INVALID;
  }
  if (max_archives > 0 && max_records == 0) return NRQ_AUDIT_ERR_INVALID;
  std::vector<uint8_t> record_key_copy;
  if (!copy_key(record_key, record_len, record_key_copy)) {
    return NRQ_AUDIT_ERR_INVALID;
  }
  struct TransientKeyWipe {
    std::vector<uint8_t>& record;
    std::vector<uint8_t>& anchor;
    bool released = false;
    ~TransientKeyWipe() {
      if (released) return;
      secure_zero_bytes(record);
      secure_zero_bytes(anchor);
    }
  };
  std::vector<uint8_t> anchor_key_copy;
  TransientKeyWipe transient_wipe{record_key_copy, anchor_key_copy};
  const bool has_anchor = anchor_path != nullptr && anchor_path[0] != '\0';
  if (has_anchor) {
    if (!copy_key(anchor_key, anchor_len, anchor_key_copy)) {
      return NRQ_AUDIT_ERR_INVALID;
    }
  }

  close_writer_locked(st);
  // Keep both previously registered keys and pending keys across a
  // reconfigure: rotated history keys remain necessary to verify the log.
  auto previous_record_keys = std::move(st.pending_record_keys);
  for (auto& entry : st.record_keys) {
    previous_record_keys[entry.first] = std::move(entry.second);
  }
  auto previous_anchor_keys = std::move(st.pending_anchor_keys);
  for (auto& entry : st.anchor_keys) {
    previous_anchor_keys[entry.first] = std::move(entry.second);
  }
  st.auto_checked = true;
  st.configured = false;
  st.closed = false;
  st.required = required_mode != 0;
  st.degraded = false;
  st.anchored = false;
  st.unconfigured_events = false;
  st.recovered_tail = false;
  st.recovered_tail_bytes = 0;
  st.sync_mode = sync_mode;
  st.max_records = max_records;
  st.max_archives = max_archives;
  st.log_path = log_path;
  st.anchor_path = has_anchor ? anchor_path : "";
  st.active_record_key = record_key_copy;
  st.active_record_key_id = record_key_id(st.active_record_key.data(),
                                          st.active_record_key.size());
  if (st.active_record_key_id.empty()) return NRQ_AUDIT_ERR_KEY;
  st.active_anchor_key.clear();
  st.active_anchor_key_id.clear();
  st.last_key_id.clear();
  st.record_keys = std::move(previous_record_keys);
  st.record_keys[st.active_record_key_id] = st.active_record_key;
  st.anchor_keys = std::move(previous_anchor_keys);
  if (has_anchor) {
    st.active_anchor_key = anchor_key_copy;
    secure_zero_bytes(anchor_key_copy);
    st.active_anchor_key_id = anchor_key_id(st.active_anchor_key.data(),
                                            st.active_anchor_key.size());
    if (st.active_anchor_key_id.empty()) return NRQ_AUDIT_ERR_KEY;
    if (st.anchor_keys.find(st.active_anchor_key_id) == st.anchor_keys.end()) {
      st.anchor_keys[st.active_anchor_key_id] = st.active_anchor_key;
    }
  }
  transient_wipe.released = true;
  secure_zero_bytes(record_key_copy);
  secure_zero_bytes(anchor_key_copy);
  st.writer = nullptr;
  st.seq = 0;
  st.last_mac = zeros64();
  st.session_records = 0;
  st.log_id.clear();
  st.boot_nonce.clear();
  st.rotation_count = 0;
  st.last_error = kNoError;
  st.anchor_present = false;
  st.anchor_seq = 0;
  st.anchor_mac = zeros64();
  st.mono_origin = std::chrono::steady_clock::now();

  uint8_t nonce[8];
  if (nirq::crypto::random_bytes(nonce, sizeof(nonce)) != 0) {
    st.last_error = NRQ_AUDIT_ERR_ENTROPY;
    return NRQ_AUDIT_ERR_ENTROPY;
  }
  st.boot_nonce = hex_encode(nonce, sizeof(nonce));

  ScanOptions options;
  options.allow_tail_recovery = true;
  options.check_anchor = true;
  options.check_prefix = true;
  ScanResult scan;
  const int32_t scan_status = verify_segments_locked(st, options, scan);
  if (scan_status != kNoError) {
    st.last_error = scan_status;
    return scan_status;
  }
  st.seq = scan.last_seq;
  st.last_mac = scan.last_mac;
  st.last_key_id = scan.last_key_id.empty() ? st.active_record_key_id
                                            : scan.last_key_id;
  st.session_records = scan.active_records;
  st.rotation_count = 0;
  {
    int highest = 0;
    int32_t archive_error = kNoError;
    if (archive_paths_exist(st.log_path, highest, true, archive_error)) {
      st.rotation_count = static_cast<uint32_t>(highest);
    }
  }
  st.anchor_present = scan.anchor_present;
  st.anchor_seq = scan.anchor_seq;
  st.anchor_mac = scan.anchor_mac;
  st.anchored = scan.anchored;
  st.recovered_tail = scan.recovered_tail;
  st.recovered_tail_bytes = scan.truncated_bytes;
  if (scan.records == 0) {
    uint8_t log_bytes[8];
    if (nirq::crypto::random_bytes(log_bytes, sizeof(log_bytes)) != 0) {
      st.last_error = NRQ_AUDIT_ERR_ENTROPY;
      return NRQ_AUDIT_ERR_ENTROPY;
    }
    st.log_id = hex_encode(log_bytes, sizeof(log_bytes));
  } else {
    st.log_id = scan.log_id;
  }

  const int32_t open_status = storage::open_append(st.log_path, &st.writer);
  if (open_status != kNoError) {
    st.writer = nullptr;
    st.last_error = open_status;
    return open_status;
  }
  st.configured = true;
  st.closed = false;
  st.degraded = false;
  st.last_error = kNoError;

  PendingEvent init;
  init.origin = "runtime";
  init.component = "runtime";
  init.category = "runtime";
  init.event = "audit.init";
  init.outcome = "success";
  init.reason = "sink_configured";
  init.operation = "audit.configure";
  init.detail = auto_config ? 1 : 0;
  int32_t status = append_pending_locked(st, init, true, true, false);
  if (status != kNoError) {
    close_writer_locked(st);
    st.configured = false;
    st.last_error = status;
    return status;
  }
  if (st.recovered_tail) {
    PendingEvent recovery;
    recovery.origin = "runtime";
    recovery.component = "runtime";
    recovery.category = "runtime";
    recovery.event = "audit.recovery";
    recovery.outcome = "transition";
    recovery.reason = "torn_tail_truncated";
    recovery.operation = "audit.recover";
    recovery.detail = static_cast<int64_t>(st.recovered_tail_bytes);
    status = append_pending_locked(st, recovery, true, true, false);
    if (status != kNoError) {
      close_writer_locked(st);
      st.configured = false;
      st.last_error = status;
      return status;
    }
  }
  if (has_anchor) {
    const int32_t checkpoint_status =
        write_checkpoint_locked(st, st.anchor_path, nullptr);
    if (checkpoint_status != kNoError) {
      close_writer_locked(st);
      st.configured = false;
      st.last_error = checkpoint_status;
      return checkpoint_status;
    }
  }
  return kNoError;
}

void ensure_auto_config_locked(AuditState& st) {
  if (st.auto_checked) return;
  st.auto_checked = true;
  // Required-audit policy must be resolved before any later validation can
  // return early. A malformed required value fails closed as required rather
  // than silently degrading the sink to advisory.
  int64_t required_mode = 0;
  if (const char* text = std::getenv("NIRQOBA_AUDIT_REQUIRED")) {
    if (!parse_env_i64(text, required_mode) ||
        (required_mode != 0 && required_mode != 1)) {
      st.required = true;
      st.last_error = NRQ_AUDIT_ERR_CONFIG;
      return;
    }
    st.required = required_mode != 0;
  } else {
    st.required = false;
  }
  const char* path = std::getenv("NIRQOBA_AUDIT_PATH");
  if (path == nullptr || path[0] == '\0') return;
  const char* key_text = std::getenv("NIRQOBA_AUDIT_KEY");
  if (key_text == nullptr || key_text[0] == '\0') {
    st.last_error = NRQ_AUDIT_ERR_CONFIG;
    return;
  }
  std::vector<uint8_t> key;
  if (!hex_decode(key_text, key) || key.size() < kKeyMinBytes ||
      key.size() > kKeyMaxBytes) {
    st.last_error = NRQ_AUDIT_ERR_CONFIG;
    return;
  }
  const char* anchor_path = std::getenv("NIRQOBA_AUDIT_ANCHOR_PATH");
  const char* anchor_key_text = std::getenv("NIRQOBA_AUDIT_ANCHOR_KEY");
  std::vector<uint8_t> anchor_key;
  struct EnvScratchWipe {
    std::vector<uint8_t>& record;
    std::vector<uint8_t>& anchor;
    std::vector<uint8_t>& old_key;
    std::vector<uint8_t>& old_anchor;
    std::string& list;
    std::string& piece;
    std::unordered_map<std::string, std::vector<uint8_t>>& record_map;
    std::unordered_map<std::string, std::vector<uint8_t>>& anchor_map;
    ~EnvScratchWipe() {
      secure_zero_bytes(record);
      secure_zero_bytes(anchor);
      secure_zero_bytes(old_key);
      secure_zero_bytes(old_anchor);
      secure_zero_string(list);
      secure_zero_string(piece);
      secure_zero_key_map(record_map);
      secure_zero_key_map(anchor_map);
    }
  };
  std::vector<uint8_t> old_key;
  std::vector<uint8_t> old_anchor;
  std::string list;
  std::string piece;
  std::unordered_map<std::string, std::vector<uint8_t>> record_map;
  std::unordered_map<std::string, std::vector<uint8_t>> anchor_map;
  EnvScratchWipe scratch{key, anchor_key, old_key, old_anchor, list, piece,
                         record_map, anchor_map};
  const bool has_anchor = anchor_path != nullptr && anchor_path[0] != '\0';
  if (has_anchor) {
    if (anchor_key_text == nullptr || anchor_key_text[0] == '\0' ||
        !hex_decode(anchor_key_text, anchor_key) ||
        anchor_key.size() < kKeyMinBytes || anchor_key.size() > kKeyMaxBytes) {
      st.last_error = NRQ_AUDIT_ERR_CONFIG;
      return;
    }
  }
  int64_t max_records = 0;
  int64_t max_archives = 0;
  int64_t sync_mode = NRQ_AUDIT_SYNC_DURABLE;
  if (const char* text = std::getenv("NIRQOBA_AUDIT_MAX_RECORDS")) {
    if (!parse_env_i64(text, max_records) || max_records < 0) {
      st.last_error = NRQ_AUDIT_ERR_CONFIG;
      return;
    }
  }
  if (const char* text = std::getenv("NIRQOBA_AUDIT_MAX_ARCHIVES")) {
    if (!parse_env_i64(text, max_archives) || max_archives < 0) {
      st.last_error = NRQ_AUDIT_ERR_CONFIG;
      return;
    }
  }
  if (const char* text = std::getenv("NIRQOBA_AUDIT_SYNC")) {
    if (!parse_env_i64(text, sync_mode) ||
        (sync_mode != NRQ_AUDIT_SYNC_NONE &&
         sync_mode != NRQ_AUDIT_SYNC_DURABLE)) {
      st.last_error = NRQ_AUDIT_ERR_CONFIG;
      return;
    }
  }
  // Optional historical HMAC keys allow verification after rotation across a
  // process restart without disabling integrity checks. Parse into scratch
  // storage so a malformed list cannot leave partial keys or unwiped copies.
  if (const char* old_keys = std::getenv("NIRQOBA_AUDIT_OLD_KEYS")) {
    list.assign(old_keys);
    std::size_t start = 0;
    while (start <= list.size()) {
      const std::size_t comma = list.find(',', start);
      piece.assign(list, start,
                   comma == std::string::npos ? std::string::npos
                                              : comma - start);
      if (!piece.empty()) {
        if (!hex_decode(piece, old_key) || old_key.size() < kKeyMinBytes ||
            old_key.size() > kKeyMaxBytes) {
          st.last_error = NRQ_AUDIT_ERR_CONFIG;
          return;
        }
        const std::string id = record_key_id(old_key.data(), old_key.size());
        if (!id.empty()) record_map[id] = old_key;
      }
      secure_zero_string(piece);
      secure_zero_bytes(old_key);
      if (comma == std::string::npos) break;
      start = comma + 1;
    }
    secure_zero_string(list);
  }
  if (const char* old_anchors = std::getenv("NIRQOBA_AUDIT_OLD_ANCHOR_KEYS")) {
    list.assign(old_anchors);
    std::size_t start = 0;
    while (start <= list.size()) {
      const std::size_t comma = list.find(',', start);
      piece.assign(list, start,
                   comma == std::string::npos ? std::string::npos
                                              : comma - start);
      if (!piece.empty()) {
        if (!hex_decode(piece, old_anchor) ||
            old_anchor.size() < kKeyMinBytes ||
            old_anchor.size() > kKeyMaxBytes) {
          st.last_error = NRQ_AUDIT_ERR_CONFIG;
          return;
        }
        const std::string id = anchor_key_id(old_anchor.data(), old_anchor.size());
        if (!id.empty()) anchor_map[id] = old_anchor;
      }
      secure_zero_string(piece);
      secure_zero_bytes(old_anchor);
      if (comma == std::string::npos) break;
      start = comma + 1;
    }
    secure_zero_string(list);
  }
  for (auto& entry : record_map) {
    st.pending_record_keys[entry.first] = entry.second;
  }
  for (auto& entry : anchor_map) {
    st.pending_anchor_keys[entry.first] = entry.second;
  }
  const int32_t status = configure_locked(
      st, path, key.data(), key.size(), has_anchor ? anchor_key.data() : nullptr,
      has_anchor ? anchor_key.size() : 0, has_anchor ? anchor_path : nullptr,
      max_records, static_cast<int32_t>(max_archives),
      static_cast<int32_t>(sync_mode), static_cast<int32_t>(required_mode),
      true);
  if (status != kNoError) st.last_error = status;
}

int32_t emit_pending_trusted(AuditState& st, PendingEvent pending,
                             bool count_unconfigured) {
  if (st.auto_checked == false) ensure_auto_config_locked(st);
  if (!st.configured) {
    if (st.closed) {
      if (count_unconfigured) ++st.dropped_mandatory;
      return NRQ_AUDIT_ERR_CLOSED;
    }
    st.unconfigured_events = true;
    if (count_unconfigured) ++st.dropped_mandatory;
    return NRQ_AUDIT_ERR_NOT_CONFIGURED;
  }
  return append_pending_locked(st, pending, true, true, count_unconfigured);
}

}  // namespace

int32_t emit_trusted(Component component, const char* event,
                     const char* outcome, const char* reason,
                     const char* operation, const char* resource,
                     const char* authority, const char* correlation,
                     int64_t detail) {
  PendingEvent pending;
  pending.origin = "runtime";
  switch (component) {
    case Component::Capability:
      pending.component = "capability";
      pending.category = "capability";
      break;
    case Component::Secret:
      pending.component = "secret";
      pending.category = "secret";
      break;
    case Component::Crypto:
      pending.component = "crypto";
      pending.category = "crypto";
      break;
    case Component::Compiler:
      pending.component = "compiler";
      pending.category = "compiler";
      break;
    case Component::Runtime:
      pending.component = "runtime";
      pending.category = "runtime";
      break;
  }
  pending.event = event != nullptr ? event : "";
  pending.outcome = outcome != nullptr ? outcome : "";
  pending.reason = reason != nullptr ? reason : "";
  pending.operation = operation != nullptr ? operation : "";
  pending.raw_resource = resource != nullptr ? resource : "";
  pending.authority = authority != nullptr ? authority : "";
  pending.correlation = correlation != nullptr ? correlation : "";
  pending.detail = detail;

  // Validate before touching the state lock so invalid runtime calls cannot
  // create records or mutate chain state.
  Event probe;
  probe.version = kSchemaVersion;
  probe.id = "0000000000000000-0000000000000001";
  probe.seq = 1;
  probe.clock = kClockSource;
  probe.log_id = "0000000000000000";
  probe.origin = pending.origin;
  probe.component = pending.component;
  probe.category = pending.category;
  probe.event = pending.event;
  probe.outcome = pending.outcome;
  probe.reason = pending.reason;
  probe.operation = pending.operation;
  probe.resource = "";
  probe.authority = pending.authority;
  probe.correlation = pending.correlation;
  probe.detail = pending.detail;
  std::string why;
  if (!validate_event(probe, &why)) {
    AuditState& st = state();
    std::lock_guard<std::mutex> lock(st.mutex);
    st.last_error = NRQ_AUDIT_ERR_INVALID;
    st.degraded = true;
    ++st.dropped_mandatory;
    return NRQ_AUDIT_ERR_INVALID;
  }
  if (!safe_text(operation, kMaxFieldText, true) ||
      !safe_text(authority, 64, true) || !safe_text(correlation, 64, true)) {
    AuditState& st = state();
    std::lock_guard<std::mutex> lock(st.mutex);
    st.last_error = NRQ_AUDIT_ERR_INVALID;
    st.degraded = true;
    ++st.dropped_mandatory;
    return NRQ_AUDIT_ERR_INVALID;
  }
  AuditState& st = state();
  std::lock_guard<std::mutex> lock(st.mutex);
  return emit_pending_trusted(st, pending, true);
}

int32_t emit_audit_lifecycle(const char* event, const char* outcome,
                             const char* reason, int64_t detail) {
  return emit_trusted(Component::Runtime, event, outcome, reason, "audit",
                      "", "", "", detail);
}

void shutdown() {
  (void)nrq_audit_shutdown();
  (void)nrq_audit_forget_keys();
}

bool delivery_required_failure(int32_t emit_status) {
  if (emit_status == NRQ_AUDIT_OK) return false;
  AuditState& st = state();
  std::lock_guard<std::mutex> lock(st.mutex);
  return st.required;
}

int32_t read_log_file(const char* log_path, char** out_text, size_t* out_len) {
  if (out_text == nullptr || out_len == nullptr || log_path == nullptr ||
      log_path[0] == '\0') {
    return NRQ_AUDIT_ERR_INVALID;
  }
  *out_text = nullptr;
  *out_len = 0;
  std::string contents;
  const int32_t status = storage::read_file(log_path, contents);
  if (status != kNoError) return status;
  char* buffer = static_cast<char*>(std::malloc(contents.size() + 1));
  if (buffer == nullptr) return NRQ_AUDIT_ERR_STORAGE;
  if (!contents.empty()) std::memcpy(buffer, contents.data(), contents.size());
  buffer[contents.size()] = '\0';
  *out_text = buffer;
  *out_len = contents.size();
  return kNoError;
}

void free_read_buffer(void* pointer) { std::free(pointer); }

}  // namespace nirq::audit

extern "C" {

int32_t nrq_audit_available(void) { return 1; }

int32_t nrq_audit_configure(const char* log_path, const uint8_t* record_key,
                            size_t record_key_len, const uint8_t* anchor_key,
                            size_t anchor_key_len, const char* anchor_path,
                            int64_t max_records, int32_t max_archives,
                            int32_t sync_mode, int32_t required_mode) {
  nirq::audit::AuditState& st = nirq::audit::state();
  std::lock_guard<std::mutex> lock(st.mutex);
  return nirq::audit::configure_locked(
      st, log_path, record_key, record_key_len, anchor_key, anchor_key_len,
      anchor_path, max_records, max_archives, sync_mode, required_mode, false);
}

int32_t nrq_audit_emit_application(const char* event, const char* outcome,
                                   const char* reason, const char* operation,
                                   const char* resource,
                                   const char* correlation) {
  using namespace nirq::audit;
  if (!safe_text(event, kMaxFieldText, false) ||
      std::strncmp(event, "app.", 4) != 0 ||
      !safe_text(outcome, 32, false) || !valid_outcome(outcome) ||
      !safe_text(reason, kMaxFieldText, false) ||
      !safe_text(operation, kMaxFieldText, true) ||
      !safe_text(correlation, 64, true)) {
    return NRQ_AUDIT_ERR_INVALID;
  }
  PendingEvent pending;
  pending.origin = "application";
  pending.component = "application";
  pending.category = "application";
  pending.event = event;
  pending.outcome = outcome;
  pending.reason = reason;
  pending.operation = operation != nullptr ? operation : "";
  pending.raw_resource = resource != nullptr ? resource : "";
  pending.correlation = correlation != nullptr ? correlation : "";
  AuditState& st = state();
  std::lock_guard<std::mutex> lock(st.mutex);
  if (!st.auto_checked) ensure_auto_config_locked(st);
  if (!st.configured) {
    if (st.closed) return NRQ_AUDIT_ERR_CLOSED;
    ++st.dropped_optional;
    return NRQ_AUDIT_ERR_NOT_CONFIGURED;
  }
  Event probe;
  probe.version = kSchemaVersion;
  probe.id = "0000000000000000-0000000000000001";
  probe.seq = 1;
  probe.clock = kClockSource;
  probe.log_id = st.log_id.empty() ? "0000000000000000" : st.log_id;
  probe.origin = pending.origin;
  probe.component = pending.component;
  probe.category = pending.category;
  probe.event = pending.event;
  probe.outcome = pending.outcome;
  probe.reason = pending.reason;
  probe.operation = pending.operation;
  probe.authority = "";
  probe.correlation = pending.correlation;
  std::string why;
  if (!validate_event(probe, &why)) return NRQ_AUDIT_ERR_INVALID;
  return append_pending_locked(st, pending, false, true, true);
}

int32_t nrq_audit_emit_compiler_event(const char* event, const char* outcome,
                                      const char* reason,
                                      const char* operation,
                                      const char* resource,
                                      const char* correlation,
                                      int64_t detail) {
  using namespace nirq::audit;
  if (!safe_text(event, kMaxFieldText, false) ||
      std::strncmp(event, "compiler.", 9) != 0 ||
      !safe_text(outcome, 32, false) || !valid_outcome(outcome) ||
      !safe_text(reason, kMaxFieldText, false) ||
      !safe_text(operation, kMaxFieldText, true) ||
      !safe_text(resource, kMaxFieldText, true) ||
      !safe_text(correlation, 64, true)) {
    return NRQ_AUDIT_ERR_INVALID;
  }
  PendingEvent pending;
  pending.origin = "compiler";
  pending.component = "compiler";
  pending.category = "compiler";
  pending.event = event;
  pending.outcome = outcome;
  pending.reason = reason;
  pending.operation = operation != nullptr ? operation : "";
  pending.raw_resource = resource != nullptr ? resource : "";
  pending.correlation = correlation != nullptr ? correlation : "";
  pending.detail = detail;
  AuditState& st = state();
  std::lock_guard<std::mutex> lock(st.mutex);
  if (!st.auto_checked) ensure_auto_config_locked(st);
  if (!st.configured) {
    if (st.closed) {
      ++st.dropped_mandatory;
      return NRQ_AUDIT_ERR_CLOSED;
    }
    st.unconfigured_events = true;
    ++st.dropped_mandatory;
    // A sink that was requested through the environment but failed to
    // configure is a configured delivery failure, not an absent sink. Report
    // the recorded failure so the compiler does not misread it as "no sink".
    if (st.last_error != kNoError) return st.last_error;
    return NRQ_AUDIT_ERR_NOT_CONFIGURED;
  }
  Event probe;
  probe.version = kSchemaVersion;
  probe.id = "0000000000000000-0000000000000001";
  probe.seq = 1;
  probe.clock = kClockSource;
  probe.log_id = st.log_id.empty() ? "0000000000000000" : st.log_id;
  probe.origin = pending.origin;
  probe.component = pending.component;
  probe.category = pending.category;
  probe.event = pending.event;
  probe.outcome = pending.outcome;
  probe.reason = pending.reason;
  probe.operation = pending.operation;
  probe.resource = "";
  probe.authority = "";
  probe.correlation = pending.correlation;
  probe.detail = pending.detail;
  std::string why;
  if (!validate_event(probe, &why)) return NRQ_AUDIT_ERR_INVALID;
  return append_pending_locked(st, pending, true, true, true);
}

int32_t nrq_audit_register_key(const uint8_t* key, size_t key_len) {
  using namespace nirq::audit;
  if (key == nullptr || key_len < kKeyMinBytes || key_len > kKeyMaxBytes) {
    return NRQ_AUDIT_ERR_INVALID;
  }
  std::vector<uint8_t> copy;
  std::string id;
  try {
    copy.assign(key, key + key_len);
    id = record_key_id(copy.data(), copy.size());
  } catch (...) {
    secure_zero_bytes(copy);
    return NRQ_AUDIT_ERR_STORAGE;
  }
  SecretVectorWipe wipe{copy};
  if (id.empty()) return NRQ_AUDIT_ERR_KEY;
  AuditState& st = state();
  std::lock_guard<std::mutex> lock(st.mutex);
  try {
    auto& keys = st.configured ? st.record_keys : st.pending_record_keys;
    const auto it = keys.find(id);
    if (it == keys.end()) {
      keys.emplace(id, copy);
    } else {
      it->second = copy;
    }
  } catch (...) {
    return NRQ_AUDIT_ERR_STORAGE;
  }
  return kNoError;
}

int32_t nrq_audit_rotate_key(const uint8_t* new_key, size_t key_len) {
  using namespace nirq::audit;
  if (new_key == nullptr || key_len < kKeyMinBytes || key_len > kKeyMaxBytes) {
    return NRQ_AUDIT_ERR_INVALID;
  }
  std::vector<uint8_t> copy;
  std::string id;
  try {
    copy.assign(new_key, new_key + key_len);
    id = record_key_id(copy.data(), copy.size());
  } catch (...) {
    secure_zero_bytes(copy);
    return NRQ_AUDIT_ERR_STORAGE;
  }
  SecretVectorWipe wipe{copy};
  if (id.empty()) return NRQ_AUDIT_ERR_KEY;
  AuditState& st = state();
  std::lock_guard<std::mutex> lock(st.mutex);
  if (!st.configured) return NRQ_AUDIT_ERR_NOT_CONFIGURED;
  try {
    const auto it = st.record_keys.find(id);
    if (it == st.record_keys.end()) {
      st.record_keys.emplace(id, copy);
    } else {
      it->second = copy;
    }
  } catch (...) {
    return NRQ_AUDIT_ERR_STORAGE;
  }
  // Install the new active key and wipe the retired local copy. Historical
  // keys stay in record_keys so existing records remain verifiable.
  st.active_record_key.swap(copy);
  st.active_record_key_id = std::move(id);
  return kNoError;
}

int32_t nrq_audit_register_anchor_key(const uint8_t* key, size_t key_len) {
  using namespace nirq::audit;
  if (key == nullptr || key_len < kKeyMinBytes || key_len > kKeyMaxBytes) {
    return NRQ_AUDIT_ERR_INVALID;
  }
  std::vector<uint8_t> copy;
  std::string id;
  try {
    copy.assign(key, key + key_len);
    id = anchor_key_id(copy.data(), copy.size());
  } catch (...) {
    secure_zero_bytes(copy);
    return NRQ_AUDIT_ERR_STORAGE;
  }
  SecretVectorWipe wipe{copy};
  if (id.empty()) return NRQ_AUDIT_ERR_KEY;
  AuditState& st = state();
  std::lock_guard<std::mutex> lock(st.mutex);
  try {
    auto& keys = st.configured ? st.anchor_keys : st.pending_anchor_keys;
    const auto it = keys.find(id);
    if (it == keys.end()) {
      keys.emplace(id, copy);
    } else {
      it->second = copy;
    }
  } catch (...) {
    return NRQ_AUDIT_ERR_STORAGE;
  }
  return kNoError;
}

int32_t nrq_audit_rotate_anchor_key(const uint8_t* new_key, size_t key_len) {
  using namespace nirq::audit;
  if (new_key == nullptr || key_len < kKeyMinBytes || key_len > kKeyMaxBytes) {
    return NRQ_AUDIT_ERR_INVALID;
  }
  std::vector<uint8_t> copy;
  std::string id;
  try {
    copy.assign(new_key, new_key + key_len);
    id = anchor_key_id(copy.data(), copy.size());
  } catch (...) {
    secure_zero_bytes(copy);
    return NRQ_AUDIT_ERR_STORAGE;
  }
  SecretVectorWipe wipe{copy};
  if (id.empty()) return NRQ_AUDIT_ERR_KEY;
  AuditState& st = state();
  std::lock_guard<std::mutex> lock(st.mutex);
  if (!st.configured) return NRQ_AUDIT_ERR_NOT_CONFIGURED;
  if (st.anchor_path.empty()) return NRQ_AUDIT_ERR_CONFIG;
  try {
    const auto it = st.anchor_keys.find(id);
    if (it == st.anchor_keys.end()) {
      st.anchor_keys.emplace(id, copy);
    } else {
      it->second = copy;
    }
  } catch (...) {
    return NRQ_AUDIT_ERR_STORAGE;
  }
  st.active_anchor_key.swap(copy);
  st.active_anchor_key_id = std::move(id);
  return kNoError;
}

int32_t nrq_audit_verify(NrqAuditVerification* out) {
  using namespace nirq::audit;
  AuditState& st = state();
  std::lock_guard<std::mutex> lock(st.mutex);
  ScanResult scan;
  int32_t status = NRQ_AUDIT_ERR_NOT_CONFIGURED;
  if (!st.configured && !(st.closed && !st.log_path.empty() &&
                          !st.active_record_key.empty())) {
    scan.failure_reason = "not_configured";
  } else {
    ScanOptions options;
    options.allow_tail_recovery = false;
    options.check_anchor = true;
    options.check_prefix = true;
    status = verify_segments_locked(st, options, scan);
    if (status == kNoError) {
      if (scan.anchored) {
        st.anchored = true;
        st.anchor_present = true;
        st.anchor_seq = scan.anchor_seq;
        st.anchor_mac = scan.anchor_mac;
      } else if (scan.unanchored) {
        st.anchored = false;
        st.anchor_present = false;
      }
    } else {
      // A failed verification cannot continue to report a prior anchor
      // agreement as current state. Keep the diagnostic degraded/error
      // fields and drop the stale anchored claim.
      st.anchored = false;
      if (status == NRQ_AUDIT_ERR_ROLLBACK ||
          status == NRQ_AUDIT_ERR_TRUNCATED ||
          status == NRQ_AUDIT_ERR_INTEGRITY) {
        st.degraded = true;
        st.last_error = status;
      }
    }
  }
  fill_verification_from_scan(scan, status, out);
  return status;
}

int32_t nrq_audit_checkpoint(void) {
  using namespace nirq::audit;
  AuditState& st = state();
  std::lock_guard<std::mutex> lock(st.mutex);
  if (!st.configured) return NRQ_AUDIT_ERR_NOT_CONFIGURED;
  if (st.anchor_path.empty() || st.active_anchor_key.empty()) {
    return NRQ_AUDIT_ERR_CONFIG;
  }
  PendingEvent pending;
  pending.origin = "runtime";
  pending.component = "runtime";
  pending.category = "runtime";
  pending.event = "audit.checkpoint";
  pending.outcome = "transition";
  pending.reason = "checkpoint_requested";
  pending.operation = "audit.checkpoint";
  int32_t status = append_pending_locked(st, pending, true, true, true);
  if (status != kNoError) return status;
  status = write_checkpoint_locked(st, st.anchor_path, nullptr);
  if (status != kNoError) record_failure_locked(st, status, true);
  return status;
}

int32_t nrq_audit_export_checkpoint(const char* out_path) {
  using namespace nirq::audit;
  if (out_path == nullptr || out_path[0] == '\0') {
    return NRQ_AUDIT_ERR_INVALID;
  }
  AuditState& st = state();
  std::lock_guard<std::mutex> lock(st.mutex);
  if (!st.configured) return NRQ_AUDIT_ERR_NOT_CONFIGURED;
  if (st.active_anchor_key.empty()) return NRQ_AUDIT_ERR_CONFIG;
  return write_checkpoint_locked(st, out_path, nullptr);
}

int32_t nrq_audit_verify_checkpoint(const char* checkpoint_path,
                                    const uint8_t* anchor_key,
                                    size_t anchor_key_len,
                                    NrqAuditCheckpointInfo* out) {
  using namespace nirq::audit;
  if (checkpoint_path == nullptr || checkpoint_path[0] == '\0') {
    return NRQ_AUDIT_ERR_INVALID;
  }
  CheckpointData cp;
  if (out != nullptr) fill_checkpoint_info(cp, NRQ_AUDIT_ERR_INVALID, out);
  if (anchor_key == nullptr || anchor_key_len < kKeyMinBytes ||
      anchor_key_len > kKeyMaxBytes) {
    if (out != nullptr) out->status = NRQ_AUDIT_ERR_KEY;
    return NRQ_AUDIT_ERR_KEY;
  }
  std::string line;
  const int32_t read_status = storage::read_file(checkpoint_path, line);
  if (read_status != kNoError) {
    if (out != nullptr) out->status = read_status;
    return read_status;
  }
  if (!line.empty() && line.back() == '\n') line.pop_back();
  std::string reason;
  const int32_t status = verify_checkpoint_text(
      line, anchor_key, anchor_key_len, cp, &reason);
  if (status != kNoError) {
    if (out != nullptr) fill_checkpoint_info(cp, status, out);
    return status;
  }
  if (out != nullptr) fill_checkpoint_info(cp, kNoError, out);
  return kNoError;
}

int32_t nrq_audit_checkpoint_info(NrqAuditCheckpointInfo* out) {
  using namespace nirq::audit;
  AuditState& st = state();
  std::lock_guard<std::mutex> lock(st.mutex);
  if (!st.configured) return NRQ_AUDIT_ERR_NOT_CONFIGURED;
  if (st.anchor_path.empty() || st.active_anchor_key.empty()) {
    return NRQ_AUDIT_ERR_CONFIG;
  }
  CheckpointData cp;
  bool present = false;
  std::string reason;
  const int32_t status = read_checkpoint_with_ring_locked(
      st, st.anchor_path, cp, present, &reason);
  if (status != kNoError) {
    st.anchored = false;
    if (out != nullptr) fill_checkpoint_info(cp, status, out);
    return status;
  }
  st.anchored = true;
  st.anchor_present = true;
  st.anchor_seq = cp.seq;
  st.anchor_mac = cp.last_mac;
  if (out != nullptr) fill_checkpoint_info(cp, kNoError, out);
  return kNoError;
}

int32_t nrq_audit_rotate_log(void) {
  using namespace nirq::audit;
  AuditState& st = state();
  std::lock_guard<std::mutex> lock(st.mutex);
  if (!st.configured) return NRQ_AUDIT_ERR_NOT_CONFIGURED;
  return rotate_locked(st, true, true);
}

int32_t nrq_audit_forget_keys(void) {
  using namespace nirq::audit;
  AuditState& st = state();
  std::lock_guard<std::mutex> lock(st.mutex);
  secure_zero_bytes(st.active_record_key);
  secure_zero_bytes(st.active_anchor_key);
  secure_zero_string(st.active_record_key_id);
  secure_zero_string(st.active_anchor_key_id);
  secure_zero_string(st.last_key_id);
  secure_zero_key_map(st.record_keys);
  secure_zero_key_map(st.anchor_keys);
  secure_zero_key_map(st.pending_record_keys);
  secure_zero_key_map(st.pending_anchor_keys);
  return kNoError;
}

int32_t nrq_audit_status_scalars(uint32_t* flags, uint64_t* records,
                                 uint64_t* dropped_mandatory,
                                 uint64_t* dropped_optional,
                                 int32_t* last_error, uint64_t* anchor_seq,
                                 uint32_t* rotation_count) {
  NrqAuditStatus full{};
  const int32_t status = nrq_audit_status(&full);
  if (status != NRQ_AUDIT_OK) return status;
  if (flags != nullptr) *flags = full.flags;
  if (records != nullptr) *records = full.records;
  if (dropped_mandatory != nullptr) *dropped_mandatory = full.dropped_mandatory;
  if (dropped_optional != nullptr) *dropped_optional = full.dropped_optional;
  if (last_error != nullptr) *last_error = full.last_error;
  if (anchor_seq != nullptr) *anchor_seq = full.anchor_seq;
  if (rotation_count != nullptr) *rotation_count = full.rotation_count;
  return NRQ_AUDIT_OK;
}

int32_t nrq_audit_status(NrqAuditStatus* out) {
  using namespace nirq::audit;
  if (out == nullptr) return NRQ_AUDIT_ERR_INVALID;
  AuditState& st = state();
  std::lock_guard<std::mutex> lock(st.mutex);
  std::memset(out, 0, sizeof(*out));
  out->struct_size = sizeof(NrqAuditStatus);
  if (st.configured) out->flags |= NRQ_AUDIT_STATUS_CONFIGURED;
  if (st.required) out->flags |= NRQ_AUDIT_STATUS_REQUIRED;
  if (st.degraded) out->flags |= NRQ_AUDIT_STATUS_DEGRADED;
  if (st.anchored) out->flags |= NRQ_AUDIT_STATUS_ANCHORED;
  if (st.unconfigured_events) {
    out->flags |= NRQ_AUDIT_STATUS_UNCONFIGURED_EVENTS;
  }
  if (st.closed) out->flags |= NRQ_AUDIT_STATUS_CLOSED;
  if (st.recovered_tail) out->flags |= NRQ_AUDIT_STATUS_RECOVERED_TAIL;
  out->records = st.seq;
  out->seq = st.seq;
  out->dropped_mandatory = st.dropped_mandatory;
  out->dropped_optional = st.dropped_optional;
  out->last_error = st.last_error;
  std::strncpy(out->active_key_id, st.active_record_key_id.c_str(),
               sizeof(out->active_key_id) - 1);
  out->active_key_id[sizeof(out->active_key_id) - 1] = '\0';
  out->anchor_seq = st.anchor_seq;
  std::strncpy(out->anchor_mac, st.anchor_mac.c_str(),
               sizeof(out->anchor_mac) - 1);
  out->anchor_mac[sizeof(out->anchor_mac) - 1] = '\0';
  out->rotation_count = st.rotation_count;
  std::strncpy(out->log_id, st.log_id.c_str(), sizeof(out->log_id) - 1);
  out->log_id[sizeof(out->log_id) - 1] = '\0';
  return kNoError;
}

int32_t nrq_audit_shutdown(void) {
  using namespace nirq::audit;
  AuditState& st = state();
  std::lock_guard<std::mutex> lock(st.mutex);
  if (!st.configured && !st.closed) return kNoError;
  if (st.writer != nullptr) {
    PendingEvent pending;
    pending.origin = "runtime";
    pending.component = "runtime";
    pending.category = "runtime";
    pending.event = "audit.shutdown";
    pending.outcome = "success";
    pending.reason = "sink_closed";
    pending.operation = "audit.shutdown";
    const int32_t status =
        append_pending_locked(st, pending, true, true, false);
    if (status == kNoError && !st.anchor_path.empty() &&
        !st.active_anchor_key.empty()) {
      const int32_t checkpoint_status =
          write_checkpoint_locked(st, st.anchor_path, nullptr);
      if (checkpoint_status != kNoError) {
        st.degraded = true;
        st.last_error = checkpoint_status;
      }
    }
    close_writer_locked(st);
  }
  st.configured = false;
  st.closed = true;
  return kNoError;
}

}  // extern "C"
