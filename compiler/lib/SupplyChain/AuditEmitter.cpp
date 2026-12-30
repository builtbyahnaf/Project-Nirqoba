#include "nirqoba/SupplyChain/AuditEmitter.h"

#include "nirqoba/runtime/audit.h"

namespace nirq::supplychain {

AuditOutcome emit_compiler_event(const char* event, const char* outcome,
                                 const char* reason, const char* operation,
                                 const std::string& resource,
                                 const std::string& correlation,
                                 int64_t detail) {
  AuditOutcome result;
  const int32_t status = nrq_audit_emit_compiler_event(
      event, outcome, reason, operation, resource.c_str(), correlation.c_str(),
      detail);
  result.code = status;
  if (status == NRQ_AUDIT_OK) {
    result.delivery = AuditDelivery::Recorded;
  } else if (status == NRQ_AUDIT_ERR_NOT_CONFIGURED) {
    result.delivery = AuditDelivery::Unconfigured;
  } else {
    result.delivery = AuditDelivery::Failed;
  }
  return result;
}

bool audit_policy_satisfied(const AuditOutcome& outcome, bool require_audit,
                            const std::string& what, std::string& error) {
  error.clear();
  switch (outcome.delivery) {
    case AuditDelivery::Recorded:
      return true;
    case AuditDelivery::Unconfigured:
      if (!require_audit) return true;
      error = "supply-chain policy requires audit delivery for " + what +
              ", but no audit sink is configured";
      return false;
    case AuditDelivery::Failed:
      error = "audit delivery failed for " + what + " (status " +
              std::to_string(outcome.code) + "); the decision is not recorded";
      return false;
  }
  error = "unknown audit delivery state for " + what;
  return false;
}

}  // namespace nirq::supplychain
