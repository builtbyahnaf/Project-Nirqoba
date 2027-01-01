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

int32_t nrq_platform_token_current(void** out_token) {
  if (out_token != nullptr) *out_token = nullptr;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_token_duplicate(void* token, uint32_t desired_access,
                                     void** out_token) {
  (void)token;
  (void)desired_access;
  if (out_token != nullptr) *out_token = nullptr;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_token_restrict(void* token, uint32_t features,
                                    void** out_restricted) {
  (void)token;
  (void)features;
  if (out_restricted != nullptr) *out_restricted = nullptr;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_token_query(void* token, uint32_t* out_flags,
                                 uint32_t* out_integrity,
                                 uint32_t* out_privilege_count,
                                 uint32_t* out_group_count) {
  (void)token;
  if (out_flags != nullptr) *out_flags = 0;
  if (out_integrity != nullptr) *out_integrity = NRQ_PLATFORM_INTEGRITY_UNKNOWN;
  if (out_privilege_count != nullptr) *out_privilege_count = 0;
  if (out_group_count != nullptr) *out_group_count = 0;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_token_remove_privilege(void* token, const char* name,
                                            int32_t* out_changed) {
  (void)token;
  (void)name;
  if (out_changed != nullptr) *out_changed = 0;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_token_free(void* token) {
  (void)token;
  return 0;  // Idempotent no-op: no token handles exist on this platform.
}

int32_t nrq_platform_policy_create(void** out_policy) {
  if (out_policy != nullptr) *out_policy = nullptr;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_policy_free(void* policy) {
  (void)policy;
  return 0;
}

int32_t nrq_platform_policy_set_feature(void* policy, uint32_t feature,
                                        int32_t enabled) {
  (void)policy;
  (void)feature;
  (void)enabled;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_policy_require_feature(void* policy, uint32_t feature,
                                            int32_t required) {
  (void)policy;
  (void)feature;
  (void)required;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_policy_validate(const void* policy) {
  (void)policy;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_policy_effective(const void* policy,
                                      uint32_t* out_requested,
                                      uint32_t* out_effective,
                                      uint32_t* out_required) {
  (void)policy;
  if (out_requested != nullptr) *out_requested = 0;
  if (out_effective != nullptr) *out_effective = 0;
  if (out_required != nullptr) *out_required = 0;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_policy_unavailable(const void* policy,
                                        uint32_t* out_unavailable) {
  (void)policy;
  if (out_unavailable != nullptr) *out_unavailable = 0;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

const char* nrq_platform_policy_describe(const void* policy) {
  (void)policy;
  return "unsupported";
}

int32_t nrq_platform_process_spawn(void* command, const void* policy,
                                   void** out_process) {
  (void)command;
  (void)policy;
  if (out_process != nullptr) *out_process = nullptr;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_process_spawn_isolated(void* command,
                                            const void* platform_policy,
                                            const void* isolation_policy,
                                            void** out_process) {
  (void)command;
  (void)platform_policy;
  (void)isolation_policy;
  if (out_process != nullptr) *out_process = nullptr;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_process_applied_features(void* process,
                                              uint32_t* out_features) {
  (void)process;
  if (out_features != nullptr) *out_features = 0;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_process_is_restricted(void* process) {
  (void)process;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_environment_name_is_sensitive(const char* name) {
  (void)name;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_environment_name_is_loader(const char* name) {
  (void)name;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_file_open_secure(const char* path, uint32_t flags,
                                      void** out_file,
                                      NrqPlatformFileIdentity* out_identity) {
  (void)path;
  (void)flags;
  if (out_file != nullptr) *out_file = nullptr;
  if (out_identity != nullptr) *out_identity = NrqPlatformFileIdentity{};
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_file_open_verified(
    const char* path, const NrqPlatformFileIdentity* expected,
    void** out_file) {
  (void)path;
  (void)expected;
  if (out_file != nullptr) *out_file = nullptr;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_file_identity(void* file,
                                   NrqPlatformFileIdentity* out_identity) {
  (void)file;
  if (out_identity != nullptr) *out_identity = NrqPlatformFileIdentity{};
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_file_identity_path(
    const char* path, NrqPlatformFileIdentity* out_identity) {
  (void)path;
  if (out_identity != nullptr) *out_identity = NrqPlatformFileIdentity{};
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_file_read(void* file, void* buffer, int64_t max_bytes,
                               int64_t* out_read) {
  (void)file;
  (void)buffer;
  (void)max_bytes;
  if (out_read != nullptr) *out_read = 0;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_file_write(void* file, const void* data, int64_t len) {
  (void)file;
  (void)data;
  (void)len;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_file_duplicate(void* file, int32_t inheritable,
                                    void** out_duplicate) {
  (void)file;
  (void)inheritable;
  if (out_duplicate != nullptr) *out_duplicate = nullptr;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_file_is_inheritable(void* file,
                                         int32_t* out_inheritable) {
  (void)file;
  if (out_inheritable != nullptr) *out_inheritable = 0;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_file_close(void* file) {
  (void)file;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_file_free(void* file) {
  (void)file;
  return 0;
}

int32_t nrq_platform_temp_file_create(const char* directory, uint32_t flags,
                                      void** out_file,
                                      char* out_path_utf8,
                                      size_t out_path_capacity) {
  (void)directory;
  (void)flags;
  (void)out_path_utf8;
  (void)out_path_capacity;
  if (out_file != nullptr) *out_file = nullptr;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

int32_t nrq_platform_path_validate(const char* path, uint32_t flags) {
  (void)path;
  (void)flags;
  return -NRQ_PLATFORM_ERR_UNSUPPORTED;
}

}  // extern "C"