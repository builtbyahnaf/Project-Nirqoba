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

// The four proof states of NVE 1.159-beta. There is deliberately no
// "assumed" or "runtime-enforced" state in this milestone.
enum class ProofState {
  Proven,
  Contradicted,
  Unproven,
  Unsupported,
};

enum class ObligationKind {
  Require,
  Assert,
};

// One verification obligation. Field names are part of the durable manifest
// encoding; add new fields at the end and bump the manifest version.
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
};

VerificationSummary summarize_verifications(
    const std::vector<FunctionVerification>& functions);

std::string proof_state_name(ProofState state);
std::string obligation_kind_name(ObligationKind kind);
bool parse_proof_state(const std::string& text, ProofState& state);
bool parse_obligation_kind(const std::string& text, ObligationKind& kind);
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
