// runtime/src/isolation_common.cpp
// Shared execution-isolation policy storage, validation and audit bridge.
#include "isolation_internal.h"

#include "audit_internal.h"

#include <cstdlib>
#include <new>
#include <string>
#include <utility>

namespace nirq::isolation {
namespace {

// A policy is a fixed-size declaration, not an unbounded collection; cap the
// launch-root list so repeated C ABI calls cannot grow policy storage forever.
constexpr size_t kMaxFsRoots = 256;

bool valid_mode_bits(int32_t mode) {
  return mode != 0 &&
         (mode & ~(NRQ_ISO_FS_READ | NRQ_ISO_FS_WRITE)) == 0;
}

}  // namespace

Policy* policy_from_handle(void* handle) {
  return static_cast<Policy*>(handle);
}

const Policy* policy_from_handle(const void* handle) {
  return static_cast<const Policy*>(handle);
}

bool valid_fs_root_path(const std::string& path) {
  if (path.empty() || path.size() > 4096) return false;
  if (path.find('\0') != std::string::npos) return false;
  const auto is_sep = [](char c) { return c == '\\' || c == '/'; };
  // Reject Win32 device and extended namespaces regardless of separator form.
  if (path.size() >= 4 && is_sep(path[0]) && is_sep(path[1]) &&
      (path[2] == '.' || path[2] == '?')) {
    return false;
  }
  // Reject UNC and any other leading double-separator path.
  if (path.size() >= 2 && is_sep(path[0]) && is_sep(path[1])) return false;
  bool absolute = false;
  if (path.size() >= 3 &&
      ((path[0] >= 'A' && path[0] <= 'Z') ||
       (path[0] >= 'a' && path[0] <= 'z')) &&
      path[1] == ':' && is_sep(path[2])) {
    absolute = true;
  }
#if defined(_WIN32)
  if (path[0] == '/') absolute = false;
#else
  if (path[0] == '/') absolute = true;
#endif
  if (!absolute) return false;
  size_t start = 0;
  while (start <= path.size()) {
    size_t end = path.size();
    for (size_t i = start; i < path.size(); ++i) {
      if (path[i] == '/' || path[i] == '\\') {
        end = i;
        break;
      }
    }
    const std::string segment = path.substr(start, end - start);
    if (segment == "..") return false;
    if (end == path.size()) break;
    start = end + 1;
  }
  return true;
}

bool valid_network_mode(int32_t mode) {
  return mode == NRQ_ISO_NETWORK_ALLOW || mode == NRQ_ISO_NETWORK_DENY;
}

bool valid_environment_mode(int32_t mode) {
  return mode == NRQ_ISO_ENV_CLEAR || mode == NRQ_ISO_ENV_INHERIT;
}

uint32_t platform_guarantees() {
#if defined(_WIN32)
  return NRQ_ISO_GUARANTEE_JOB_OBJECT |
         NRQ_ISO_GUARANTEE_HANDLE_INHERITANCE |
         NRQ_ISO_GUARANTEE_MEMORY_LIMIT | NRQ_ISO_GUARANTEE_CPU_LIMIT |
         NRQ_ISO_GUARANTEE_PROCESS_LIMIT |
         NRQ_ISO_GUARANTEE_WALL_TIMEOUT | NRQ_ISO_GUARANTEE_OUTPUT_LIMIT |
         NRQ_ISO_GUARANTEE_ENVIRONMENT_CONTROL |
         NRQ_ISO_GUARANTEE_FS_LAUNCH_ROOTS;
#elif defined(__linux__)
  return NRQ_ISO_GUARANTEE_PROCESS_GROUP | NRQ_ISO_GUARANTEE_RLIMIT |
         NRQ_ISO_GUARANTEE_MEMORY_LIMIT | NRQ_ISO_GUARANTEE_CPU_LIMIT |
         NRQ_ISO_GUARANTEE_WALL_TIMEOUT | NRQ_ISO_GUARANTEE_OUTPUT_LIMIT |
         NRQ_ISO_GUARANTEE_ENVIRONMENT_CONTROL |
         NRQ_ISO_GUARANTEE_FS_LAUNCH_ROOTS;
#else
  return 0;
#endif
}

int32_t validate_policy(const Policy& policy) {
  if (!valid_environment_mode(policy.env_mode)) {
    return -NRQ_ISO_ERR_INVALID;
  }
  if (!valid_network_mode(policy.network_mode)) {
    return -NRQ_ISO_ERR_INVALID;
  }
  if (policy.max_processes == 0) return -NRQ_ISO_ERR_POLICY;
  if (policy.max_output_bytes == 0) return -NRQ_ISO_ERR_POLICY;
  if (policy.max_output_bytes > (1024ull * 1024ull * 1024ull)) {
    return -NRQ_ISO_ERR_POLICY;
  }
  if (policy.network_mode == NRQ_ISO_NETWORK_DENY &&
      (platform_guarantees() & NRQ_ISO_GUARANTEE_NETWORK_DENY) == 0) {
    return -NRQ_ISO_ERR_UNSUPPORTED;
  }
  if (policy.roots.size() > kMaxFsRoots) return -NRQ_ISO_ERR_POLICY;
  for (const FsRoot& root : policy.roots) {
    if (!valid_fs_root_path(root.path) || !valid_mode_bits(root.mode)) {
      return -NRQ_ISO_ERR_POLICY;
    }
  }
  return 0;
}

int32_t emit_event(const char* event, const char* outcome, const char* reason,
                   const char* operation, const char* resource,
                   const char* authority, int64_t detail) {
  return nirq::audit::emit_trusted(nirq::audit::Component::Runtime, event,
                                   outcome, reason, operation, resource,
                                   authority, nullptr, detail);
}

bool audit_blocks(int32_t emit_status) {
  return nirq::audit::delivery_required_failure(emit_status);
}

}  // namespace nirq::isolation

extern "C" {

int32_t nrq_isolation_available(void) {
#if defined(_WIN32) || defined(__linux__)
  return 1;
#else
  return 0;
#endif
}

uint32_t nrq_isolation_guarantees(void) {
  return nirq::isolation::platform_guarantees();
}

int32_t nrq_isolation_policy_create(void** out_policy) {
  if (out_policy == nullptr) return -NRQ_ISO_ERR_INVALID;
  *out_policy = nullptr;
  auto* policy = new (std::nothrow) nirq::isolation::Policy();
  if (policy == nullptr) return -NRQ_ISO_ERR_STATE;
  *out_policy = policy;
  return 0;
}

void nrq_isolation_policy_free(void* handle) {
  delete nirq::isolation::policy_from_handle(handle);
}

int32_t nrq_isolation_policy_set_limits(void* handle, uint64_t wall_timeout_ms,
                                        uint64_t memory_bytes,
                                        uint64_t cpu_time_ms,
                                        uint32_t max_processes,
                                        uint64_t max_output_bytes) {
  auto* policy = nirq::isolation::policy_from_handle(handle);
  if (policy == nullptr) return -NRQ_ISO_ERR_INVALID;
  if (max_processes == 0 || max_output_bytes == 0 ||
      max_output_bytes > (1024ull * 1024ull * 1024ull)) {
    return -NRQ_ISO_ERR_POLICY;
  }
  policy->wall_timeout_ms = wall_timeout_ms;
  policy->memory_bytes = memory_bytes;
  policy->cpu_time_ms = cpu_time_ms;
  policy->max_processes = max_processes;
  policy->max_output_bytes = max_output_bytes;
  return 0;
}

int32_t nrq_isolation_policy_set_environment(void* handle, int32_t mode) {
  auto* policy = nirq::isolation::policy_from_handle(handle);
  if (policy == nullptr) return -NRQ_ISO_ERR_INVALID;
  if (!nirq::isolation::valid_environment_mode(mode)) {
    return -NRQ_ISO_ERR_INVALID;
  }
  policy->env_mode = mode;
  return 0;
}

int32_t nrq_isolation_policy_set_network(void* handle, int32_t mode) {
  auto* policy = nirq::isolation::policy_from_handle(handle);
  if (policy == nullptr) return -NRQ_ISO_ERR_INVALID;
  if (!nirq::isolation::valid_network_mode(mode)) {
    return -NRQ_ISO_ERR_INVALID;
  }
  policy->network_mode = mode;
  return 0;
}

int32_t nrq_isolation_policy_add_fs_root(void* handle, const char* root,
                                         int32_t access_mode) {
  auto* policy = nirq::isolation::policy_from_handle(handle);
  if (policy == nullptr || root == nullptr) return -NRQ_ISO_ERR_INVALID;
  if (access_mode == 0 ||
      (access_mode & ~(NRQ_ISO_FS_READ | NRQ_ISO_FS_WRITE)) != 0) {
    return -NRQ_ISO_ERR_INVALID;
  }
  try {
    std::string text(root);
    if (!nirq::isolation::valid_fs_root_path(text) || text.size() > 4096) {
      return -NRQ_ISO_ERR_POLICY;
    }
    if (policy->roots.size() >= nirq::isolation::kMaxFsRoots) {
      return -NRQ_ISO_ERR_POLICY;
    }
    nirq::isolation::FsRoot entry;
    entry.path = std::move(text);
    entry.mode = access_mode;
    policy->roots.push_back(std::move(entry));
  } catch (...) {
    return -NRQ_ISO_ERR_STATE;
  }
  return 0;
}

int32_t nrq_isolation_policy_clear_fs_roots(void* handle) {
  auto* policy = nirq::isolation::policy_from_handle(handle);
  if (policy == nullptr) return -NRQ_ISO_ERR_INVALID;
  policy->roots.clear();
  return 0;
}

int32_t nrq_isolation_policy_validate(const void* handle) {
  const auto* policy = nirq::isolation::policy_from_handle(handle);
  if (policy == nullptr) return -NRQ_ISO_ERR_INVALID;
  return nirq::isolation::validate_policy(*policy);
}

}  // extern "C"
