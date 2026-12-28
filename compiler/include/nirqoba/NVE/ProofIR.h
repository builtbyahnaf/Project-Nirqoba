#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace nirq::nve::proof {

// Verification outcome produced by the independent proof checker.
enum class ProofStatus {
    Proven,
    Disproven,
    Unproven,
    Unsupported,
    InvalidCertificate,
    ResourceLimit,
};

std::string_view proof_status_name(ProofStatus status);
bool parse_proof_status(std::string_view text, ProofStatus& out);
int proof_status_exit_code(ProofStatus status);

// Logical and arithmetic proposition node kinds.
enum class PropKind {
    BoolConst,
    IntConst,
    Var,
    Not,
    And,
    Or,
    Implies,
    Iff,
    Eq,
    Ne,
    Lt,
    Le,
    Gt,
    Ge,
    InRange,
    // Quantified propositions are representable so unsupported obligations can
    // be reported distinctly as ProofStatus::Unsupported instead of malformed.
    ForAll,
    Exists,
};

std::string_view prop_kind_name(PropKind kind);
bool parse_prop_kind(std::string_view text, PropKind& out);

struct Proposition {
    // Hard safety cap applied by depth() to guard against stack overflow or
    // runaway traversal on adversarial inputs.
    static constexpr std::size_t kHardMaxDepth = 1024;

    PropKind kind = PropKind::BoolConst;
    bool bool_val = false;
    std::int64_t int_val = 0;
    std::int64_t range_lo = 0;
    std::int64_t range_hi = 0;
    std::string name; // Used for Var and InRange variable name.
    std::vector<Proposition> children;

    static Proposition make_bool(bool value);
    static Proposition make_int(std::int64_t value);
    static Proposition make_var(std::string var_name);
    static Proposition make_not(Proposition operand);
    static Proposition make_binary(PropKind kind, Proposition lhs, Proposition rhs);
    static Proposition make_in_range(std::string var_name, std::int64_t lo, std::int64_t hi);

    bool equals(const Proposition& other) const;
    std::size_t depth() const;
    std::string canonical_string() const;
    std::string sha256() const;
};

// Inference rules accepted by the standalone proof kernel.
enum class ProofRule {
    Assumption,
    Axiom,
    TrueIntro,
    Refl,
    AndIntro,
    AndElimLeft,
    AndElimRight,
    OrIntroLeft,
    OrIntroRight,
    ImpliesElim,
    ImpliesIntro,
    OrElim,
    NotIntro,
    NotElim,
    DoubleNegElim,
    ExFalso,
    IntCompareEval,
    IntervalEntails,
    IntervalCompare,
    DependencyRef,
};

std::string_view proof_rule_name(ProofRule rule);
bool parse_proof_rule(std::string_view text, ProofRule& out);

struct ProofStep {
    std::uint64_t step_id = 0;
    ProofRule rule = ProofRule::Assumption;
    Proposition conclusion;
    std::vector<std::uint64_t> premises; // Earlier step IDs.
    std::uint64_t discharged_step_id = 0; // Optional; used by ImpliesIntro.
    std::string label; // Assumption, Axiom, or DependencyRef target obligation ID.
    std::string ref_prop_sha256; // DependencyRef expected proposition SHA-256.
};

struct ProofObligation {
    std::string obligation_id; // Stable content-derived ID (never pointer/unstable index).
    Proposition proposition;
    std::string source_file;
    std::uint32_t source_line = 0;
    std::uint32_t source_column = 0;
    std::string origin_kind; // e.g., "nve-contract", "nve-memory", "nve-resource", "manual".
    std::vector<std::string> dependency_ids;
    std::string spec_sha256;
};

struct ProofCertificate {
    std::string format_version = "NVE-PROOF-V1";
    std::string obligation_id;
    std::string generator_kind = "unknown"; // ALWAYS treated as untrusted by the checker.
    std::vector<ProofStep> steps;
    std::uint64_t conclusion_step_id = 0;
    std::vector<std::string> declared_assumptions;
    std::vector<std::string> declared_axioms;
    std::vector<std::string> dependencies;
    std::string integrity_sha256; // Filled by serializer; verified on load.
};

struct CheckerLimits {
    std::size_t max_steps = 4096;
    std::size_t max_prop_depth = 64;
    std::size_t max_cert_bytes = 1024 * 1024; // 1 MiB.
    std::size_t max_dependencies = 256;
    std::size_t max_dep_depth = 32;
};

struct TrustReport {
    ProofStatus status = ProofStatus::Unproven;
    std::string checker_id = "nirqoba-proof-kernel-v1";
    std::string obligation_id;
    std::string proposition;
    std::string origin_kind;
    std::string spec_sha256;
    std::string generator_kind;
    bool generator_trusted = false; // ALWAYS false.
    std::vector<std::string> trusted_assumptions;
    std::vector<std::string> trusted_axioms;
    std::vector<std::string> dependencies_used;
    std::vector<std::string> unresolved_obligations;
    std::vector<std::string> tcb_components;
    std::string detail;
    std::string spec_validity_note;

    std::string format_text() const;
    std::string format_json() const;
};

} // namespace nirq::nve::proof
