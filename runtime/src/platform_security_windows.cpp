// runtime/src/platform_security_windows.cpp
// Windows implementation of S10 process identity, token/privilege handling,
// platform capability queries and policy feature support.
#include "platform_security_internal.h"

#ifndef _WIN32
#  error "platform_security_windows.cpp is Windows-only."
#endif

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <bcrypt.h>
#include <sddl.h>

#include <cstdint>
#include <cstring>
#include <cwchar>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <unordered_map>
#include <vector>

#include "win32_utf.h"

namespace nirq::platform_security {
uint32_t platform_supported_features() {
  return NRQ_PLATFORM_FEATURE_RESTRICTED_TOKEN |
         NRQ_PLATFORM_FEATURE_LOW_INTEGRITY |
         NRQ_PLATFORM_FEATURE_STRIP_SENSITIVE_ENV |
         NRQ_PLATFORM_FEATURE_CLEAR_ENV |
         NRQ_PLATFORM_FEATURE_REQUIRE_ABS_IMAGE |
         NRQ_PLATFORM_FEATURE_STRICT_HANDLE_LIST;
}
}  // namespace nirq::platform_security

extern "C" {
int32_t nrq_platform_security_available(void) { return 1; }

int32_t nrq_platform_security_platform(void) { return NRQ_PLATFORM_WINDOWS; }

const char* nrq_platform_security_platform_name(void) { return "windows-x64"; }

uint32_t nrq_platform_security_guarantees(void) {
  return NRQ_PLATFORM_GUARANTEE_PROCESS_IDENTITY |
         NRQ_PLATFORM_GUARANTEE_TOKEN_DUPLICATION |
         NRQ_PLATFORM_GUARANTEE_RESTRICTED_TOKEN |
         NRQ_PLATFORM_GUARANTEE_LOW_INTEGRITY |
         NRQ_PLATFORM_GUARANTEE_EXPLICIT_IMAGE_PATH |
         NRQ_PLATFORM_GUARANTEE_HANDLE_INHERITANCE |
         NRQ_PLATFORM_GUARANTEE_ENV_FILTER |
         NRQ_PLATFORM_GUARANTEE_FILE_IDENTITY |
         NRQ_PLATFORM_GUARANTEE_REPARSE_REJECTION |
         NRQ_PLATFORM_GUARANTEE_SECURE_TEMP_FILE |
         NRQ_PLATFORM_GUARANTEE_RESTRICTED_PRIVILEGES;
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

const char* nrq_platform_feature_name(uint32_t bit) {
  switch (bit) {
    case NRQ_PLATFORM_FEATURE_RESTRICTED_TOKEN: return "restricted_token";
    case NRQ_PLATFORM_FEATURE_LOW_INTEGRITY: return "low_integrity";
    case NRQ_PLATFORM_FEATURE_STRIP_SENSITIVE_ENV: return "strip_sensitive_env";
    case NRQ_PLATFORM_FEATURE_CLEAR_ENV: return "clear_env";
    case NRQ_PLATFORM_FEATURE_REQUIRE_ABS_IMAGE: return "require_absolute_image";
    case NRQ_PLATFORM_FEATURE_STRICT_HANDLE_LIST: return "strict_handle_list";
    default: return "unknown";
  }
}
}  // extern "C"