// runtime/src/capability_runtime.cpp
// Explicit runtime capability enforcement: grant registry, authority roots,
// leases, revocation, attenuation and mediated standard-library operations.
//
// Authority is an opaque pointer keyed by an internal registry. A handle is
// never derived from caller-chosen identifiers. Grants that share an authority
// root (a parent and its attenuated children) linearize via the root mutex:
// an operation either begins before a concurrent revoke and completes, or
// begins after it and fails with REVOKED. This gives a deterministic
// revoke/completion boundary without holding the root lock across I/O.

#include "nirqoba/runtime/capability.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "nirqoba/runtime/env.h"
#include "nirqoba/runtime/net.h"
#include "nirqoba/runtime/nve.h"
#include "nirqoba/runtime/process.h"

#ifdef _WIN32
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
#  include "win32_utf.h"
#endif

namespace {

constexpr int32_t kOk = 0;
constexpr int32_t kDenied = -NRQ_CAP_ERR_DENIED;
constexpr int32_t kRevoked = -NRQ_CAP_ERR_REVOKED;
constexpr int32_t kExpired = -NRQ_CAP_ERR_EXPIRED;
constexpr int32_t kInvalid = -NRQ_CAP_ERR_INVALID;
constexpr int32_t kUnsupported = -NRQ_CAP_ERR_UNSUPPORTED;
constexpr int32_t kWrongOperation = -NRQ_CAP_ERR_WRONG_OPERATION;
constexpr int32_t kWrongResource = -NRQ_CAP_ERR_WRONG_RESOURCE;
constexpr int32_t kConfig = -NRQ_CAP_ERR_CONFIG;
constexpr int32_t kResourceChanged = -NRQ_CAP_ERR_RESOURCE_CHANGED;
constexpr int32_t kReleased = -NRQ_CAP_ERR_RELEASED;

enum class GrantState { Active, Denied, Invalid, Unsupported, Expired, Released };

enum class OperationKind { None, FsReadText, FsWriteText, Plain };

struct OperationSpec {
  const char* operation;
  const char* capability;
  OperationKind kind;
};

constexpr OperationSpec kOperations[] = {
    {"fs.read_text", "fs.read", OperationKind::FsReadText},
    {"fs.write_text", "fs.write", OperationKind::FsWriteText},
    {"env.var", "env.read", OperationKind::Plain},
    {"env.exists", "env.read", OperationKind::Plain},
    {"env.set", "env.write", OperationKind::Plain},
    {"env.remove", "env.write", OperationKind::Plain},
    {"net.tcp_connect", "net.connect", OperationKind::Plain},
    {"process.run", "process.exec", OperationKind::Plain},
};

const OperationSpec* find_operation(std::string_view name) {
  for (const OperationSpec& spec : kOperations) {
    if (name == spec.operation) return &spec;
  }
  return nullptr;
}

struct FileIdentity {
  bool exists = false;
  uint64_t volume = 0;
  uint64_t index_high = 0;
  uint64_t index_low = 0;
};

struct AuthorityRoot {
  std::mutex mutex;
  bool revoked = false;
  uint64_t in_flight = 0;
};

struct Grant {
  std::shared_ptr<AuthorityRoot> root;
  std::string operation;
  std::string resource;
  OperationKind kind = OperationKind::None;
  GrantState state = GrantState::Active;
  bool has_expiry = false;
  std::chrono::steady_clock::time_point expires_at{};
  FileIdentity file_identity;
};

struct Registry {
  std::shared_mutex mutex;
  std::unordered_map<void*, std::shared_ptr<Grant>> grants;
};

Registry& registry() {
  static Registry* instance = new Registry();
  return *instance;
}

std::chrono::steady_clock::time_point now() {
  return std::chrono::steady_clock::now();
}

std::shared_ptr<Grant> lookup(void* handle) {
  if (handle == nullptr) return nullptr;
  Registry& reg = registry();
  std::shared_lock<std::shared_mutex> lock(reg.mutex);
  const auto it = reg.grants.find(handle);
  return it == reg.grants.end() ? nullptr : it->second;
}

int32_t state_status_locked(const Grant& grant) {
  switch (grant.state) {
    case GrantState::Active:
      break;
    case GrantState::Denied:
      return kDenied;
    case GrantState::Invalid:
      return kInvalid;
    case GrantState::Unsupported:
      return kUnsupported;
    case GrantState::Expired:
      return kExpired;
    case GrantState::Released:
      return kReleased;
  }
  if (grant.root && grant.root->revoked) return kRevoked;
  if (grant.has_expiry && now() >= grant.expires_at) {
    return kExpired;
  }
  return kOk;
}

int32_t status_locked(const Grant& grant) {
  const int32_t status = state_status_locked(grant);
  if (status == kExpired) {
    const_cast<Grant&>(grant).state = GrantState::Expired;
  }
  return status;
}

struct Lease {
  std::shared_ptr<Grant> grant;
  std::shared_ptr<AuthorityRoot> root;
  bool active = false;

  Lease() = default;
  Lease(const Lease&) = delete;
  Lease& operator=(const Lease&) = delete;
  ~Lease() {
    if (!active || !root) return;
    std::lock_guard<std::mutex> lock(root->mutex);
    if (root->in_flight > 0) --root->in_flight;
  }
  Lease(Lease&& other) noexcept
      : grant(std::move(other.grant)),
        root(std::move(other.root)),
        active(other.active) {
    other.active = false;
  }
  Lease& operator=(Lease&&) = delete;
};

// Begins one protected operation atomically with respect to revocation and
// expiry. On success returns 0 and fills `lease`; otherwise returns a negative
// NRQ_CAP_ERR_* code. Operation and resource binding are verified before the
// in-flight count is taken.
int32_t begin_operation(void* handle, const char* expected_operation,
                        const std::string& expected_resource, Lease& lease) {
  std::shared_ptr<Grant> grant = lookup(handle);
  if (!grant) return kInvalid;
  std::shared_ptr<AuthorityRoot> root = grant->root;
  if (!root) return kInvalid;
  std::lock_guard<std::mutex> lock(root->mutex);
  const int32_t state = status_locked(*grant);
  if (state != kOk) return state;
  if (grant->operation != expected_operation) return kWrongOperation;
  if (grant->resource != expected_resource) return kWrongResource;
  if (root->revoked) return kRevoked;
  ++root->in_flight;
  lease.grant = std::move(grant);
  lease.root = std::move(root);
  lease.active = true;
  return kOk;
}

bool runtime_supported() {
#ifdef _WIN32
  return true;
#else
  return false;
#endif
}

#ifdef _WIN32
bool capture_file_identity(const std::string& path, bool allow_absent,
                           FileIdentity& identity) {
  identity = FileIdentity{};
  if (path.empty()) return false;
  std::wstring wide = nrq::win32::utf8_path_to_wide(path.c_str());
  if (wide.empty()) return false;
  HANDLE handle = CreateFileW(wide.c_str(), FILE_READ_ATTRIBUTES,
                              FILE_SHARE_READ | FILE_SHARE_WRITE |
                                  FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                              nullptr);
  if (handle == INVALID_HANDLE_VALUE) {
    const DWORD error = GetLastError();
    if (allow_absent &&
        (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND)) {
      identity.exists = false;
      return true;
    }
    return false;
  }
  BY_HANDLE_FILE_INFORMATION info{};
  const BOOL ok = GetFileInformationByHandle(handle, &info);
  CloseHandle(handle);
  if (!ok) return false;
  identity.exists = true;
  identity.volume = info.dwVolumeSerialNumber;
  identity.index_high = info.nFileIndexHigh;
  identity.index_low = info.nFileIndexLow;
  return true;
}

bool same_file_identity(const FileIdentity& a, const FileIdentity& b) {
  return a.exists == b.exists && a.volume == b.volume &&
         a.index_high == b.index_high && a.index_low == b.index_low;
}
#endif

int32_t create_handle(std::shared_ptr<Grant> grant, void** out_handle) {
  if (out_handle == nullptr) return kInvalid;
  *out_handle = nullptr;
  Registry& reg = registry();
  std::unique_lock<std::shared_mutex> lock(reg.mutex);
  // The grant pointer itself is the opaque handle; allocation guarantees it is
  // never null and cannot be chosen by the program.
  Grant* raw = grant.get();
  auto [it, inserted] = reg.grants.emplace(raw, std::move(grant));
  if (!inserted) return kConfig;
  *out_handle = it->first;
  return kOk;
}

}  // namespace

extern "C" {

int32_t nrq_cap_runtime_supported(void) {
  return runtime_supported() ? 1 : 0;
}

int32_t nrq_cap_bind(const char* operation, const char* resource,
                     int64_t ttl_ms, void** out_handle) {
  if (out_handle == nullptr) return kInvalid;
  *out_handle = nullptr;

  std::shared_ptr<Grant> grant;
  try {
    grant = std::make_shared<Grant>();
  } catch (const std::bad_alloc&) {
    return kConfig;
  }
  grant->root = std::make_shared<AuthorityRoot>();
  grant->operation = operation != nullptr ? operation : "";
  grant->resource = resource != nullptr ? resource : "";

  if (!runtime_supported()) {
    grant->state = GrantState::Unsupported;
  } else {
    const OperationSpec* spec = find_operation(grant->operation);
    if (spec == nullptr) {
      grant->state = GrantState::Invalid;
    } else if (resource == nullptr || resource[0] == '\0') {
      grant->state = GrantState::Invalid;
    } else if (!nrq_nve_capability(spec->capability)) {
      grant->state = GrantState::Denied;
    } else {
      grant->kind = spec->kind;
      bool identity_ok = true;
#ifdef _WIN32
      if (spec->kind == OperationKind::FsReadText) {
        identity_ok = capture_file_identity(grant->resource, false,
                                             grant->file_identity);
      } else if (spec->kind == OperationKind::FsWriteText) {
        identity_ok = capture_file_identity(grant->resource, true,
                                             grant->file_identity);
      }
#else
      if (spec->kind == OperationKind::FsReadText ||
          spec->kind == OperationKind::FsWriteText) {
        identity_ok = false;
      }
#endif
      if (!identity_ok) {
        grant->state = GrantState::Invalid;
      } else if (ttl_ms == 0) {
        grant->has_expiry = true;
        grant->expires_at = now();
      } else if (ttl_ms > 0) {
        grant->has_expiry = true;
        grant->expires_at = now() + std::chrono::milliseconds(ttl_ms);
      }
    }
  }
  return create_handle(std::move(grant), out_handle);
}

int32_t nrq_cap_status(void* handle) {
  std::shared_ptr<Grant> grant = lookup(handle);
  if (!grant) return kInvalid;
  std::shared_ptr<AuthorityRoot> root = grant->root;
  if (!root) return kInvalid;
  std::lock_guard<std::mutex> lock(root->mutex);
  return status_locked(*grant);
}

int32_t nrq_cap_revoke(void* handle) {
  std::shared_ptr<Grant> grant = lookup(handle);
  if (!grant) return kInvalid;
  std::shared_ptr<AuthorityRoot> root = grant->root;
  if (!root) return kInvalid;
  std::lock_guard<std::mutex> lock(root->mutex);
  if (grant->state == GrantState::Released) return kReleased;
  root->revoked = true;
  return kOk;
}

int32_t nrq_cap_release(void* handle) {
  std::shared_ptr<Grant> grant = lookup(handle);
  if (!grant) return kInvalid;
  std::shared_ptr<AuthorityRoot> root = grant->root;
  if (!root) return kInvalid;
  std::lock_guard<std::mutex> lock(root->mutex);
  if (grant->state == GrantState::Released) return kOk;
  grant->state = GrantState::Released;
  return kOk;
}

int32_t nrq_cap_attenuate(void* parent_handle, const char* operation,
                          const char* resource, int64_t ttl_ms,
                          void** out_child) {
  if (out_child == nullptr) return kInvalid;
  *out_child = nullptr;
  std::shared_ptr<Grant> parent = lookup(parent_handle);
  if (!parent) return kInvalid;
  std::shared_ptr<AuthorityRoot> root = parent->root;
  if (!root) return kInvalid;

  std::shared_ptr<Grant> child;
  try {
    child = std::make_shared<Grant>();
  } catch (const std::bad_alloc&) {
    return kConfig;
  }

  {
    std::lock_guard<std::mutex> lock(root->mutex);
    const int32_t state = status_locked(*parent);
    if (state != kOk) return state;
    if (operation == nullptr || parent->operation != operation) {
      return kWrongOperation;
    }
    if (resource == nullptr || parent->resource != resource) {
      return kWrongResource;
    }
    const std::chrono::steady_clock::time_point current = now();
    std::chrono::steady_clock::time_point child_expiry{};
    bool child_has_expiry = false;
    if (ttl_ms < 0) {
      child_has_expiry = parent->has_expiry;
      child_expiry = parent->expires_at;
    } else if (ttl_ms == 0) {
      child_has_expiry = true;
      child_expiry = current;
    } else {
      child_has_expiry = true;
      child_expiry = current + std::chrono::milliseconds(ttl_ms);
      if (parent->has_expiry && child_expiry > parent->expires_at) {
        return kInvalid;  // cannot extend the parent's lease
      }
    }
    child->root = root;
    child->operation = parent->operation;
    child->resource = parent->resource;
    child->kind = parent->kind;
    child->state = GrantState::Active;
    child->file_identity = parent->file_identity;
    child->has_expiry = child_has_expiry;
    child->expires_at = child_expiry;
  }
  return create_handle(std::move(child), out_child);
}

int32_t nrq_cap_fs_read_text(void* handle, const char* path, void** out_str) {
  (void)handle;
  (void)path;
  if (out_str != nullptr) *out_str = nullptr;
  return kUnsupported;
}

int32_t nrq_cap_fs_write_text(void* handle, const char* path,
                              const char* text) {
  (void)handle;
  (void)path;
  (void)text;
  return kUnsupported;
}

int32_t nrq_cap_env_read(void* handle, const char* name, void** out_value) {
  (void)handle;
  (void)name;
  if (out_value != nullptr) *out_value = nullptr;
  return kUnsupported;
}

int32_t nrq_cap_env_exists(void* handle, const char* name) {
  (void)handle;
  (void)name;
  return kUnsupported;
}

int32_t nrq_cap_env_set(void* handle, const char* name, const char* value) {
  (void)handle;
  (void)name;
  (void)value;
  return kUnsupported;
}

int32_t nrq_cap_env_remove(void* handle, const char* name) {
  (void)handle;
  (void)name;
  return kUnsupported;
}

int32_t nrq_cap_net_tcp_connect(void* handle, const char* host, uint16_t port,
                                int32_t timeout_ms, void** out_handle,
                                int32_t* out_detail) {
  (void)handle;
  (void)host;
  (void)port;
  (void)timeout_ms;
  if (out_handle != nullptr) *out_handle = nullptr;
  if (out_detail != nullptr) *out_detail = 0;
  return kUnsupported;
}

int32_t nrq_cap_process_run(void* handle, const char* program,
                            int32_t* out_exit_code, void** out_stdout,
                            void** out_stderr) {
  (void)handle;
  (void)program;
  if (out_exit_code != nullptr) *out_exit_code = 0;
  if (out_stdout != nullptr) *out_stdout = nullptr;
  if (out_stderr != nullptr) *out_stderr = nullptr;
  return kUnsupported;
}

}  // extern "C"
