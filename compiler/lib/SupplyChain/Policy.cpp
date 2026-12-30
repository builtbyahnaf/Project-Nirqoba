#include "nirqoba/SupplyChain/Policy.h"

#include <algorithm>
#include <set>

#include "nirqoba/SupplyChain/Canonical.h"

namespace nirq::supplychain {
namespace {

bool parse_bool_field(const CanonicalObject& object, std::string_view key,
                      bool& target, std::string& error) {
  std::string token;
  if (!object.required(key, token, error)) return false;
  if (!parse_bool_token(token, target)) {
    error = "field '" + std::string(key) + "' is not a boolean token";
    return false;
  }
  return true;
}

}  // namespace

bool is_supported_signature_algorithm(std::string_view algorithm) {
  return algorithm == "hmac-sha256-v1" || algorithm == "rsa-pss-sha256-v1";
}

bool SupplyChainPolicy::to_text(std::string& out, std::string& error) const {
  out.clear();
  error.clear();
  if (format_version != "1") {
    error = "unsupported policy format version";
    return false;
  }
  if (rollback_mode != "off" && rollback_mode != "enforce") {
    error = "rollback_mode must be 'off' or 'enforce'";
    return false;
  }
  std::vector<std::string> sorted = allowed_algorithms;
  std::sort(sorted.begin(), sorted.end());
  sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
  for (const auto& algorithm : sorted) {
    if (!is_supported_signature_algorithm(algorithm)) {
      error = "unsupported allowed signature algorithm '" + algorithm + "'";
      return false;
    }
  }
  if (require_signature && sorted.empty()) {
    error = "signature_required policy needs at least one allowed algorithm";
    return false;
  }
  CanonicalWriter writer(kPolicyHeader);
  writer.add("format_version", format_version);
  writer.add("require_provenance", require_provenance ? "true" : "false");
  writer.add("require_attestation", require_attestation ? "true" : "false");
  writer.add("require_signature", require_signature ? "true" : "false");
  writer.add("require_lockfile", require_lockfile ? "true" : "false");
  writer.add("require_audit", require_audit ? "true" : "false");
  writer.add("rollback_mode", rollback_mode);
  for (const auto& algorithm : sorted) writer.add("allowed_algorithm", algorithm);
  if (!writer.ok()) {
    error = "policy exceeds canonical document bounds";
    return false;
  }
  out = writer.finish();
  return true;
}

bool SupplyChainPolicy::parse(std::string_view text, SupplyChainPolicy& out,
                              std::string& error) {
  out = SupplyChainPolicy{};
  error.clear();
  static const std::set<std::string> kAllowed = {
      "format_version", "require_provenance", "require_attestation",
      "require_signature", "require_lockfile", "require_audit",
      "rollback_mode", "allowed_algorithm",
  };
  CanonicalObject object;
  if (!object.parse(text, std::string(kPolicyHeader), kAllowed, error)) {
    return false;
  }
  if (!object.required("format_version", out.format_version, error) ||
      !parse_bool_field(object, "require_provenance", out.require_provenance,
                        error) ||
      !parse_bool_field(object, "require_attestation", out.require_attestation,
                        error) ||
      !parse_bool_field(object, "require_signature", out.require_signature,
                        error) ||
      !parse_bool_field(object, "require_lockfile", out.require_lockfile,
                        error) ||
      !parse_bool_field(object, "require_audit", out.require_audit, error) ||
      !object.required("rollback_mode", out.rollback_mode, error) ||
      !object.list("allowed_algorithm", out.allowed_algorithms, error)) {
    return false;
  }
  std::string canonical;
  SupplyChainPolicy normalized = out;
  if (!normalized.to_text(canonical, error)) return false;
  if (canonical != object.canonical_text()) {
    if (error.empty()) error = "policy document is not canonical";
    return false;
  }
  return true;
}

bool SupplyChainPolicy::allows_algorithm(std::string_view algorithm) const {
  return std::find(allowed_algorithms.begin(), allowed_algorithms.end(),
                   algorithm) != allowed_algorithms.end();
}

}  // namespace nirq::supplychain
