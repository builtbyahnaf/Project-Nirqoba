#include "nirqoba/NVE/ProofChecker.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace nirq::nve::proof {
namespace {

constexpr const char* kExpectedFormatVersion = "NVE-PROOF-V1";
constexpr std::size_t kHardMaxDependencyDepth = 256;
constexpr const char* kSpecValidityNote =
    "Proof validity confirms only that the conclusion follows from the stated "
    "axioms, assumptions, and dependencies under the kernel rules; it does not "
    "establish real-world specification correctness.";

TrustReport make_base_report(const ProofObligation& obligation,
                             const ProofCertificate& cert) {
    TrustReport report;
    report.checker_id = ProofChecker::kCheckerId;
    report.obligation_id = obligation.obligation_id;
    report.proposition = obligation.proposition.canonical_string();
    report.origin_kind = obligation.origin_kind;
    report.spec_sha256 = obligation.spec_sha256;
    report.generator_kind = cert.generator_kind;
    report.generator_trusted = false;
    report.tcb_components = {
        "ProofCrypto",
        "ProofIR",
        "ProofSerializer",
        "ProofChecker",
    };
    report.spec_validity_note = kSpecValidityNote;
    return report;
}

TrustReport finish_report(TrustReport report, ProofStatus status, std::string detail) {
    report.status = status;
    report.detail = std::move(detail);
    return report;
}

bool contains_unsupported_kind(const Proposition& root) {
    std::vector<const Proposition*> worklist;
    worklist.push_back(&root);
    while (!worklist.empty()) {
        const Proposition* node = worklist.back();
        worklist.pop_back();
        if (node->kind == PropKind::ForAll || node->kind == PropKind::Exists ||
            node->kind == PropKind::Iff) {
            return true;
        }
        for (const Proposition& child : node->children) {
            worklist.push_back(&child);
        }
    }
    return false;
}

bool is_comparison_kind(PropKind kind) {
    switch (kind) {
    case PropKind::Eq:
    case PropKind::Ne:
    case PropKind::Lt:
    case PropKind::Le:
    case PropKind::Gt:
    case PropKind::Ge:
        return true;
    default:
        return false;
    }
}

PropKind flip_comparison(PropKind kind) {
    switch (kind) {
    case PropKind::Lt: return PropKind::Gt;
    case PropKind::Le: return PropKind::Ge;
    case PropKind::Gt: return PropKind::Lt;
    case PropKind::Ge: return PropKind::Le;
    default:           return kind;
    }
}

bool eval_int_comparison(PropKind kind, std::int64_t lhs, std::int64_t rhs) {
    switch (kind) {
    case PropKind::Eq: return lhs == rhs;
    case PropKind::Ne: return lhs != rhs;
    case PropKind::Lt: return lhs < rhs;
    case PropKind::Le: return lhs <= rhs;
    case PropKind::Gt: return lhs > rhs;
    case PropKind::Ge: return lhs >= rhs;
    default:           return false;
    }
}

bool interval_implies_comparison(PropKind kind,
                                 std::int64_t lo,
                                 std::int64_t hi,
                                 std::int64_t k) {
    switch (kind) {
    case PropKind::Ge: return lo >= k;
    case PropKind::Gt: return lo > k;
    case PropKind::Le: return hi <= k;
    case PropKind::Lt: return hi < k;
    case PropKind::Eq: return lo == k && hi == k;
    case PropKind::Ne: return hi < k || lo > k;
    default:           return false;
    }
}

bool is_well_formed_prop(const Proposition& prop, std::size_t max_depth, std::size_t depth = 1) {
    if (depth > max_depth || depth > Proposition::kHardMaxDepth) {
        return false;
    }
    // Well-formed propositions must not carry fields that are irrelevant for
    // their kind: canonical hashing ignores those fields while structural
    // equality would otherwise compare them, creating representation aliasing.
    const bool base_clear = !prop.bool_val && prop.int_val == 0 && prop.name.empty() &&
                            prop.range_lo == 0 && prop.range_hi == 0;
    switch (prop.kind) {
    case PropKind::BoolConst:
        return prop.children.empty() && prop.name.empty() && prop.int_val == 0 &&
               prop.range_lo == 0 && prop.range_hi == 0;
    case PropKind::IntConst:
        return prop.children.empty() && !prop.bool_val && prop.name.empty() &&
               prop.range_lo == 0 && prop.range_hi == 0;
    case PropKind::Var:
        return prop.children.empty() && !prop.bool_val && prop.int_val == 0 &&
               !prop.name.empty() && prop.range_lo == 0 && prop.range_hi == 0;
    case PropKind::InRange:
        return prop.children.empty() && !prop.bool_val && prop.int_val == 0 &&
               !prop.name.empty() && prop.range_lo <= prop.range_hi;
    case PropKind::Not:
        return base_clear && prop.children.size() == 1 &&
               is_well_formed_prop(prop.children[0], max_depth, depth + 1);
    case PropKind::And:
    case PropKind::Or:
    case PropKind::Implies:
    case PropKind::Iff:
    case PropKind::Eq:
    case PropKind::Ne:
    case PropKind::Lt:
    case PropKind::Le:
    case PropKind::Gt:
    case PropKind::Ge:
        return base_clear && prop.children.size() == 2 &&
               is_well_formed_prop(prop.children[0], max_depth, depth + 1) &&
               is_well_formed_prop(prop.children[1], max_depth, depth + 1);
    case PropKind::ForAll:
    case PropKind::Exists:
        return !prop.bool_val && prop.int_val == 0 && !prop.name.empty() &&
               prop.range_lo == 0 && prop.range_hi == 0 && prop.children.size() == 1 &&
               is_well_formed_prop(prop.children[0], max_depth, depth + 1);
    }
    return false;
}

enum class VisitState {
    Unvisited,
    Visiting,
    Visited,
};

// Returns ProofStatus::Proven if acyclic and within max_dep_depth,
// ProofStatus::InvalidCertificate on self-dependency or cycle,
// ProofStatus::ResourceLimit if depth exceeds limits.max_dep_depth.
ProofStatus dfs_check_dep(const std::string& dep_id,
                          const std::string& root_obligation_id,
                          const CheckerContext& context,
                          std::size_t depth,
                          std::size_t max_dep_depth,
                          std::unordered_map<std::string, VisitState>& state,
                          std::string& detail_out,
                          std::string* unresolved_out = nullptr) {
    if (dep_id == root_obligation_id) {
        detail_out = "dependency cycle involving obligation " + root_obligation_id;
        return ProofStatus::InvalidCertificate;
    }
    if (depth > max_dep_depth || depth > kHardMaxDependencyDepth) {
        detail_out = "dependency graph exceeds max_dep_depth limit";
        return ProofStatus::ResourceLimit;
    }

    auto st_it = state.find(dep_id);
    if (st_it != state.end()) {
        if (st_it->second == VisitState::Visiting) {
            detail_out = "cycle detected in dependency graph at " + dep_id;
            return ProofStatus::InvalidCertificate;
        }
        return ProofStatus::Proven;
    }

    state[dep_id] = VisitState::Visiting;

    auto ctx_it = context.dependencies.find(dep_id);
    if (ctx_it != context.dependencies.end()) {
        const VerifiedDependency& dep = ctx_it->second;
        if (dep.obligation_id != dep_id) {
            detail_out = "dependency context id mismatch at " + dep_id;
            return ProofStatus::InvalidCertificate;
        }
        if (dep.status == ProofStatus::Unproven) {
            if (unresolved_out != nullptr) {
                *unresolved_out = dep_id;
            }
            detail_out = "dependency obligation is Unproven: " + dep_id;
            return ProofStatus::Unproven;
        }
        if (dep.status == ProofStatus::Unsupported) {
            detail_out = "dependency obligation is Unsupported: " + dep_id;
            return ProofStatus::Unsupported;
        }
        if (dep.status != ProofStatus::Proven) {
            detail_out = "dependency obligation is not Proven: " + dep_id;
            return ProofStatus::InvalidCertificate;
        }
        for (const std::string& child_id : dep.dependency_ids) {
            if (child_id == dep_id) {
                detail_out = "self-dependency detected at " + dep_id;
                return ProofStatus::InvalidCertificate;
            }
            auto child_it = context.dependencies.find(child_id);
            if (child_it == context.dependencies.end()) {
                if (unresolved_out != nullptr) {
                    *unresolved_out = child_id;
                }
                detail_out = "missing transitive dependency obligation: " + child_id;
                return ProofStatus::Unproven;
            }
            if (child_it->second.obligation_id != child_id) {
                detail_out = "dependency context id mismatch at " + child_id;
                return ProofStatus::InvalidCertificate;
            }
            ProofStatus child_status = dfs_check_dep(
                child_id, root_obligation_id, context, depth + 1, max_dep_depth, state,
                detail_out, unresolved_out);
            if (child_status != ProofStatus::Proven) {
                return child_status;
            }
        }
    }

    state[dep_id] = VisitState::Visited;
    return ProofStatus::Proven;
}

} // namespace

TrustReport ProofChecker::verify(const ProofObligation& obligation,
                                 const ProofCertificate& cert,
                                 const CheckerContext& context,
                                 const CheckerLimits& limits) const {
    TrustReport report = make_base_report(obligation, cert);

    // 1. Check resource limits FIRST.
    if (cert.steps.size() > limits.max_steps ||
        cert.declared_assumptions.size() > limits.max_steps ||
        cert.declared_axioms.size() > limits.max_steps) {
        return finish_report(std::move(report), ProofStatus::ResourceLimit,
                             "certificate list or step count exceeds max_steps");
    }
    if (cert.dependencies.size() > limits.max_dependencies) {
        return finish_report(std::move(report), ProofStatus::ResourceLimit,
                             "certificate dependency count exceeds max_dependencies");
    }
    const std::size_t depth_limit =
        std::min(limits.max_prop_depth, Proposition::kHardMaxDepth);
    if (obligation.proposition.depth() > depth_limit) {
        return finish_report(std::move(report), ProofStatus::ResourceLimit,
                             "obligation proposition depth exceeds max_prop_depth");
    }
    for (const ProofStep& step : cert.steps) {
        if (step.premises.size() > limits.max_steps) {
            return finish_report(std::move(report), ProofStatus::ResourceLimit,
                                 "step " + std::to_string(step.step_id) +
                                     " premise count exceeds max_steps");
        }
        if (step.conclusion.depth() > depth_limit) {
            return finish_report(std::move(report), ProofStatus::ResourceLimit,
                                 "step " + std::to_string(step.step_id) +
                                     " conclusion depth exceeds max_prop_depth");
        }
    }

    // 2. Check certificate format version.
    if (cert.format_version != kExpectedFormatVersion) {
        return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                             "unsupported format_version: " + cert.format_version);
    }

    // 3. Check obligation binding.
    if (cert.obligation_id != obligation.obligation_id) {
        return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                             "certificate obligation_id does not match obligation");
    }

    // 3a. Validate proposition well-formedness, then classify explicitly
    // unsupported logic classes (quantifiers) as Unsupported rather than
    // treating them as malformed certificates.
    if (!is_well_formed_prop(obligation.proposition, depth_limit)) {
        return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                             "obligation proposition is malformed");
    }
    for (const ProofStep& step : cert.steps) {
        if (!is_well_formed_prop(step.conclusion, depth_limit)) {
            return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                 "step " + std::to_string(step.step_id) +
                                     " conclusion proposition is malformed");
        }
    }
    if (contains_unsupported_kind(obligation.proposition)) {
        return finish_report(std::move(report), ProofStatus::Unsupported,
                             "obligation uses unsupported quantified proposition kind");
    }
    for (const ProofStep& step : cert.steps) {
        if (contains_unsupported_kind(step.conclusion)) {
            return finish_report(std::move(report), ProofStatus::Unsupported,
                                 "step " + std::to_string(step.step_id) +
                                     " uses unsupported quantified proposition kind");
        }
    }

    // 4. Check steps are non-empty and step IDs are unique and non-zero.
    if (cert.steps.empty()) {
        return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                             "certificate contains no proof steps");
    }

    std::unordered_map<std::uint64_t, std::size_t> step_index;
    step_index.reserve(cert.steps.size());
    for (std::size_t i = 0; i < cert.steps.size(); ++i) {
        const std::uint64_t id = cert.steps[i].step_id;
        if (id == 0) {
            return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                 "proof step has invalid step_id 0");
        }
        if (!step_index.emplace(id, i).second) {
            return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                 "duplicate step_id: " + std::to_string(id));
        }
    }

    // 5. Check conclusion_step_id exists in cert.steps.
    auto conclusion_it = step_index.find(cert.conclusion_step_id);
    if (conclusion_it == step_index.end()) {
        return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                             "conclusion_step_id not found in certificate steps");
    }

    // 6. Check dependencies for self-dependency, cycles, depth limits, and
    // verified/proven transitive states before any proof reuse.
    {
        std::unordered_map<std::string, VisitState> dep_state;
        std::string dep_detail;
        for (const std::string& dep_id : cert.dependencies) {
            std::string unresolved_dep;
            ProofStatus dep_status = dfs_check_dep(
                dep_id, obligation.obligation_id, context, 1, limits.max_dep_depth, dep_state,
                dep_detail, &unresolved_dep);
            if (dep_status != ProofStatus::Proven) {
                if (!unresolved_dep.empty() &&
                    std::find(report.unresolved_obligations.begin(),
                              report.unresolved_obligations.end(),
                              unresolved_dep) == report.unresolved_obligations.end()) {
                    report.unresolved_obligations.push_back(unresolved_dep);
                }
                return finish_report(std::move(report), dep_status, std::move(dep_detail));
            }
        }
    }

    // Declared assumptions/axioms and declared dependency labels.
    std::unordered_set<std::string> declared_assumptions(
        cert.declared_assumptions.begin(), cert.declared_assumptions.end());
    std::unordered_set<std::string> declared_axioms(
        cert.declared_axioms.begin(), cert.declared_axioms.end());
    std::unordered_set<std::string> declared_dependencies(
        cert.dependencies.begin(), cert.dependencies.end());

    // Only steps verified so far are placed here, enforcing strict ordering
    // (no forward references, no self-references, no unknown step IDs).
    std::unordered_map<std::uint64_t, std::size_t> verified_steps;
    verified_steps.reserve(cert.steps.size());

    // Track undischarged Assumption step IDs plus used axiom/dependency labels
    // flowing into each step so TrustReport lists only what the conclusion
    // actually depends on.
    std::unordered_map<std::uint64_t, std::unordered_set<std::uint64_t>> open_assumptions;
    std::unordered_map<std::uint64_t, std::string> assumption_labels;
    std::unordered_map<std::uint64_t, std::unordered_set<std::string>> used_axioms;
    std::unordered_map<std::uint64_t, std::unordered_set<std::string>> used_dependencies;
    open_assumptions.reserve(cert.steps.size());
    used_axioms.reserve(cert.steps.size());
    used_dependencies.reserve(cert.steps.size());

    // 7. Verify each step in order.
    for (std::size_t i = 0; i < cert.steps.size(); ++i) {
        const ProofStep& step = cert.steps[i];
        const std::string step_tag = "step " + std::to_string(step.step_id) + ": ";

        // All premises must refer to strictly earlier verified steps.
        for (std::uint64_t premise_id : step.premises) {
            if (verified_steps.find(premise_id) == verified_steps.end()) {
                return finish_report(
                    std::move(report), ProofStatus::InvalidCertificate,
                    step_tag + "premise " + std::to_string(premise_id) +
                        " is unknown or not strictly earlier");
            }
        }

        std::unordered_set<std::uint64_t> step_open;
        std::unordered_set<std::string> step_axioms;
        std::unordered_set<std::string> step_dependencies;
        for (std::uint64_t premise_id : step.premises) {
            const auto& p_open = open_assumptions[premise_id];
            step_open.insert(p_open.begin(), p_open.end());
            const auto& p_axioms = used_axioms[premise_id];
            step_axioms.insert(p_axioms.begin(), p_axioms.end());
            const auto& p_deps = used_dependencies[premise_id];
            step_dependencies.insert(p_deps.begin(), p_deps.end());
        }

        auto premise_prop = [&](std::size_t idx) -> const Proposition& {
            return cert.steps[verified_steps.at(step.premises[idx])].conclusion;
        };

        switch (step.rule) {
        case ProofRule::Assumption: {
            if (!step.premises.empty()) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "Assumption takes 0 premises");
            }
            if (step.label.empty()) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "Assumption label must be non-empty");
            }
            const bool context_allowed =
                context.allowed_assumptions.find(step.label) != context.allowed_assumptions.end();
            if (declared_assumptions.find(step.label) == declared_assumptions.end() &&
                !context_allowed && !context.allow_undeclared_assumptions) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "assumption '" + step.label +
                                         "' is not in declared_assumptions or allowed_assumptions");
            }
            if (context.require_explicit_assumption_allowlist && !context_allowed) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "assumption '" + step.label +
                                         "' is not in allowed_assumptions");
            }
            if (!context.allowed_assumptions.empty() && !context_allowed) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "assumption '" + step.label +
                                         "' is not allowed by checker context");
            }
            assumption_labels[step.step_id] = step.label;
            step_open.insert(step.step_id);
            break;
        }

        case ProofRule::Axiom: {
            if (!step.premises.empty()) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "Axiom takes 0 premises");
            }
            if (step.label.empty()) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "Axiom label must be non-empty");
            }
            const bool context_allowed =
                context.allowed_axioms.find(step.label) != context.allowed_axioms.end();
            if (declared_axioms.find(step.label) == declared_axioms.end() &&
                !context_allowed && !context.allow_undeclared_axioms) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "axiom '" + step.label +
                                         "' is not in declared_axioms or allowed_axioms");
            }
            if (context.require_explicit_axiom_allowlist && !context_allowed) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "axiom '" + step.label +
                                         "' is not in allowed_axioms");
            }
            if (!context.allowed_axioms.empty() && !context_allowed) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "axiom '" + step.label +
                                         "' is not allowed by checker context");
            }
            step_axioms.insert(step.label);
            break;
        }

        case ProofRule::TrueIntro: {
            if (!step.premises.empty()) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "TrueIntro takes 0 premises");
            }
            if (step.conclusion.kind != PropKind::BoolConst || !step.conclusion.bool_val ||
                !step.conclusion.children.empty()) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "TrueIntro conclusion must be BoolConst(true)");
            }
            break;
        }

        case ProofRule::Refl: {
            if (!step.premises.empty()) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "Refl takes 0 premises");
            }
            if (step.conclusion.kind != PropKind::Eq || step.conclusion.children.size() != 2 ||
                !step.conclusion.children[0].equals(step.conclusion.children[1])) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "Refl conclusion must be Eq(a, a)");
            }
            break;
        }

        case ProofRule::AndIntro: {
            if (step.premises.size() != 2) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "AndIntro requires exactly 2 premises");
            }
            const Proposition& a = premise_prop(0);
            const Proposition& b = premise_prop(1);
            if (step.conclusion.kind != PropKind::And || step.conclusion.children.size() != 2 ||
                !step.conclusion.children[0].equals(a) ||
                !step.conclusion.children[1].equals(b)) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "AndIntro conclusion must be And(A, B)");
            }
            break;
        }

        case ProofRule::AndElimLeft: {
            if (step.premises.size() != 1) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "AndElimLeft requires exactly 1 premise");
            }
            const Proposition& p = premise_prop(0);
            if (p.kind != PropKind::And || p.children.size() != 2 ||
                !step.conclusion.equals(p.children[0])) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "AndElimLeft conclusion does not match left conjunct");
            }
            break;
        }

        case ProofRule::AndElimRight: {
            if (step.premises.size() != 1) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "AndElimRight requires exactly 1 premise");
            }
            const Proposition& p = premise_prop(0);
            if (p.kind != PropKind::And || p.children.size() != 2 ||
                !step.conclusion.equals(p.children[1])) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "AndElimRight conclusion does not match right conjunct");
            }
            break;
        }

        case ProofRule::OrIntroLeft: {
            if (step.premises.size() != 1) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "OrIntroLeft requires exactly 1 premise");
            }
            const Proposition& a = premise_prop(0);
            if (step.conclusion.kind != PropKind::Or || step.conclusion.children.size() != 2 ||
                !step.conclusion.children[0].equals(a)) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "OrIntroLeft conclusion must be Or(A, _)");
            }
            break;
        }

        case ProofRule::OrIntroRight: {
            if (step.premises.size() != 1) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "OrIntroRight requires exactly 1 premise");
            }
            const Proposition& b = premise_prop(0);
            if (step.conclusion.kind != PropKind::Or || step.conclusion.children.size() != 2 ||
                !step.conclusion.children[1].equals(b)) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "OrIntroRight conclusion must be Or(_, B)");
            }
            break;
        }

        case ProofRule::ImpliesElim: {
            if (step.premises.size() != 2) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "ImpliesElim requires exactly 2 premises");
            }
            const Proposition& a = premise_prop(0);
            const Proposition& imp = premise_prop(1);
            if (imp.kind != PropKind::Implies || imp.children.size() != 2 ||
                !imp.children[0].equals(a) || !step.conclusion.equals(imp.children[1])) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "ImpliesElim premises/conclusion mismatch");
            }
            break;
        }

        case ProofRule::ImpliesIntro: {
            if (step.premises.size() != 1) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "ImpliesIntro requires exactly 1 premise");
            }
            auto dis_it = verified_steps.find(step.discharged_step_id);
            if (step.discharged_step_id == 0 || dis_it == verified_steps.end()) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "ImpliesIntro discharged_step_id is unknown or not earlier");
            }
            const ProofStep& discharged = cert.steps[dis_it->second];
            if (discharged.rule != ProofRule::Assumption) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "ImpliesIntro discharged_step_id must refer to an Assumption step");
            }
            const Proposition& a = discharged.conclusion;
            const Proposition& b = premise_prop(0);
            if (step.conclusion.kind != PropKind::Implies || step.conclusion.children.size() != 2 ||
                !step.conclusion.children[0].equals(a) ||
                !step.conclusion.children[1].equals(b)) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "ImpliesIntro conclusion must be Implies(A, B)");
            }
            step_open.erase(step.discharged_step_id);
            break;
        }

        case ProofRule::OrElim: {
            if (step.premises.size() != 3) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "OrElim requires exactly 3 premises");
            }
            const Proposition& disjunction = premise_prop(0);
            const Proposition& left_imp = premise_prop(1);
            const Proposition& right_imp = premise_prop(2);
            if (disjunction.kind != PropKind::Or || disjunction.children.size() != 2) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "OrElim premise 0 must be Or(A, B)");
            }
            const Proposition& a = disjunction.children[0];
            const Proposition& b = disjunction.children[1];
            if (left_imp.kind != PropKind::Implies || left_imp.children.size() != 2 ||
                !left_imp.children[0].equals(a) || !left_imp.children[1].equals(step.conclusion) ||
                right_imp.kind != PropKind::Implies || right_imp.children.size() != 2 ||
                !right_imp.children[0].equals(b) || !right_imp.children[1].equals(step.conclusion)) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "OrElim premises 1 and 2 must be Implies(A, C) and Implies(B, C)");
            }
            break;
        }

        case ProofRule::NotIntro: {
            if (step.premises.size() != 1) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "NotIntro requires exactly 1 premise");
            }
            const Proposition& p = premise_prop(0);
            if (p.kind != PropKind::Implies || p.children.size() != 2 ||
                p.children[1].kind != PropKind::BoolConst || p.children[1].bool_val ||
                !p.children[1].children.empty() ||
                step.conclusion.kind != PropKind::Not || step.conclusion.children.size() != 1 ||
                !step.conclusion.children[0].equals(p.children[0])) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "NotIntro requires premise Implies(A, false) and conclusion Not(A)");
            }
            break;
        }

        case ProofRule::NotElim: {
            if (step.premises.size() != 2) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "NotElim requires exactly 2 premises");
            }
            const Proposition& negated = premise_prop(0);
            const Proposition& positive = premise_prop(1);
            if (negated.kind != PropKind::Not || negated.children.size() != 1 ||
                !negated.children[0].equals(positive) ||
                step.conclusion.kind != PropKind::BoolConst || step.conclusion.bool_val ||
                !step.conclusion.children.empty()) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "NotElim requires premises Not(A), A and conclusion false");
            }
            break;
        }

        case ProofRule::DoubleNegElim: {
            if (step.premises.size() != 1) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "DoubleNegElim requires exactly 1 premise");
            }
            const Proposition& p = premise_prop(0);
            if (p.kind != PropKind::Not || p.children.size() != 1 ||
                p.children[0].kind != PropKind::Not || p.children[0].children.size() != 1 ||
                !step.conclusion.equals(p.children[0].children[0])) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "DoubleNegElim requires premise Not(Not(A)) and conclusion A");
            }
            break;
        }

        case ProofRule::ExFalso: {
            if (step.premises.size() != 1) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "ExFalso requires exactly 1 premise");
            }
            const Proposition& p = premise_prop(0);
            if (p.kind != PropKind::BoolConst || p.bool_val || !p.children.empty()) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "ExFalso premise must be BoolConst(false)");
            }
            if (!is_well_formed_prop(step.conclusion, limits.max_prop_depth)) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "ExFalso conclusion is malformed");
            }
            break;
        }

        case ProofRule::IntCompareEval: {
            if (!step.premises.empty()) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "IntCompareEval takes 0 premises");
            }
            const Proposition* comparison = &step.conclusion;
            const bool negated = comparison->kind == PropKind::Not &&
                                 comparison->children.size() == 1;
            if (negated) {
                comparison = &comparison->children[0];
            }
            if (!is_comparison_kind(comparison->kind) ||
                comparison->children.size() != 2 ||
                comparison->children[0].kind != PropKind::IntConst ||
                comparison->children[1].kind != PropKind::IntConst) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "IntCompareEval must compare two IntConst values (optionally negated)");
            }
            const bool holds = eval_int_comparison(
                comparison->kind, comparison->children[0].int_val,
                comparison->children[1].int_val);
            if (negated) {
                if (holds) {
                    return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                         step_tag + "IntCompareEval cannot prove Not(cmp) when cmp is true");
                }
            } else if (!holds) {
                // A false ground comparison is not a proof step. It may refute
                // the obligation only when it is the final conclusion and the
                // obligation itself is that exact comparison.
                if (i == conclusion_it->second &&
                    step.conclusion.equals(obligation.proposition)) {
                    return finish_report(std::move(report), ProofStatus::Disproven,
                                         step_tag + "integer comparison evaluates to false for obligation proposition");
                }
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "integer comparison evaluates to false and cannot be proved");
            }
            break;
        }

        case ProofRule::IntervalEntails: {
            if (step.premises.size() != 1) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "IntervalEntails requires exactly 1 premise");
            }
            const Proposition& p = premise_prop(0);
            const Proposition& c = step.conclusion;
            if (p.kind != PropKind::InRange || c.kind != PropKind::InRange ||
                p.name.empty() || p.name != c.name ||
                p.range_lo > p.range_hi || c.range_lo > c.range_hi) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "IntervalEntails requires valid InRange premise and conclusion on same variable");
            }
            if (!(c.range_lo <= p.range_lo && p.range_hi <= c.range_hi)) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "IntervalEntails conclusion interval does not contain premise interval");
            }
            break;
        }

        case ProofRule::IntervalCompare: {
            if (step.premises.size() != 1) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "IntervalCompare requires exactly 1 premise");
            }
            const Proposition& p = premise_prop(0);
            const Proposition& c = step.conclusion;
            if (p.kind != PropKind::InRange || p.name.empty() || p.range_lo > p.range_hi) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "IntervalCompare premise must be a non-empty InRange");
            }
            if (!is_comparison_kind(c.kind) || c.children.size() != 2) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "IntervalCompare conclusion must be a binary comparison");
            }

            const Proposition& lhs = c.children[0];
            const Proposition& rhs = c.children[1];
            PropKind normalized = c.kind;
            std::int64_t k = 0;

            if (lhs.kind == PropKind::Var && rhs.kind == PropKind::IntConst &&
                lhs.name == p.name) {
                k = rhs.int_val;
            } else if (lhs.kind == PropKind::IntConst && rhs.kind == PropKind::Var &&
                       rhs.name == p.name) {
                normalized = flip_comparison(c.kind);
                k = lhs.int_val;
            } else {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "IntervalCompare must compare the ranged variable against an IntConst");
            }

            if (!interval_implies_comparison(normalized, p.range_lo, p.range_hi, k)) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "IntervalCompare does not hold across the full interval");
            }
            break;
        }

        case ProofRule::DependencyRef: {
            if (!step.premises.empty()) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "DependencyRef takes 0 premises");
            }
            if (step.label.empty()) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "DependencyRef label must be non-empty");
            }
            if (declared_dependencies.find(step.label) == declared_dependencies.end()) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "dependency '" + step.label +
                                         "' is not declared in certificate dependencies");
            }
            auto dep_it = context.dependencies.find(step.label);
            if (dep_it == context.dependencies.end()) {
                report.unresolved_obligations.push_back(step.label);
                return finish_report(std::move(report), ProofStatus::Unproven,
                                     step_tag + "missing dependency obligation: " + step.label);
            }
            const VerifiedDependency& dep = dep_it->second;
            if (dep.obligation_id != step.label) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "dependency context entry id mismatch for '" + step.label + "'");
            }
            if (dep.status == ProofStatus::Unproven) {
                report.unresolved_obligations.push_back(step.label);
                return finish_report(std::move(report), ProofStatus::Unproven,
                                     step_tag + "dependency obligation is Unproven: " + step.label);
            }
            if (dep.status == ProofStatus::Unsupported) {
                return finish_report(std::move(report), ProofStatus::Unsupported,
                                     step_tag + "dependency obligation is Unsupported: " + step.label);
            }
            if (dep.status != ProofStatus::Proven) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "dependency '" + step.label + "' is not Proven");
            }
            const std::string actual_hash = step.conclusion.sha256();
            if (step.ref_prop_sha256.empty() ||
                !constant_time_equal(dep.prop_sha256, step.ref_prop_sha256) ||
                !constant_time_equal(step.ref_prop_sha256, actual_hash)) {
                return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                                     step_tag + "dependency '" + step.label +
                                         "' proposition SHA-256 mismatch");
            }
            step_dependencies.insert(step.label);
            break;
        }

        default:
            return finish_report(std::move(report), ProofStatus::Unsupported,
                                 step_tag + "unsupported proof rule");
        }

        verified_steps.emplace(step.step_id, i);
        open_assumptions.emplace(step.step_id, std::move(step_open));
        used_axioms.emplace(step.step_id, std::move(step_axioms));
        used_dependencies.emplace(step.step_id, std::move(step_dependencies));
    }

    // 8. Populate trust-boundary lists from the steps the conclusion actually
    // depends on, in deterministic order.
    {
        std::vector<std::uint64_t> open_ids;
        const auto open_it = open_assumptions.find(cert.conclusion_step_id);
        if (open_it != open_assumptions.end()) {
            open_ids.assign(open_it->second.begin(), open_it->second.end());
            std::sort(open_ids.begin(), open_ids.end());
        }
        std::unordered_set<std::string> seen_assumption_labels;
        for (std::uint64_t step_id : open_ids) {
            const auto label_it = assumption_labels.find(step_id);
            if (label_it != assumption_labels.end() &&
                seen_assumption_labels.insert(label_it->second).second) {
                report.trusted_assumptions.push_back(label_it->second);
            }
        }
        const auto axioms_it = used_axioms.find(cert.conclusion_step_id);
        if (axioms_it != used_axioms.end()) {
            report.trusted_axioms.assign(axioms_it->second.begin(), axioms_it->second.end());
            std::sort(report.trusted_axioms.begin(), report.trusted_axioms.end());
        }
        const auto deps_it = used_dependencies.find(cert.conclusion_step_id);
        if (deps_it != used_dependencies.end()) {
            report.dependencies_used.assign(deps_it->second.begin(), deps_it->second.end());
            std::sort(report.dependencies_used.begin(), report.dependencies_used.end());
        }
    }

    // 9. Check final conclusion step matches the obligation proposition (or its negation).
    const Proposition& final_prop = cert.steps[conclusion_it->second].conclusion;
    if (final_prop.equals(obligation.proposition)) {
        return finish_report(std::move(report), ProofStatus::Proven,
                             "all inference steps verified by kernel");
    }
    if (final_prop.kind == PropKind::Not && final_prop.children.size() == 1 &&
        final_prop.children[0].equals(obligation.proposition)) {
        return finish_report(std::move(report), ProofStatus::Disproven,
                             "certificate proves the negation of the obligation proposition");
    }

    return finish_report(std::move(report), ProofStatus::InvalidCertificate,
                         "conclusion step proposition does not match obligation proposition");
}

} // namespace nirq::nve::proof
