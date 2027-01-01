// runtime/src/platform_security_unsupported.cpp
// Non-Windows S10 platform-security ABI. This build deliberately provides no
// partial or emulated privilege boundary: every operation fails closed with
// -NRQ_PLATFORM_ERR_UNSUPPORTED and the capability queries report no
// guarantees. Linux is not qualified for S10 until the mechanisms are
// implemented and tested natively; callers must not assume Windows behavior.
#include "nirqoba/runtime/platform_security.h"

extern "C" {

int32_t nrq_platform_security_available(void) { return 0; }

int32_t nrq_platform_security_platform(void) {
#if defined(__linux__)
  return NRQ_PLATFORM_LINUX;
#else
  return NRQ_PLATFORM_UNKNOWN;
#endif
}

uint32_t nrq_platform_security_guarantees(void) { return 0; }

const char* nrq_platform_security_platform_name(void) {
#if defined(__linux__)
  return "linux-unsupported";
#else
  return "unsupported";
#endif
}

const char* nrq_platform_error_name(int32_t code) {
  switch (code < 0 ? -code : code) {
    case NRQ_PLATFORM_ERR_INVALID: return "invalid";
    case NRQ_PLATFORM_ERR_UNSUPPORTED: return "unsupported";
    case NRQ_PLATFORM_ERR_DENIED: return "denied";
    case NRQ_PLATFORM_ERR_POLICY: return "policy";
    case NRQ_PLATFORM_ERR_STATE: return "state";
    case NRQ_PLATFORM_ERR_AUDIT: return "audit";
    case NRQ_PLATFORM_ERR_STALE: return "stale";
    case NRQ_PLATFORM_ERR_REPARSE: return "reparse";
    case NRQ_PLATFORM_ERR_UNSAFE_ENV: return "unsafe_env";
    default: return "other";
  }
}

const char* nrq_platform_feature_name(uint32_t feature_bit) {
  switch (feature_bit) {
    case NRQ_PLATFORM_FEATURE_RESTRICTED_TOKEN: return "restricted_token";
    case NRQ_PLATFORM_FEATURE_LOW_INTEGRITY: return "low_integrity";
    case NRQ_PLATFORM_FEATURE_STRIP_SENSITIVE_ENV:
      return "strip_sensitive_env";
    case NRQ_PLATFORM_FEATURE_CLEAR_ENV: return "clear_env";
    case NRQ_PLATFORM_FEATURE_REQUIRE_ABS_IMAGE:
      return "require_absolute_image";
    case NRQ_PLATFORM_FEATURE_STRICT_HANDLE_LIST: return "strict_handle_list";
    default: return "unknown";
  }
}

int32_t nrq_platform_identity_self(NrqPlatformIdentity* out_identity) {
  if (out_identity != nullptr) *out_identity = NrqPlatformIdentity{};
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_identity_query(uint64_t pid,
                                    NrqPlatformIdentity* out_identity) {
  (void)pid;
  if (out_identity != nullptr) *out_identity = NrqPlatformIdentity{};
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_identity_from_process(void* process,
                                           NrqPlatformIdentity* out_identity) {
  (void)process;
  if (out_identity != nullptr) *out_identity = NrqPlatformIdentity{};
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_identity_revalidate(
    const NrqPlatformIdentity* identity) {
  (void)identity;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_identity_equal(const NrqPlatformIdentity* a,
                                    const NrqPlatformIdentity* b) {
  (void)a;
  (void)b;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

}  // extern "C"