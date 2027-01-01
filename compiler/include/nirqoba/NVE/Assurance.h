// NVE security assurance classification (1.287-beta, Phase S11).
//
// Compiler-native vocabulary over the existing verification records. It adds
// no parallel proof engine and no runtime mechanism: every class below is a
// deterministic view of an obligation's proof state, trust classification and
// reachability. The vocabulary keeps the assurance distinctions explicit:
//
//   CompileTimeProven      - proven false-of-violation by static analysis
//   CompileTimeRejected    - contradicted at compile time; compilation fails
//   RuntimeEnforced        - no static proof; a mandatory runtime guard runs
//   AssumedPrecondition    - trusted only as an assumed contract precondition;
//                            callers must discharge it, never a static proof
//   ExternalBoundary       - originates at an external/unverified boundary
//   AdvisoryUnproven       - static analysis could not prove it and no guard
//                            was requested; it is not an enforcement claim
//   UnsupportedUnqualified - outside the supported static analysis subset
//   VacuouslyProven        - proven only because the clause is unreachable
//
// Passing tests, audit records and manifests are not proofs; this module only
// classifies evidence that already exists in the verification table.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "nirqoba/NVE/VerificationIR.h"

namespace nirq {

namespace nve {

enum class GuaranteeClass {
  CompileTimeProven,
  CompileTimeRejected,
  RuntimeEnforced,
  AssumedPrecondition,
  ExternalBoundary,
  AdvisoryUnproven,
  UnsupportedUnqualified,
  VacuouslyProven,
};

// Stable lowercase name for reports and tests.
const char* guarantee_class_name(GuaranteeClass guarantee);

// Deterministic classification of one obligation. The order of rules is:
// unreachable -> external trust -> compile-time contradiction -> assumed trust
// -> runtime enforcement -> proven -> unsupported -> unproven.
GuaranteeClass classify_obligation(const Obligation& obligation);

// Counts per guarantee class over a set of function verification records.
struct AssuranceInventory {
  std::size_t total = 0;
  std::size_t compile_time_proven = 0;
  std::size_t compile_time_rejected = 0;
  std::size_t runtime_enforced = 0;
  std::size_t assumed_precondition = 0;
  std::size_t external_boundary = 0;
  std::size_t advisory_unproven = 0;
  std::size_t unsupported_unqualified = 0;
  std::size_t vacuously_proven = 0;
};

AssuranceInventory build_assurance_inventory(
    const std::vector<FunctionVerification>& verifications);

// Single deterministic summary line for verbose compiler output, for example:
// "assurance: proven=1 rejected=0 runtime_enforced=1 assumed=0 external=0
//  advisory=0 unsupported=0 vacuous=0".
std::string format_assurance_inventory(const AssuranceInventory& inventory);

}  // namespace nve

}  // namespace nirq
