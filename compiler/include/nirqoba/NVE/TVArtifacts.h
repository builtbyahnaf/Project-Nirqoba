#pragma once

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "nirqoba/NVE/TVEvidence.h"

namespace nirq::nve::tv {

struct FunctionSig {
  std::string name;
  std::string return_type;
  std::vector<std::string> param_types;
  bool is_extern = false;
  bool is_public = false;
  bool is_internal = false;
  std::string calling_convention = "ccc";
};

struct ObligationRecord {
  std::string function;
  std::string kind;
  std::string state;
  std::string contract;
  std::string scope;
  std::string trust;
  std::string text;

  bool operator==(const ObligationRecord& other) const;
};

struct AstClause {
  std::string function;  // Unqualified AST function name.
  std::string module;    // Enclosing AST module.
  std::string kind;      // require/assert/ensure/invariant/reject.
  std::string mode;      // static/runtime/hybrid/reject.
  std::string text;      // Normalized expression text.
};

// Observable summary extracted independently from one compiler artifact.
// Well-formedness and supported-subset membership are separate so the checker
// can distinguish malformed output (Disproven) from unmodeled constructs
// (Unsupported).
struct ArtifactSummary {
  ArtifactKind kind = ArtifactKind::Ast;
  bool well_formed = false;
  bool supported = true;
  std::string detail;

  // AST-specific
  std::vector<std::string> modules;
  std::string entry_module;
  std::map<std::string, std::string> function_module;
  std::set<std::string> struct_names;
  std::vector<AstClause> ast_clauses;

  // Functions: defined (with body) and declarations (extern/runtime/imports).
  // AST extern functions are stored in declarations (by qualified or raw name).
  std::map<std::string, FunctionSig> functions;
  std::map<std::string, FunctionSig> declarations;

  // Obligations and manifests at TIR/MLIR/LLVM boundaries.
  std::vector<ObligationRecord> obligations;
  std::string manifest;
  std::vector<ObligationRecord> manifest_records;
  std::map<std::string, std::string> function_obligation_attrs;

  // Call graph and runtime guard preservation.
  std::map<std::string, std::vector<std::string>> calls;
  std::map<std::string, std::size_t> guard_counts;
  std::map<std::string, std::size_t> guard_callee_counts;
  std::size_t total_guard_calls = 0;

  // Drop operation expansion (TIR).
  bool has_drop = false;
  std::vector<std::string> drop_release_callees;

  // LLVM-specific.
  std::string target_triple;
  std::string target_meta_triple;
  std::map<std::string, std::string> string_constants;
  std::vector<std::string> guard_strings;

  // Object/executable structural facts.
  std::uint16_t machine = 0;
  std::set<std::string> defined_symbols;
  std::set<std::string> undefined_symbols;
  std::vector<std::string> guard_markers;
  bool pe_entry_in_executable = false;
};

struct MlirViews {
  bool has_unlowered = false;
  bool has_lowered = false;
  ArtifactSummary unlowered;
  ArtifactSummary lowered;
};

struct ParsedArtifact {
  ArtifactKind kind = ArtifactKind::Ast;
  bool well_formed = false;
  bool supported = true;
  bool resource_limit = false;
  std::string error;
  ArtifactSummary summary;
  MlirViews mlir;
};

bool parse_artifact(ArtifactKind kind, std::string_view bytes,
                    const TVLimits& limits, ParsedArtifact& out);

bool parse_manifest(std::string_view manifest,
                    std::vector<ObligationRecord>& out, std::string& error);

// Normalizes scalar/pointer/array/struct types to a boundary-independent token.
// Returns empty when a type is outside the modeled subset.
std::string normalize_ast_type(std::string_view type,
                               const std::set<std::string>& structs);
std::string normalize_ir_type(std::string_view type);

// Normalizes source clause text for cross-stage comparison: strips balanced
// outer parentheses and whitespace outside quoted string literals, and maps
// AST `forbid` to obligation kind `reject`.
std::string normalize_clause_text(std::string_view text);
std::string normalize_clause_kind(std::string_view kind);

}  // namespace nirq::nve::tv
