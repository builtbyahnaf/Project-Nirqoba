// Supply-chain verification policy (NIRQOBA-POLICY-V1, S6, 1.262-beta).
//
// A policy states which evidence must be present before an artifact is
// accepted and which signature algorithms are allowed. Policies are bounded,
// canonical documents; unknown fields or unsupported algorithm names fail
// closed.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace nirq::supplychain {

inline constexpr std::string_view kPolicyHeader = "NIRQOBA-POLICY-V1";

struct SupplyChainPolicy {
  std::string format_version = "1";
  bool require_provenance = false;
  bool require_attestation = false;
  bool require_signature = false;
  bool require_lockfile = false;
  // When true, a configured audit sink failure fails the operation closed and
  // an unconfigured sink is also treated as a policy violation. When false,
  // an unconfigured sink is allowed but a configured delivery failure still
  // fails closed.
  bool require_audit = false;
  std::string rollback_mode = "off";  // "off" | "enforce"
  std::vector<std::string> allowed_algorithms;

  bool to_text(std::string& out, std::string& error) const;
  static bool parse(std::string_view text, SupplyChainPolicy& out,
                    std::string& error);
  bool allows_algorithm(std::string_view algorithm) const;
};

bool is_supported_signature_algorithm(std::string_view algorithm);

}  // namespace nirq::supplychain
