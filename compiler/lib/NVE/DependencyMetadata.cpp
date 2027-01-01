#include "nirqoba/NVE/DependencyMetadata.h"

#include <algorithm>
#include <cctype>
#include <limits>
#include <queue>
#include <set>
#include <sstream>

#include "nirqoba/NVE/FfiContract.h"
#include "nirqoba/NVE/ProofCrypto.h"

namespace nirq::nve::ffi {

namespace {

constexpr std::size_t kMaxDependencyMetadataBytes = 4u * 1024u * 1024u;
constexpr std::size_t kMaxDependencyMetadataLineBytes = 64u * 1024u;

bool parse_u64_strict(std::string_view text, std::uint64_t& out) {
  if (text.empty()) return false;
  if (text.size() > 1 && text[0] == '0') return false;
  std::uint64_t value = 0;
  for (char c : text) {
    if (c < '0' || c > '9') return false;
    const std::uint64_t digit = static_cast<std::uint64_t>(c - '0');
    if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / 10) {
      return false;
    }
    value = value * 10 + digit;
  }
  out = value;
  return true;
}

bool parse_bool_strict(std::string_view text, bool& out) {
  if (text == "true" || text == "1") {
    out = true;
    return true;
  }
  if (text == "false" || text == "0") {
    out = false;
    return true;
  }
  return false;
}

std::vector<std::string_view> split_fields(std::string_view line, char delim) {
  std::vector<std::string_view> out;
  std::size_t pos = 0;
  while (pos <= line.size()) {
    const std::size_t idx = line.find(delim, pos);
    if (idx == std::string_view::npos) {
      out.push_back(line.substr(pos));
      break;
    }
    out.push_back(line.substr(pos, idx - pos));
    pos = idx + 1;
  }
  return out;
}

std::string serialize_body(const DependencyMetadata& m) {
  std::ostringstream os;
  os << "format_version=" << m.format_version << "\n";
  os << "dependency_id=" << percent_encode_canonical(m.dependency_id) << "\n";
  os << "version=" << percent_encode_canonical(m.version) << "\n";
  os << "content_sha256=" << m.content_sha256 << "\n";
  os << "content_size=" << m.content_size << "\n";
  os << "contract_version=" << percent_encode_canonical(m.contract_version)
     << "\n";
  os << "abi_triple=" << percent_encode_canonical(m.abi_triple) << "\n";
  os << "pointer_size=" << m.pointer_size << "\n";
  os << "calling_convention=" << calling_convention_name(m.calling_convention)
     << "\n";
  os << "requested_trust=" << trust_level_name(m.requested_trust_level) << "\n";

  auto contracts = m.exported_contracts;
  std::sort(contracts.begin(), contracts.end());
  contracts.erase(std::unique(contracts.begin(), contracts.end(),
                              [](const DependencyContractRef& a,
                                 const DependencyContractRef& b) {
                                return a.symbol == b.symbol;
                              }),
                  contracts.end());
  os << "contract_count=" << contracts.size() << "\n";
  for (const auto& ref : contracts) {
    os << "contract=" << percent_encode_canonical(ref.symbol) << ":"
       << percent_encode_canonical(ref.contract_version) << ":"
       << ref.contract_sha256 << "\n";
  }

  auto evidence = m.evidence;
  std::sort(evidence.begin(), evidence.end(),
            [](const DependencyEvidenceRef& a, const DependencyEvidenceRef& b) {
              if (a.kind != b.kind) return static_cast<int>(a.kind) < static_cast<int>(b.kind);
              return a.digest_sha256 < b.digest_sha256;
            });
  os << "evidence_count=" << evidence.size() << "\n";
  for (const auto& ev : evidence) {
    // Non-proof evidence kinds NEVER carry verified_by_kernel=true.
    const bool kernel_ok =
        evidence_kind_can_establish_independent_verification(ev.kind) &&
        ev.verified_by_kernel;
    os << "evidence=" << evidence_kind_name(ev.kind) << ":"
       << ev.digest_sha256 << ":"
       << percent_encode_canonical(ev.verifier_version) << ":"
       << (kernel_ok ? "1" : "0") << "\n";
  }

  auto deps = m.transitive_dependencies;
  std::sort(deps.begin(), deps.end());
  deps.erase(std::unique(deps.begin(), deps.end(),
                         [](const TransitiveDependencyPin& a,
                            const TransitiveDependencyPin& b) {
                           return a.dependency_id == b.dependency_id;
                         }),
             deps.end());
  os << "transitive_count=" << deps.size() << "\n";
  for (const auto& pin : deps) {
    os << "transitive=" << percent_encode_canonical(pin.dependency_id) << ":"
       << percent_encode_canonical(pin.version) << ":" << pin.content_sha256
       << "\n";
  }
  return os.str();
}

}  // namespace

const char* evidence_kind_name(EvidenceKind kind) {
  switch (kind) {
    case EvidenceKind::ProofBundle:
      return "proof_bundle";
    case EvidenceKind::TvBundle:
      return "tv_bundle";
    case EvidenceKind::ContractCheck:
      return "contract_check";
    case EvidenceKind::RuntimeHarness:
      return "runtime_harness";
    case EvidenceKind::Checksum:
      return "checksum";
    case EvidenceKind::Signature:
      return "signature";
    case EvidenceKind::RegistryClaim:
      return "registry_claim";
  }
  return "checksum";
}

bool parse_evidence_kind(std::string_view text, EvidenceKind& out) {
  if (text == "proof_bundle") out = EvidenceKind::ProofBundle;
  else if (text == "tv_bundle") out = EvidenceKind::TvBundle;
  else if (text == "contract_check") out = EvidenceKind::ContractCheck;
  else if (text == "runtime_harness") out = EvidenceKind::RuntimeHarness;
  else if (text == "checksum") out = EvidenceKind::Checksum;
  else if (text == "signature") out = EvidenceKind::Signature;
  else if (text == "registry_claim") out = EvidenceKind::RegistryClaim;
  else return false;
  return true;
}

bool evidence_kind_can_establish_independent_verification(EvidenceKind kind) {
  return kind == EvidenceKind::ProofBundle || kind == EvidenceKind::TvBundle;
}

const char* dependency_status_name(DependencyStatus status) {
  switch (status) {
    case DependencyStatus::Valid:
      return "valid";
    case DependencyStatus::Missing:
      return "missing";
    case DependencyStatus::Malformed:
      return "malformed";
    case DependencyStatus::IntegrityMismatch:
      return "integrity_mismatch";
    case DependencyStatus::StaleVersion:
      return "stale_version";
    case DependencyStatus::AbiMismatch:
      return "abi_mismatch";
    case DependencyStatus::TransitiveChanged:
      return "transitive_changed";
    case DependencyStatus::InsufficientEvidence:
      return "insufficient_evidence";
    case DependencyStatus::EscalationAttempt:
      return "escalation_attempt";
    case DependencyStatus::Prohibited:
      return "prohibited";
  }
  return "missing";
}

std::string DependencyMetadata::body_sha256() const {
  return proof::sha256_hex(serialize_body(*this));
}

bool DependencyMetadata::has_independent_evidence() const {
  for (const auto& ev : evidence) {
    if (evidence_kind_can_establish_independent_verification(ev.kind) &&
        ev.verified_by_kernel && is_lower_hex_sha256(ev.digest_sha256)) {
      return true;
    }
  }
  return false;
}

bool DependencyMetadata::has_contract_evidence() const {
  for (const auto& ev : evidence) {
    if (ev.kind == EvidenceKind::ContractCheck &&
        is_lower_hex_sha256(ev.digest_sha256)) {
      return true;
    }
  }
  return false;
}

bool DependencyMetadata::has_runtime_evidence() const {
  for (const auto& ev : evidence) {
    if (ev.kind == EvidenceKind::RuntimeHarness &&
        is_lower_hex_sha256(ev.digest_sha256)) {
      return true;
    }
  }
  return false;
}

std::string serialize_dependency_metadata(const DependencyMetadata& meta) {
  const std::string body = serialize_body(meta);
  return body + "integrity_sha256=" + proof::sha256_hex(body) + "\n";
}

bool parse_dependency_metadata(std::string_view text, DependencyMetadata& out,
                               std::string& error) {
  out = DependencyMetadata{};
  if (text.empty()) {
    error = "empty dependency metadata";
    return false;
  }
  if (text.size() > kMaxDependencyMetadataBytes) {
    error = "dependency metadata exceeds the size limit";
    return false;
  }
  if (text.find('\0') != std::string_view::npos) {
    error = "dependency metadata contains NUL byte";
    return false;
  }
  if (text.find('\r') != std::string_view::npos) {
    error = "dependency metadata must use LF line endings";
    return false;
  }
  if (text.back() != '\n') {
    error = "dependency metadata must end with LF";
    return false;
  }

  const std::string_view footer_marker = "integrity_sha256=";
  const std::size_t footer_pos = text.rfind(footer_marker);
  if (footer_pos == std::string_view::npos) {
    error = "dependency metadata missing integrity_sha256 footer";
    return false;
  }
  if (footer_pos != 0 && text[footer_pos - 1] != '\n') {
    error = "integrity_sha256 footer must start on its own line";
    return false;
  }
  const std::string_view body = text.substr(0, footer_pos);
  const std::string_view footer_line =
      text.substr(footer_pos, text.size() - footer_pos - 1);
  if (footer_line.find('\n') != std::string_view::npos) {
    error = "integrity_sha256 must be the final line";
    return false;
  }
  const std::string_view expected_digest =
      footer_line.substr(footer_marker.size());
  if (!is_lower_hex_sha256(expected_digest)) {
    error = "integrity_sha256 is not a valid lowercase 64-hex SHA-256 digest";
    return false;
  }
  if (!proof::constant_time_equal(proof::sha256_hex(body), expected_digest)) {
    error = "dependency metadata integrity_sha256 mismatch";
    return false;
  }

  std::size_t expected_contracts = 0;
  std::size_t expected_evidence = 0;
  std::size_t expected_transitive = 0;
  bool has_format = false;
  bool has_id = false;
  bool has_version = false;
  bool has_sha = false;
  bool has_contract_count = false;
  bool has_evidence_count = false;
  bool has_transitive_count = false;
  std::uint32_t seen = 0;
  auto mark = [&](unsigned bit) {
    if ((seen & (1u << bit)) != 0) return false;
    seen |= (1u << bit);
    return true;
  };

  std::size_t pos = 0;
  while (pos < body.size()) {
    const std::size_t nl = body.find('\n', pos);
    if (nl == std::string_view::npos) {
      error = "malformed metadata line ending";
      return false;
    }
    const std::string_view line = body.substr(pos, nl - pos);
    pos = nl + 1;
    if (line.size() > kMaxDependencyMetadataLineBytes) {
      error = "dependency metadata line exceeds the length limit";
      return false;
    }
    const std::size_t eq = line.find('=');
    if (eq == std::string_view::npos) {
      error = "malformed metadata line (expected key=value)";
      return false;
    }
    const std::string_view key = line.substr(0, eq);
    const std::string_view val = line.substr(eq + 1);

    if (key == "format_version") {
      if (!mark(0)) {
        error = "duplicate format_version field";
        return false;
      }
      if (val != kDependencyMetadataFormatVersion) {
        error = "unsupported dependency metadata format_version";
        return false;
      }
      out.format_version = std::string(val);
      has_format = true;
    } else if (key == "dependency_id") {
      if (!mark(1)) {
        error = "duplicate dependency_id field";
        return false;
      }
      if (!percent_decode_canonical(val, out.dependency_id) ||
          out.dependency_id.empty()) {
        error = "invalid canonical dependency_id";
        return false;
      }
      has_id = true;
    } else if (key == "version") {
      if (!mark(2)) {
        error = "duplicate version field";
        return false;
      }
      if (!percent_decode_canonical(val, out.version) || out.version.empty()) {
        error = "invalid canonical version";
        return false;
      }
      has_version = true;
    } else if (key == "content_sha256") {
      if (!mark(3)) {
        error = "duplicate content_sha256 field";
        return false;
      }
      if (!is_lower_hex_sha256(val)) {
        error = "invalid content_sha256";
        return false;
      }
      out.content_sha256 = std::string(val);
      has_sha = true;
    } else if (key == "content_size") {
      if (!mark(4)) {
        error = "duplicate content_size field";
        return false;
      }
      if (!parse_u64_strict(val, out.content_size)) {
        error = "invalid content_size";
        return false;
      }
    } else if (key == "contract_version") {
      if (!mark(5)) {
        error = "duplicate contract_version field";
        return false;
      }
      if (!percent_decode_canonical(val, out.contract_version) ||
          out.contract_version.empty()) {
        error = "invalid canonical contract_version";
        return false;
      }
    } else if (key == "abi_triple") {
      if (!mark(6)) {
        error = "duplicate abi_triple field";
        return false;
      }
      if (!percent_decode_canonical(val, out.abi_triple)) {
        error = "invalid canonical abi_triple";
        return false;
      }
    } else if (key == "pointer_size") {
      if (!mark(7)) {
        error = "duplicate pointer_size field";
        return false;
      }
      std::uint64_t ps = 0;
      if (!parse_u64_strict(val, ps) || (ps != 4 && ps != 8)) {
        error = "invalid pointer_size";
        return false;
      }
      out.pointer_size = static_cast<std::uint32_t>(ps);
    } else if (key == "calling_convention") {
      if (!mark(8)) {
        error = "duplicate calling_convention field";
        return false;
      }
      if (!parse_calling_convention(val, out.calling_convention)) {
        error = "unknown calling_convention";
        return false;
      }
    } else if (key == "requested_trust") {
      if (!mark(9)) {
        error = "duplicate requested_trust field";
        return false;
      }
      if (val == "unspecified") {
        out.requested_trust_level = TrustLevel::Unspecified;
      } else if (!parse_trust_level(val, out.requested_trust_level)) {
        error = "invalid requested_trust";
        return false;
      }
    } else if (key == "contract_count") {
      if (!mark(10)) {
        error = "duplicate contract_count field";
        return false;
      }
      std::uint64_t n = 0;
      if (!parse_u64_strict(val, n)) {
        error = "invalid contract_count";
        return false;
      }
      expected_contracts = static_cast<std::size_t>(n);
      has_contract_count = true;
    } else if (key == "contract") {
      auto parts = split_fields(val, ':');
      if (parts.size() != 3) {
        error = "malformed contract entry";
        return false;
      }
      DependencyContractRef ref;
      if (!percent_decode_canonical(parts[0], ref.symbol) ||
          ref.symbol.empty() ||
          !percent_decode_canonical(parts[1], ref.contract_version) ||
          ref.contract_version.empty() || !is_lower_hex_sha256(parts[2])) {
        error = "invalid contract entry values";
        return false;
      }
      ref.contract_sha256 = std::string(parts[2]);
      if (!out.exported_contracts.empty() &&
          ref.symbol <= out.exported_contracts.back().symbol) {
        error = "exported contracts must be strictly sorted and unique";
        return false;
      }
      out.exported_contracts.push_back(std::move(ref));
    } else if (key == "evidence_count") {
      if (!mark(11)) {
        error = "duplicate evidence_count field";
        return false;
      }
      std::uint64_t n = 0;
      if (!parse_u64_strict(val, n)) {
        error = "invalid evidence_count";
        return false;
      }
      expected_evidence = static_cast<std::size_t>(n);
      has_evidence_count = true;
    } else if (key == "evidence") {
      auto parts = split_fields(val, ':');
      if (parts.size() != 4) {
        error = "malformed evidence entry";
        return false;
      }
      DependencyEvidenceRef ev;
      if (!parse_evidence_kind(parts[0], ev.kind) ||
          !is_lower_hex_sha256(parts[1]) ||
          !percent_decode_canonical(parts[2], ev.verifier_version) ||
          !parse_bool_strict(parts[3], ev.verified_by_kernel)) {
        error = "invalid evidence entry values";
        return false;
      }
      ev.digest_sha256 = std::string(parts[1]);
      // Reject forged kernel verification on non-proof evidence kinds.
      if (ev.verified_by_kernel &&
          !evidence_kind_can_establish_independent_verification(ev.kind)) {
        error = "non-proof evidence kind cannot claim verified_by_kernel=1";
        return false;
      }
      out.evidence.push_back(std::move(ev));
    } else if (key == "transitive_count") {
      if (!mark(12)) {
        error = "duplicate transitive_count field";
        return false;
      }
      std::uint64_t n = 0;
      if (!parse_u64_strict(val, n)) {
        error = "invalid transitive_count";
        return false;
      }
      expected_transitive = static_cast<std::size_t>(n);
      has_transitive_count = true;
    } else if (key == "transitive") {
      auto parts = split_fields(val, ':');
      if (parts.size() != 3) {
        error = "malformed transitive entry";
        return false;
      }
      TransitiveDependencyPin pin;
      if (!percent_decode_canonical(parts[0], pin.dependency_id) ||
          pin.dependency_id.empty() ||
          !percent_decode_canonical(parts[1], pin.version) ||
          pin.version.empty() || !is_lower_hex_sha256(parts[2])) {
        error = "invalid transitive entry values";
        return false;
      }
      pin.content_sha256 = std::string(parts[2]);
      if (!out.transitive_dependencies.empty() &&
          pin.dependency_id <=
              out.transitive_dependencies.back().dependency_id) {
        error = "transitive dependencies must be strictly sorted and unique";
        return false;
      }
      out.transitive_dependencies.push_back(std::move(pin));
    } else {
      error = "unknown dependency metadata key '" + std::string(key) + "'";
      return false;
    }
  }

  if (!has_format || !has_id || !has_version || !has_sha ||
      !has_contract_count || !has_evidence_count || !has_transitive_count) {
    error = "dependency metadata missing required header fields";
    return false;
  }
  if (out.exported_contracts.size() != expected_contracts ||
      out.evidence.size() != expected_evidence ||
      out.transitive_dependencies.size() != expected_transitive) {
    error = "dependency metadata entry count mismatch";
    return false;
  }
  out.integrity_sha256 = std::string(expected_digest);
  return true;
}

DependencyValidationResult verify_dependency_metadata(
    const DependencyMetadata& meta, const AbiTargetSpec& target,
    const std::string& expected_id, const std::string& expected_version,
    const std::string& expected_content_sha256,
    std::uint64_t expected_content_size, const TrustPolicy& policy) {
  DependencyValidationResult res;

  if (meta.format_version != kDependencyMetadataFormatVersion) {
    res.status = DependencyStatus::Malformed;
    res.reasons.push_back("unsupported metadata format_version");
    return res;
  }
  if (meta.dependency_id != expected_id) {
    res.status = DependencyStatus::IntegrityMismatch;
    res.reasons.push_back("metadata dependency_id '" + meta.dependency_id +
                          "' does not match expected '" + expected_id + "'");
    return res;
  }
  if (meta.version != expected_version) {
    res.status = DependencyStatus::StaleVersion;
    res.reasons.push_back("metadata version '" + meta.version +
                          "' is stale for expected '" + expected_version + "'");
    return res;
  }
  if (!expected_content_sha256.empty() &&
      !proof::constant_time_equal(meta.content_sha256,
                                  expected_content_sha256)) {
    res.status = DependencyStatus::IntegrityMismatch;
    res.reasons.push_back("dependency content SHA-256 mismatch");
    return res;
  }
  if (expected_content_size != 0 &&
      meta.content_size != expected_content_size) {
    res.status = DependencyStatus::IntegrityMismatch;
    res.reasons.push_back("dependency content size mismatch");
    return res;
  }
  if (!meta.abi_triple.empty() && meta.abi_triple != target.triple) {
    res.status = DependencyStatus::AbiMismatch;
    res.reasons.push_back("metadata ABI triple '" + meta.abi_triple +
                          "' does not match target '" + target.triple + "'");
    return res;
  }
  if (meta.pointer_size != 0 && meta.pointer_size != target.pointer_size) {
    res.status = DependencyStatus::AbiMismatch;
    res.reasons.push_back("metadata pointer size does not match target");
    return res;
  }
  if (!calling_convention_compatible(meta.calling_convention, target)) {
    res.status = DependencyStatus::AbiMismatch;
    res.reasons.push_back(
        "metadata calling convention is incompatible with target");
    return res;
  }

  // Determine what evidence actually supports.
  TrustLevel supported = TrustLevel::ExplicitlyTrusted;
  if (meta.has_independent_evidence()) {
    supported = TrustLevel::IndependentlyVerified;
  } else if (meta.has_contract_evidence()) {
    supported = TrustLevel::ContractVerified;
  } else if (meta.has_runtime_evidence()) {
    supported = TrustLevel::RuntimeEnforced;
  }

  const TrustLevel policy_level = policy.resolve_dependency(expected_id);
  const TrustLevel effective_request =
      policy_level != TrustLevel::Unspecified ? policy_level
                                              : meta.requested_trust_level;

  if (effective_request == TrustLevel::Prohibited) {
    res.status = DependencyStatus::Prohibited;
    res.effective_trust_level = TrustLevel::Prohibited;
    res.reasons.push_back("dependency '" + expected_id +
                          "' is prohibited by trust policy");
    return res;
  }

  if (effective_request == TrustLevel::IndependentlyVerified &&
      !meta.has_independent_evidence()) {
    res.status = DependencyStatus::EscalationAttempt;
    res.effective_trust_level = supported;
    res.reasons.push_back(
        "dependency '" + expected_id +
        "' claims independently_verified without kernel-verified proof/TV "
        "evidence (checksum, signature, or registry claim is not proof)");
    return res;
  }
  if (effective_request == TrustLevel::ContractVerified &&
      !meta.has_contract_evidence() && !meta.has_independent_evidence()) {
    res.status = DependencyStatus::InsufficientEvidence;
    res.effective_trust_level = supported;
    res.reasons.push_back(
        "dependency '" + expected_id +
        "' requires contract_verified but lacks contract_check evidence");
    return res;
  }
  if (effective_request == TrustLevel::RuntimeEnforced &&
      !meta.has_runtime_evidence() && !meta.has_contract_evidence() &&
      !meta.has_independent_evidence()) {
    res.status = DependencyStatus::InsufficientEvidence;
    res.effective_trust_level = supported;
    res.reasons.push_back(
        "dependency '" + expected_id +
        "' requires runtime_enforced but lacks runtime_harness evidence");
    return res;
  }

  // Never silently promote above what the project requested or evidence backs.
  TrustLevel final_level = effective_request == TrustLevel::Unspecified
                               ? TrustLevel::ExplicitlyTrusted
                               : effective_request;
  if (trust_level_rank(final_level) > trust_level_rank(supported)) {
    final_level = supported;
  }

  if (policy.mode == TrustPolicyMode::Strict &&
      trust_level_rank(final_level) < trust_level_rank(policy.min_level)) {
    res.status = DependencyStatus::InsufficientEvidence;
    res.effective_trust_level = final_level;
    res.reasons.push_back(
        "dependency '" + expected_id + "' effective trust '" +
        std::string(trust_level_name(final_level)) +
        "' is below strict policy minimum '" +
        std::string(trust_level_name(policy.min_level)) + "'");
    return res;
  }

  res.valid = true;
  res.status = DependencyStatus::Valid;
  res.effective_trust_level = final_level;
  return res;
}

std::vector<std::string> compute_invalidation_set(
    const std::map<std::string, DependencyMetadata>& previous,
    const std::map<std::string, DependencyMetadata>& current) {
  std::set<std::string> invalidated;
  std::queue<std::string> worklist;

  auto mark = [&](const std::string& id) {
    if (invalidated.insert(id).second) {
      worklist.push(id);
    }
  };

  for (const auto& [id, prev_meta] : previous) {
    auto it = current.find(id);
    if (it == current.end()) {
      mark(id);
      continue;
    }
    if (prev_meta.body_sha256() != it->second.body_sha256()) {
      mark(id);
    }
  }
  for (const auto& [id, curr_meta] : current) {
    if (previous.find(id) == previous.end()) {
      mark(id);
      continue;
    }
    for (const auto& pin : curr_meta.transitive_dependencies) {
      auto prev_dep = current.find(pin.dependency_id);
      if (prev_dep != current.end() &&
          (prev_dep->second.version != pin.version ||
           prev_dep->second.content_sha256 != pin.content_sha256)) {
        mark(id);
      }
    }
  }

  // Build reverse dependency graph across both previous and current graphs.
  std::map<std::string, std::set<std::string>> dependents;
  auto add_edges = [&](const std::map<std::string, DependencyMetadata>& g) {
    for (const auto& [id, meta] : g) {
      for (const auto& pin : meta.transitive_dependencies) {
        dependents[pin.dependency_id].insert(id);
      }
    }
  };
  add_edges(previous);
  add_edges(current);

  while (!worklist.empty()) {
    const std::string id = worklist.front();
    worklist.pop();
    auto it = dependents.find(id);
    if (it == dependents.end()) continue;
    for (const auto& parent : it->second) {
      mark(parent);
    }
  }

  return std::vector<std::string>(invalidated.begin(), invalidated.end());
}

}  // namespace nirq::nve::ffi
