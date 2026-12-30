// runtime/src/resilience_recovery.cpp
// S9 recovery classification and security-preserving authority gates.
// Recovery policy never grants authority, extends a lease, restores a revoked
// key/session, or bypasses audit. It only classifies safe actions and checks
// whether current S2/S4/S5/S8 authority is still active.

#include "nirqoba/runtime/resilience.h"

#include <cstdint>

#include "nirqoba/runtime/audit.h"
#include "nirqoba/runtime/capability.h"
#include "nirqoba/runtime/crypto.h"
#include "nirqoba/runtime/ipc.h"
#include "resilience_internal.h"

namespace {

int32_t deny_with_audit(const char* domain, const char* reason, int32_t code) {
  const int32_t emit_status = nirq::resilience::emit_event(
      "runtime.resilience_authority_rejected", "denied", reason,
      "recovery.authority", domain, static_cast<int64_t>(code));
  if (nirq::resilience::audit_blocks(emit_status)) {
    return -NRQ_RESILIENCE_ERR_AUDIT;
  }
  return code;
}

bool valid_category(int32_t category) {
  return category >= NRQ_RESILIENCE_CATEGORY_NONE &&
         category <= NRQ_RESILIENCE_CATEGORY_SUPERVISION;
}

bool transient_category(int32_t category) {
  switch (category) {
    case NRQ_RESILIENCE_CATEGORY_DEADLINE:
    case NRQ_RESILIENCE_CATEGORY_EXHAUSTED:
    case NRQ_RESILIENCE_CATEGORY_ALLOCATION:
    case NRQ_RESILIENCE_CATEGORY_IO:
    case NRQ_RESILIENCE_CATEGORY_IPC:
    case NRQ_RESILIENCE_CATEGORY_TASK:
    case NRQ_RESILIENCE_CATEGORY_UNAVAILABLE:
      return true;
    default:
      return false;
  }
}

int32_t check_capability(const void* handle) {
  const int32_t status = nrq_cap_status(const_cast<void*>(handle));
  if (status == 0) return 0;
  if (status == -NRQ_CAP_ERR_REVOKED) {
    return deny_with_audit("capability", "revoked",
                           -NRQ_RESILIENCE_ERR_REVOKED);
  }
  if (status == -NRQ_CAP_ERR_EXPIRED) {
    return deny_with_audit("capability", "expired",
                           -NRQ_RESILIENCE_ERR_EXPIRED);
  }
  if (status == -NRQ_CAP_ERR_DENIED) {
    return deny_with_audit("capability", "denied",
                           -NRQ_RESILIENCE_ERR_REVOKED);
  }
  if (status == -NRQ_CAP_ERR_RELEASED) {
    return deny_with_audit("capability", "released",
                           -NRQ_RESILIENCE_ERR_STATE);
  }
  if (status == -NRQ_CAP_ERR_AUDIT) {
    return -NRQ_RESILIENCE_ERR_AUDIT;
  }
  if (status == -NRQ_CAP_ERR_UNSUPPORTED) {
    return -NRQ_RESILIENCE_ERR_UNSUPPORTED;
  }
  return deny_with_audit("capability", "invalid_or_changed",
                         -NRQ_RESILIENCE_ERR_STATE);
}

int32_t check_crypto_key(const void* handle) {
  const int32_t status = nrq_crypto_key_status(handle);
  if (status == NRQ_CRYPTO_KEY_STATUS_ACTIVE) return 0;
  if (status == NRQ_CRYPTO_KEY_STATUS_EXPIRED) {
    return deny_with_audit("crypto_key", "expired",
                           -NRQ_RESILIENCE_ERR_EXPIRED);
  }
  if (status == NRQ_CRYPTO_KEY_STATUS_REVOKED) {
    return deny_with_audit("crypto_key", "revoked",
                           -NRQ_RESILIENCE_ERR_REVOKED);
  }
  if (status == NRQ_CRYPTO_KEY_STATUS_DESTROYED) {
    return deny_with_audit("crypto_key", "destroyed",
                           -NRQ_RESILIENCE_ERR_STATE);
  }
  return deny_with_audit("crypto_key", "invalid",
                         -NRQ_RESILIENCE_ERR_INVALID);
}

int32_t check_ipc_session(const void* handle) {
  uint32_t flags = 0;
  int32_t last_error = 0;
  const int32_t status = nrq_ipc_session_status(
      handle, &flags, nullptr, nullptr, nullptr, &last_error);
  if (status != 0) {
    return deny_with_audit("ipc_session", "invalid",
                           -NRQ_RESILIENCE_ERR_INVALID);
  }
  if ((flags & NRQ_IPC_STATUS_REVOKED) != 0) {
    return deny_with_audit("ipc_session", "revoked",
                           -NRQ_RESILIENCE_ERR_REVOKED);
  }
  if ((flags & NRQ_IPC_STATUS_EXPIRED) != 0) {
    return deny_with_audit("ipc_session", "expired",
                           -NRQ_RESILIENCE_ERR_EXPIRED);
  }
  if ((flags & (NRQ_IPC_STATUS_CLOSED | NRQ_IPC_STATUS_PEER_CLOSED |
                NRQ_IPC_STATUS_FAILED)) != 0 ||
      (flags & NRQ_IPC_STATUS_ESTABLISHED) == 0) {
    return deny_with_audit("ipc_session", "not_established",
                           -NRQ_RESILIENCE_ERR_STATE);
  }
  (void)last_error;
  return 0;
}

int32_t check_audit() {
  if (nrq_audit_available() == 0) {
    return deny_with_audit("audit", "unsupported",
                           -NRQ_RESILIENCE_ERR_UNSUPPORTED);
  }
  uint32_t flags = 0;
  uint64_t records = 0;
  uint64_t dropped_mandatory = 0;
  uint64_t dropped_optional = 0;
  uint64_t anchor_seq = 0;
  uint32_t rotation_count = 0;
  int32_t last_error = 0;
  if (nrq_audit_status_scalars(&flags, &records, &dropped_mandatory,
                               &dropped_optional, &last_error, &anchor_seq,
                               &rotation_count) != NRQ_AUDIT_OK) {
    return deny_with_audit("audit", "unavailable",
                           -NRQ_RESILIENCE_ERR_UNAVAILABLE);
  }
  (void)records;
  (void)dropped_optional;
  (void)anchor_seq;
  (void)rotation_count;
  if ((flags & NRQ_AUDIT_STATUS_CONFIGURED) == 0 ||
      (flags & NRQ_AUDIT_STATUS_CLOSED) != 0) {
    return deny_with_audit("audit", "not_configured",
                           -NRQ_RESILIENCE_ERR_UNAVAILABLE);
  }
  if ((flags & NRQ_AUDIT_STATUS_DEGRADED) != 0 ||
      dropped_mandatory != 0 || last_error != NRQ_AUDIT_OK) {
    return deny_with_audit("audit", "degraded_or_delivery_failed",
                           -NRQ_RESILIENCE_ERR_AUDIT);
  }
  return 0;
}

}  // namespace

extern "C" {

int32_t nrq_resilience_recovery_plan(int32_t execution_state,
                                     int32_t failure_category,
                                     int32_t idempotent,
                                     int32_t security_sensitive,
                                     int32_t* out_action,
                                     uint32_t* out_flags) {
  if (out_action == nullptr || out_flags == nullptr) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  if (execution_state < NRQ_RESILIENCE_EXEC_NOT_STARTED ||
      execution_state > NRQ_RESILIENCE_EXEC_UNKNOWN ||
      !valid_category(failure_category) || (idempotent != 0 && idempotent != 1) ||
      (security_sensitive != 0 && security_sensitive != 1)) {
    return -NRQ_RESILIENCE_ERR_INVALID;
  }
  int32_t action = NRQ_RESILIENCE_RECOVERY_ESCALATE;
  uint32_t flags = NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUDIT;

  if (failure_category == NRQ_RESILIENCE_CATEGORY_NONE) {
    action = NRQ_RESILIENCE_RECOVERY_NONE;
    flags = 0;
    *out_action = action;
    *out_flags = flags;
    return 0;
  }

  // Explicit cancellation is a decision, never a transient retry signal.
  if (failure_category == NRQ_RESILIENCE_CATEGORY_CANCELLED) {
    action = NRQ_RESILIENCE_RECOVERY_ESCALATE;
    flags = NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUDIT;
    if (security_sensitive != 0) {
      flags |= NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUTHORITY;
    }
    *out_action = action;
    *out_flags = flags;
    return 0;
  }

  // Security-relevant failures and recovery of security-sensitive operations
  // always require an explicit authority check. They are never silently
  // restored by retrying or restarting a task.
  if (security_sensitive != 0 ||
      failure_category == NRQ_RESILIENCE_CATEGORY_SECURITY) {
    flags |= NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUTHORITY |
             NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUDIT;
    if (execution_state == NRQ_RESILIENCE_EXEC_NOT_STARTED) {
      action = NRQ_RESILIENCE_RECOVERY_REAUTHORIZE;
      flags |= NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_NEW_TASK;
    } else {
      action = NRQ_RESILIENCE_RECOVERY_ESCALATE;
    }
    *out_action = action;
    *out_flags = flags;
    return 0;
  }

  // Side effects that may have partially or fully executed, or whose execution
  // state is unknown, are never retried automatically - even when the operation
  // was declared idempotent. The idempotency declaration is caller context for
  // an explicit recovery decision, not an automatic retry permission.
  if (execution_state != NRQ_RESILIENCE_EXEC_NOT_STARTED) {
    action = NRQ_RESILIENCE_RECOVERY_ESCALATE;
    flags = NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUDIT;
    if (failure_category == NRQ_RESILIENCE_CATEGORY_IPC) {
      flags |= NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUTHORITY;
    }
    *out_action = action;
    *out_flags = flags;
    return 0;
  }

  if (!transient_category(failure_category)) {
    action = NRQ_RESILIENCE_RECOVERY_ESCALATE;
    flags = NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUDIT;
    if (failure_category == NRQ_RESILIENCE_CATEGORY_CORRUPT) {
      flags |= NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_NEW_TASK;
    }
    *out_action = action;
    *out_flags = flags;
    return 0;
  }

  // Known not to have executed and transient: a bounded, audited retry is
  // allowed. IPC still requires an authority/session check before retrying.
  action = NRQ_RESILIENCE_RECOVERY_RETRY;
  flags = NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUDIT |
          NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_BACKOFF |
          NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_NEW_TASK;
  if (failure_category == NRQ_RESILIENCE_CATEGORY_IPC) {
    flags |= NRQ_RESILIENCE_RECOVERY_FLAG_REQUIRES_AUTHORITY;
  }
  *out_action = action;
  *out_flags = flags;
  return 0;
}

int32_t nrq_resilience_authority_check(int32_t domain, const void* handle) {
  switch (domain) {
    case NRQ_RESILIENCE_DOMAIN_CAPABILITY:
      if (handle == nullptr) return -NRQ_RESILIENCE_ERR_INVALID;
      return check_capability(handle);
    case NRQ_RESILIENCE_DOMAIN_CRYPTO_KEY:
      if (handle == nullptr) return -NRQ_RESILIENCE_ERR_INVALID;
      return check_crypto_key(handle);
    case NRQ_RESILIENCE_DOMAIN_IPC_SESSION:
      if (handle == nullptr) return -NRQ_RESILIENCE_ERR_INVALID;
      return check_ipc_session(handle);
    case NRQ_RESILIENCE_DOMAIN_AUDIT:
      return check_audit();
    case NRQ_RESILIENCE_DOMAIN_SECRET:
      // S3 secret buffers are compile-time owned secure allocations with no
      // runtime authority handle. Recovery must acquire and release them
      // explicitly through S3; there is nothing to restore automatically.
      return deny_with_audit("secret", "no_runtime_handle",
                             -NRQ_RESILIENCE_ERR_UNSUPPORTED);
    case NRQ_RESILIENCE_DOMAIN_ISOLATION:
      // S7 isolated processes are never restarted by resilience policy; a new
      // isolated child must be launched with a fresh validated policy.
      return deny_with_audit("isolation", "no_auto_restart",
                             -NRQ_RESILIENCE_ERR_UNSUPPORTED);
    default:
      return -NRQ_RESILIENCE_ERR_INVALID;
  }
}

}  // extern "C"
