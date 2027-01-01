// runtime/src/platform_security_internal.h
// Shared policy representation, feature queries and audit bridge for S10.
#pragma once

#include "nirqoba/runtime/platform_security.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace nirq::platform_security {

struct Policy {
  uint32_t enabled = 0;
  uint32_t required = 0;
};

Policy* policy_from_handle(void* handle);
const Policy* policy_from_handle(const void* handle);

// Bitmask of NRQ_PLATFORM_FEATURE_* this compiled implementation can enforce.
uint32_t supported_features();
// Effective features for a requested mask: requested & supported.
uint32_t effective_features(uint32_t requested);
// Returns 0 or negative -NRQ_PLATFORM_ERR_* for an invalid policy, unknown
// feature bits, or a required feature unavailable on this build.
int32_t validate_policy(const Policy& policy);
// Effective feature mask (enabled & supported) for an already validated policy.
uint32_t effective_for(const Policy& policy);
std::string describe_policy(const Policy& policy);

bool env_name_is_sensitive(std::string_view name);
bool env_name_is_loader(std::string_view name);

// Emits one trusted runtime platform event through S5. Never pass raw paths,
// environment values, tokens or secrets; use stable labels or hashed values.
int32_t emit_event(const char* event, const char* outcome, const char* reason,
                   const char* operation, const char* resource,
                   const char* authority = "platform", int64_t detail = 0);
bool audit_blocks(int32_t emit_status);

// Platform-specific helpers implemented by platform_security_<platform>.cpp.
uint32_t platform_supported_features();

// Captures an identity from an already-open native process handle. Used by the
// process runtime so identity never relies on a caller-supplied PID alone.
bool identity_from_native_handle(void* native_process, uint64_t pid,
                                 NrqPlatformIdentity* out_identity);

// Creates a native launch token for the requested feature bits. The returned
// handle is owned by the caller and must be closed with CloseHandle. On
// success, applied receives the subset actually enforced and restricted is set
// when the token is a restricted version of the caller's token.
int32_t create_launch_token(uint32_t features, void** out_native_handle,
                            uint32_t* out_applied, bool* out_restricted);

}  // namespace nirq::platform_security