// Conservative static verification engine for NVE 1.159-beta.
//
// The engine runs after Sema on a fully type-checked AST. It evaluates every
// `require` and `assert` clause in a strict static `verify` block, records a
// durable obligation for each clause in the Program's verification table, and
// reports a structured diagnostic for each obligation it cannot prove.
//
// The engine never treats an unproven condition, an unsupported expression, or
// an unverified function as true. Proof states are exactly Proven,
// Contradicted, Unproven, and Unsupported.
#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Frontend/Ast.h"
#include "nirqoba/NVE/VerificationIR.h"

namespace nirq {

namespace nve {

class StaticVerifier {
 public:
  // `symbol_declarations` maps the link symbol a CallExpr records in
  // `resolved_symbol()` to the declaration Sema checked. It includes functions
  // from every module of the compilation.
  StaticVerifier(
      DiagnosticEngine& diagnostics,
      std::unordered_map<std::string, const FunctionDecl*> symbol_declarations,
      std::unordered_map<const FunctionDecl*, std::string> declaration_symbols);
  ~StaticVerifier();

  StaticVerifier(const StaticVerifier&) = delete;
  StaticVerifier& operator=(const StaticVerifier&) = delete;

  // Analyzes every concrete function in `programs` that contains a verify
  // clause. Results are stored in each Program's verification table.
  VerificationSummary run(std::vector<Program*> programs);

  // Removes cached summaries for `function_symbol` and every summary that
  // depends on it. The engine also checks definition/dependency fingerprints
  // on every lookup, so an AST change invalidates a stale entry automatically.
  void invalidate_summary(const std::string& function_symbol);

  std::size_t summary_cache_hits() const;
  std::size_t summary_cache_misses() const;
  std::size_t summaries_computed() const;
  std::size_t summary_invalidations() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace nve

}  // namespace nirq
