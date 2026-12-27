// NVE verification intermediate representation.
//
// Compiler-native, stage-independent records for verification obligations. An
// obligation is created by the static verification engine after Sema, copied
// into TIR, embedded in MLIR attributes and carried as LLVM named metadata.
// The canonical manifest encoding below is the durable identity used to detect
// an obligation that is dropped or changed by any pipeline stage.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "nirqoba/Diagnostics/SourceLocation.h"

namespace nirq {

namespace nve {

// The five proof states of NVE. RuntimeEnforced means static analysis could not
// establish the clause, so the compiler emitted a mandatory runtime guard in
// runtime/hybrid mode. It is not a static proof; trust in an assumed contract
// precondition is still recorded separately in TrustClassification.
enum class ProofState {
  Proven,
  Contradicted,
  Unproven,
  Unsupported,
  RuntimeEnforced,
};

enum class ObligationKind {
  Require,
  Assert,
  Ensure,
  Invariant,
  Reject,
};

// How an obligation or contract claim is justified:
//   Verified - established by the static engine or written by verified code
//   Assumed  - a precondition assumed inside a callee when the caller cannot
//              prove it; never counted as Proven
//   External - comes from an external/unverified boundary; never a proof
enum class TrustClassification {
  Verified,
  Assumed,
  External,
};

// One verification obligation. Field names are part of the durable manifest
// encoding; add new fields or obligation kinds at the end and bump the manifest
// version.
struct Obligation {
  std::uint64_t id = 0;
  ObligationKind kind = ObligationKind::Assert;
  std::string function_symbol;
  std::string function_name;
  // Location of the `require`/`assert` keyword; source_text is sliced from the
  // exact original source expression.
  SourceLocation location;
  std::string source_text;
  std::string type_info = "bool";
  // Human-readable path context where the obligation appears (entry, if-then,
  // while-body, ...). It records the control-flow shape, not a proof fact.
  std::string control_flow_context = "entry";
  // Earlier obligations whose established facts contributed to this proof.
  std::vector<std::uint64_t> dependencies;
  ProofState state = ProofState::Unproven;
  // Stable failure category. Empty for Proven; otherwise one of the categories
  // documented in docs/nve/SEMANTICS.md (contradicted, insufficient_information,
  // division_by_zero, overflow, unverified_call, unsupported_expression, ...).
  std::string failure_category;
  // Name of the reasoning rule that produced the state.
  std::string rule;
  // Relevant inferred values or ranges (for diagnostics).
  std::string inferred;
  std::string explanation;
  std::string guidance;
  // False when the obligation sits on a path the engine proved unreachable.
  bool reachable = true;
  // Stable contract identity carried through every compiler stage. It names
  // the clause (function text, kind, source span, and source digest) so an
  // obligation can be matched to its contract even if lowering reorders it.
  std::string contract_id;
  // Contract scope: "function", "scoped", "loop", "object", or "call-site".
  std::string contract_scope = "function";
  // Trust classification of this obligation. Assumptions are never proofs.
  TrustClassification trust = TrustClassification::Verified;
};

struct FunctionVerification {
  std::string function_symbol;
  std::string function_name;
  std::vector<Obligation> obligations;
  // Internal counter used while the engine assigns stable per-function ids.
  // It is not part of the manifest encoding.
  std::uint64_t next_obligation_id = 1;
};

struct VerificationSummary {
  std::size_t total = 0;
  std::size_t proven = 0;
  std::size_t contradicted = 0;
  std::size_t unproven = 0;
  std::size_t unsupported = 0;
  std::size_t runtime_enforced = 0;
};

VerificationSummary summarize_verifications(
    const std::vector<FunctionVerification>& functions);

std::string proof_state_name(ProofState state);
std::string obligation_kind_name(ObligationKind kind);
std::string trust_classification_name(TrustClassification trust);
bool parse_proof_state(const std::string& text, ProofState& state);
bool parse_obligation_kind(const std::string& text, ObligationKind& kind);
bool parse_trust_classification(const std::string& text,
                                TrustClassification& trust);
bool obligation_failed(const Obligation& obligation);

// Stable digest and canonical single-line manifest encoding. The encoding
// percent-encodes every field byte outside [A-Za-z0-9_.-] so separators and
// newlines cannot occur inside a field and the result is safe inside MLIR
// string attributes and LLVM metadata strings.
std::uint64_t fnv1a64(const std::string& text);
std::string encode_obligation_record(const Obligation& obligation);
std::string encode_manifest(const std::vector<FunctionVerification>& functions);
bool decode_manifest(const std::string& manifest,
                     std::vector<Obligation>& obligations);
std::string percent_decode(const std::string& encoded);

// Expected-to-actual manifest comparison used by pipeline integrity checks.
// Returns true when both encode the same obligations in the same order; when
// false, `difference` describes the first mismatch (missing, extra, changed).
bool compare_manifests(const std::string& expected, const std::string& actual,
                       std::string& difference);

}  // namespace nve

}  // namespace nirq
