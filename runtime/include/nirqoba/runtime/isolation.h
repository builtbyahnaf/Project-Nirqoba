// runtime/include/nirqoba/runtime/isolation.h
// Execution isolation and process-boundary policy ABI for Nirqoba S7.
//
// Isolation is opt-in. Ordinary nrq_process_* execution keeps its historical
// behavior; only nrq_process_spawn_isolated applies a policy and returns a
// boundary-qualified process handle. A requested control that the platform
// cannot enforce is rejected instead of being silently weakened.
//
// Return convention: 0 or a positive platform/process status on success-shaped
// calls; negative -NRQ_ISO_ERR_* values for policy/isolation failures. The
// public function comments state the exact per-platform guarantee.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define NRQ_ISO_ERR_INVALID 1
#define NRQ_ISO_ERR_UNSUPPORTED 2
#define NRQ_ISO_ERR_POLICY 3
#define NRQ_ISO_ERR_AUDIT 4
#define NRQ_ISO_ERR_STATE 5
#define NRQ_ISO_ERR_DENIED 6
#define NRQ_ISO_ERR_LIMIT 7

// Guarantee bits returned by nrq_isolation_guarantees(). These describe the
// qualified implementation of this runtime build, not a claim about arbitrary
// native code or unmediated operating-system access.
#define NRQ_ISO_GUARANTEE_JOB_OBJECT (1u << 0)
#define NRQ_ISO_GUARANTEE_HANDLE_INHERITANCE (1u << 1)
#define NRQ_ISO_GUARANTEE_MEMORY_LIMIT (1u << 2)
#define NRQ_ISO_GUARANTEE_CPU_LIMIT (1u << 3)
#define NRQ_ISO_GUARANTEE_PROCESS_LIMIT (1u << 4)
#define NRQ_ISO_GUARANTEE_WALL_TIMEOUT (1u << 5)
#define NRQ_ISO_GUARANTEE_OUTPUT_LIMIT (1u << 6)
#define NRQ_ISO_GUARANTEE_ENVIRONMENT_CONTROL (1u << 7)
#define NRQ_ISO_GUARANTEE_FS_LAUNCH_ROOTS (1u << 8)
#define NRQ_ISO_GUARANTEE_NETWORK_DENY (1u << 9)
#define NRQ_ISO_GUARANTEE_PROCESS_GROUP (1u << 10)
#define NRQ_ISO_GUARANTEE_RLIMIT (1u << 11)

// Environment policy. Default is clear (no parent environment inherited).
#define NRQ_ISO_ENV_CLEAR 0
#define NRQ_ISO_ENV_INHERIT 1

// Network policy. ALLOW leaves network access to the child's own operating
// system authority. DENY requires an enforceable platform mechanism; on a
// platform without one nrq_process_spawn_isolated fails closed with
// -NRQ_ISO_ERR_UNSUPPORTED.
#define NRQ_ISO_NETWORK_ALLOW 0
#define NRQ_ISO_NETWORK_DENY 1

// Filesystem launch-root access modes. Roots constrain the launch inputs the
// runtime validates (executable, working directory, output redirection); they
// are not an operating-system filesystem jail for arbitrary child access.
#define NRQ_ISO_FS_READ 1
#define NRQ_ISO_FS_WRITE 2

// Boundary / termination reasons reported by nrq_isolation_process_info.
#define NRQ_ISO_REASON_NONE 0
#define NRQ_ISO_REASON_EXITED 1
#define NRQ_ISO_REASON_WALL_TIMEOUT 2
#define NRQ_ISO_REASON_CPU_LIMIT 3
#define NRQ_ISO_REASON_MEMORY_LIMIT 4
#define NRQ_ISO_REASON_PROCESS_LIMIT 5
#define NRQ_ISO_REASON_TERMINATED 6
#define NRQ_ISO_REASON_CAPABILITY_REVOKED 7
#define NRQ_ISO_REASON_OUTPUT_TRUNCATED 8

// Boundary information flags.
#define NRQ_ISO_INFO_ISOLATED (1u << 0)
#define NRQ_ISO_INFO_ENV_CLEARED (1u << 1)
#define NRQ_ISO_INFO_NETWORK_DENIED (1u << 2)
#define NRQ_ISO_INFO_FS_ROOTS (1u << 3)
#define NRQ_ISO_INFO_OUTPUT_TRUNCATED (1u << 4)
#define NRQ_ISO_INFO_WALL_TIMED_OUT (1u << 5)
#define NRQ_ISO_INFO_HARD_LIMITS (1u << 6)
#define NRQ_ISO_INFO_REVOKED (1u << 7)

typedef struct NrqIsolationBoundaryInfo {
  uint32_t struct_size;
  uint32_t flags;
  uint64_t root_process_id;
  int64_t exit_code;
  int32_t running;
  int32_t termination_reason;
  uint32_t max_processes;
  uint32_t output_truncated;
  uint64_t max_memory_bytes;
  uint64_t max_cpu_time_ms;
  uint64_t wall_timeout_ms;
  uint64_t max_output_bytes;
} NrqIsolationBoundaryInfo;

// Returns 1 when this runtime build has an isolation implementation and 0
// otherwise. A return of 1 does not imply every optional control is supported;
// query nrq_isolation_guarantees() and validate the policy.
int32_t nrq_isolation_available(void);

// Returns a bitmask of NRQ_ISO_GUARANTEE_* controls that this build enforces.
uint32_t nrq_isolation_guarantees(void);

// Creates an opaque policy with secure defaults:
//   environment cleared, process limit 1 (root only), output limit 16 MiB,
//   network allowed (explicit DENY must be supported), no wall/memory/CPU
//   limit, no launch-root restriction. Release with nrq_isolation_policy_free.
int32_t nrq_isolation_policy_create(void** out_policy);
void nrq_isolation_policy_free(void* policy);

// Sets hard/accounted limits. Zero disables a limit except max_processes where
// 0 is rejected; valid process counts are >= 1.
// wall_timeout_ms is runtime-enforced wall-clock termination.
// memory_bytes and cpu_time_ms are OS-enforced where the guarantee bit is set.
// max_output_bytes caps each captured/spooled stream independently.
int32_t nrq_isolation_policy_set_limits(void* policy, uint64_t wall_timeout_ms,
                                        uint64_t memory_bytes,
                                        uint64_t cpu_time_ms,
                                        uint32_t max_processes,
                                        uint64_t max_output_bytes);

// mode is NRQ_ISO_ENV_CLEAR or NRQ_ISO_ENV_INHERIT.
int32_t nrq_isolation_policy_set_environment(void* policy, int32_t mode);

// mode is NRQ_ISO_NETWORK_ALLOW or NRQ_ISO_NETWORK_DENY.
int32_t nrq_isolation_policy_set_network(void* policy, int32_t mode);

// Adds a lexical filesystem launch root (UTF-8 absolute path) with
// NRQ_ISO_FS_READ and/or NRQ_ISO_FS_WRITE. Relative paths, drive-relative
// paths, UNC paths, Win32 device/extended namespaces and traversal components
// are rejected. Up to 256 roots may be added; duplicate/overlapping roots are
// allowed. Reparse-point/symlink components are rejected at launch time.
int32_t nrq_isolation_policy_add_fs_root(void* policy, const char* root,
                                         int32_t access_mode);
int32_t nrq_isolation_policy_clear_fs_roots(void* policy);

// Validates the policy for the current platform. Returns 0 or a negative
// -NRQ_ISO_ERR_* value. Does not mutate or launch anything.
int32_t nrq_isolation_policy_validate(const void* policy);

// Spawns an already configured Command with the policy applied. The policy is
// copied at spawn time; freeing or mutating it afterwards does not change the
// running boundary. On failure no child is left running. The returned process
// handle uses the normal nrq_process_* lifecycle and output APIs.
int32_t nrq_process_spawn_isolated(void* command, void* policy,
                                   void** out_process);

// Fills boundary information for a process created by
// nrq_process_spawn_isolated. Returns -NRQ_ISO_ERR_INVALID when info is null
// or the process was not created through the isolated API. struct_size is set
// to sizeof(NrqIsolationBoundaryInfo).
int32_t nrq_isolation_process_info(void* process,
                                   NrqIsolationBoundaryInfo* out_info);

#ifdef __cplusplus
}
#endif
