#include "nirqoba/NVE/FfiContract.h"

#include <algorithm>
#include <cctype>
#include <limits>
#include <sstream>

#include "nirqoba/NVE/ProofCrypto.h"

namespace nirq::nve::ffi {

namespace {

constexpr std::size_t kMaxFfiContractBytes = 4u * 1024u * 1024u;
constexpr std::size_t kMaxFfiContractLineBytes = 64u * 1024u;

bool is_power_of_two(std::uint32_t v) {
  return v != 0 && (v & (v - 1)) == 0;
}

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

bool parse_i64_strict(std::string_view text, std::int64_t& out) {
  if (text.empty()) return false;
  bool neg = false;
  if (text[0] == '-') {
    neg = true;
    text.remove_prefix(1);
  }
  if (text.empty()) return false;
  if (neg && text == "0") return false;
  std::uint64_t mag = 0;
  if (!parse_u64_strict(text, mag)) return false;
  if (!neg) {
    if (mag > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max())) {
      return false;
    }
    out = static_cast<std::int64_t>(mag);
  } else {
    constexpr std::uint64_t kMaxNeg =
        static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()) + 1u;
    if (mag > kMaxNeg) return false;
    out = mag == kMaxNeg ? std::numeric_limits<std::int64_t>::min()
                         : -static_cast<std::int64_t>(mag);
  }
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

std::string serialize_contract_body(const FfiContract& c) {
  std::ostringstream os;
  os << "format_version=" << c.format_version << "\n";
  os << "contract_version=" << percent_encode_canonical(c.contract_version)
     << "\n";
  os << "symbol=" << percent_encode_canonical(c.symbol) << "\n";
  os << "dependency=" << percent_encode_canonical(c.dependency_name) << "\n";
  os << "abi=" << percent_encode_canonical(c.abi) << "\n";
  os << "calling_convention=" << calling_convention_name(c.calling_convention)
     << "\n";
  os << "platform=" << percent_encode_canonical(c.platform_constraint) << "\n";
  os << "variadic=" << (c.variadic ? "1" : "0") << "\n";
  os << "fixed_param_count=" << c.fixed_param_count << "\n";
  os << "effects=" << format_effect_mask(c.effects) << "\n";

  std::vector<std::string> caps = c.capabilities_required;
  std::sort(caps.begin(), caps.end());
  caps.erase(std::unique(caps.begin(), caps.end()), caps.end());
  os << "capability_count=" << caps.size() << "\n";
  for (const auto& cap : caps) {
    os << "capability=" << percent_encode_canonical(cap) << "\n";
  }

  os << "declared_trust=" << trust_level_name(c.declared_trust_level) << "\n";
  os << "evidence_sha256=" << c.evidence_sha256 << "\n";

  os << "return=" << percent_encode_canonical(c.return_contract.type_desc)
     << ":" << c.return_contract.size_bytes << ":"
     << c.return_contract.align_bytes << ":"
     << ownership_mode_name(c.return_contract.ownership) << ":"
     << pointer_validity_name(c.return_contract.pointer_validity) << ":"
     << release_rule_name(c.return_contract.release_rule) << ":"
     << (c.return_contract.is_pointer ? "1" : "0") << ":"
     << (c.return_contract.tainted_return ? "1" : "0") << ":"
     << (c.return_contract.secret_return ? "1" : "0") << ":"
     << c.return_contract.lifetime_arg_index << "\n";

  os << "param_count=" << c.params.size() << "\n";
  for (const auto& p : c.params) {
    os << "param=" << p.index << ":" << percent_encode_canonical(p.name) << ":"
       << percent_encode_canonical(p.type_desc) << ":" << p.size_bytes << ":"
       << p.align_bytes << ":" << ownership_mode_name(p.ownership) << ":"
       << pointer_validity_name(p.pointer_validity) << ":"
       << alias_rule_name(p.alias_rule) << ":"
       << lifetime_rule_name(p.lifetime_rule) << ":"
       << release_rule_name(p.release_rule) << ":"
       << (p.is_pointer ? "1" : "0") << ":" << (p.is_mutable ? "1" : "0") << ":"
       << (p.is_out_param ? "1" : "0") << ":"
       << (p.retains_pointer ? "1" : "0") << ":"
       << (p.accepts_secret ? "1" : "0") << ":"
       << (p.requires_trusted ? "1" : "0") << ":" << p.lifetime_arg_index
       << "\n";
  }

  os << "callback_count=" << c.callbacks.size() << "\n";
  for (const auto& cb : c.callbacks) {
    os << "callback=" << cb.param_index << ":"
       << calling_convention_name(cb.calling_convention) << ":"
       << format_effect_mask(cb.effects) << ":"
       << (cb.retains_callback ? "1" : "0") << ":"
       << (cb.may_reenter ? "1" : "0") << ":"
       << (cb.conservative_provenance ? "1" : "0") << "\n";
  }
  return os.str();
}

}  // namespace

const char* contract_issue_kind_name(ContractIssueKind kind) {
  switch (kind) {
    case ContractIssueKind::MissingContract:
      return "missing_contract";
    case ContractIssueKind::MalformedContract:
      return "malformed_contract";
    case ContractIssueKind::VersionMismatch:
      return "version_mismatch";
    case ContractIssueKind::CallingConventionMismatch:
      return "calling_convention_mismatch";
    case ContractIssueKind::PlatformMismatch:
      return "platform_mismatch";
    case ContractIssueKind::ParamCountMismatch:
      return "param_count_mismatch";
    case ContractIssueKind::VariadicMismatch:
      return "variadic_mismatch";
    case ContractIssueKind::LayoutSizeMismatch:
      return "layout_size_mismatch";
    case ContractIssueKind::AlignmentMismatch:
      return "alignment_mismatch";
    case ContractIssueKind::PointerValidityConflict:
      return "pointer_validity_conflict";
    case ContractIssueKind::OwnershipTransferConflict:
      return "ownership_transfer_conflict";
    case ContractIssueKind::DoubleReleaseRisk:
      return "double_release_risk";
    case ContractIssueKind::AliasingConflict:
      return "aliasing_conflict";
    case ContractIssueKind::LifetimeHazard:
      return "lifetime_hazard";
    case ContractIssueKind::MutabilityConflict:
      return "mutability_conflict";
    case ContractIssueKind::RetainedPointerHazard:
      return "retained_pointer_hazard";
    case ContractIssueKind::CallbackHazard:
      return "callback_hazard";
  }
  return "unknown";
}

void ContractValidationResult::add_issue(ContractIssueKind kind,
                                         std::int64_t param_index,
                                         std::string message,
                                         std::string remediation) {
  ok = false;
  issues.push_back(ContractIssue{kind, param_index, std::move(message),
                                 std::move(remediation)});
}

bool FfiContract::is_complete() const {
  if (symbol.empty() || format_version != kFfiContractFormatVersion) {
    return false;
  }
  if (contract_version.empty()) return false;
  for (const auto& p : params) {
    if (p.size_bytes == 0 || p.align_bytes == 0) return false;
    if (p.is_pointer) {
      if (p.ownership == OwnershipMode::Unknown ||
          p.pointer_validity == PointerValidity::Unknown ||
          p.alias_rule == AliasRule::Unknown ||
          p.lifetime_rule == LifetimeRule::Unknown ||
          p.release_rule == ReleaseRule::Unknown) {
        return false;
      }
    }
  }
  if (return_contract.is_pointer) {
    if (return_contract.ownership == OwnershipMode::Unknown ||
        return_contract.pointer_validity == PointerValidity::Unknown ||
        return_contract.release_rule == ReleaseRule::Unknown) {
      return false;
    }
  }
  return true;
}

std::string FfiContract::content_sha256() const {
  return proof::sha256_hex(serialize_contract_body(*this));
}

bool parse_calling_convention(std::string_view text, CallingConvention& out) {
  if (text == "C" || text == "c" || text == "default" || text == "ccc") {
    out = CallingConvention::Default;
    return true;
  }
  if (text == "__cdecl" || text == "cdecl") {
    out = CallingConvention::Cdecl;
    return true;
  }
  if (text == "__stdcall" || text == "stdcall") {
    out = CallingConvention::StdCall;
    return true;
  }
  if (text == "__fastcall" || text == "fastcall") {
    out = CallingConvention::FastCall;
    return true;
  }
  if (text == "__win64" || text == "win64") {
    out = CallingConvention::Win64;
    return true;
  }
  if (text == "__sysv64" || text == "sysv64") {
    out = CallingConvention::SysV64;
    return true;
  }
  if (text == "__vectorcall" || text == "vectorcall") {
    out = CallingConvention::VectorCall;
    return true;
  }
  return false;
}

std::string serialize_ffi_contract(const FfiContract& contract) {
  const std::string body = serialize_contract_body(contract);
  const std::string digest = proof::sha256_hex(body);
  return body + "integrity_sha256=" + digest + "\n";
}

bool parse_ffi_contract(std::string_view text, FfiContract& out,
                        std::string& error) {
  out = FfiContract{};
  if (text.empty()) {
    error = "empty FFI contract";
    return false;
  }
  if (text.size() > kMaxFfiContractBytes) {
    error = "FFI contract exceeds the size limit";
    return false;
  }
  if (text.find('\0') != std::string_view::npos) {
    error = "FFI contract contains NUL byte";
    return false;
  }
  if (text.find('\r') != std::string_view::npos) {
    error = "FFI contract must use LF line endings";
    return false;
  }
  if (text.back() != '\n') {
    error = "FFI contract must end with LF";
    return false;
  }

  const std::string_view footer_marker = "integrity_sha256=";
  const std::size_t footer_pos = text.rfind(footer_marker);
  if (footer_pos == std::string_view::npos) {
    error = "FFI contract missing integrity_sha256 footer";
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
  const std::string actual_digest = proof::sha256_hex(body);
  if (!proof::constant_time_equal(actual_digest, expected_digest)) {
    error = "FFI contract integrity_sha256 mismatch";
    return false;
  }

  std::size_t expected_caps = 0;
  std::size_t expected_params = 0;
  std::size_t expected_callbacks = 0;
  bool has_format = false;
  bool has_symbol = false;
  bool has_cap_count = false;
  bool has_param_count = false;
  bool has_cb_count = false;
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
      error = "malformed contract line ending";
      return false;
    }
    const std::string_view line = body.substr(pos, nl - pos);
    pos = nl + 1;
    if (line.size() > kMaxFfiContractLineBytes) {
      error = "FFI contract line exceeds the length limit";
      return false;
    }
    const std::size_t eq = line.find('=');
    if (eq == std::string_view::npos) {
      error = "malformed contract line (expected key=value)";
      return false;
    }
    const std::string_view key = line.substr(0, eq);
    const std::string_view val = line.substr(eq + 1);

    if (key == "format_version") {
      if (!mark(0)) {
        error = "duplicate format_version field";
        return false;
      }
      if (val != kFfiContractFormatVersion) {
        error = "unsupported FFI contract format_version";
        return false;
      }
      out.format_version = std::string(val);
      has_format = true;
    } else if (key == "contract_version") {
      if (!mark(1)) {
        error = "duplicate contract_version field";
        return false;
      }
      if (!percent_decode_canonical(val, out.contract_version) ||
          out.contract_version.empty()) {
        error = "invalid canonical contract_version";
        return false;
      }
    } else if (key == "symbol") {
      if (!mark(2)) {
        error = "duplicate symbol field";
        return false;
      }
      if (!percent_decode_canonical(val, out.symbol) || out.symbol.empty()) {
        error = "invalid canonical symbol";
        return false;
      }
      has_symbol = true;
    } else if (key == "dependency") {
      if (!mark(3)) {
        error = "duplicate dependency field";
        return false;
      }
      if (!percent_decode_canonical(val, out.dependency_name)) {
        error = "invalid canonical dependency";
        return false;
      }
    } else if (key == "abi") {
      if (!mark(4)) {
        error = "duplicate abi field";
        return false;
      }
      if (!percent_decode_canonical(val, out.abi)) {
        error = "invalid canonical abi";
        return false;
      }
    } else if (key == "calling_convention") {
      if (!mark(5)) {
        error = "duplicate calling_convention field";
        return false;
      }
      if (!parse_calling_convention(val, out.calling_convention)) {
        error = "unknown calling_convention";
        return false;
      }
    } else if (key == "platform") {
      if (!mark(6)) {
        error = "duplicate platform field";
        return false;
      }
      if (!percent_decode_canonical(val, out.platform_constraint)) {
        error = "invalid canonical platform";
        return false;
      }
    } else if (key == "variadic") {
      if (!mark(7)) {
        error = "duplicate variadic field";
        return false;
      }
      if (!parse_bool_strict(val, out.variadic)) {
        error = "invalid variadic flag";
        return false;
      }
    } else if (key == "fixed_param_count") {
      if (!mark(8)) {
        error = "duplicate fixed_param_count field";
        return false;
      }
      std::uint64_t n = 0;
      if (!parse_u64_strict(val, n)) {
        error = "invalid fixed_param_count";
        return false;
      }
      out.fixed_param_count = static_cast<std::size_t>(n);
    } else if (key == "effects") {
      if (!mark(9)) {
        error = "duplicate effects field";
        return false;
      }
      if (!parse_effect_list(val, out.effects)) {
        error = "invalid effects list";
        return false;
      }
    } else if (key == "capability_count") {
      if (!mark(10)) {
        error = "duplicate capability_count field";
        return false;
      }
      std::uint64_t n = 0;
      if (!parse_u64_strict(val, n)) {
        error = "invalid capability_count";
        return false;
      }
      expected_caps = static_cast<std::size_t>(n);
      has_cap_count = true;
    } else if (key == "capability") {
      std::string cap;
      if (!percent_decode_canonical(val, cap) || cap.empty()) {
        error = "invalid canonical capability";
        return false;
      }
      if (!out.capabilities_required.empty() &&
          cap <= out.capabilities_required.back()) {
        error = "capabilities must be strictly sorted and unique";
        return false;
      }
      out.capabilities_required.push_back(std::move(cap));
    } else if (key == "declared_trust") {
      if (!mark(11)) {
        error = "duplicate declared_trust field";
        return false;
      }
      if (val == "unspecified") {
        out.declared_trust_level = TrustLevel::Unspecified;
      } else if (!parse_trust_level(val, out.declared_trust_level)) {
        error = "invalid declared_trust";
        return false;
      }
    } else if (key == "evidence_sha256") {
      if (!mark(12)) {
        error = "duplicate evidence_sha256 field";
        return false;
      }
      if (!val.empty() && !is_lower_hex_sha256(val)) {
        error = "invalid evidence_sha256";
        return false;
      }
      out.evidence_sha256 = std::string(val);
    } else if (key == "return") {
      if (!mark(13)) {
        error = "duplicate return field";
        return false;
      }
      auto parts = split_fields(val, ':');
      if (parts.size() != 10) {
        error = "malformed return field";
        return false;
      }
      std::uint64_t align64 = 0;
      if (!percent_decode_canonical(parts[0], out.return_contract.type_desc) ||
          !parse_u64_strict(parts[1], out.return_contract.size_bytes) ||
          !parse_u64_strict(parts[2], align64) ||
          !parse_ownership_mode(parts[3], out.return_contract.ownership) ||
          !parse_pointer_validity(parts[4],
                                  out.return_contract.pointer_validity) ||
          !parse_release_rule(parts[5], out.return_contract.release_rule) ||
          !parse_bool_strict(parts[6], out.return_contract.is_pointer) ||
          !parse_bool_strict(parts[7], out.return_contract.tainted_return) ||
          !parse_bool_strict(parts[8], out.return_contract.secret_return) ||
          !parse_i64_strict(parts[9], out.return_contract.lifetime_arg_index)) {
        error = "invalid return contract value";
        return false;
      }
      if (align64 > std::numeric_limits<std::uint32_t>::max()) {
        error = "return contract alignment is out of range";
        return false;
      }
      out.return_contract.align_bytes = static_cast<std::uint32_t>(align64);
    } else if (key == "param_count") {
      if (!mark(14)) {
        error = "duplicate param_count field";
        return false;
      }
      std::uint64_t n = 0;
      if (!parse_u64_strict(val, n)) {
        error = "invalid param_count";
        return false;
      }
      expected_params = static_cast<std::size_t>(n);
      has_param_count = true;
    } else if (key == "param") {
      auto parts = split_fields(val, ':');
      if (parts.size() != 17) {
        error = "malformed param field";
        return false;
      }
      FfiParamContract p;
      std::uint64_t idx64 = 0;
      std::uint64_t align64 = 0;
      if (!parse_u64_strict(parts[0], idx64) ||
          !percent_decode_canonical(parts[1], p.name) ||
          !percent_decode_canonical(parts[2], p.type_desc) ||
          !parse_u64_strict(parts[3], p.size_bytes) ||
          !parse_u64_strict(parts[4], align64) ||
          !parse_ownership_mode(parts[5], p.ownership) ||
          !parse_pointer_validity(parts[6], p.pointer_validity) ||
          !parse_alias_rule(parts[7], p.alias_rule) ||
          !parse_lifetime_rule(parts[8], p.lifetime_rule) ||
          !parse_release_rule(parts[9], p.release_rule) ||
          !parse_bool_strict(parts[10], p.is_pointer) ||
          !parse_bool_strict(parts[11], p.is_mutable) ||
          !parse_bool_strict(parts[12], p.is_out_param) ||
          !parse_bool_strict(parts[13], p.retains_pointer) ||
          !parse_bool_strict(parts[14], p.accepts_secret) ||
          !parse_bool_strict(parts[15], p.requires_trusted) ||
          !parse_i64_strict(parts[16], p.lifetime_arg_index)) {
        error = "invalid param contract value";
        return false;
      }
      if (align64 > std::numeric_limits<std::uint32_t>::max()) {
        error = "param contract alignment is out of range";
        return false;
      }
      p.index = static_cast<std::size_t>(idx64);
      p.align_bytes = static_cast<std::uint32_t>(align64);
      out.params.push_back(std::move(p));
    } else if (key == "callback_count") {
      if (!mark(15)) {
        error = "duplicate callback_count field";
        return false;
      }
      std::uint64_t n = 0;
      if (!parse_u64_strict(val, n)) {
        error = "invalid callback_count";
        return false;
      }
      expected_callbacks = static_cast<std::size_t>(n);
      has_cb_count = true;
    } else if (key == "callback") {
      auto parts = split_fields(val, ':');
      if (parts.size() != 6) {
        error = "malformed callback field";
        return false;
      }
      FfiCallbackContract cb;
      std::uint64_t idx64 = 0;
      if (!parse_u64_strict(parts[0], idx64) ||
          !parse_calling_convention(parts[1], cb.calling_convention) ||
          !parse_effect_list(parts[2], cb.effects) ||
          !parse_bool_strict(parts[3], cb.retains_callback) ||
          !parse_bool_strict(parts[4], cb.may_reenter) ||
          !parse_bool_strict(parts[5], cb.conservative_provenance)) {
        error = "invalid callback contract value";
        return false;
      }
      cb.param_index = static_cast<std::size_t>(idx64);
      out.callbacks.push_back(std::move(cb));
    } else {
      error = "unknown FFI contract key '" + std::string(key) + "'";
      return false;
    }
  }

  if (!has_format || !has_symbol || !has_cap_count || !has_param_count ||
      !has_cb_count) {
    error = "FFI contract missing required header fields";
    return false;
  }
  if (out.capabilities_required.size() != expected_caps ||
      out.params.size() != expected_params ||
      out.callbacks.size() != expected_callbacks) {
    error = "FFI contract entry count mismatch";
    return false;
  }
  out.integrity_sha256 = std::string(expected_digest);
  return true;
}

ContractValidationResult validate_abi_compatibility(
    const FfiContract& contract, const AbiTargetSpec& target,
    std::size_t actual_param_count, bool actual_variadic,
    CallingConvention actual_cc) {
  ContractValidationResult result;

  if (contract.format_version != kFfiContractFormatVersion) {
    result.add_issue(
        ContractIssueKind::VersionMismatch, -1,
        "contract format_version '" + contract.format_version +
            "' does not match '" + std::string(kFfiContractFormatVersion) + "'",
        "regenerate contract using NVE-FFI-CONTRACT-V1");
  }

  if (!contract.platform_constraint.empty()) {
    const std::string& p = contract.platform_constraint;
    const bool matches =
        (p == target.os) || (p == target.arch) || (p == target.triple);
    if (!matches) {
      result.add_issue(
          ContractIssueKind::PlatformMismatch, -1,
          "contract for '" + contract.symbol + "' requires platform '" + p +
              "' which does not match target '" + target.triple + "'",
          "guard declaration with @cfg(...) or supply a target-specific contract");
    }
  }

  if (!calling_convention_compatible(contract.calling_convention, target)) {
    result.add_issue(
        ContractIssueKind::CallingConventionMismatch, -1,
        "calling convention '" +
            std::string(calling_convention_name(contract.calling_convention)) +
            "' is incompatible with target '" + target.triple + "'",
        "use a calling convention supported on the target ABI");
  }

  if (actual_cc != CallingConvention::Default &&
      contract.calling_convention != CallingConvention::Default &&
      actual_cc != contract.calling_convention) {
    result.add_issue(
        ContractIssueKind::CallingConventionMismatch, -1,
        "extern declaration calling convention '" +
            std::string(calling_convention_name(actual_cc)) +
            "' disagrees with contract calling convention '" +
            std::string(calling_convention_name(contract.calling_convention)) +
            "'",
        "align the extern calling convention with the declared contract");
  }

  if (contract.variadic != actual_variadic) {
    result.add_issue(
        ContractIssueKind::VariadicMismatch, -1,
        "extern variadic flag disagrees with contract for '" + contract.symbol +
            "'",
        "ensure variadic signature matches the external contract");
  }

  if (!contract.variadic) {
    if (contract.params.size() != actual_param_count) {
      result.add_issue(
          ContractIssueKind::ParamCountMismatch, -1,
          "contract declares " + std::to_string(contract.params.size()) +
              " parameters but declaration/call has " +
              std::to_string(actual_param_count),
          "update contract parameter list to match the exact ABI signature");
    }
  } else {
    if (actual_param_count < contract.fixed_param_count) {
      result.add_issue(
          ContractIssueKind::ParamCountMismatch, -1,
          "variadic call supplies " + std::to_string(actual_param_count) +
              " arguments but contract requires at least " +
              std::to_string(contract.fixed_param_count) + " fixed arguments",
          "supply all required fixed arguments");
    }
  }

  for (const auto& p : contract.params) {
    if (p.align_bytes != 0 && !is_power_of_two(p.align_bytes)) {
      result.add_issue(
          ContractIssueKind::AlignmentMismatch,
          static_cast<std::int64_t>(p.index),
          "parameter '" + p.name + "' alignment " +
              std::to_string(p.align_bytes) + " is not a power of two",
          "specify a power-of-two ABI alignment");
    }
    if (p.is_pointer && p.size_bytes != 0 &&
        p.size_bytes != target.pointer_size) {
      result.add_issue(
          ContractIssueKind::LayoutSizeMismatch,
          static_cast<std::int64_t>(p.index),
          "pointer parameter '" + p.name + "' has size " +
              std::to_string(p.size_bytes) + " bytes, expected " +
              std::to_string(target.pointer_size) + " for target '" +
              target.triple + "'",
          "update pointer layout size for the target architecture");
    }
    if (p.is_pointer && p.align_bytes != 0 &&
        p.align_bytes != target.pointer_align) {
      result.add_issue(
          ContractIssueKind::AlignmentMismatch,
          static_cast<std::int64_t>(p.index),
          "pointer parameter '" + p.name + "' has alignment " +
              std::to_string(p.align_bytes) + " bytes, expected " +
              std::to_string(target.pointer_align) + " for target '" +
              target.triple + "'",
          "update pointer alignment for the target architecture");
    }
    if (p.size_bytes != 0 && p.align_bytes != 0 &&
        (p.size_bytes % p.align_bytes) != 0) {
      result.add_issue(
          ContractIssueKind::LayoutSizeMismatch,
          static_cast<std::int64_t>(p.index),
          "parameter '" + p.name + "' size " + std::to_string(p.size_bytes) +
              " is not a multiple of alignment " +
              std::to_string(p.align_bytes),
          "adjust struct/parameter layout padding to satisfy alignment");
    }
  }

  const auto& r = contract.return_contract;
  if (r.align_bytes != 0 && !is_power_of_two(r.align_bytes)) {
    result.add_issue(
        ContractIssueKind::AlignmentMismatch, -1,
        "return value alignment " + std::to_string(r.align_bytes) +
            " is not a power of two",
        "specify a power-of-two return alignment");
  }
  if (r.is_pointer && r.size_bytes != 0 &&
      r.size_bytes != target.pointer_size) {
    result.add_issue(
        ContractIssueKind::LayoutSizeMismatch, -1,
        "pointer return value size " + std::to_string(r.size_bytes) +
            " bytes does not match target pointer size " +
            std::to_string(target.pointer_size),
        "update return pointer size for the target architecture");
  }

  return result;
}

ContractValidationResult validate_ownership_contract(
    const FfiContract& contract) {
  ContractValidationResult result;

  for (const auto& p : contract.params) {
    if (!p.is_pointer) continue;
    const auto idx = static_cast<std::int64_t>(p.index);

    if (p.ownership == OwnershipMode::Release &&
        p.release_rule == ReleaseRule::CallerReleases) {
      result.add_issue(
          ContractIssueKind::DoubleReleaseRisk, idx,
          "parameter '" + p.name +
              "' transfers ownership to release while keeping caller_releases",
          "set release_rule to callee_releases or change ownership to borrow");
    }

    if (p.ownership == OwnershipMode::TransferIn &&
        p.release_rule == ReleaseRule::CallerReleases) {
      result.add_issue(
          ContractIssueKind::DoubleReleaseRisk, idx,
          "parameter '" + p.name +
              "' specifies transfer_in ownership with caller_releases",
          "transfer_in requires callee_releases or allocator_specific");
    }

    if (p.ownership == OwnershipMode::Borrow && p.is_mutable) {
      result.add_issue(
          ContractIssueKind::MutabilityConflict, idx,
          "parameter '" + p.name +
              "' is marked immutable borrow but also mutable",
          "use borrow_mut for mutable borrows");
    }

    if (p.is_mutable && p.alias_rule == AliasRule::Shared) {
      result.add_issue(
          ContractIssueKind::AliasingConflict, idx,
          "parameter '" + p.name +
              "' combines mutability with shared aliasing",
          "require exclusive/no_alias for mutable pointers");
    }

    if (p.is_out_param && p.pointer_validity == PointerValidity::ValidForRead) {
      result.add_issue(
          ContractIssueKind::PointerValidityConflict, idx,
          "out-parameter '" + p.name + "' is only valid_read",
          "mark out-parameters valid_write or caller_alloc");
    }

    if (p.retains_pointer && p.lifetime_rule == LifetimeRule::CallDuration) {
      result.add_issue(
          ContractIssueKind::RetainedPointerHazard, idx,
          "parameter '" + p.name +
              "' is retained past the call but only valid for call_duration",
          "require static or owned_by_callee lifetime for retained pointers");
    }

    if (p.lifetime_rule == LifetimeRule::BorrowedFromArg &&
        (p.lifetime_arg_index < 0 ||
         static_cast<std::size_t>(p.lifetime_arg_index) >=
             contract.params.size())) {
      result.add_issue(
          ContractIssueKind::LifetimeHazard, idx,
          "parameter '" + p.name +
              "' references an out-of-range lifetime_arg_index",
          "set lifetime_arg_index to a valid parameter index");
    }
  }

  const auto& r = contract.return_contract;
  if (r.is_pointer) {
    if (r.ownership == OwnershipMode::TransferOut &&
        r.release_rule == ReleaseRule::CalleeReleases) {
      result.add_issue(
          ContractIssueKind::OwnershipTransferConflict, -1,
          "returned pointer specifies transfer_out with callee_releases",
          "transfer_out requires caller_releases or allocator_specific");
    }
    if (r.ownership == OwnershipMode::Borrow &&
        r.release_rule == ReleaseRule::CallerReleases) {
      result.add_issue(
          ContractIssueKind::DoubleReleaseRisk, -1,
          "borrowed return pointer specifies caller_releases",
          "borrowed return pointers must use none or callee_releases");
    }
    if (r.lifetime_arg_index >= 0 &&
        static_cast<std::size_t>(r.lifetime_arg_index) >=
            contract.params.size()) {
      result.add_issue(
          ContractIssueKind::LifetimeHazard, -1,
          "return pointer references an out-of-range lifetime_arg_index",
          "set lifetime_arg_index to a valid parameter index");
    }
  }

  for (const auto& cb : contract.callbacks) {
    if (cb.param_index >= contract.params.size()) {
      result.add_issue(
          ContractIssueKind::CallbackHazard,
          static_cast<std::int64_t>(cb.param_index),
          "callback contract references out-of-range parameter index",
          "align callback param_index with the declared parameter list");
    }
  }

  return result;
}

ContractValidationResult validate_ffi_contract(
    const FfiContract& contract, const AbiTargetSpec& target,
    std::size_t actual_param_count, bool actual_variadic,
    CallingConvention actual_cc) {
  ContractValidationResult combined = validate_abi_compatibility(
      contract, target, actual_param_count, actual_variadic, actual_cc);
  ContractValidationResult ownership = validate_ownership_contract(contract);
  if (!ownership.ok) {
    combined.ok = false;
    for (auto& issue : ownership.issues) {
      combined.issues.push_back(std::move(issue));
    }
  }
  return combined;
}

}  // namespace nirq::nve::ffi
