// Canonical audit record serialization, strict parsing and key/MAC helper
// tests (S5).
#include "test_harness.h"

#include <cstdint>
#include <string>
#include <vector>

#include "audit_schema.h"

namespace {

using namespace nirq::audit;

Event sample_event() {
  Event event;
  event.version = kSchemaVersion;
  event.id = "0123456789abcdef-0000000000000001";
  event.seq = 1;
  event.ts_unix_ms = 1700000000123LL;
  event.clock = kClockSource;
  event.mono_ns = 987654;
  event.pid = 4321;
  event.log_id = "0011223344556677";
  event.origin = "runtime";
  event.component = "runtime";
  event.category = "runtime";
  event.event = "audit.init";
  event.outcome = "success";
  event.reason = "sink_configured";
  event.operation = "audit.configure";
  event.resource = "";
  event.authority = "";
  event.correlation = "";
  event.detail = 0;
  return event;
}

Record sample_record() {
  Record record;
  record.body = sample_event();
  record.integrity.scheme = kIntegrityScheme;
  record.integrity.key_id = "rk-0123456789abcdef";
  record.integrity.prev = std::string(64, '0');
  record.integrity.mac = std::string(64, 'a');
  return record;
}

std::string serialized() { return serialize_record(sample_record()); }

std::string replace_once(std::string text, const std::string& from,
                         const std::string& to) {
  const std::size_t position = text.find(from);
  if (position == std::string::npos) return std::string();
  text.replace(position, from.size(), to);
  return text;
}

std::vector<uint8_t> key_of_length(std::size_t length, uint8_t seed) {
  std::vector<uint8_t> key(length);
  for (std::size_t i = 0; i < length; ++i) {
    key[i] = static_cast<uint8_t>((seed + i * 13) & 0xff);
  }
  return key;
}

}  // namespace

TEST(AuditCanonicalTest, BodyAndRecordSerializationAreDeterministic) {
  const Event event = sample_event();
  const std::string expected_body =
      "{\"v\":1,\"id\":\"0123456789abcdef-0000000000000001\",\"seq\":1,"
      "\"ts_unix_ms\":1700000000123,\"clock\":\"unix_ms+monotonic_ns\","
      "\"mono_ns\":987654,\"pid\":4321,\"log_id\":\"0011223344556677\","
      "\"origin\":\"runtime\",\"component\":\"runtime\","
      "\"category\":\"runtime\",\"event\":\"audit.init\","
      "\"outcome\":\"success\",\"reason\":\"sink_configured\","
      "\"operation\":\"audit.configure\",\"resource\":\"\",\"authority\":\"\","
      "\"correlation\":\"\",\"detail\":0}";
  ASSERT_EQ(serialize_body(event), expected_body);
  ASSERT_EQ(serialize_body(event), serialize_body(event));

  const Record record = sample_record();
  const std::string line = serialize_record(record);
  ASSERT_EQ(line,
            "{\"body\":" + expected_body +
                ",\"integrity\":{\"scheme\":\"hmac-sha256-v1\","
                "\"key_id\":\"rk-0123456789abcdef\",\"prev\":\"" +
                std::string(64, '0') + "\",\"mac\":\"" + std::string(64, 'a') +
                "\"}}");
  ASSERT_TRUE(line.size() < kMaxRecordBytes);
  ASSERT_EQ(serialize_record(record), line);
}

TEST(AuditCanonicalTest, ParseRoundTripsCanonicalRecord) {
  const Record original = sample_record();
  const std::string line = serialize_record(original);
  const ParseResult parsed = parse_record(line);
  ASSERT_EQ(parsed.status, ParseStatus::Ok);
  const Event& body = parsed.record.body;
  ASSERT_EQ(body.version, original.body.version);
  ASSERT_EQ(body.id, original.body.id);
  ASSERT_EQ(body.seq, original.body.seq);
  ASSERT_EQ(body.ts_unix_ms, original.body.ts_unix_ms);
  ASSERT_EQ(body.clock, original.body.clock);
  ASSERT_EQ(body.mono_ns, original.body.mono_ns);
  ASSERT_EQ(body.pid, original.body.pid);
  ASSERT_EQ(body.log_id, original.body.log_id);
  ASSERT_EQ(body.origin, original.body.origin);
  ASSERT_EQ(body.component, original.body.component);
  ASSERT_EQ(body.category, original.body.category);
  ASSERT_EQ(body.event, original.body.event);
  ASSERT_EQ(body.outcome, original.body.outcome);
  ASSERT_EQ(body.reason, original.body.reason);
  ASSERT_EQ(body.operation, original.body.operation);
  ASSERT_EQ(body.resource, original.body.resource);
  ASSERT_EQ(body.authority, original.body.authority);
  ASSERT_EQ(body.correlation, original.body.correlation);
  ASSERT_EQ(body.detail, original.body.detail);
  ASSERT_EQ(parsed.record.integrity.scheme, original.integrity.scheme);
  ASSERT_EQ(parsed.record.integrity.key_id, original.integrity.key_id);
  ASSERT_EQ(parsed.record.integrity.prev, original.integrity.prev);
  ASSERT_EQ(parsed.record.integrity.mac, original.integrity.mac);
  ASSERT_EQ(serialize_record(parsed.record), line);

  // An application body with a hashed resource also round-trips.
  Record application = sample_record();
  application.body.origin = "application";
  application.body.component = "application";
  application.body.category = "application";
  application.body.event = "app.smoke";
  application.body.outcome = "info";
  application.body.reason = "ok";
  application.body.operation = "app.op";
  application.body.resource = "sha256:" + std::string(64, 'b');
  application.body.correlation = "corr-1";
  const ParseResult app = parse_record(serialize_record(application));
  ASSERT_EQ(app.status, ParseStatus::Ok);
  ASSERT_EQ(app.record.body.resource, application.body.resource);
}

TEST(AuditCanonicalTest, ParseRejectsMalformedAndTruncatedRecords) {
  const std::string line = serialized();
  ASSERT_EQ(parse_record("").status, ParseStatus::Malformed);
  ASSERT_EQ(parse_record(std::string(kMaxRecordBytes + 1, 'x')).status,
            ParseStatus::Malformed);
  ASSERT_EQ(parse_record(line + "\n").status, ParseStatus::Malformed);
  ASSERT_EQ(parse_record(line + "\r").status, ParseStatus::Malformed);
  ASSERT_EQ(parse_record(line.substr(0, line.size() - 1)).status,
            ParseStatus::Malformed);
  ASSERT_EQ(parse_record(" " + line).status, ParseStatus::Malformed);
  ASSERT_EQ(parse_record(line + " ").status, ParseStatus::Malformed);

  // Top-level order is fixed: integrity before body is rejected.
  const Record record = sample_record();
  const std::string body = serialize_body(record.body);
  const std::string integrity =
      "{\"scheme\":\"hmac-sha256-v1\",\"key_id\":\"rk-0123456789abcdef\","
      "\"prev\":\"" +
      std::string(64, '0') + "\",\"mac\":\"" + std::string(64, 'a') + "\"}";
  const std::string swapped =
      "{\"integrity\":" + integrity + ",\"body\":" + body + "}";
  ASSERT_EQ(parse_record(swapped).status, ParseStatus::Malformed);

  // Body field order and exact separators are part of the canonical form.
  const std::string reordered = replace_once(
      line, "\"seq\":1,\"ts_unix_ms\":1700000000123",
      "\"ts_unix_ms\":1700000000123,\"seq\":1");
  ASSERT_FALSE(reordered.empty());
  ASSERT_EQ(parse_record(reordered).status, ParseStatus::Malformed);
  const std::string spaced =
      replace_once(line, "\"seq\":1", "\"seq\": 1");
  ASSERT_FALSE(spaced.empty());
  ASSERT_EQ(parse_record(spaced).status, ParseStatus::Malformed);
  const std::string extra_comma =
      replace_once(line, ",\"detail\":0}", ",\"detail\":0,}");
  ASSERT_FALSE(extra_comma.empty());
  ASSERT_EQ(parse_record(extra_comma).status, ParseStatus::Malformed);

  // Integrity object field order, missing fields and extra fields are rejected.
  const std::string integrity_reordered = replace_once(
      line,
      "\"scheme\":\"hmac-sha256-v1\",\"key_id\":\"rk-0123456789abcdef\"",
      "\"key_id\":\"rk-0123456789abcdef\",\"scheme\":\"hmac-sha256-v1\"");
  ASSERT_FALSE(integrity_reordered.empty());
  ASSERT_EQ(parse_record(integrity_reordered).status, ParseStatus::Malformed);
  const std::string missing_tail =
      replace_once(line, ",\"correlation\":\"\"", "");
  ASSERT_FALSE(missing_tail.empty());
  ASSERT_EQ(parse_record(missing_tail).status, ParseStatus::Malformed);
}

TEST(AuditCanonicalTest, ParseEnforcesVersionNumbersAndCanonicalForm) {
  const std::string line = serialized();

  const std::string future =
      replace_once(line, "\"v\":1", "\"v\":2");
  ASSERT_FALSE(future.empty());
  ASSERT_EQ(parse_record(future).status, ParseStatus::UnsupportedVersion);
  const std::string zero_version =
      replace_once(line, "\"v\":1", "\"v\":0");
  ASSERT_FALSE(zero_version.empty());
  ASSERT_EQ(parse_record(zero_version).status, ParseStatus::UnsupportedVersion);

  const std::string leading_zero = replace_once(
      line, "\"seq\":1", "\"seq\":01");
  ASSERT_FALSE(leading_zero.empty());
  ASSERT_EQ(parse_record(leading_zero).status, ParseStatus::Malformed);
  const std::string negative_seq = replace_once(
      line, "\"seq\":1", "\"seq\":-1");
  ASSERT_FALSE(negative_seq.empty());
  ASSERT_EQ(parse_record(negative_seq).status, ParseStatus::Malformed);
  const std::string overflow = replace_once(
      line, "\"mono_ns\":987654",
      "\"mono_ns\":18446744073709551616");
  ASSERT_FALSE(overflow.empty());
  ASSERT_EQ(parse_record(overflow).status, ParseStatus::Malformed);
  const std::string detail_overflow = replace_once(
      line, "\"detail\":0", "\"detail\":9223372036854775808");
  ASSERT_FALSE(detail_overflow.empty());
  ASSERT_EQ(parse_record(detail_overflow).status, ParseStatus::Malformed);

  // "-0" parses to zero but is not the canonical decimal spelling.
  const std::string negative_zero = replace_once(
      line, "\"detail\":0", "\"detail\":-0");
  ASSERT_FALSE(negative_zero.empty());
  ASSERT_EQ(parse_record(negative_zero).status, ParseStatus::NonCanonical);
}

TEST(AuditCanonicalTest, ParseRejectsInvalidFieldsAndIntegrityEnvelope) {
  const std::string line = serialized();

  const std::string bad_version = replace_once(line, "\"v\":1", "\"v\":true");
  ASSERT_FALSE(bad_version.empty());
  ASSERT_EQ(parse_record(bad_version).status, ParseStatus::Malformed);

  const std::string bad_id = replace_once(
      line, "0123456789abcdef-0000000000000001",
      "0123456789abcde-00000000000000001");
  ASSERT_FALSE(bad_id.empty());
  ASSERT_EQ(parse_record(bad_id).status, ParseStatus::InvalidField);

  const std::string uppercase_id = replace_once(
      line, "0123456789abcdef-0000000000000001",
      "0123456789ABCDEF-0000000000000001");
  ASSERT_FALSE(uppercase_id.empty());
  ASSERT_EQ(parse_record(uppercase_id).status, ParseStatus::InvalidField);

  const std::string bad_event =
      replace_once(line, "\"event\":\"audit.init\"",
                   "\"event\":\"runtime.unknown\"");
  ASSERT_FALSE(bad_event.empty());
  ASSERT_EQ(parse_record(bad_event).status, ParseStatus::InvalidField);

  const std::string bad_outcome =
      replace_once(line, "\"outcome\":\"success\"",
                   "\"outcome\":\"ok\"");
  ASSERT_FALSE(bad_outcome.empty());
  ASSERT_EQ(parse_record(bad_outcome).status, ParseStatus::InvalidField);

  const std::string bad_resource =
      replace_once(line, "\"resource\":\"\"",
                   "\"resource\":\"/raw/path\"");
  ASSERT_FALSE(bad_resource.empty());
  ASSERT_EQ(parse_record(bad_resource).status, ParseStatus::InvalidField);

  const std::string bad_scheme = replace_once(
      line, "\"scheme\":\"hmac-sha256-v1\"", "\"scheme\":\"hmac-sha1\"");
  ASSERT_FALSE(bad_scheme.empty());
  ASSERT_EQ(parse_record(bad_scheme).status, ParseStatus::InvalidField);

  const std::string bad_key_prefix = replace_once(
      line, "\"key_id\":\"rk-", "\"key_id\":\"ak-");
  ASSERT_FALSE(bad_key_prefix.empty());
  ASSERT_EQ(parse_record(bad_key_prefix).status, ParseStatus::InvalidField);

  const std::string uppercase_key = replace_once(
      line, "\"key_id\":\"rk-0123456789abcdef\"",
      "\"key_id\":\"rk-0123456789ABCDEF\"");
  ASSERT_FALSE(uppercase_key.empty());
  ASSERT_EQ(parse_record(uppercase_key).status, ParseStatus::InvalidField);

  const std::string short_prev = replace_once(
      line, "\"prev\":\"" + std::string(64, '0') + "\"",
      "\"prev\":\"" + std::string(62, '0') + "\"");
  ASSERT_FALSE(short_prev.empty());
  ASSERT_EQ(parse_record(short_prev).status, ParseStatus::InvalidField);

  const std::string bad_log_id = replace_once(
      line, "\"log_id\":\"0011223344556677\"",
      "\"log_id\":\"001122334455667\"");
  ASSERT_FALSE(bad_log_id.empty());
  ASSERT_EQ(parse_record(bad_log_id).status, ParseStatus::InvalidField);

  const std::string escaped_quote = replace_once(
      line, "\"reason\":\"sink_configured\"",
      "\"reason\":\"sink\\\"configured\"");
  ASSERT_FALSE(escaped_quote.empty());
  ASSERT_EQ(parse_record(escaped_quote).status, ParseStatus::Malformed);

  ASSERT_EQ(std::string(parse_status_reason(ParseStatus::Ok)),
            std::string("ok"));
  ASSERT_EQ(std::string(parse_status_reason(ParseStatus::Malformed)),
            std::string("malformed"));
  ASSERT_EQ(std::string(parse_status_reason(ParseStatus::NonCanonical)),
            std::string("non_canonical"));
  ASSERT_EQ(
      std::string(parse_status_reason(ParseStatus::UnsupportedVersion)),
      std::string("unsupported_version"));
  ASSERT_EQ(std::string(parse_status_reason(ParseStatus::DuplicateId)),
            std::string("duplicate_id"));
  ASSERT_EQ(std::string(parse_status_reason(ParseStatus::InvalidField)),
            std::string("invalid_field"));
}

TEST(AuditCanonicalTest, S13RecordTruncationAndMutationFuzz) {
  const std::string line = serialized();
  for (std::size_t len = 0; len < line.size(); ++len) {
    ASSERT_NE(parse_record(line.substr(0, len)).status, ParseStatus::Ok);
  }
  // Injected NUL and CR bytes fail closed at every sampled position.
  for (std::size_t pos = 0; pos <= line.size(); pos += 17) {
    std::string with_nul = line;
    with_nul.insert(pos, 1, '\0');
    ASSERT_NE(parse_record(with_nul).status, ParseStatus::Ok);
    std::string with_cr = line;
    with_cr.insert(pos, 1, '\r');
    ASSERT_NE(parse_record(with_cr).status, ParseStatus::Ok);
  }
  // Deterministic byte mutations fail closed or re-serialize identically.
  for (std::size_t pos = 0; pos < line.size(); pos += 7) {
    std::string mutated = line;
    mutated[pos] = mutated[pos] == 'X' ? 'Y' : 'X';
    const ParseResult result = parse_record(mutated);
    if (result.status == ParseStatus::Ok) {
      ASSERT_EQ(serialize_record(result.record), mutated);
    }
  }
  // Deterministic pseudo-random garbage never parses as a valid record.
  std::uint64_t state = 0x9e3779b97f4a7c15ULL;
  for (int i = 0; i < 256; ++i) {
    std::string garbage;
    const std::size_t len = static_cast<std::size_t>(i % 129);
    garbage.resize(len);
    for (std::size_t j = 0; j < len; ++j) {
      state = state * 6364136223846793005ULL + 1442695040888963407ULL;
      garbage[j] = static_cast<char>(32 + ((state >> 33) % 95));
    }
    const ParseResult result = parse_record(garbage);
    if (result.status == ParseStatus::Ok) {
      ASSERT_EQ(serialize_record(result.record), garbage);
    }
  }
}

TEST(AuditCanonicalTest, KeyIdentifierDerivationValidatesLengthsAndPrefixes) {
  ASSERT_TRUE(record_key_id(nullptr, 32).empty());
  ASSERT_TRUE(anchor_key_id(nullptr, 32).empty());
  for (std::size_t length : {std::size_t{0}, std::size_t{15},
                             std::size_t{65}}) {
    const auto key = key_of_length(length, 1);
    ASSERT_TRUE(record_key_id(key.data(), key.size()).empty());
    ASSERT_TRUE(anchor_key_id(key.data(), key.size()).empty());
  }
  for (std::size_t length : {std::size_t{16}, std::size_t{32},
                             std::size_t{64}}) {
    const auto key = key_of_length(length, 2);
    const std::string record_id = record_key_id(key.data(), key.size());
    const std::string anchor_id = anchor_key_id(key.data(), key.size());
    ASSERT_EQ(record_id.size(), std::size_t{19});
    ASSERT_EQ(anchor_id.size(), std::size_t{19});
    ASSERT_TRUE(record_id.rfind("rk-", 0) == 0);
    ASSERT_TRUE(anchor_id.rfind("ak-", 0) == 0);
    ASSERT_EQ(record_id.substr(3), anchor_id.substr(3));
    ASSERT_EQ(record_id, record_key_id(key.data(), key.size()));
  }
  const auto first = key_of_length(32, 3);
  const auto second = key_of_length(32, 4);
  ASSERT_TRUE(record_key_id(first.data(), first.size()) !=
              record_key_id(second.data(), second.size()));
}

TEST(AuditCanonicalTest, RecordMacIsDeterministicAndSensitiveToAllInputs) {
  const auto key = key_of_length(32, 5);
  const std::string key_id = record_key_id(key.data(), key.size());
  const std::string prev(64, '0');
  const std::string body = serialize_body(sample_event());
  std::string first;
  ASSERT_TRUE(compute_record_mac(key.data(), key.size(), key_id, prev, body,
                                 &first));
  ASSERT_EQ(first.size(), std::size_t{64});
  for (char ch : first) {
    ASSERT_TRUE((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'));
  }
  std::string again;
  ASSERT_TRUE(compute_record_mac(key.data(), key.size(), key_id, prev, body,
                                 &again));
  ASSERT_EQ(first, again);

  std::string changed;
  ASSERT_TRUE(compute_record_mac(key.data(), key.size(), key_id,
                                 std::string(64, '1'), body, &changed));
  ASSERT_TRUE(changed != first);
  ASSERT_TRUE(compute_record_mac(key.data(), key.size(), key_id, prev,
                                 body + " ", &changed));
  ASSERT_TRUE(changed != first);
  const auto other_key = key_of_length(32, 6);
  const std::string other_id =
      record_key_id(other_key.data(), other_key.size());
  ASSERT_TRUE(compute_record_mac(other_key.data(), other_key.size(), other_id,
                                 prev, body, &changed));
  ASSERT_TRUE(changed != first);
  ASSERT_TRUE(compute_record_mac(key.data(), key.size(), "rk-other", prev, body,
                                 &changed));
  ASSERT_TRUE(changed != first);
  ASSERT_FALSE(compute_record_mac(key.data(), key.size(), key_id, prev, body,
                                  nullptr));
  // Domain separation includes the key identifier, not only key bytes.
  std::string same_body_different_id;
  ASSERT_TRUE(compute_record_mac(key.data(), key.size(), key_id, prev,
                                 body, &same_body_different_id));
  ASSERT_EQ(same_body_different_id, first);
}
