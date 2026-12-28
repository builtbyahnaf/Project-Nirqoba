// NVE Phase 8.4 (1.207-beta) resource guarantees verifier.
//
// ResourceGuaranteesVerifier performs opt-in static verification of explicit
// resource constraints declared via `@budget`, `@deadline`, `@lock_order`, and
// `lib/std/resource.nrqba` (`budget`, `deadline`, `tmr<T>`).
//
// Ordinary programs with no resource annotations and no use of the resource API
// return immediately with zero analysis work, zero diagnostics, zero metadata,
// and zero runtime overhead.
//
// Diagnostic policy:
//   - Contradicted explicit guarantees (e.g., static allocation exceeding a
//     declared @budget, caller deadline tighter than callee deadline,
//     @budget("recursion", 0) on a recursive function, reversed @lock_order,
//     function ceiling looser than module ceiling) always fail closed with
//     NRQ3064 regardless of advisory/enforce policy or --ignore-warnings.
//   - Unproven or unsupported obligations (e.g., dynamic allocation size under
//     a static budget, unbounded loop under @budget("exec", N), recursive
//     cycle without @budget("recursion", N), unresolved indirect call) emit
//     NRQ4112 (High security advisory) under default `advisory` policy and
//     NRQ3064 under `enforce` policy.
//
// Limitations:
//   - Does NOT prove general termination, liveness, universal deadlock freedom,
//     OS scheduling guarantees, or universal resource bounds across arbitrary
//     FFI, allocator, or unmodeled synchronization code.
#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Frontend/Ast.h"
#include "nirqoba/NVE/Policy.h"

namespace nirq {
namespace nve {

class ResourceGuaranteesVerifier {
 public:
  ResourceGuaranteesVerifier(
      DiagnosticEngine& diagnostics,
      std::unordered_map<std::string, const FunctionDecl*> symbol_declarations,
      std::unordered_map<const FunctionDecl*, std::string> declaration_symbols);
  ~ResourceGuaranteesVerifier();

  ResourceGuaranteesVerifier(const ResourceGuaranteesVerifier&) = delete;
  ResourceGuaranteesVerifier& operator=(const ResourceGuaranteesVerifier&) =
      delete;

  void set_policy(NvePolicy policy);

  // Runs resource verification across the provided programs if any opts in.
  // Returns the number of findings/obligations checked.
  std::size_t run(std::vector<Program*> programs);

  std::size_t functions_analyzed() const;
  std::size_t contradictions_reported() const;
  std::size_t advisories_reported() const;
  std::size_t recursion_cycles_found() const;
  std::size_t lock_violations_found() const;
  double elapsed_milliseconds() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace nve
}  // namespace nirq
