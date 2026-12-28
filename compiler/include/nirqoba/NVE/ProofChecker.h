#pragma once

#include "nirqoba/NVE/ProofCrypto.h"
#include "nirqoba/NVE/ProofIR.h"

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace nirq::nve::proof {

struct VerifiedDependency {
    std::string obligation_id;
    std::string prop_sha256;
    ProofStatus status = ProofStatus::Unproven;
    std::vector<std::string> dependency_ids;
};

struct CheckerContext {
    std::unordered_map<std::string, VerifiedDependency> dependencies;
    std::unordered_set<std::string> allowed_assumptions;
    std::unordered_set<std::string> allowed_axioms;
    bool allow_undeclared_assumptions = false;
    bool allow_undeclared_axioms = false;
    bool require_explicit_assumption_allowlist = false;
    bool require_explicit_axiom_allowlist = false;
};

class ProofChecker {
public:
    static constexpr const char* kCheckerId = "nirqoba-proof-kernel-v1";

    TrustReport verify(const ProofObligation& obligation,
                       const ProofCertificate& cert,
                       const CheckerContext& context = {},
                       const CheckerLimits& limits = {}) const;
};

} // namespace nirq::nve::proof
