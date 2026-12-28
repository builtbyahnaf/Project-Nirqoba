// NVE Phase 11 (1.221-beta) concurrency verifier.
//
// Opt-in via function/module `@concurrency`. The verifier models shared-state
// accesses from concurrent spawn/launch contexts, modeled locks and atomics,
// and interprocedural lock-order cycles. Definite contradictions are errors
// (NRQ3065) under every policy; unproven or unsupported obligations are
// advisory NRQ4113 under the default advisory policy and NRQ3065 under enforce.
// It adds no runtime checks or metadata.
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

class ConcurrencyVerifier {
 public:
  ConcurrencyVerifier(
      DiagnosticEngine& diagnostics,
      std::unordered_map<std::string, const FunctionDecl*> symbol_declarations,
      std::unordered_map<const FunctionDecl*, std::string> declaration_symbols);
  ~ConcurrencyVerifier();

  ConcurrencyVerifier(const ConcurrencyVerifier&) = delete;
  ConcurrencyVerifier& operator=(const ConcurrencyVerifier&) = delete;

  void set_policy(NvePolicy policy);
  std::size_t run(std::vector<Program*> programs);

  std::size_t functions_analyzed() const;
  std::size_t contradictions_reported() const;
  std::size_t advisories_reported() const;
  std::size_t races_detected() const;
  std::size_t lock_cycles_detected() const;
  double elapsed_milliseconds() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace nve
}  // namespace nirq

