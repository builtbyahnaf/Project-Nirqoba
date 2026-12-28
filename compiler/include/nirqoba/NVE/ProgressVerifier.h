// NVE Phase 11 (1.221-beta) progress, termination, liveness and timing verifier.
//
// Opt-in via function/module `@terminates`, function `@liveness("prop")`, and
// existing Phase 8.4 `@deadline(ms)` / `@budget("exec"|"recursion", N)`.
// Definite contradictions (literal non-exiting infinite loop, known modeled
// sleep/timeout bound exceeding @deadline, known loop trip count exceeding
// @budget("exec", N)) are errors (NRQ3066) under every policy. Unproven or
// unsupported obligations (unbounded loops, unknown/indirect/external calls,
// recursion without a structural decreasing measure, untimed blocking waits,
// dynamic durations) emit advisory NRQ4114 under the default advisory policy
// and NRQ3066 under enforce.
//
// Proven termination is structural and assumption-scoped: timed waits and
// with_timeout are treated as bounded only under the documented assumption that
// the timer/clock and scheduler make progress. The verifier does not prove
// general termination, temporal liveness properties, real-time deadlines, or
// anything about unmodeled FFI or OS behavior.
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

class ProgressVerifier {
 public:
  ProgressVerifier(
      DiagnosticEngine& diagnostics,
      std::unordered_map<std::string, const FunctionDecl*> symbol_declarations,
      std::unordered_map<const FunctionDecl*, std::string> declaration_symbols);
  ~ProgressVerifier();

  ProgressVerifier(const ProgressVerifier&) = delete;
  ProgressVerifier& operator=(const ProgressVerifier&) = delete;

  void set_policy(NvePolicy policy);
  std::size_t run(std::vector<Program*> programs);

  std::size_t functions_analyzed() const;
  std::size_t contradictions_reported() const;
  std::size_t advisories_reported() const;
  std::size_t termination_proven() const;
  std::size_t liveness_obligations_proven() const;
  std::size_t timing_violations() const;
  double elapsed_milliseconds() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace nve
}  // namespace nirq
