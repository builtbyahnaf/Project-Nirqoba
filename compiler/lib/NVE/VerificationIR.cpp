#include "nirqoba/NVE/VerificationIR.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <limits>
#include <set>
#include <sstream>

namespace nirq {

namespace nve {

namespace {

// V5 appends the Phase 8.1 memory obligation kinds and the static_bound field.
constexpr const char* kManifestVersion = "NVE-MANIFEST-V5";

bool is_unreserved(unsigned char c) {
  return std::isalnum(c) != 0 || c == '_' || c == '.' || c == '-';
}

std::string percent_encode(const std::string& text) {
  std::string out;
  out.reserve(text.size());
  for (unsigned char c : text) {
    if (is_unreserved(c)) {
      out.push_back(static_cast<char>(c));
    } else {
      char buffer[4];
      std::snprintf(buffer, sizeof(buffer), "%%%02X", static_cast<unsigned>(c));
      out += buffer;
    }
  }
  return out;
}

int hex_value(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

std::string encode_dependencies(const std::vector<std::uint64_t>& dependencies) {
  std::string out;
  for (std::size_t i = 0; i < dependencies.size(); ++i) {
    if (i > 0) out.push_back(',');
    out += std::to_string(dependencies[i]);
  }
  return out;
}

// Strict canonical unsigned decimal: no sign, whitespace, leading zero (except
// "0"), or trailing characters. This mirrors std::to_string output exactly so
// a non-canonical manifest cannot smuggle an alternate spelling past decoding.
bool parse_canonical_u64(std::string_view text, std::uint64_t& out) {
  if (text.empty()) return false;
  if (text.size() > 1 && text[0] == '0') return false;
  for (char c : text) {
    if (c < '0' || c > '9') return false;
  }
  std::uint64_t value = 0;
  const auto [ptr, ec] =
      std::from_chars(text.data(), text.data() + text.size(), value, 10);
  if (ec != std::errc{} || ptr != text.data() + text.size()) return false;
  out = value;
  return true;
}

bool parse_canonical_i64(std::string_view text, std::int64_t& out) {
  if (text.empty()) return false;
  std::size_t digits_start = 0;
  if (text[0] == '-') {
    if (text.size() == 1) return false;
    digits_start = 1;
    // The encoder never emits "-0", and leading zeros are non-canonical.
    if (text[1] == '0') return false;
  }
  if (text.size() - digits_start > 1 && text[digits_start] == '0') return false;
  for (std::size_t i = digits_start; i < text.size(); ++i) {
    if (text[i] < '0' || text[i] > '9') return false;
  }
  std::int64_t value = 0;
  const auto [ptr, ec] =
      std::from_chars(text.data(), text.data() + text.size(), value, 10);
  if (ec != std::errc{} || ptr != text.data() + text.size()) return false;
  out = value;
  return true;
}

// Decode a percent-encoded manifest field only when the input is exactly the
// canonical encoding produced by percent_encode. This rejects lowercase hex,
// malformed or truncated escapes, unencoded reserved characters and overlong
// forms that the permissive public decoder would otherwise accept.
bool decode_canonical_field(std::string_view encoded, std::string& out) {
  std::string decoded = percent_decode(std::string(encoded));
  if (percent_encode(decoded) != encoded) return false;
  out = std::move(decoded);
  return true;
}

bool decode_dependencies(const std::string& text,
                         std::vector<std::uint64_t>& dependencies) {
  dependencies.clear();
  if (text.empty()) return true;
  std::size_t start = 0;
  while (start <= text.size()) {
    const std::size_t comma = text.find(',', start);
    const std::string_view piece =
        std::string_view(text).substr(start, comma == std::string::npos
                                                ? std::string_view::npos
                                                : comma - start);
    std::uint64_t dependency = 0;
    if (!parse_canonical_u64(piece, dependency)) return false;
    dependencies.push_back(dependency);
    if (comma == std::string::npos) break;
    start = comma + 1;
  }
  return true;
}

std::vector<std::string> split_fields(const std::string& record) {
  std::vector<std::string> fields;
  std::size_t start = 0;
  while (true) {
    const std::size_t bar = record.find('|', start);
    if (bar == std::string::npos) {
      fields.push_back(record.substr(start));
      break;
    }
    fields.push_back(record.substr(start, bar - start));
    start = bar + 1;
  }
  return fields;
}

}  // namespace

VerificationSummary summarize_verifications(
    const std::vector<FunctionVerification>& functions) {
  VerificationSummary summary;
  for (const FunctionVerification& function : functions) {
    for (const Obligation& obligation : function.obligations) {
      ++summary.total;
      switch (obligation.state) {
        case ProofState::Proven: ++summary.proven; break;
        case ProofState::Contradicted: ++summary.contradicted; break;
        case ProofState::Unproven: ++summary.unproven; break;
        case ProofState::Unsupported: ++summary.unsupported; break;
        case ProofState::RuntimeEnforced: ++summary.runtime_enforced; break;
      }
    }
  }
  return summary;
}

std::string invariant_field_name(
    VerificationInvariantViolation::Field field) {
  switch (field) {
    case VerificationInvariantViolation::Field::Record: return "record";
    case VerificationInvariantViolation::Field::ObligationId:
      return "obligation_id";
    case VerificationInvariantViolation::Field::FunctionSymbol:
      return "function_symbol";
    case VerificationInvariantViolation::Field::SourceText:
      return "source_text";
    case VerificationInvariantViolation::Field::ContractIdentity:
      return "contract_identity";
    case VerificationInvariantViolation::Field::ContractScope:
      return "contract_scope";
    case VerificationInvariantViolation::Field::FailureCategory:
      return "failure_category";
  }
  return "record";
}

namespace {

void add_invariant_violation(
    std::vector<VerificationInvariantViolation>& violations,
    VerificationInvariantViolation::Field field,
    const std::string& function_symbol, std::uint64_t obligation_id,
    std::string message) {
  VerificationInvariantViolation violation;
  violation.field = field;
  violation.function_symbol = function_symbol;
  violation.obligation_id = obligation_id;
  violation.message = std::move(message);
  violations.push_back(std::move(violation));
}

}  // namespace

bool validate_verification_record(
    const FunctionVerification& verification,
    std::vector<VerificationInvariantViolation>& violations) {
  const std::size_t before = violations.size();
  if (!verification.obligations.empty() &&
      verification.function_symbol.empty()) {
    add_invariant_violation(
        violations, VerificationInvariantViolation::Field::Record, "", 0,
        "verification record with obligations has an empty function symbol");
  }
  std::set<std::uint64_t> seen_ids;
  for (const Obligation& obligation : verification.obligations) {
    const std::string& symbol = obligation.function_symbol;
    if (obligation.id == 0) {
      add_invariant_violation(
          violations, VerificationInvariantViolation::Field::ObligationId,
          symbol, obligation.id,
          "obligation has id 0; obligation ids are one-based");
    } else if (!seen_ids.insert(obligation.id).second) {
      add_invariant_violation(
          violations, VerificationInvariantViolation::Field::ObligationId,
          symbol, obligation.id,
          "duplicate obligation id " + std::to_string(obligation.id));
    }
    if (obligation.function_symbol.empty()) {
      add_invariant_violation(
          violations, VerificationInvariantViolation::Field::FunctionSymbol,
          symbol, obligation.id, "obligation has an empty function symbol");
    } else if (obligation.function_symbol != verification.function_symbol) {
      add_invariant_violation(
          violations, VerificationInvariantViolation::Field::FunctionSymbol,
          symbol, obligation.id,
          "obligation function symbol '" + obligation.function_symbol +
              "' does not match record symbol '" +
              verification.function_symbol + "'");
    }
    if (obligation.source_text.empty()) {
      add_invariant_violation(
          violations, VerificationInvariantViolation::Field::SourceText,
          symbol, obligation.id, "obligation has no source expression");
    }
    if (obligation.contract_id.empty()) {
      add_invariant_violation(
          violations, VerificationInvariantViolation::Field::ContractIdentity,
          symbol, obligation.id, "obligation has no contract identity");
    }
    if (obligation.contract_scope.empty()) {
      add_invariant_violation(
          violations, VerificationInvariantViolation::Field::ContractScope,
          symbol, obligation.id, "obligation has no contract scope");
    }
    if (obligation.state == ProofState::Proven) {
      if (!obligation.failure_category.empty()) {
        add_invariant_violation(
            violations, VerificationInvariantViolation::Field::FailureCategory,
            symbol, obligation.id,
            "proven obligation carries failure category '" +
                obligation.failure_category + "'");
      }
    } else if (obligation.failure_category.empty()) {
      add_invariant_violation(
          violations, VerificationInvariantViolation::Field::FailureCategory,
          symbol, obligation.id,
          "non-proven obligation (" + proof_state_name(obligation.state) +
              ") has no failure category");
    }
  }
  return violations.size() == before;
}

bool validate_verification_records(
    const std::vector<FunctionVerification>& verifications,
    std::vector<VerificationInvariantViolation>& violations) {
  const std::size_t before = violations.size();
  for (const FunctionVerification& verification : verifications) {
    validate_verification_record(verification, violations);
  }
  return violations.size() == before;
}

std::string proof_state_name(ProofState state) {
  switch (state) {
    case ProofState::Proven: return "proven";
    case ProofState::Contradicted: return "contradicted";
    case ProofState::Unproven: return "unproven";
    case ProofState::Unsupported: return "unsupported";
    case ProofState::RuntimeEnforced: return "runtime_enforced";
  }
  return "unproven";
}

std::string obligation_kind_name(ObligationKind kind) {
  switch (kind) {
    case ObligationKind::Require: return "require";
    case ObligationKind::Assert: return "assert";
    case ObligationKind::Ensure: return "ensure";
    case ObligationKind::Invariant: return "invariant";
    case ObligationKind::Reject: return "reject";
    case ObligationKind::MemoryNullability: return "memory_nullability";
    case ObligationKind::MemoryBounds: return "memory_bounds";
    case ObligationKind::MemoryLifetime: return "memory_lifetime";
    case ObligationKind::MemoryOwnership: return "memory_ownership";
    case ObligationKind::MemoryAliasing: return "memory_aliasing";
    case ObligationKind::MemoryInitialization: return "memory_initialization";
    case ObligationKind::MemoryDeallocation: return "memory_deallocation";
    case ObligationKind::MemoryPermission: return "memory_permission";
  }
  return "assert";
}

std::string trust_classification_name(TrustClassification trust) {
  switch (trust) {
    case TrustClassification::Verified: return "verified";
    case TrustClassification::Assumed: return "assumed";
    case TrustClassification::External: return "external";
  }
  return "verified";
}

bool parse_proof_state(const std::string& text, ProofState& state) {
  if (text == "proven") { state = ProofState::Proven; return true; }
  if (text == "contradicted") { state = ProofState::Contradicted; return true; }
  if (text == "unproven") { state = ProofState::Unproven; return true; }
  if (text == "unsupported") { state = ProofState::Unsupported; return true; }
  if (text == "runtime_enforced") { state = ProofState::RuntimeEnforced; return true; }
  return false;
}

bool parse_obligation_kind(const std::string& text, ObligationKind& kind) {
  if (text == "require") { kind = ObligationKind::Require; return true; }
  if (text == "assert") { kind = ObligationKind::Assert; return true; }
  if (text == "ensure") { kind = ObligationKind::Ensure; return true; }
  if (text == "invariant") { kind = ObligationKind::Invariant; return true; }
  if (text == "reject") { kind = ObligationKind::Reject; return true; }
  if (text == "memory_nullability") { kind = ObligationKind::MemoryNullability; return true; }
  if (text == "memory_bounds") { kind = ObligationKind::MemoryBounds; return true; }
  if (text == "memory_lifetime") { kind = ObligationKind::MemoryLifetime; return true; }
  if (text == "memory_ownership") { kind = ObligationKind::MemoryOwnership; return true; }
  if (text == "memory_aliasing") { kind = ObligationKind::MemoryAliasing; return true; }
  if (text == "memory_initialization") { kind = ObligationKind::MemoryInitialization; return true; }
  if (text == "memory_deallocation") { kind = ObligationKind::MemoryDeallocation; return true; }
  if (text == "memory_permission") { kind = ObligationKind::MemoryPermission; return true; }
  return false;
}

bool parse_trust_classification(const std::string& text,
                                TrustClassification& trust) {
  if (text == "verified") { trust = TrustClassification::Verified; return true; }
  if (text == "assumed") { trust = TrustClassification::Assumed; return true; }
  if (text == "external") { trust = TrustClassification::External; return true; }
  return false;
}

bool obligation_failed(const Obligation& obligation) {
  if (obligation.state == ProofState::Proven) return false;
  // A runtime-enforced obligation is discharged by a compiler-emitted guard,
  // not by a failed static proof. The guard is mandatory at execution.
  if (obligation.state == ProofState::RuntimeEnforced) return false;
  // A precondition assumed inside a callee is not a proof, but it is also not
  // reported as a failed obligation at the definition; callers must discharge
  // it. Contradictions and unsupported forms still fail.
  if (obligation.state == ProofState::Unproven &&
      obligation.kind == ObligationKind::Require &&
      obligation.trust == TrustClassification::Assumed) {
    return false;
  }
  return true;
}

std::uint64_t fnv1a64(const std::string& text) {
  std::uint64_t hash = 1469598103934665603ULL;
  for (unsigned char c : text) {
    hash ^= static_cast<std::uint64_t>(c);
    hash *= 1099511628211ULL;
  }
  return hash;
}

std::string percent_decode(const std::string& encoded) {
  std::string out;
  out.reserve(encoded.size());
  for (std::size_t i = 0; i < encoded.size(); ++i) {
    if (encoded[i] == '%' && i + 2 < encoded.size()) {
      const int high = hex_value(encoded[i + 1]);
      const int low = hex_value(encoded[i + 2]);
      if (high >= 0 && low >= 0) {
        out.push_back(static_cast<char>((high << 4) | low));
        i += 2;
        continue;
      }
    }
    out.push_back(encoded[i]);
  }
  return out;
}

std::string encode_obligation_record(const Obligation& obligation) {
  std::ostringstream out;
  out << "O"
      << "|" << percent_encode(obligation.function_symbol)
      << "|" << percent_encode(obligation.function_name)
      << "|" << obligation.id
      << "|" << obligation_kind_name(obligation.kind)
      << "|" << proof_state_name(obligation.state)
      << "|" << percent_encode(obligation.failure_category)
      << "|" << percent_encode(obligation.rule)
      << "|" << encode_dependencies(obligation.dependencies)
      << "|" << percent_encode(obligation.location.file)
      << "|" << obligation.location.line
      << "|" << obligation.location.column
      << "|" << obligation.location.offset
      << "|" << obligation.location.length
      << "|" << percent_encode(obligation.source_text)
      << "|" << percent_encode(obligation.type_info)
      << "|" << percent_encode(obligation.control_flow_context)
      << "|" << percent_encode(obligation.inferred)
      << "|" << percent_encode(obligation.explanation)
      << "|" << percent_encode(obligation.guidance)
      << "|" << (obligation.reachable ? "1" : "0")
      << "|" << percent_encode(obligation.contract_id)
      << "|" << percent_encode(obligation.contract_scope)
      << "|" << trust_classification_name(obligation.trust)
      << "|" << obligation.static_bound;
  return out.str();
}

std::string encode_manifest(const std::vector<FunctionVerification>& functions) {
  // Canonical order: sorted by function symbol, then obligation id. This makes
  // the manifest independent of insertion order in intermediate stages.
  std::vector<const Obligation*> obligations;
  for (const FunctionVerification& function : functions) {
    for (const Obligation& obligation : function.obligations) {
      obligations.push_back(&obligation);
    }
  }
  std::stable_sort(obligations.begin(), obligations.end(),
                   [](const Obligation* lhs, const Obligation* rhs) {
                     if (lhs->function_symbol != rhs->function_symbol)
                       return lhs->function_symbol < rhs->function_symbol;
                     return lhs->id < rhs->id;
                   });
  std::string records;
  for (std::size_t i = 0; i < obligations.size(); ++i) {
    if (i > 0) records.push_back(';');
    records += encode_obligation_record(*obligations[i]);
  }
  const std::uint64_t digest = fnv1a64(records);
  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), "%016llx",
                static_cast<unsigned long long>(digest));
  std::string manifest = kManifestVersion;
  manifest += "|";
  manifest += buffer;
  manifest += "|";
  manifest += std::to_string(obligations.size());
  if (!records.empty()) {
    manifest += ";";
    manifest += records;
  }
  return manifest;
}

bool decode_manifest(const std::string& manifest,
                     std::vector<Obligation>& obligations) {
  obligations.clear();
  const std::string prefix = std::string(kManifestVersion) + "|";
  if (manifest.compare(0, prefix.size(), prefix) != 0) return false;
  const std::size_t digest_end = manifest.find('|', prefix.size());
  if (digest_end == std::string::npos) return false;
  const std::string_view digest =
      std::string_view(manifest).substr(prefix.size(), digest_end - prefix.size());
  const std::size_t count_end = manifest.find(';', digest_end + 1);
  const std::string_view count_text = std::string_view(manifest).substr(
      digest_end + 1,
      count_end == std::string::npos ? std::string_view::npos
                                     : count_end - digest_end - 1);
  std::uint64_t count64 = 0;
  if (!parse_canonical_u64(count_text, count64)) return false;
  if (count64 > std::numeric_limits<std::size_t>::max()) return false;
  const std::size_t count = static_cast<std::size_t>(count64);
  const std::string_view records = count_end == std::string::npos
                                       ? std::string_view()
                                       : std::string_view(manifest).substr(count_end + 1);
  char expected_digest[32];
  std::snprintf(expected_digest, sizeof(expected_digest), "%016llx",
                static_cast<unsigned long long>(fnv1a64(std::string(records))));
  if (digest != expected_digest) return false;

  if (records.empty()) {
    // A zero count is encoded without a trailing separator.
    return count == 0 && count_end == std::string::npos;
  }
  if (count_end == std::string::npos) return false;

  std::size_t start = 0;
  std::size_t decoded_count = 0;
  while (start <= records.size()) {
    const std::size_t semicolon = records.find(';', start);
    const std::string_view record =
        records.substr(start, semicolon == std::string_view::npos
                                  ? std::string_view::npos
                                  : semicolon - start);
    const std::vector<std::string> fields = split_fields(std::string(record));
    // O + 24 fields = 25 entries (V2 added contract identity, scope and trust;
    // V3 added the reject obligation kind without changing the field layout;
    // V4 added the RuntimeEnforced state; V5 adds the memory obligation kinds
    // and the static_bound field at the end).
    if (fields.size() != 25 || fields[0] != "O") return false;
    Obligation obligation;
    if (!decode_canonical_field(fields[1], obligation.function_symbol) ||
        !decode_canonical_field(fields[2], obligation.function_name)) {
      return false;
    }
    if (!parse_canonical_u64(fields[3], obligation.id) ||
        !parse_canonical_u64(fields[10], obligation.location.line) ||
        !parse_canonical_u64(fields[11], obligation.location.column) ||
        !parse_canonical_u64(fields[12], obligation.location.offset) ||
        !parse_canonical_u64(fields[13], obligation.location.length)) {
      return false;
    }
    if (!parse_obligation_kind(fields[4], obligation.kind)) return false;
    if (!parse_proof_state(fields[5], obligation.state)) return false;
    if (!decode_canonical_field(fields[6], obligation.failure_category) ||
        !decode_canonical_field(fields[7], obligation.rule)) {
      return false;
    }
    if (!decode_dependencies(fields[8], obligation.dependencies)) return false;
    if (!decode_canonical_field(fields[9], obligation.location.file) ||
        !decode_canonical_field(fields[14], obligation.source_text) ||
        !decode_canonical_field(fields[15], obligation.type_info) ||
        !decode_canonical_field(fields[16], obligation.control_flow_context) ||
        !decode_canonical_field(fields[17], obligation.inferred) ||
        !decode_canonical_field(fields[18], obligation.explanation) ||
        !decode_canonical_field(fields[19], obligation.guidance)) {
      return false;
    }
    if (fields[20] != "0" && fields[20] != "1") return false;
    obligation.reachable = fields[20] == "1";
    if (!decode_canonical_field(fields[21], obligation.contract_id) ||
        !decode_canonical_field(fields[22], obligation.contract_scope)) {
      return false;
    }
    if (!parse_trust_classification(fields[23], obligation.trust)) return false;
    if (!parse_canonical_i64(fields[24], obligation.static_bound)) return false;
    obligations.push_back(std::move(obligation));
    ++decoded_count;
    if (semicolon == std::string_view::npos) break;
    start = semicolon + 1;
  }
  return decoded_count == count;
}

bool compare_manifests(const std::string& expected, const std::string& actual,
                       std::string& difference) {
  difference.clear();
  if (expected == actual) return true;
  if (actual.empty()) {
    difference = "the verification manifest is missing";
    return false;
  }
  std::vector<Obligation> expected_obligations;
  std::vector<Obligation> actual_obligations;
  if (!decode_manifest(expected, expected_obligations)) {
    difference = "the expected verification manifest cannot be decoded";
    return false;
  }
  if (!decode_manifest(actual, actual_obligations)) {
    difference = "the emitted verification manifest is malformed or fails its digest";
    return false;
  }
  if (actual_obligations.size() < expected_obligations.size()) {
    difference = "obligations disappeared: expected " +
                 std::to_string(expected_obligations.size()) + ", found " +
                 std::to_string(actual_obligations.size());
    return false;
  }
  if (actual_obligations.size() > expected_obligations.size()) {
    difference = "unexpected extra obligations: expected " +
                 std::to_string(expected_obligations.size()) + ", found " +
                 std::to_string(actual_obligations.size());
    return false;
  }
  for (std::size_t i = 0; i < expected_obligations.size(); ++i) {
    const std::string expected_record = encode_obligation_record(expected_obligations[i]);
    const std::string actual_record = encode_obligation_record(actual_obligations[i]);
    if (expected_record != actual_record) {
      difference = "obligation " + std::to_string(expected_obligations[i].id) +
                   " in '" + expected_obligations[i].function_symbol +
                   "' changed during compilation";
      return false;
    }
  }
  difference = "verification manifest digest differs";
  return false;
}

}  // namespace nve

}  // namespace nirq
