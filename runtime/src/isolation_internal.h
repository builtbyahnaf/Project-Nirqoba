// runtime/src/isolation_internal.h
// Internal policy representation and shared helpers for execution isolation.
#pragma once

#include "nirqoba/runtime/isolation.h"

#include <cstdint>
#include <string>
#include <vector>

namespace nirq::isolation {

constexpr uint64_t kDefaultOutputLimit = 16ull * 1024ull * 1024ull;

struct FsRoot {
  std::string path;
  int32_t mode = 0;
};

struct Policy {
  uint64_t wall_timeout_ms = 0;
  uint64_t memory_bytes = 0;
  uint64_t cpu_time_ms = 0;
  uint32_t max_processes = 1;
  uint64_t max_output_bytes = kDefaultOutputLimit;
  int32_t env_mode = NRQ_ISO_ENV_CLEAR;
  int32_t network_mode = NRQ_ISO_NETWORK_ALLOW;
  std::vector<FsRoot> roots;
};

Policy* policy_from_handle(void* handle);
const Policy* policy_from_handle(const void* handle);
int32_t validate_policy(const Policy& policy);
uint32_t platform_guarantees();
bool valid_fs_root_path(const std::string& path);
bool valid_network_mode(int32_t mode);
bool valid_environment_mode(int32_t mode);

// Emits one trusted runtime isolation event through the S5 audit sink. Never
// pass environment values, secrets or raw payloads as resource/detail.
int32_t emit_event(const char* event, const char* outcome, const char* reason,
                   const char* operation, const char* resource,
                   const char* authority, int64_t detail = 0);

// True when a configured required-mode audit sink refused the event and the
// protected operation must fail closed.
bool audit_blocks(int32_t emit_status);

// Platform hook: marks an isolated process as revoked and terminates its
// process tree. Returns true when termination was requested.
bool terminate_for_revocation(void* process, int32_t* out_requested);

}  // namespace nirq::isolation
