// runtime/include/nirqoba/runtime/platform_security.h
// Nirqoba S10 platform security and privilege-boundary ABI.
//
// This layer mediates a narrow, explicit set of operating-system security
// operations: durable process identity, token ownership and restriction,
// secure child-process creation, handle-based filesystem identity, reparse-point
// rejection, secure temporary files and environment filtering. It complements
// S2 capability mediation, S5 audit, S7 execution isolation, S8 secure IPC and
// S9 resilience; it does not replace them.
//
// Guarantees are platform-specific. Query nrq_platform_security_guarantees()
// and nrq_platform_security_platform() before relying on an optional mechanism.
// A required policy feature that the current build cannot enforce fails closed
// with -NRQ_PLATFORM_ERR_UNSUPPORTED. Windows x64 RelWithDebInfo is the
// qualified implementation; other platforms report unsupported explicitly.
//
// Return convention: 0 success; negative -NRQ_PLATFORM_ERR_* failure. Process
// creation returns positive native status codes for launch failures, matching
// nrq_process_spawn. No function logs raw secrets, environment values or token
// contents; audit resources are stable labels or hashed values.
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NRQ_PLATFORM_ERR_INVALID 1
#define NRQ_PLATFORM_ERR_UNSUPPORTED 2
#define NRQ_PLATFORM_ERR_DENIED 3
#define NRQ_PLATFORM_ERR_POLICY 4
#define NRQ_PLATFORM_ERR_STATE 5
#define NRQ_PLATFORM_ERR_AUDIT 6
#define NRQ_PLATFORM_ERR_STALE 7
#define NRQ_PLATFORM_ERR_REPARSE 8
#define NRQ_PLATFORM_ERR_UNSAFE_ENV 9

// Platform identifiers returned by nrq_platform_security_platform().
#define NRQ_PLATFORM_UNKNOWN 0
#define NRQ_PLATFORM_WINDOWS 1
#define NRQ_PLATFORM_LINUX 2

// Guarantee bits for the compiled implementation. These describe OS-enforced
// mechanisms that the runtime actually uses, not merely an API that looks
// restricted.
#define NRQ_PLATFORM_GUARANTEE_PROCESS_IDENTITY (1u << 0)
#define NRQ_PLATFORM_GUARANTEE_TOKEN_DUPLICATION (1u << 1)
#define NRQ_PLATFORM_GUARANTEE_RESTRICTED_TOKEN (1u << 2)
#define NRQ_PLATFORM_GUARANTEE_LOW_INTEGRITY (1u << 3)
#define NRQ_PLATFORM_GUARANTEE_EXPLICIT_IMAGE_PATH (1u << 4)
#define NRQ_PLATFORM_GUARANTEE_HANDLE_INHERITANCE (1u << 5)
#define NRQ_PLATFORM_GUARANTEE_ENV_FILTER (1u << 6)
#define NRQ_PLATFORM_GUARANTEE_FILE_IDENTITY (1u << 7)
#define NRQ_PLATFORM_GUARANTEE_REPARSE_REJECTION (1u << 8)
#define NRQ_PLATFORM_GUARANTEE_SECURE_TEMP_FILE (1u << 9)
#define NRQ_PLATFORM_GUARANTEE_RESTRICTED_PRIVILEGES (1u << 10)

// Security policy feature flags. A feature can be enabled without being
// required; nrq_platform_policy_effective() reports the mechanisms actually
// enforceable in this build. A required but unavailable feature fails closed.
#define NRQ_PLATFORM_FEATURE_RESTRICTED_TOKEN (1u << 0)
#define NRQ_PLATFORM_FEATURE_LOW_INTEGRITY (1u << 1)
#define NRQ_PLATFORM_FEATURE_STRIP_SENSITIVE_ENV (1u << 2)
#define NRQ_PLATFORM_FEATURE_CLEAR_ENV (1u << 3)
#define NRQ_PLATFORM_FEATURE_REQUIRE_ABS_IMAGE (1u << 4)
#define NRQ_PLATFORM_FEATURE_STRICT_HANDLE_LIST (1u << 5)

// Token query flags.
#define NRQ_PLATFORM_TOKEN_RESTRICTED (1u << 0)
#define NRQ_PLATFORM_TOKEN_ELEVATED (1u << 1)
#define NRQ_PLATFORM_TOKEN_LOW_INTEGRITY (1u << 2)

// Integrity level classification reported for tokens and processes.
#define NRQ_PLATFORM_INTEGRITY_UNKNOWN 0
#define NRQ_PLATFORM_INTEGRITY_UNTRUSTED 1
#define NRQ_PLATFORM_INTEGRITY_LOW 2
#define NRQ_PLATFORM_INTEGRITY_MEDIUM 3
#define NRQ_PLATFORM_INTEGRITY_HIGH 4
#define NRQ_PLATFORM_INTEGRITY_SYSTEM 5

// Secure file-open flags.
#define NRQ_PLATFORM_OPEN_REJECT_REPARSE (1u << 0)
#define NRQ_PLATFORM_OPEN_REQUIRE_REGULAR (1u << 1)
#define NRQ_PLATFORM_OPEN_WRITE (1u << 2)
#define NRQ_PLATFORM_OPEN_CREATE_NEW (1u << 3)
#define NRQ_PLATFORM_OPEN_TEMP (1u << 4)

#define NRQ_PLATFORM_IDENTITY_EXECUTABLE_CHARS 65
#define NRQ_PLATFORM_IDENTITY_IMAGE_HASH_CHARS 65
#define NRQ_PLATFORM_IDENTITY_USER_CHARS 192

// Durable OS-observed process identity. 'pid' alone is never an identity:
// revalidation opens the live process and requires both the creation time and
// image identity to match, rejecting PID reuse and image replacement.
typedef struct NrqPlatformIdentity {
  uint32_t struct_size;
  uint32_t platform;
  uint64_t pid;
  uint64_t process_creation_time;
  uint64_t image_volume_serial;
  uint64_t image_file_index;
  uint64_t image_size;
  uint32_t integrity_level;
  uint32_t flags;
  char user_id[NRQ_PLATFORM_IDENTITY_USER_CHARS];
  char executable_hash[NRQ_PLATFORM_IDENTITY_EXECUTABLE_CHARS];
  char image_hash[NRQ_PLATFORM_IDENTITY_IMAGE_HASH_CHARS];
} NrqPlatformIdentity;

// Handle-based filesystem identity. Reparse-point safe opens return both the
// open handle and the identity captured from that handle.
typedef struct NrqPlatformFileIdentity {
  uint32_t struct_size;
  uint32_t attributes;
  uint64_t volume_serial;
  uint64_t file_index;
  uint64_t size;
  uint64_t last_write_100ns;
} NrqPlatformFileIdentity;

int32_t nrq_platform_security_available(void);
int32_t nrq_platform_security_platform(void);
uint32_t nrq_platform_security_guarantees(void);
const char* nrq_platform_security_platform_name(void);
const char* nrq_platform_error_name(int32_t code);
const char* nrq_platform_feature_name(uint32_t feature_bit);

// Process and security-principal identity.
int32_t nrq_platform_identity_self(NrqPlatformIdentity* out_identity);
int32_t nrq_platform_identity_query(uint64_t pid, NrqPlatformIdentity* out_identity);
// Captures the identity of a live process created by nrq_process_*.
int32_t nrq_platform_identity_from_process(void* process,
                                           NrqPlatformIdentity* out_identity);
// Revalidates a captured identity against the live PID. Returns 0 when the
// same process instance and image are still alive, -STALE when PID reuse,
// image replacement or termination is observed, and -DENIED when the process
// cannot be opened for verification.
int32_t nrq_platform_identity_revalidate(const NrqPlatformIdentity* identity);
// Returns 1 for identical identity fields, 0 for different, -INVALID for null
// or malformed structs.
int32_t nrq_platform_identity_equal(const NrqPlatformIdentity* a,
                                    const NrqPlatformIdentity* b);

// Token ownership and privilege handling. Token handles own a duplicated
// primary/identification token; freeing is idempotent and never closes the
// process's original token handle.
int32_t nrq_platform_token_current(void** out_token);
int32_t nrq_platform_token_duplicate(void* token, uint32_t desired_access,
                                     void** out_token);
// Creates a restricted token with DISABLE_MAX_PRIVILEGE and WRITE_RESTRICTED
// semantics. Optional LOW_INTEGRITY sets Low mandatory integrity. The source
// token is unchanged.
int32_t nrq_platform_token_restrict(void* token, uint32_t features,
                                    void** out_restricted);
int32_t nrq_platform_token_query(void* token, uint32_t* out_flags,
                                 uint32_t* out_integrity,
                                 uint32_t* out_privilege_count,
                                 uint32_t* out_group_count);
// Removes a named privilege from a mutable duplicated token when present.
// out_changed receives 1 when the token was adjusted, 0 when absent.
int32_t nrq_platform_token_remove_privilege(void* token, const char* name,
                                            int32_t* out_changed);
int32_t nrq_platform_token_free(void* token);

// Platform security policy. Defaults request no optional mechanisms.
int32_t nrq_platform_policy_create(void** out_policy);
int32_t nrq_platform_policy_free(void* policy);
int32_t nrq_platform_policy_set_feature(void* policy, uint32_t feature,
                                        int32_t enabled);
// Required features fail policy validation when unavailable.
int32_t nrq_platform_policy_require_feature(void* policy, uint32_t feature,
                                            int32_t required);
int32_t nrq_platform_policy_validate(const void* policy);
// Reports the requested and effective feature masks.
int32_t nrq_platform_policy_effective(const void* policy,
                                      uint32_t* out_requested,
                                      uint32_t* out_effective,
                                      uint32_t* out_required);
// Reports all features unavailable in this build for the given policy mask.
int32_t nrq_platform_policy_unavailable(const void* policy,
                                        uint32_t* out_unavailable);
const char* nrq_platform_policy_describe(const void* policy);

// Secure child creation. Uses the existing command builder but resolves the
// image to an absolute path and passes it explicitly as the application name,
// applies explicit handle-list inheritance, and optionally launches under a
// restricted/low-integrity token. Environment inheritance follows the command
// builder and policy; with sensitive filtering, credential-like variable names
// are removed from the inherited base and may not be re-added through the
// command. Returns 0, a positive native launch error, or negative
// -NRQ_PLATFORM_ERR_* policy failure. On failure no child remains.
int32_t nrq_platform_process_spawn(void* command, const void* policy,
                                   void** out_process);
// Combines S7 isolation and S10 platform policy in one launch. Both policies are
// validated before any child or job is created; either failure leaves no child.
int32_t nrq_platform_process_spawn_isolated(void* command,
                                            const void* platform_policy,
                                            const void* isolation_policy,
                                            void** out_process);
int32_t nrq_platform_process_applied_features(void* process,
                                              uint32_t* out_features);
// Returns 1 when the launch used a restricted token, 0 otherwise.
int32_t nrq_platform_process_is_restricted(void* process);

// Environment helpers. Name matching is ASCII case-insensitive and only used
// for filtering/diagnostics, never to reveal values.
int32_t nrq_platform_environment_name_is_sensitive(const char* name);
int32_t nrq_platform_environment_name_is_loader(const char* name);

// Handle-based filesystem and temporary-file ownership.
int32_t nrq_platform_file_open_secure(const char* path, uint32_t flags,
                                      void** out_file,
                                      NrqPlatformFileIdentity* out_identity);
int32_t nrq_platform_file_open_verified(const char* path,
                                        const NrqPlatformFileIdentity* expected,
                                        void** out_file);
int32_t nrq_platform_file_identity(void* file,
                                   NrqPlatformFileIdentity* out_identity);
int32_t nrq_platform_file_identity_path(const char* path,
                                        NrqPlatformFileIdentity* out_identity);
int32_t nrq_platform_file_read(void* file, void* buffer, int64_t max_bytes,
                               int64_t* out_read);
int32_t nrq_platform_file_write(void* file, const void* data, int64_t len);
int32_t nrq_platform_file_duplicate(void* file, int32_t inheritable,
                                    void** out_duplicate);
int32_t nrq_platform_file_is_inheritable(void* file, int32_t* out_inheritable);
int32_t nrq_platform_file_close(void* file);
int32_t nrq_platform_file_free(void* file);
int32_t nrq_platform_temp_file_create(const char* directory, uint32_t flags,
                                      void** out_file,
                                      char* out_path_utf8,
                                      size_t out_path_capacity);

// Safe path validation for callers that need an explicit lexical check.
// Rejects NUL, traversal components and (when requested) reparse points in any
// existing component. This is advisory for path strings; use file_open_secure
// for an actual handle-based boundary.
int32_t nrq_platform_path_validate(const char* path, uint32_t flags);

#ifdef __cplusplus
}
#endif