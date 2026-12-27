// NVE Phase 8.1 (1.189-beta) memory-safety integration.
//
// MemorySafetyVerifier extends the NVE static verification pipeline over the
// HMMM/CDMM ownership model that Sema and TIR already implement. It analyses
// only functions that already carry an NVE verification record (functions
// with at least one verify clause), appends memory-safety obligations to that
// same FunctionVerification table, and leaves ordinary programs with no
// clauses untouched: no obligations, no metadata, no diagnostics.
//
// Proof states reuse the NVE vocabulary:
//   Proven          - established by the static memory analysis
//   Contradicted    - the analysis proves the access is unsafe
//   Unproven        - the analysis cannot establish the property (static mode
//                     error; never accepted as safe)
//   Unsupported     - the access crosses a boundary the analysis does not
//                     model (external/indirect call, unknown construct)
//   RuntimeEnforced - runtime/hybrid mode only: a mandatory guard bound to the
//                     protected operation checks the property at run time
//
// Nullability and bounds obligations with a statically known bound may become
// RuntimeEnforced in a runtime/hybrid function; every other unproven or
// unsupported memory obligation remains a compile-time error.
#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Frontend/Ast.h"

namespace nirq {

namespace nve {

class MemorySafetyVerifier {
 public:
  // `symbol_declarations` maps the link symbol a CallExpr records in
  // `resolved_symbol()` to the declaration Sema checked.
  MemorySafetyVerifier(
      DiagnosticEngine& diagnostics,
      std::unordered_map<std::string, const FunctionDecl*> symbol_declarations,
      std::unordered_map<const FunctionDecl*, std::string> declaration_symbols);
  ~MemorySafetyVerifier();

  MemorySafetyVerifier(const MemorySafetyVerifier&) = delete;
  MemorySafetyVerifier& operator=(const MemorySafetyVerifier&) = delete;

  // Appends memory-safety obligations to each function that already carries a
  // verification record. Returns the number of obligations generated.
  std::size_t run(std::vector<Program*> programs);

  std::size_t functions_analyzed() const;
  std::size_t obligations_generated() const;
  std::size_t runtime_enforced() const;
  double elapsed_milliseconds() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace nve

}  // namespace nirq
