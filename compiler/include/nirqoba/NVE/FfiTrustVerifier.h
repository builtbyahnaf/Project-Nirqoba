// NVE Phase 12 — Compiler-integrated FFI, Dependency & Ecosystem Trust
// verifier.
//
// Runs after Phase 11 verifiers in the unified Sema pipeline. Inspects `extern`
// declarations and call sites against loaded explicit `NVE-FFI-CONTRACT-V1`
// contracts, `NVE-DEP-META-V1` dependency metadata, and the effective
// `TrustPolicy` (CLI > manifest > default).
//
// Under the default Advisory policy, unverified or explicitly-trusted FFI
// boundaries emit NRQ4116/NRQ4117 warnings carrying the exact AI-agent
// directive. Under Strict policy (or when a boundary is explicitly prohibited,
// fails ABI/ownership validation, or has malformed/mismatched metadata), the
// verifier reports NRQ3068/NRQ3069/NRQ3070 errors and fails closed.
#pragma once

#include <cstddef>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Frontend/Ast.h"
#include "nirqoba/NVE/DependencyMetadata.h"
#include "nirqoba/NVE/FfiContract.h"
#include "nirqoba/NVE/FfiTrust.h"
#include "nirqoba/NVE/Policy.h"

namespace nirq::nve {

class FfiTrustVerifier {
 public:
  FfiTrustVerifier(
      DiagnosticEngine& diagnostics,
      std::unordered_map<std::string, const FunctionDecl*> symbol_declarations,
      std::unordered_map<const FunctionDecl*, std::string> declaration_symbols);
  ~FfiTrustVerifier();

  FfiTrustVerifier(const FfiTrustVerifier&) = delete;
  FfiTrustVerifier& operator=(const FfiTrustVerifier&) = delete;

  void set_policy(NvePolicy policy);
  void set_trust_policy(ffi::TrustPolicy policy);
  void set_target_spec(ffi::AbiTargetSpec target);

  void register_contract(ffi::FfiContract contract);
  void register_dependency_metadata(ffi::DependencyMetadata metadata);

  // Returns the number of error diagnostics reported.
  std::size_t run(std::vector<Program*> programs);

  std::size_t extern_declarations_seen() const;
  std::size_t extern_calls_checked() const;
  std::size_t contracts_validated() const;
  std::size_t boundary_advisories() const;
  std::size_t trust_errors() const;
  std::size_t abi_errors() const;
  std::size_t metadata_errors() const;
  double elapsed_milliseconds() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace nirq::nve
