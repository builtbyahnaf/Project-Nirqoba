// runtime/src/audit_schema.cpp
// Stable event catalog, deterministic canonical JSON serialization and strict
// parsing for S5 audit records.
//
// Canonical encoding is a fixed-order subset of JSON: strings may contain only
// safe printable ASCII characters (no escapes are needed), numbers are strict
// decimal without leading zeros, and every schema field is always present.
// Optional fields `correlation` and `detail` use the explicit sentinels "" and
// 0 when absent. A record with fields in another order or with unsupported
// schema version is rejected.

#include "audit_schema.h"

#include <cstdio>
#include <cstring>
#include <limits>
#include <string_view>

#include "crypto_provider.h"

namespace nirq::audit {
namespace {

struct CatalogEntry {
  const char* component;
  const char* category;
  const char* event;
};

constexpr CatalogEntry kCatalog[] = {
    {"capability", "capability", "capability.bind"},
    {"capability", "capability", "capability.attenuate"},
    {"capability", "capability", "capability.revoke"},
    {"capability", "capability", "capability.release"},
    {"capability", "capability", "capability.authorization"},
    {"capability", "capability", "capability.operation_denied"},
    {"capability", "capability", "capability.operation_failed"},
    {"secret", "secret", "secret.secure_allocate"},
    {"secret", "secret", "secret.secure_allocate_failure"},
    {"secret", "secret", "secret.secure_duplicate"},
    {"secret", "secret", "secret.secure_release"},
    {"secret", "secret", "secret.secure_zero"},
    {"secret", "secret", "secret.copy"},
    {"secret", "secret", "secret.copy_rejected"},
    {"secret", "secret", "secret.declassify"},
    {"secret", "secret", "secret.access_denied"},
    {"crypto", "crypto", "crypto.key_generate"},
    {"crypto", "crypto", "crypto.key_import"},
    {"crypto", "crypto", "crypto.key_rotate"},
    {"crypto", "crypto", "crypto.key_revoke"},
    {"crypto", "crypto", "crypto.key_destroy"},
    {"crypto", "crypto", "crypto.key_export_denied"},
    {"crypto", "crypto", "crypto.aead_auth_failure"},
    {"crypto", "crypto", "crypto.certificate_verify_failure"},
    {"crypto", "crypto", "crypto.signature_verify_failure"},
    {"crypto", "crypto", "crypto.csprng_failure"},
    {"crypto", "crypto", "crypto.provider_failure"},
    {"crypto", "crypto", "crypto.policy_violation"},
    {"compiler", "compiler", "compiler.verification_failure"},
    {"compiler", "compiler", "compiler.security_policy_violation"},
    {"compiler", "compiler", "compiler.ffi_trust_failure"},
    {"compiler", "compiler", "compiler.dependency_trust_failure"},
    {"compiler", "compiler", "compiler.provenance_recorded"},
    {"compiler", "compiler", "compiler.attestation_verified"},
    {"compiler", "compiler", "compiler.signature_verified"},
    {"compiler", "compiler", "compiler.signature_verification_failure"},
    {"compiler", "compiler", "compiler.lockfile_verified"},
    {"compiler", "compiler", "compiler.lockfile_mismatch"},
    {"compiler", "compiler", "compiler.rollback_rejected"},
    {"compiler", "compiler", "compiler.artifact_verified"},
    {"compiler", "compiler", "compiler.artifact_verification_failure"},
    {"compiler", "compiler", "compiler.dependency_pin_failure"},
    {"compiler", "compiler", "compiler.toolchain_identity_recorded"},
    {"runtime", "runtime", "audit.init"},
    {"runtime", "runtime", "audit.shutdown"},
    {"runtime", "runtime", "audit.recovery"},
    {"runtime", "runtime", "audit.integrity_failure"},
    {"runtime", "runtime", "audit.delivery_failure"},
    {"runtime", "runtime", "audit.rollback_detected"},
    {"runtime", "runtime", "audit.truncation_detected"},
    {"runtime", "runtime", "audit.rotation"},
    {"runtime", "runtime", "audit.checkpoint"},
    {"runtime", "runtime", "runtime.init"},
    {"runtime", "runtime", "runtime.shutdown"},
    {"runtime", "runtime", "runtime.provider_failure"},
    {"runtime", "runtime", "runtime.permission_failure"},
    {"runtime", "runtime", "runtime.nve_guard_rejected"},
    {"runtime", "runtime", "runtime.nve_rejection"},
    {"runtime", "runtime", "runtime.nve_enforcement_error"},
    {"runtime", "runtime", "runtime.nve_resource_limit"},
    {"runtime", "runtime", "runtime.isolation_policy_denied"},
    {"runtime", "runtime", "runtime.isolation_launch"},
    {"runtime", "runtime", "runtime.isolation_launch_failed"},
    {"runtime", "runtime", "runtime.isolation_limit_exceeded"},
    {"runtime", "runtime", "runtime.isolation_terminated"},
    {"runtime", "runtime", "runtime.isolation_cleanup"},
    {"runtime", "runtime", "runtime.isolation_verification_failure"},
    {"runtime", "runtime", "runtime.isolation_capability_revoked"},
    {"runtime", "runtime", "runtime.ipc_listen"},
    {"runtime", "runtime", "runtime.ipc_connect_attempt"},
    {"runtime", "runtime", "runtime.ipc_auth_success"},
    {"runtime", "runtime", "runtime.ipc_auth_failed"},
    {"runtime", "runtime", "runtime.ipc_session_established"},
    {"runtime", "runtime", "runtime.ipc_integrity_failure"},
    {"runtime", "runtime", "runtime.ipc_replay_rejected"},
    {"runtime", "runtime", "runtime.ipc_message_rejected"},
    {"runtime", "runtime", "runtime.ipc_key_rotated"},
    {"runtime", "runtime", "runtime.ipc_delegation_granted"},
    {"runtime", "runtime", "runtime.ipc_delegation_denied"},
    {"runtime", "runtime", "runtime.ipc_delegation_used"},
    {"runtime", "runtime", "runtime.ipc_session_revoked"},
    {"runtime", "runtime", "runtime.ipc_session_closed"},
    {"runtime", "runtime", "runtime.ipc_session_expired"},
    {"runtime", "runtime", "runtime.resilience_task_cancelled"},
    {"runtime", "runtime", "runtime.resilience_task_timed_out"},
    {"runtime", "runtime", "runtime.resilience_deadline_set"},
    {"runtime", "runtime", "runtime.resilience_scope_cancelled"},
    {"runtime", "runtime", "runtime.resilience_supervisor_restart"},
    {"runtime", "runtime", "runtime.resilience_supervisor_gave_up"},
    {"runtime", "runtime", "runtime.resilience_supervisor_cancelled"},
    {"runtime", "runtime", "runtime.resilience_supervisor_shutdown"},
    {"runtime", "runtime", "runtime.resilience_admission_rejected"},
    {"runtime", "runtime", "runtime.resilience_degraded"},
    {"runtime", "runtime", "runtime.resilience_recovering"},
    {"runtime", "runtime", "runtime.resilience_recovered"},
    {"runtime", "runtime", "runtime.resilience_queue_rejected"},
    {"runtime", "runtime", "runtime.resilience_authority_rejected"},
    {"runtime", "runtime", "runtime.resilience_corruption_detected"},
    {"runtime", "runtime", "runtime.resilience_cleanup"},
    {"runtime", "runtime", "runtime.platform_policy_denied"},
    {"runtime", "runtime", "runtime.platform_policy_required_unavailable"},
    {"runtime", "runtime", "runtime.platform_identity_verified"},
    {"runtime", "runtime", "runtime.platform_identity_rejected"},
    {"runtime", "runtime", "runtime.platform_token_created"},
    {"runtime", "runtime", "runtime.platform_token_restricted"},
    {"runtime", "runtime", "runtime.platform_privilege_removed"},
    {"runtime", "runtime", "runtime.platform_process_launch"},
    {"runtime", "runtime", "runtime.platform_process_launch_failed"},
    {"runtime", "runtime", "runtime.platform_handle_denied"},
    {"runtime", "runtime", "runtime.platform_file_opened"},
    {"runtime", "runtime", "runtime.platform_file_denied"},
    {"runtime", "runtime", "runtime.platform_environment_filtered"},
    {"runtime", "runtime", "runtime.platform_environment_denied"},
    {"runtime", "runtime", "runtime.platform_cleanup"},
    {"runtime", "runtime", "runtime.platform_corruption_detected"},
};

constexpr const char* kOutcomes[] = {
    "success", "denied", "failure", "transition", "detected", "info",
};

bool equals(const char* left, const char* right) {
  return left != nullptr && right != nullptr &&
         std::strcmp(left, right) == 0;
}

bool is_app_event(const char* event) {
  if (event == nullptr || std::strncmp(event, "app.", 4) != 0) return false;
  const std::size_t length = std::strlen(event);
  if (length <= 4 || length > kMaxFieldText) return false;
  for (std::size_t i = 4; i < length; ++i) {
    const unsigned char ch = static_cast<unsigned char>(event[i]);
    const bool lower = ch >= 'a' && ch <= 'z';
    const bool digit = ch >= '0' && ch <= '9';
    if (!lower && !digit && ch != '.' && ch != '_' && ch != '-') return false;
  }
  return true;
}

std::string escape(const std::string& value) {
  // Values are validated before reaching serialization; this helper only keeps
  // the canonical path defensive if a caller bypasses validation accidentally.
  return value;
}

bool parse_uint64(const std::string& text, uint64_t& out) {
  if (text.empty()) return false;
  if (text.size() > 1 && text[0] == '0') return false;
  uint64_t value = 0;
  for (char ch : text) {
    if (ch < '0' || ch > '9') return false;
    const uint64_t digit = static_cast<uint64_t>(ch - '0');
    if (value > (std::numeric_limits<uint64_t>::max() - digit) / 10) return false;
    value = value * 10 + digit;
  }
  out = value;
  return true;
}

bool parse_int64(const std::string& text, int64_t& out) {
  if (text.empty()) return false;
  std::size_t start = 0;
  bool negative = false;
  if (text[0] == '-') {
    negative = true;
    start = 1;
    if (start == text.size()) return false;
  }
  if (text.size() - start > 1 && text[start] == '0') return false;
  uint64_t magnitude = 0;
  for (std::size_t i = start; i < text.size(); ++i) {
    const char ch = text[i];
    if (ch < '0' || ch > '9') return false;
    const uint64_t digit = static_cast<uint64_t>(ch - '0');
    if (magnitude > (std::numeric_limits<uint64_t>::max() - digit) / 10) return false;
    magnitude = magnitude * 10 + digit;
  }
  if (negative) {
    const uint64_t limit = static_cast<uint64_t>(std::numeric_limits<int64_t>::max()) + 1u;
    if (magnitude > limit) return false;
    if (magnitude == limit) {
      out = std::numeric_limits<int64_t>::min();
    } else {
      out = -static_cast<int64_t>(magnitude);
    }
  } else {
    if (magnitude > static_cast<uint64_t>(std::numeric_limits<int64_t>::max())) return false;
    out = static_cast<int64_t>(magnitude);
  }
  return true;
}

bool read_string_token(const std::string& line, std::size_t& cursor,
                       std::string& out) {
  if (cursor >= line.size() || line[cursor] != '"') return false;
  ++cursor;
  const std::size_t start = cursor;
  while (cursor < line.size()) {
    const unsigned char ch = static_cast<unsigned char>(line[cursor]);
    if (ch == '"') {
      out = line.substr(start, cursor - start);
      ++cursor;
      return true;
    }
    if (ch < 0x21 || ch > 0x7e || ch == '\\') return false;
    ++cursor;
  }
  return false;
}

bool expect_char(const std::string& line, std::size_t& cursor, char ch) {
  if (cursor >= line.size() || line[cursor] != ch) return false;
  ++cursor;
  return true;
}

bool read_number_token(const std::string& line, std::size_t& cursor,
                       std::string& out) {
  const std::size_t start = cursor;
  if (cursor < line.size() && line[cursor] == '-') ++cursor;
  const std::size_t digits_start = cursor;
  while (cursor < line.size() && line[cursor] >= '0' && line[cursor] <= '9') {
    ++cursor;
  }
  if (cursor == digits_start) return false;
  out = line.substr(start, cursor - start);
  return true;
}


bool parse_body_object(const std::string& line, std::size_t& cursor,
                       Event& event, std::string& raw_body,
                       ParseStatus& status) {
  const std::size_t start = cursor;
  if (!expect_char(line, cursor, '{')) {
    status = ParseStatus::Malformed;
    return false;
  }
  auto key = [&](const char* name) -> bool {
    if (!expect_char(line, cursor, '"')) return false;
    if (line.compare(cursor, std::strlen(name), name) != 0) return false;
    cursor += std::strlen(name);
    if (!expect_char(line, cursor, '"')) return false;
    return expect_char(line, cursor, ':');
  };
  auto read_string = [&](const char* name, std::string& out, bool& ok) {
    if (!key(name)) { ok = false; return; }
    if (!read_string_token(line, cursor, out)) { ok = false; return; }
    ok = true;
  };
  auto comma = [&](bool& ok) {
    if (!expect_char(line, cursor, ',')) { ok = false; return; }
    ok = true;
  };

  bool ok = true;
  std::string number;
  if (!key("v")) { status = ParseStatus::Malformed; return false; }
  int64_t schema_version = 0;
  if (!read_number_token(line, cursor, number) ||
      !parse_int64(number, schema_version)) {
    status = ParseStatus::Malformed; return false;
  }
  if (schema_version != kSchemaVersion) {
    status = ParseStatus::UnsupportedVersion;
    return false;
  }
  event.version = static_cast<int32_t>(schema_version);
  comma(ok);
  read_string("id", event.id, ok);
  if (!ok) { status = ParseStatus::Malformed; return false; }
  comma(ok);
  if (!key("seq")) { status = ParseStatus::Malformed; return false; }
  if (!read_number_token(line, cursor, number) || !parse_uint64(number, event.seq)) {
    status = ParseStatus::Malformed; return false;
  }
  comma(ok);
  if (!key("ts_unix_ms")) { status = ParseStatus::Malformed; return false; }
  if (!read_number_token(line, cursor, number) || !parse_int64(number, event.ts_unix_ms)) {
    status = ParseStatus::Malformed; return false;
  }
  comma(ok);
  read_string("clock", event.clock, ok);
  if (!ok) { status = ParseStatus::Malformed; return false; }
  comma(ok);
  if (!key("mono_ns")) { status = ParseStatus::Malformed; return false; }
  if (!read_number_token(line, cursor, number) || !parse_uint64(number, event.mono_ns)) {
    status = ParseStatus::Malformed; return false;
  }
  comma(ok);
  if (!key("pid")) { status = ParseStatus::Malformed; return false; }
  if (!read_number_token(line, cursor, number) || !parse_uint64(number, event.pid)) {
    status = ParseStatus::Malformed; return false;
  }
  comma(ok);
  read_string("log_id", event.log_id, ok);
  if (!ok) { status = ParseStatus::Malformed; return false; }
  comma(ok);
  read_string("origin", event.origin, ok);
  if (!ok) { status = ParseStatus::Malformed; return false; }
  comma(ok);
  read_string("component", event.component, ok);
  if (!ok) { status = ParseStatus::Malformed; return false; }
  comma(ok);
  read_string("category", event.category, ok);
  if (!ok) { status = ParseStatus::Malformed; return false; }
  comma(ok);
  read_string("event", event.event, ok);
  if (!ok) { status = ParseStatus::Malformed; return false; }
  comma(ok);
  read_string("outcome", event.outcome, ok);
  if (!ok) { status = ParseStatus::Malformed; return false; }
  comma(ok);
  read_string("reason", event.reason, ok);
  if (!ok) { status = ParseStatus::Malformed; return false; }
  comma(ok);
  read_string("operation", event.operation, ok);
  if (!ok) { status = ParseStatus::Malformed; return false; }
  comma(ok);
  read_string("resource", event.resource, ok);
  if (!ok) { status = ParseStatus::Malformed; return false; }
  comma(ok);
  read_string("authority", event.authority, ok);
  if (!ok) { status = ParseStatus::Malformed; return false; }
  comma(ok);
  read_string("correlation", event.correlation, ok);
  if (!ok) { status = ParseStatus::Malformed; return false; }
  comma(ok);
  if (!key("detail")) { status = ParseStatus::Malformed; return false; }
  if (!read_number_token(line, cursor, number) || !parse_int64(number, event.detail)) {
    status = ParseStatus::Malformed; return false;
  }
  if (!expect_char(line, cursor, '}')) {
    status = ParseStatus::Malformed; return false;
  }
  raw_body = line.substr(start, cursor - start);
  return true;
}

bool parse_integrity_object(const std::string& line, std::size_t& cursor,
                            Integrity& integrity) {
  if (!expect_char(line, cursor, '{')) return false;
  auto key = [&](const char* name) -> bool {
    if (!expect_char(line, cursor, '"')) return false;
    if (line.compare(cursor, std::strlen(name), name) != 0) return false;
    cursor += std::strlen(name);
    if (!expect_char(line, cursor, '"')) return false;
    return expect_char(line, cursor, ':');
  };
  auto read_string = [&](const char* name, std::string& out) -> bool {
    if (!key(name)) return false;
    return read_string_token(line, cursor, out);
  };
  if (!read_string("scheme", integrity.scheme)) return false;
  if (!expect_char(line, cursor, ',')) return false;
  if (!read_string("key_id", integrity.key_id)) return false;
  if (!expect_char(line, cursor, ',')) return false;
  if (!read_string("prev", integrity.prev)) return false;
  if (!expect_char(line, cursor, ',')) return false;
  if (!read_string("mac", integrity.mac)) return false;
  return expect_char(line, cursor, '}');
}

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

std::string derive_key_id(const char* prefix, const uint8_t* key,
                          std::size_t key_len) {
  if (key == nullptr || key_len < 16 || key_len > 64) return std::string();
  uint8_t digest[32];
  if (nirq::crypto::sha256(key, key_len, digest) != 0) return std::string();
  return std::string(prefix) + hex_encode(digest, 8);
}

bool is_hex_string(const std::string& text, std::size_t bytes) {
  if (text.size() != bytes * 2) return false;
  for (char ch : text) {
    const bool digit = ch >= '0' && ch <= '9';
    const bool lower = ch >= 'a' && ch <= 'f';
    if (!digit && !lower) return false;
  }
  return true;
}

}  // namespace

const char* category_for_component(const char* component) {
  if (component == nullptr) return "";
  if (std::strcmp(component, "capability") == 0) return "capability";
  if (std::strcmp(component, "secret") == 0) return "secret";
  if (std::strcmp(component, "crypto") == 0) return "crypto";
  if (std::strcmp(component, "compiler") == 0) return "compiler";
  if (std::strcmp(component, "runtime") == 0) return "runtime";
  if (std::strcmp(component, "application") == 0) return "application";
  return "";
}

bool catalog_allows(const char* component, const char* category,
                    const char* event) {
  if (component == nullptr || category == nullptr || event == nullptr) {
    return false;
  }
  if (std::strcmp(component, "application") == 0) {
    return std::strcmp(category, "application") == 0 && is_app_event(event);
  }
  for (const CatalogEntry& entry : kCatalog) {
    if (std::strcmp(entry.component, component) == 0 &&
        std::strcmp(entry.category, category) == 0 &&
        std::strcmp(entry.event, event) == 0) {
      return true;
    }
  }
  return false;
}

bool valid_outcome(const char* outcome) {
  if (outcome == nullptr) return false;
  for (const char* candidate : kOutcomes) {
    if (equals(outcome, candidate)) return true;
  }
  return false;
}

bool safe_text(const char* text, std::size_t max_len, bool allow_empty) {
  if (text == nullptr) return allow_empty;
  const std::size_t length = std::strlen(text);
  if (length == 0) return allow_empty;
  if (length > max_len) return false;
  for (std::size_t i = 0; i < length; ++i) {
    const unsigned char ch = static_cast<unsigned char>(text[i]);
    if (ch < 0x21 || ch > 0x7e || ch == '"' || ch == '\\') return false;
  }
  return true;
}

bool validate_event(const Event& event, std::string* reason) {
  auto fail = [&](const char* why) {
    if (reason != nullptr) *reason = why;
    return false;
  };
  if (event.version != kSchemaVersion) return fail("unsupported_version");
  if (!safe_text(event.id.c_str(), 64, false)) return fail("invalid_id");
  if ((event.id.size() != 33) || (event.id[16] != '-') ||
      !is_hex_string(event.id.substr(0, 16), 8) ||
      !is_hex_string(event.id.substr(17, 16), 8)) {
    return fail("invalid_id");
  }
  if (event.seq == 0) return fail("invalid_seq");
  if (event.clock != kClockSource) return fail("invalid_clock");
  if (!safe_text(event.log_id.c_str(), 32, false) ||
      !is_hex_string(event.log_id, 8)) {
    return fail("invalid_log_id");
  }
  if (!equals(event.origin.c_str(), "runtime") &&
      !equals(event.origin.c_str(), "application") &&
      !equals(event.origin.c_str(), "compiler")) {
    return fail("invalid_origin");
  }
  const char* expected_category = category_for_component(event.component.c_str());
  if (expected_category[0] == '\0') return fail("invalid_component");
  if (event.category != expected_category) return fail("invalid_category");
  if (!safe_text(event.component.c_str(), 32, false)) return fail("invalid_component");
  if (!safe_text(event.category.c_str(), 32, false)) return fail("invalid_category");
  if (!safe_text(event.event.c_str(), kMaxFieldText, false)) return fail("invalid_event");
  if (!safe_text(event.outcome.c_str(), 32, false) ||
      !valid_outcome(event.outcome.c_str())) {
    return fail("invalid_outcome");
  }
  if (!safe_text(event.reason.c_str(), kMaxFieldText, false)) return fail("invalid_reason");
  if (!safe_text(event.operation.c_str(), kMaxFieldText, true)) return fail("invalid_operation");
  if (!safe_text(event.resource.c_str(), kMaxFieldText, true)) return fail("invalid_resource");
  if (!event.resource.empty()) {
    if (event.resource.size() != 71 ||
        event.resource.compare(0, 7, "sha256:") != 0 ||
        !is_hex_string(event.resource.substr(7), 32)) {
      return fail("invalid_resource");
    }
  }
  if (!safe_text(event.authority.c_str(), 64, true)) return fail("invalid_authority");
  if (!safe_text(event.correlation.c_str(), 64, true)) return fail("invalid_correlation");
  if (event.origin == "application") {
    if (event.component != "application" || event.category != "application") {
      return fail("invalid_origin");
    }
    if (!is_app_event(event.event.c_str())) return fail("invalid_event");
    if (event.authority.size() != 0) return fail("invalid_authority");
  } else if (event.origin == "compiler") {
    // Compiler-origin records are restricted to compiler catalog events and
    // never carry a runtime authority field.
    if (event.component != "compiler" || event.category != "compiler") {
      return fail("invalid_origin");
    }
    if (event.authority.size() != 0) return fail("invalid_authority");
    if (!catalog_allows("compiler", "compiler", event.event.c_str())) {
      return fail("unknown_event");
    }
  } else if (event.component == "application") {
    return fail("invalid_origin");
  }
  if (!catalog_allows(event.component.c_str(), event.category.c_str(),
                      event.event.c_str())) {
    return fail("unknown_event");
  }
  return true;
}

std::string serialize_body(const Event& event) {
  std::string out;
  out.reserve(512);
  out += "{\"v\":";
  out += std::to_string(event.version);
  out += ",\"id\":\"";
  out += escape(event.id);
  out += "\",\"seq\":";
  out += std::to_string(event.seq);
  out += ",\"ts_unix_ms\":";
  out += std::to_string(event.ts_unix_ms);
  out += ",\"clock\":\"";
  out += escape(event.clock);
  out += "\",\"mono_ns\":";
  out += std::to_string(event.mono_ns);
  out += ",\"pid\":";
  out += std::to_string(event.pid);
  out += ",\"log_id\":\"";
  out += escape(event.log_id);
  out += "\",\"origin\":\"";
  out += escape(event.origin);
  out += "\",\"component\":\"";
  out += escape(event.component);
  out += "\",\"category\":\"";
  out += escape(event.category);
  out += "\",\"event\":\"";
  out += escape(event.event);
  out += "\",\"outcome\":\"";
  out += escape(event.outcome);
  out += "\",\"reason\":\"";
  out += escape(event.reason);
  out += "\",\"operation\":\"";
  out += escape(event.operation);
  out += "\",\"resource\":\"";
  out += escape(event.resource);
  out += "\",\"authority\":\"";
  out += escape(event.authority);
  out += "\",\"correlation\":\"";
  out += escape(event.correlation);
  out += "\",\"detail\":";
  out += std::to_string(event.detail);
  out += "}";
  return out;
}

std::string serialize_record(const Record& record) {
  std::string out = "{\"body\":";
  out += serialize_body(record.body);
  out += ",\"integrity\":{\"scheme\":\"";
  out += escape(record.integrity.scheme);
  out += "\",\"key_id\":\"";
  out += escape(record.integrity.key_id);
  out += "\",\"prev\":\"";
  out += escape(record.integrity.prev);
  out += "\",\"mac\":\"";
  out += escape(record.integrity.mac);
  out += "\"}}";
  return out;
}

ParseResult parse_record(const std::string& line) {
  ParseResult result;
  if (line.empty() || line.size() > kMaxRecordBytes) {
    result.status = ParseStatus::Malformed;
    return result;
  }
  if (line.find('\n') != std::string::npos || line.find('\r') != std::string::npos) {
    result.status = ParseStatus::Malformed;
    return result;
  }
  std::size_t cursor = 0;
  std::string raw_body;
  if (!expect_char(line, cursor, '{')) {
    result.status = ParseStatus::Malformed;
    return result;
  }
  const char* body_key = "\"body\":";
  if (line.compare(cursor, std::strlen(body_key), body_key) != 0) {
    result.status = ParseStatus::Malformed;
    return result;
  }
  cursor += std::strlen(body_key);
  if (!parse_body_object(line, cursor, result.record.body, raw_body,
                         result.status)) {
    return result;
  }
  if (!expect_char(line, cursor, ',')) {
    result.status = ParseStatus::Malformed;
    return result;
  }
  const char* integrity_key = "\"integrity\":";
  if (line.compare(cursor, std::strlen(integrity_key), integrity_key) != 0) {
    result.status = ParseStatus::Malformed;
    return result;
  }
  cursor += std::strlen(integrity_key);
  Integrity integrity;
  if (!parse_integrity_object(line, cursor, integrity)) {
    result.status = ParseStatus::Malformed;
    return result;
  }
  if (!expect_char(line, cursor, '}') || cursor != line.size()) {
    result.status = ParseStatus::Malformed;
    return result;
  }
  result.record.integrity = integrity;
  if (!is_hex_string(integrity.prev, 32) || !is_hex_string(integrity.mac, 32) ||
      integrity.scheme != kIntegrityScheme ||
      !safe_text(integrity.key_id.c_str(), kKeyIdBytes, false) ||
      integrity.key_id.size() != 19 ||
      integrity.key_id.compare(0, 3, "rk-") != 0 ||
      !is_hex_string(integrity.key_id.substr(3), 8)) {
    result.status = ParseStatus::InvalidField;
    return result;
  }
  std::string reason;
  if (!validate_event(result.record.body, &reason)) {
    result.status = ParseStatus::InvalidField;
    return result;
  }
  if (serialize_record(result.record) != line) {
    result.status = ParseStatus::NonCanonical;
    return result;
  }
  result.status = ParseStatus::Ok;
  return result;
}

const char* parse_status_reason(ParseStatus status) {
  switch (status) {
    case ParseStatus::Ok: return "ok";
    case ParseStatus::Malformed: return "malformed";
    case ParseStatus::NonCanonical: return "non_canonical";
    case ParseStatus::UnsupportedVersion: return "unsupported_version";
    case ParseStatus::DuplicateId: return "duplicate_id";
    case ParseStatus::InvalidField: return "invalid_field";
  }
  return "malformed";
}

std::string record_key_id(const uint8_t* key, std::size_t key_len) {
  return derive_key_id("rk-", key, key_len);
}

std::string anchor_key_id(const uint8_t* key, std::size_t key_len) {
  return derive_key_id("ak-", key, key_len);
}

bool compute_record_mac(const uint8_t* key, std::size_t key_len,
                        const std::string& key_id, const std::string& prev,
                        const std::string& body_hex_or_raw,
                        std::string* out_mac_hex) {
  if (out_mac_hex == nullptr) return false;
  std::string input;
  input.reserve(32 + prev.size() + key_id.size() + body_hex_or_raw.size());
  input += "nirqoba-audit-record-v1\n";
  input += prev;
  input += "\n";
  input += key_id;
  input += "\n";
  input += body_hex_or_raw;
  uint8_t mac[32];
  const int32_t status = nirq::crypto::hmac_sha256(
      key, key_len, reinterpret_cast<const uint8_t*>(input.data()),
      input.size(), mac);
  if (status != 0) return false;
  *out_mac_hex = hex_encode(mac, 32);
  return true;
}

}  // namespace nirq::audit
