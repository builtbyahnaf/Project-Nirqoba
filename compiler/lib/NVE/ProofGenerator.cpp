#include "nirqoba/NVE/ProofGenerator.h"

#include "nirqoba/NVE/ProofCrypto.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace nirq::nve::proof {
namespace {

constexpr std::string_view kUntrustedAiGenerator = "untrusted-ai";
constexpr std::string_view kUntrustedPrefix = "untrusted-";
constexpr std::string_view kBuilderGenerator = "nirqoba-builder-untrusted";

void append_length_prefixed(std::string& out, std::string_view value) {
    out.append(std::to_string(value.size()));
    out.push_back(':');
    out.append(value);
}

std::string origin_kind_for_nve(nirq::nve::ObligationKind kind) {
    switch (kind) {
    case nirq::nve::ObligationKind::Require:
    case nirq::nve::ObligationKind::Assert:
    case nirq::nve::ObligationKind::Ensure:
    case nirq::nve::ObligationKind::Invariant:
    case nirq::nve::ObligationKind::Reject:
        return "nve-contract";
    case nirq::nve::ObligationKind::MemoryNullability:
    case nirq::nve::ObligationKind::MemoryBounds:
    case nirq::nve::ObligationKind::MemoryLifetime:
    case nirq::nve::ObligationKind::MemoryOwnership:
    case nirq::nve::ObligationKind::MemoryAliasing:
    case nirq::nve::ObligationKind::MemoryInitialization:
    case nirq::nve::ObligationKind::MemoryDeallocation:
    case nirq::nve::ObligationKind::MemoryPermission:
        return "nve-memory";
    }
    return "nve-resource";
}

bool starts_with(std::string_view value, std::string_view prefix) {
    return value.size() >= prefix.size() &&
           value.substr(0, prefix.size()) == prefix;
}

std::string normalize_untrusted_generator_kind(std::string_view raw) {
    if (starts_with(raw, kUntrustedPrefix) && raw.size() > kUntrustedPrefix.size()) {
        std::string out;
        for (char ch : raw) {
            const bool safe = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
                              (ch >= '0' && ch <= '9') || ch == '_' || ch == '.' || ch == '-';
            if (safe) {
                out.push_back(ch);
            }
        }
        if (out.size() > kUntrustedPrefix.size() && out.size() <= 64) {
            return out;
        }
    }
    return std::string(kUntrustedAiGenerator);
}

ProofCertificate make_base_certificate(const ProofObligation& obligation) {
    ProofCertificate cert;
    cert.format_version = "NVE-PROOF-V1";
    cert.obligation_id = obligation.obligation_id;
    cert.generator_kind = std::string(kBuilderGenerator);
    return cert;
}

std::uint64_t next_available_step_id(const std::vector<ProofStep>& steps) {
    std::uint64_t max_id = 0;
    for (const ProofStep& step : steps) {
        max_id = std::max(max_id, step.step_id);
    }
    return max_id == std::numeric_limits<std::uint64_t>::max() ? 0 : max_id + 1;
}

} // namespace

ProofObligation obligation_from_nve(const nirq::nve::Obligation& nve_ob) {
    ProofObligation out;
    out.source_file = nve_ob.location.file;
    out.source_line = static_cast<std::uint32_t>(nve_ob.location.line);
    out.source_column = static_cast<std::uint32_t>(nve_ob.location.column);
    out.origin_kind = origin_kind_for_nve(nve_ob.kind);

    if (nve_ob.source_text == "true") {
        out.proposition = Proposition::make_bool(true);
    } else if (nve_ob.source_text == "false") {
        out.proposition = Proposition::make_bool(false);
    } else if (!nve_ob.source_text.empty()) {
        out.proposition = Proposition::make_var(nve_ob.source_text);
    } else {
        std::string fallback = nirq::nve::obligation_kind_name(nve_ob.kind);
        if (!nve_ob.function_symbol.empty()) {
            fallback = nve_ob.function_symbol + ":" + fallback;
        }
        out.proposition = Proposition::make_var(std::move(fallback));
    }

    // Build a canonical, content-derived specification payload.
    // Explicitly excludes pointer values and unstable compiler indices (`nve_ob.id`).
    std::string spec_payload;
    append_length_prefixed(spec_payload, "NVE-OBL-SPEC-V1");
    append_length_prefixed(spec_payload, out.origin_kind);
    append_length_prefixed(spec_payload, nirq::nve::obligation_kind_name(nve_ob.kind));
    append_length_prefixed(spec_payload, nve_ob.function_symbol);
    append_length_prefixed(spec_payload, nve_ob.function_name);
    append_length_prefixed(spec_payload, nve_ob.contract_id);
    append_length_prefixed(spec_payload, nve_ob.contract_scope);
    append_length_prefixed(spec_payload, nve_ob.control_flow_context);
    append_length_prefixed(spec_payload, out.source_file);
    append_length_prefixed(spec_payload, std::to_string(out.source_line));
    append_length_prefixed(spec_payload, std::to_string(out.source_column));
    append_length_prefixed(spec_payload, nve_ob.source_text);
    append_length_prefixed(spec_payload, nve_ob.type_info);
    append_length_prefixed(spec_payload, std::to_string(nve_ob.static_bound));
    append_length_prefixed(spec_payload, out.proposition.sha256());

    out.spec_sha256 = sha256_hex(spec_payload);

    std::string id_payload;
    append_length_prefixed(id_payload, "NVE-OBL-ID-V1");
    append_length_prefixed(id_payload, out.spec_sha256);
    out.obligation_id = "obl-" + sha256_hex(id_payload);

    return out;
}

ProofCertificate AiCandidateAdapter::sanitize_candidate(const CandidateSubmission& submission) {
    ProofCertificate cert = submission.certificate;

    // Force untrusted provenance; preserve an explicit "untrusted-*" tag if supplied.
    std::string_view candidate_gen = !submission.generator_kind.empty()
                                         ? std::string_view(submission.generator_kind)
                                         : std::string_view(cert.generator_kind);
    cert.generator_kind = normalize_untrusted_generator_kind(candidate_gen);

    // Explicitly ignore `submission.claimed_proven`, `submission.confidence_score`,
    // and `submission.requested_assumptions`. Strip every assumption/axiom
    // declaration supplied by the untrusted candidate: only the host-supplied
    // CheckerContext allowlists may authorize premises for an AI candidate.
    cert.declared_assumptions.clear();
    cert.declared_axioms.clear();

    // Drop any pre-existing integrity digest so callers cannot treat an adapted
    // candidate as already verified or intact before independent serialization.
    cert.integrity_sha256.clear();

    return cert;
}

bool AiCandidateAdapter::is_trusted_generator(std::string_view /*generator_kind*/) {
    // No proof generator is ever trusted. Only the independent ProofChecker
    // kernel determines proof validity.
    return false;
}

ProofCertificate SimpleCertificateBuilder::build_true_intro(const ProofObligation& obligation) {
    ProofCertificate cert = make_base_certificate(obligation);

    ProofStep step;
    step.step_id = 1;
    step.rule = ProofRule::TrueIntro;
    step.conclusion = obligation.proposition;

    cert.steps.push_back(std::move(step));
    cert.conclusion_step_id = 1;
    return cert;
}

ProofCertificate SimpleCertificateBuilder::build_refl(const ProofObligation& obligation) {
    ProofCertificate cert = make_base_certificate(obligation);

    ProofStep step;
    step.step_id = 1;
    step.rule = ProofRule::Refl;
    step.conclusion = obligation.proposition;

    cert.steps.push_back(std::move(step));
    cert.conclusion_step_id = 1;
    return cert;
}

ProofCertificate SimpleCertificateBuilder::build_int_compare_eval(const ProofObligation& obligation) {
    ProofCertificate cert = make_base_certificate(obligation);

    ProofStep step;
    step.step_id = 1;
    step.rule = ProofRule::IntCompareEval;
    step.conclusion = obligation.proposition;

    cert.steps.push_back(std::move(step));
    cert.conclusion_step_id = 1;
    return cert;
}

ProofCertificate SimpleCertificateBuilder::build_interval_compare(const ProofObligation& obligation,
                                                                  const Proposition& range) {
    ProofCertificate cert = make_base_certificate(obligation);

    ProofStep range_step;
    range_step.step_id = 1;
    range_step.rule = ProofRule::Assumption;
    range_step.conclusion = range;
    range_step.label = "interval_range";

    ProofStep cmp_step;
    cmp_step.step_id = 2;
    cmp_step.rule = ProofRule::IntervalCompare;
    cmp_step.conclusion = obligation.proposition;
    cmp_step.premises = {1};

    cert.declared_assumptions.push_back("interval_range");
    cert.steps.push_back(std::move(range_step));
    cert.steps.push_back(std::move(cmp_step));
    cert.conclusion_step_id = 2;
    return cert;
}

ProofCertificate SimpleCertificateBuilder::build_and_intro(const ProofObligation& obligation,
                                                           const std::vector<ProofStep>& lhs_steps,
                                                           std::uint64_t lhs_conclusion_id,
                                                           const std::vector<ProofStep>& rhs_steps,
                                                           std::uint64_t rhs_conclusion_id) {
    ProofCertificate cert = make_base_certificate(obligation);

    for (const ProofStep& step : lhs_steps) {
        cert.steps.push_back(step);
    }
    for (const ProofStep& step : rhs_steps) {
        cert.steps.push_back(step);
    }

    ProofStep and_step;
    and_step.step_id = next_available_step_id(cert.steps);
    and_step.rule = ProofRule::AndIntro;
    and_step.conclusion = obligation.proposition;
    and_step.premises = {lhs_conclusion_id, rhs_conclusion_id};

    cert.conclusion_step_id = and_step.step_id;
    cert.steps.push_back(std::move(and_step));
    return cert;
}

} // namespace nirq::nve::proof
