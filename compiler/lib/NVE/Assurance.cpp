#include "nirqoba/NVE/Assurance.h"

#include <sstream>

namespace nirq {

namespace nve {

const char* guarantee_class_name(GuaranteeClass guarantee) {
  switch (guarantee) {
    case GuaranteeClass::CompileTimeProven: return "compile_time_proven";
    case GuaranteeClass::CompileTimeRejected: return "compile_time_rejected";
    case GuaranteeClass::RuntimeEnforced: return "runtime_enforced";
    case GuaranteeClass::AssumedPrecondition: return "assumed_precondition";
    case GuaranteeClass::ExternalBoundary: return "external_boundary";
    case GuaranteeClass::AdvisoryUnproven: return "advisory_unproven";
    case GuaranteeClass::UnsupportedUnqualified:
      return "unsupported_unqualified";
    case GuaranteeClass::VacuouslyProven: return "vacuously_proven";
  }
  return "advisory_unproven";
}

GuaranteeClass classify_obligation(const Obligation& obligation) {
  if (!obligation.reachable) return GuaranteeClass::VacuouslyProven;
  if (obligation.trust == TrustClassification::External)
    return GuaranteeClass::ExternalBoundary;
  if (obligation.state == ProofState::Contradicted)
    return GuaranteeClass::CompileTimeRejected;
  if (obligation.trust == TrustClassification::Assumed)
    return GuaranteeClass::AssumedPrecondition;
  switch (obligation.state) {
    case ProofState::RuntimeEnforced: return GuaranteeClass::RuntimeEnforced;
    case ProofState::Proven: return GuaranteeClass::CompileTimeProven;
    case ProofState::Unsupported:
      return GuaranteeClass::UnsupportedUnqualified;
    case ProofState::Unproven: return GuaranteeClass::AdvisoryUnproven;
    case ProofState::Contradicted:
      return GuaranteeClass::CompileTimeRejected;
  }
  return GuaranteeClass::AdvisoryUnproven;
}

AssuranceInventory build_assurance_inventory(
    const std::vector<FunctionVerification>& verifications) {
  AssuranceInventory inventory;
  for (const FunctionVerification& function : verifications) {
    for (const Obligation& obligation : function.obligations) {
      ++inventory.total;
      switch (classify_obligation(obligation)) {
        case GuaranteeClass::CompileTimeProven:
          ++inventory.compile_time_proven;
          break;
        case GuaranteeClass::CompileTimeRejected:
          ++inventory.compile_time_rejected;
          break;
        case GuaranteeClass::RuntimeEnforced:
          ++inventory.runtime_enforced;
          break;
        case GuaranteeClass::AssumedPrecondition:
          ++inventory.assumed_precondition;
          break;
        case GuaranteeClass::ExternalBoundary:
          ++inventory.external_boundary;
          break;
        case GuaranteeClass::AdvisoryUnproven:
          ++inventory.advisory_unproven;
          break;
        case GuaranteeClass::UnsupportedUnqualified:
          ++inventory.unsupported_unqualified;
          break;
        case GuaranteeClass::VacuouslyProven:
          ++inventory.vacuously_proven;
          break;
      }
    }
  }
  return inventory;
}

std::string format_assurance_inventory(const AssuranceInventory& inventory) {
  std::ostringstream out;
  out << "assurance: proven=" << inventory.compile_time_proven
      << " rejected=" << inventory.compile_time_rejected
      << " runtime_enforced=" << inventory.runtime_enforced
      << " assumed=" << inventory.assumed_precondition
      << " external=" << inventory.external_boundary
      << " advisory=" << inventory.advisory_unproven
      << " unsupported=" << inventory.unsupported_unqualified
      << " vacuous=" << inventory.vacuously_proven;
  return out.str();
}

}  // namespace nve

}  // namespace nirq
