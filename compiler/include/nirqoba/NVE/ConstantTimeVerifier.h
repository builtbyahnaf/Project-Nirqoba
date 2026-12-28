// NVE Phase 11 (1.221-beta) constant-time verifier.
//
// Opt-in via function/module `@constant_time`. Under the annotation this
// verifier tracks explicitly classified secret values (Phase 8.2
// `secret.classify`) through assignments, expressions, direct-call arguments
// and returns, and reports secret-dependent branches, indexes, loop bounds and
// timing-sensitive sinks. Detected source-level risks are errors (NRQ3067);
// unsupported operations, unknown/external/indirect calls that receive secret
// data, variable-latency arithmetic and recursion are unproven: advisory
// NRQ4115 by default and NRQ3067 under enforce. It adds no runtime checks or
// metadata and makes no machine-level constant-time claim.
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

class ConstantTimeVerifier {
 public:
  ConstantTimeVerifier(
      DiagnosticEngine& diagnostics,
      std::unordered_map<std::string, const FunctionDecl*> symbol_declarations,
      std::unordered_map<const FunctionDecl*, std::string>
          declaration_symbols);
  ~ConstantTimeVerifier();

  ConstantTimeVerifier(const ConstantTimeVerifier&) = delete;
  ConstantTimeVerifier& operator=(const ConstantTimeVerifier&) = delete;

  void set_policy(NvePolicy policy);
  std::size_t run(std::vector<Program*> programs);

  std::size_t functions_analyzed() const;
  std::size_t contradictions_reported() const;
  std::size_t advisories_reported() const;
  std::size_t timing_risks_detected() const;
  double elapsed_milliseconds() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace nve
}  // namespace nirq
