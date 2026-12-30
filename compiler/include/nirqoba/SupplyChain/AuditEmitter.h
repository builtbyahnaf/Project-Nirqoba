// Compiler-side supply-chain audit emission (S6, 1.262-beta).
//
// Wraps nrq_audit_emit_compiler_event and turns its result into an explicit
// delivery status. Audit failure is never silently treated as success: a
// configured sink that rejects a record always fails the operation, and an
// unconfigured sink fails when the active policy requires audit delivery.
// Only non-secret labels (event, reason, operation, resource digest input and
// correlation) reach this layer; raw keys and credentials never do.
#pragma once

#include <cstdint>
#include <string>

namespace nirq::supplychain {

enum class AuditDelivery {
  Unconfigured,  // no audit sink is configured; no record was written
  Recorded,      // a configured sink accepted the record
  Failed,        // invalid call or configured sink rejected the record
};

struct AuditOutcome {
  AuditDelivery delivery = AuditDelivery::Unconfigured;
  int32_t code = 0;
};

// Emits one compiler-origin audit event. The resource argument is hashed by
// the audit runtime before persistence; pass a path or stable identifier,
// never a secret.
AuditOutcome emit_compiler_event(const char* event, const char* outcome,
                                 const char* reason, const char* operation,
                                 const std::string& resource,
                                 const std::string& correlation,
                                 int64_t detail);

// Applies the audit-delivery rule for a supply-chain decision. Returns false
// and fills error when a configured sink failed, or when the sink was
// unconfigured and require_audit is true.
bool audit_policy_satisfied(const AuditOutcome& outcome, bool require_audit,
                            const std::string& what, std::string& error);

}  // namespace nirq::supplychain
