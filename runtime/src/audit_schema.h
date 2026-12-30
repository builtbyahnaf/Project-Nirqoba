// runtime/src/audit_schema.h
// Versioned security-event schema, event catalog, canonical serialization and
// strict parsing for Nirqoba S5.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace nirq::audit {

constexpr int32_t kSchemaVersion = 1;
constexpr const char* kClockSource = "unix_ms+monotonic_ns";
constexpr const char* kIntegrityScheme = "hmac-sha256-v1";
constexpr std::size_t kMaxFieldText = 128;
constexpr std::size_t kMaxRecordBytes = 8192;
constexpr std::size_t kKeyIdBytes = 32;
constexpr std::size_t kMacHexBytes = 64;

struct Event {
  int32_t version = kSchemaVersion;
  std::string id;
  uint64_t seq = 0;
  int64_t ts_unix_ms = 0;
  std::string clock = kClockSource;
  uint64_t mono_ns = 0;
  uint64_t pid = 0;
  std::string log_id;
  std::string origin;
  std::string component;
  std::string category;
  std::string event;
  std::string outcome;
  std::string reason;
  std::string operation;
  std::string resource;
  std::string authority;
  std::string correlation;
  int64_t detail = 0;
};

struct Integrity {
  std::string scheme = kIntegrityScheme;
  std::string key_id;
  std::string prev;
  std::string mac;
};

struct Record {
  Event body;
  Integrity integrity;
};

enum class ParseStatus {
  Ok,
  Malformed,
  NonCanonical,
  UnsupportedVersion,
  DuplicateId,
  InvalidField,
};

struct ParseResult {
  ParseStatus status = ParseStatus::Malformed;
  Record record;
};

// Returns the category string for a component. Runtime components map to
// capability/secret/crypto/compiler/runtime; application maps to application.
const char* category_for_component(const char* component);

// True when `event` is a reserved catalog event for `component` and `category`.
// Application events are validated separately and must start with "app.".
bool catalog_allows(const char* component, const char* category,
                    const char* event);

// True when `outcome` is one of the stable schema outcome values.
bool valid_outcome(const char* outcome);

// True when text is safe for canonical JSON without escaping: printable ASCII
// excluding quote, backslash and control characters, bounded in length.
bool safe_text(const char* text, std::size_t max_len, bool allow_empty);

// True when a complete event passes schema/catalog validation. `origin` may
// be "runtime", "application" or "compiler"; application events are
// restricted to the application component/category and the "app." prefix, and
// compiler-origin events to compiler catalog entries with no authority.
bool validate_event(const Event& event, std::string* reason);

// Canonical serialization of the event object only (no integrity envelope).
std::string serialize_body(const Event& event);

// Canonical serialization of the complete record line without trailing newline.
std::string serialize_record(const Record& record);

// Strict parse of one complete record line (no newline). Checks syntax, field
// order, schema version, catalog, safe field contents and canonical
// re-serialization. Duplicate identifiers are checked by the chain verifier.
ParseResult parse_record(const std::string& line);

// Returns an empty string on success, or a single-word failure reason for
// verification output ("malformed", "non_canonical", "unsupported_version",
// "invalid_field", "tamper", "chain", "duplicate_id", "unknown_key", ...).
const char* parse_status_reason(ParseStatus status);

// Derives the stable key identifier ("rk-<16 hex>") from a 16..64 byte key.
// Returns an empty string for an invalid key.
std::string record_key_id(const uint8_t* key, std::size_t key_len);
std::string anchor_key_id(const uint8_t* key, std::size_t key_len);

// Computes the record MAC over canonical record inputs. Returns false on
// provider failure.
bool compute_record_mac(const uint8_t* key, std::size_t key_len,
                        const std::string& key_id, const std::string& prev,
                        const std::string& body_hex_or_raw,
                        std::string* out_mac_hex);

}  // namespace nirq::audit
