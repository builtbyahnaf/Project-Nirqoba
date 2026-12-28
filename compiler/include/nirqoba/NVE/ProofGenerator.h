#pragma once

// Proof-obligation bridge and untrusted candidate-generator boundary for
// Nirqoba NVE Phase 9 (Proof System & Independent Verification).
//
// NOT PART OF THE TRUSTED COMPUTING BASE (TCB).
//
// Every certificate, counterexample, confidence score, or assumption request
// produced or adapted here is strictly untrusted and MUST be independently
// verified by the standalone `ProofChecker` kernel.

#include <string>
#include <string_view>
#include <vector>

#include "nirqoba/NVE/ProofIR.h"
#include "nirqoba/NVE/VerificationIR.h"

namespace nirq::nve::proof {

// Bridges a compiler-native NVE `Obligation` into a standalone, content-
// addressed `ProofObligation`.
//
// - `obligation_id` is a stable content-derived SHA-256 identifier (never a
//   pointer address or unstable compiler index).
// - `source_file`, `source_line`, and `source_column` are copied explicitly
//   from `nve_ob.location`.
// - `origin_kind` is one of "nve-contract", "nve-memory", or "nve-resource".
// - `spec_sha256` commits to the canonical obligation specification content.
ProofObligation obligation_from_nve(const nirq::nve::Obligation& nve_ob);

// Untrusted candidate counterexample proposed by an external/AI generator.
// `validated` ALWAYS starts false and can only be flipped after independent
// evaluation outside this adapter.
struct CandidateCounterexample {
    std::string obligation_id;
    std::string description;
    std::string witness_json;
    bool validated = false;
    std::string generator_kind = "untrusted-ai";
};

// Untrusted candidate proof submission produced by an AI or heuristic solver.
// `claimed_proven`, `confidence_score`, and `requested_assumptions` are never
// trusted by the proof kernel and never alter verification status or context.
struct CandidateSubmission {
    std::string generator_kind = "untrusted-ai";
    ProofCertificate certificate;
    bool claimed_proven = false;
    double confidence_score = 0.0;
    std::vector<std::string> requested_assumptions;
};

// Purely untrusted sanitizer/adapter that prepares an AI-generated
// `CandidateSubmission` for independent verification by `ProofChecker`.
//
// Guarantees:
// - Always forces `generator_kind` to "untrusted-ai" (or preserves an existing
//   "untrusted-*" prefix).
// - Strips all candidate-declared assumptions and axioms; only host-supplied
//   CheckerContext allowlists can authorize premises for an AI candidate.
// - Never modifies `CheckerContext`.
// - Never suppresses failed obligations or promotes Unsupported to Proven.
class AiCandidateAdapter {
public:
    static ProofCertificate sanitize_candidate(const CandidateSubmission& submission);
    static bool is_trusted_generator(std::string_view generator_kind);
};

// Untrusted convenience builder for constructing well-formed
// `ProofCertificate` objects for simple supported inference rules.
// Every certificate emitted explicitly sets
// `generator_kind = "nirqoba-builder-untrusted"`.
class SimpleCertificateBuilder {
public:
    static ProofCertificate build_true_intro(const ProofObligation& obligation);
    static ProofCertificate build_refl(const ProofObligation& obligation);
    static ProofCertificate build_int_compare_eval(const ProofObligation& obligation);
    static ProofCertificate build_interval_compare(const ProofObligation& obligation,
                                                   const Proposition& range);
    static ProofCertificate build_and_intro(const ProofObligation& obligation,
                                            const std::vector<ProofStep>& lhs_steps,
                                            std::uint64_t lhs_conclusion_id,
                                            const std::vector<ProofStep>& rhs_steps,
                                            std::uint64_t rhs_conclusion_id);
};

} // namespace nirq::nve::proof
