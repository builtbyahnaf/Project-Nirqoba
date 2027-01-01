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
#include <atomic>
#include <chrono>
#include <cstdio>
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

#include "audit_internal.h"
#include "isolation_internal.h"
#include "nirqoba/runtime/audit.h"
#include "nirqoba/runtime/isolation.h"
#include "nirqoba/runtime/env.h"
#include "nirqoba/runtime/ipc.h"
#include "nirqoba/runtime/net.h"
#include "nirqoba/runtime/nve.h"
#include "nirqoba/runtime/process.h"
#include "nirqoba/runtime/platform_security.h"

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
constexpr int32_t kAuditFailure = -NRQ_CAP_ERR_AUDIT;

enum class GrantState { Active, Denied, Invalid, Unsupported, Expired, Released };

enum class OperationKind {
  None,
  FsReadText,
  FsWriteText,
  AuditConfigure,
  AuditRead,
  AuditStatus,
  Plain
};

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
    {"tls.connect", "net.connect", OperationKind::Plain},
    {"process.run", "process.exec", OperationKind::Plain},
    {"process.run.isolated", "process.exec", OperationKind::Plain},
    {"process.run.secure", "process.exec", OperationKind::Plain},
    {"ipc.listen", "ipc.listen", OperationKind::Plain},
    {"ipc.connect", "ipc.connect", OperationKind::Plain},
    {"audit.configure", "audit.admin", OperationKind::AuditConfigure},
    {"audit.read", "audit.read", OperationKind::AuditRead},
    {"audit.status", "audit.read", OperationKind::AuditStatus},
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
  uint64_t audit_id = 0;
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

std::atomic<uint64_t>& next_audit_id() {
  static std::atomic<uint64_t> next{1};
  return next;
}

std::string authority_label(const std::shared_ptr<Grant>& grant) {
  if (!grant || grant->audit_id == 0) return "cap-0";
  return "cap-" + std::to_string(grant->audit_id);
}

std::string authority_label(void* handle);

int32_t emit_capability_event(const char* event, const char* outcome,
                              const char* reason, const char* operation,
                              const char* resource, const std::string& authority,
                              int64_t detail = 0) {
  return nirq::audit::emit_trusted(
      nirq::audit::Component::Capability, event, outcome, reason, operation,
      resource, authority.c_str(), nullptr, detail);
}

// Returns true when a runtime audit delivery error must fail the protected
// capability operation (required mode and configured sink delivery failure).
bool audit_blocks_operation(int32_t emit_status) {
  return nirq::audit::delivery_required_failure(emit_status);
}

const char* status_reason(int32_t status) {
  switch (status) {
    case kDenied:
      return "capability_denied";
    case kRevoked:
      return "revoked";
    case kExpired:
      return "expired";
    case kInvalid:
      return "invalid_handle";
    case kUnsupported:
      return "unsupported";
    case kWrongOperation:
      return "wrong_operation";
    case kWrongResource:
      return "wrong_resource";
    case kReleased:
      return "released";
    default:
      return "denied";
  }
}

std::chrono::steady_clock::time_point now() {
  return std::chrono::steady_clock::now();
}

bool lease_deadline(int64_t ttl_ms,
                    std::chrono::steady_clock::time_point& deadline) {
  if (ttl_ms <= 0) return false;
  const auto current = now();
  const auto remaining =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::time_point::max() - current);
  if (ttl_ms > remaining.count()) return false;
  deadline = current + std::chrono::milliseconds(ttl_ms);
  return true;
}

std::shared_ptr<Grant> lookup(void* handle) {
  if (handle == nullptr) return nullptr;
  Registry& reg = registry();
  std::shared_lock<std::shared_mutex> lock(reg.mutex);
  const auto it = reg.grants.find(handle);
  return it == reg.grants.end() ? nullptr : it->second;
}

std::string authority_label(void* handle) {
  return authority_label(lookup(handle));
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

  // Releases an already-reserved in-flight marker when mandatory audit
  // delivery rejects the operation before any backend work starts.
  void abort() {
    if (!active || !root) return;
    std::lock_guard<std::mutex> lock(root->mutex);
    if (root->in_flight > 0) --root->in_flight;
    active = false;
    grant.reset();
    root.reset();
  }
};

// Begins one protected operation atomically with respect to revocation and
// expiry. On success returns 0 and fills `lease`; otherwise returns a negative
// NRQ_CAP_ERR_* code. Operation and resource binding are verified before the
// in-flight count is taken. Audit evidence is emitted after the authority lock
// is released so slow disk I/O never serializes revocation.
int32_t begin_operation(void* handle, const char* expected_operation,
                        std::string_view expected_resource, Lease& lease) {
  std::string resource;
  try {
    resource.assign(expected_resource);
  } catch (const std::bad_alloc&) {
    return kConfig;
  }
  std::shared_ptr<Grant> grant = lookup(handle);
  if (!grant) {
    (void)emit_capability_event("capability.authorization", "denied",
                                "invalid_handle", expected_operation,
                                resource.c_str(), "cap-0", kInvalid);
    return kInvalid;
  }
  std::shared_ptr<AuthorityRoot> root = grant->root;
  if (!root) {
    (void)emit_capability_event("capability.authorization", "denied",
                                "invalid_handle", expected_operation,
                                resource.c_str(), authority_label(grant),
                                kInvalid);
    return kInvalid;
  }
  int32_t rejection = kOk;
  {
    std::lock_guard<std::mutex> lock(root->mutex);
    const int32_t state = status_locked(*grant);
    if (state != kOk) {
      rejection = state;
    } else if (grant->operation != expected_operation) {
      rejection = kWrongOperation;
    } else if (grant->resource.size() != expected_resource.size() ||
               std::memcmp(grant->resource.data(), expected_resource.data(),
                           expected_resource.size()) != 0) {
      rejection = kWrongResource;
    } else if (root->revoked) {
      rejection = kRevoked;
    } else {
      ++root->in_flight;
      lease.grant = grant;
      lease.root = root;
      lease.active = true;
    }
  }
  if (rejection != kOk) {
    (void)emit_capability_event("capability.authorization", "denied",
                                status_reason(rejection), expected_operation,
                                resource.c_str(), authority_label(grant),
                                rejection);
    return rejection;
  }
  const std::string authority = authority_label(grant);
  const int32_t emit_status = emit_capability_event(
      "capability.authorization", "success", "authorized", expected_operation,
      resource.c_str(), authority);
  if (audit_blocks_operation(emit_status)) {
    lease.abort();
    return kAuditFailure;
  }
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
struct HandleGuard {
  HANDLE value = INVALID_HANDLE_VALUE;
  explicit HandleGuard(HANDLE handle) : value(handle) {}
  HandleGuard(const HandleGuard&) = delete;
  HandleGuard& operator=(const HandleGuard&) = delete;
  ~HandleGuard() { close(); }
  void close() {
    if (value != INVALID_HANDLE_VALUE) {
      CloseHandle(value);
      value = INVALID_HANDLE_VALUE;
    }
  }
};

bool capture_file_identity(const std::string& path, bool allow_absent,
                           FileIdentity& identity) {
  identity = FileIdentity{};
  if (path.empty()) return false;
  std::wstring wide = nirq::win32::utf8_path_to_wide(path.c_str());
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

std::string network_resource(const char* host, uint16_t port) {
  std::string key = host != nullptr ? host : "";
  key.push_back(':');
  key += std::to_string(static_cast<unsigned int>(port));
  return key;
}

int hex_nibble(char ch) {
  if (ch >= '0' && ch <= '9') return ch - '0';
  if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
  if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
  return -1;
}

void wipe_key_buffer(std::vector<uint8_t>& bytes) {
  if (!bytes.empty()) {
    volatile uint8_t* out = static_cast<volatile uint8_t*>(bytes.data());
    for (std::size_t i = 0; i < bytes.size(); ++i) out[i] = 0;
    std::atomic_thread_fence(std::memory_order_seq_cst);
  }
  bytes.clear();
}

struct SecretVectorWipe {
  std::vector<uint8_t>& bytes;
  ~SecretVectorWipe() { wipe_key_buffer(bytes); }
};

enum class KeyDecode { Ok, Invalid, AllocationFailed };

KeyDecode decode_hex_key(const char* text, std::vector<uint8_t>& out) {
  wipe_key_buffer(out);
  if (text == nullptr) return KeyDecode::Invalid;
  const std::size_t length = std::strlen(text);
  if (length < 32 || length > 128 || length % 2 != 0) {
    return KeyDecode::Invalid;
  }
  try {
    out.reserve(length / 2);
    for (std::size_t i = 0; i < length; i += 2) {
      const int high = hex_nibble(text[i]);
      const int low = hex_nibble(text[i + 1]);
      if (high < 0 || low < 0) {
        wipe_key_buffer(out);
        return KeyDecode::Invalid;
      }
      out.push_back(static_cast<uint8_t>((high << 4) | low));
    }
  } catch (const std::bad_alloc&) {
    wipe_key_buffer(out);
    return KeyDecode::AllocationFailed;
  }
  return KeyDecode::Ok;
}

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
  try {
  std::shared_ptr<Grant> grant;
  try {
    grant = std::make_shared<Grant>();
    grant->audit_id = next_audit_id().fetch_add(1);
    grant->root = std::make_shared<AuthorityRoot>();
    grant->operation = operation != nullptr ? operation : "";
    grant->resource = resource != nullptr ? resource : "";
  } catch (const std::bad_alloc&) {
    return kConfig;
  }

  const char* reason = "granted";
  const char* outcome = "success";
  if (!runtime_supported()) {
    grant->state = GrantState::Unsupported;
    outcome = "failure";
    reason = "unsupported";
  } else {
    const OperationSpec* spec = find_operation(grant->operation);
    if (spec == nullptr) {
      grant->state = GrantState::Invalid;
      outcome = "denied";
      reason = "invalid_operation";
    } else if (resource == nullptr || resource[0] == '\0') {
      grant->state = GrantState::Invalid;
      outcome = "denied";
      reason = "invalid_resource";
    } else if (!nrq_nve_capability(spec->capability)) {
      grant->state = GrantState::Denied;
      outcome = "denied";
      reason = "capability_denied";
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
        outcome = "denied";
        reason = "resource_identity_failed";
      } else if (ttl_ms == 0) {
        grant->has_expiry = true;
        grant->expires_at = now();
      } else if (ttl_ms > 0) {
        if (lease_deadline(ttl_ms, grant->expires_at)) {
          grant->has_expiry = true;
        } else {
          grant->state = GrantState::Invalid;
          outcome = "denied";
          reason = "lease_overflow_rejected";
        }
      }
    }
  }
  const int32_t emit_status = emit_capability_event(
      "capability.bind", outcome, reason, "capability.bind",
      resource != nullptr ? resource : "", authority_label(grant), ttl_ms);
  if (audit_blocks_operation(emit_status)) return kAuditFailure;
  return create_handle(std::move(grant), out_handle);
  } catch (const std::bad_alloc&) {
    return kConfig;
  } catch (...) {
    return kConfig;
  }
}

int64_t nrq_cap_handle_to_token(void* handle) {
  return static_cast<int64_t>(reinterpret_cast<intptr_t>(handle));
}

void* nrq_cap_handle_from_token(int64_t token) {
  return reinterpret_cast<void*>(static_cast<intptr_t>(token));
}

int32_t nrq_cap_status(void* handle) {
  try {
    std::shared_ptr<Grant> grant = lookup(handle);
    if (!grant) return kInvalid;
    std::shared_ptr<AuthorityRoot> root = grant->root;
    if (!root) return kInvalid;
    std::lock_guard<std::mutex> lock(root->mutex);
    return status_locked(*grant);
  } catch (...) {
    return kConfig;
  }
}

int32_t nrq_cap_revoke(void* handle) {
  try {
  std::shared_ptr<Grant> grant = lookup(handle);
  if (!grant) {
    (void)emit_capability_event("capability.revoke", "denied",
                                "invalid_handle", "capability.revoke", "",
                                "cap-0", kInvalid);
    return kInvalid;
  }
  std::shared_ptr<AuthorityRoot> root = grant->root;
  if (!root) return kInvalid;
  int32_t rejection = kOk;
  {
    std::lock_guard<std::mutex> lock(root->mutex);
    if (grant->state == GrantState::Released) rejection = kReleased;
  }
  if (rejection != kOk) {
    (void)emit_capability_event("capability.revoke", "denied",
                                status_reason(rejection), "capability.revoke",
                                "", authority_label(grant), rejection);
    return rejection;
  }
  // Revocation is fail-safe: it takes effect even when mandatory audit
  // delivery fails, and the audit failure is still reported explicitly.
  {
    std::lock_guard<std::mutex> lock(root->mutex);
    if (grant->state == GrantState::Released) return kReleased;
    root->revoked = true;
  }
  const int32_t emit_status = emit_capability_event(
      "capability.revoke", "success", "revoked", "capability.revoke", "",
      authority_label(grant));
  if (audit_blocks_operation(emit_status)) return kAuditFailure;
  return kOk;
  } catch (const std::bad_alloc&) {
    return kConfig;
  } catch (...) {
    return kConfig;
  }
}

int32_t nrq_cap_release(void* handle) {
  try {
  std::shared_ptr<Grant> grant = lookup(handle);
  if (!grant) {
    (void)emit_capability_event("capability.release", "denied",
                                "invalid_handle", "capability.release", "",
                                "cap-0", kInvalid);
    return kInvalid;
  }
  std::shared_ptr<AuthorityRoot> root = grant->root;
  if (!root) return kInvalid;
  {
    std::lock_guard<std::mutex> lock(root->mutex);
    if (grant->state == GrantState::Released) return kOk;
  }
  // Release also completes even if audit delivery fails so authority cannot
  // leak during teardown; the audit failure remains explicit to the caller.
  {
    std::lock_guard<std::mutex> lock(root->mutex);
    if (grant->state == GrantState::Released) return kOk;
    grant->state = GrantState::Released;
  }
  const int32_t emit_status = emit_capability_event(
      "capability.release", "success", "released", "capability.release", "",
      authority_label(grant));
  if (audit_blocks_operation(emit_status)) return kAuditFailure;
  return kOk;
  } catch (const std::bad_alloc&) {
    return kConfig;
  } catch (...) {
    return kConfig;
  }
}

int32_t nrq_cap_attenuate(void* parent_handle, const char* operation,
                          const char* resource, int64_t ttl_ms,
                          void** out_child) {
  if (out_child == nullptr) return kInvalid;
  *out_child = nullptr;
  try {
  std::shared_ptr<Grant> parent = lookup(parent_handle);
  if (!parent) {
    (void)emit_capability_event("capability.attenuate", "denied",
                                "invalid_handle", "capability.attenuate",
                                resource != nullptr ? resource : "", "cap-0",
                                kInvalid);
    return kInvalid;
  }
  std::shared_ptr<AuthorityRoot> root = parent->root;
  if (!root) return kInvalid;

  std::shared_ptr<Grant> child;
  try {
    child = std::make_shared<Grant>();
    child->audit_id = next_audit_id().fetch_add(1);
  } catch (const std::bad_alloc&) {
    return kConfig;
  }

  int32_t rejection = kOk;
  const char* reason = "attenuated";
  {
    std::lock_guard<std::mutex> lock(root->mutex);
    const int32_t state = status_locked(*parent);
    if (state != kOk) {
      rejection = state;
      reason = status_reason(state);
    } else if (operation == nullptr || parent->operation != operation) {
      rejection = kWrongOperation;
      reason = "wrong_operation";
    } else if (resource == nullptr || parent->resource != resource) {
      rejection = kWrongResource;
      reason = "wrong_resource";
    } else {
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
        if (!lease_deadline(ttl_ms, child_expiry)) {
          rejection = kInvalid;
          reason = "lease_overflow_rejected";
        } else {
          child_has_expiry = true;
          if (parent->has_expiry && child_expiry > parent->expires_at) {
            rejection = kInvalid;  // cannot extend the parent's lease
            reason = "lease_extension_rejected";
          }
        }
      }
      if (rejection == kOk) {
        child->root = root;
        child->operation = parent->operation;
        child->resource = parent->resource;
        child->kind = parent->kind;
        child->state = GrantState::Active;
        child->file_identity = parent->file_identity;
        child->has_expiry = child_has_expiry;
        child->expires_at = child_expiry;
      }
    }
  }
  if (rejection != kOk) {
    (void)emit_capability_event("capability.attenuate", "denied", reason,
                                "capability.attenuate",
                                resource != nullptr ? resource : "",
                                authority_label(parent), rejection);
    return rejection;
  }
  const int32_t emit_status = emit_capability_event(
      "capability.attenuate", "success", "attenuated", "capability.attenuate",
      child->resource.c_str(), authority_label(child), ttl_ms);
  if (audit_blocks_operation(emit_status)) return kAuditFailure;
  return create_handle(std::move(child), out_child);
  } catch (const std::bad_alloc&) {
    return kConfig;
  } catch (...) {
    return kConfig;
  }
}

int32_t nrq_cap_fs_read_text(void* handle, const char* path, void** out_str) {
  if (out_str == nullptr) return kInvalid;
  *out_str = nullptr;
  if (path == nullptr) return kInvalid;
  try {
  Lease lease;
  const int32_t status =
      begin_operation(handle, "fs.read_text", path, lease);
  if (status != kOk) return status;
#ifdef _WIN32
  if (lease.grant->kind != OperationKind::FsReadText) return kWrongOperation;
  const std::wstring wide = nirq::win32::utf8_path_to_wide(path);
  if (wide.empty()) return kInvalid;
  const HANDLE file = CreateFileW(
      wide.c_str(), GENERIC_READ,
      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    const DWORD error = GetLastError();
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
      return kResourceChanged;
    }
    return static_cast<int32_t>(error);
  }
  HandleGuard guard(file);
  BY_HANDLE_FILE_INFORMATION info{};
  if (!GetFileInformationByHandle(file, &info)) {
    return static_cast<int32_t>(GetLastError());
  }
  FileIdentity actual;
  actual.exists = true;
  actual.volume = info.dwVolumeSerialNumber;
  actual.index_high = info.nFileIndexHigh;
  actual.index_low = info.nFileIndexLow;
  if (!same_file_identity(lease.grant->file_identity, actual)) {
    return kResourceChanged;
  }
  std::vector<char> data;
  char chunk[65536];
  for (;;) {
    DWORD read = 0;
    if (!ReadFile(file, chunk, sizeof(chunk), &read, nullptr)) {
      return static_cast<int32_t>(GetLastError());
    }
    if (read == 0) break;
    data.insert(data.end(), chunk, chunk + read);
  }
  guard.close();
  // fs.read_text returns a NUL-terminated text string. A file with an
  // embedded NUL cannot be represented without silent truncation (for example
  // across IPC delegated reads), so fail closed instead.
  if (!data.empty() &&
      std::memchr(data.data(), '\0', data.size()) != nullptr) {
    return ERROR_INVALID_DATA;
  }
  char* buffer = static_cast<char*>(std::malloc(data.size() + 1));
  if (buffer == nullptr) return ERROR_NOT_ENOUGH_MEMORY;
  if (!data.empty()) std::memcpy(buffer, data.data(), data.size());
  buffer[data.size()] = '\0';
  *out_str = buffer;
  return kOk;
#else
  return kUnsupported;
#endif
  } catch (const std::bad_alloc&) {
    return kConfig;
  } catch (...) {
    return kConfig;
  }
}

int32_t nrq_cap_fs_write_text(void* handle, const char* path,
                              const char* text) {
  if (path == nullptr || text == nullptr) return kInvalid;
  try {
  Lease lease;
  const int32_t status =
      begin_operation(handle, "fs.write_text", path, lease);
  if (status != kOk) return status;
#ifdef _WIN32
  if (lease.grant->kind != OperationKind::FsWriteText) return kWrongOperation;
  const std::wstring wide = nirq::win32::utf8_path_to_wide(path);
  if (wide.empty()) return kInvalid;
  HANDLE file = INVALID_HANDLE_VALUE;
  if (lease.grant->file_identity.exists) {
    file = CreateFileW(
        wide.c_str(), GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
      const DWORD error = GetLastError();
      if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
        return kResourceChanged;
      }
      return static_cast<int32_t>(error);
    }
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(file, &info)) {
      const DWORD error = GetLastError();
      CloseHandle(file);
      return static_cast<int32_t>(error);
    }
    FileIdentity actual;
    actual.exists = true;
    actual.volume = info.dwVolumeSerialNumber;
    actual.index_high = info.nFileIndexHigh;
    actual.index_low = info.nFileIndexLow;
    if (!same_file_identity(lease.grant->file_identity, actual)) {
      CloseHandle(file);
      return kResourceChanged;
    }
    LARGE_INTEGER zero{};
    if (!SetFilePointerEx(file, zero, nullptr, FILE_BEGIN) ||
        !SetEndOfFile(file)) {
      const DWORD error = GetLastError();
      CloseHandle(file);
      return static_cast<int32_t>(error);
    }
  } else {
    file = CreateFileW(
        wide.c_str(), GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
      const DWORD error = GetLastError();
      if (error == ERROR_FILE_EXISTS || error == ERROR_ALREADY_EXISTS) {
        return kResourceChanged;
      }
      return static_cast<int32_t>(error);
    }
  }
  const std::size_t total = std::strlen(text);
  std::size_t offset = 0;
  while (offset < total) {
    const std::size_t remaining = total - offset;
    const DWORD chunk = static_cast<DWORD>(
        std::min<std::size_t>(remaining, 1u << 30));
    DWORD written = 0;
    if (!WriteFile(file, text + offset, chunk, &written, nullptr)) {
      const DWORD error = GetLastError();
      CloseHandle(file);
      return static_cast<int32_t>(error);
    }
    offset += written;
    if (written == 0) {
      CloseHandle(file);
      return ERROR_WRITE_FAULT;
    }
  }
  CloseHandle(file);
  return kOk;
#else
  return kUnsupported;
#endif
  } catch (const std::bad_alloc&) {
    return kConfig;
  } catch (...) {
    return kConfig;
  }
}

// The environment backend is shared by Windows and Linux and returns
// platform status values (0 on success, error code otherwise). Authority
// checks run before the backend call, so a revoked/expired/wrong-scope grant
// never reaches the operating system.
int32_t nrq_cap_env_read(void* handle, const char* name, void** out_value) {
  if (out_value == nullptr) return kInvalid;
  *out_value = nullptr;
  if (name == nullptr) return kInvalid;
  try {
    Lease lease;
    const int32_t status = begin_operation(handle, "env.var", name, lease);
    if (status != kOk) return status;
    const int32_t result = nrq_env_read(name, out_value);
    if (result != 0) {
      (void)emit_capability_event("capability.operation_failed", "failure",
                                  "backend_error", "env.var", name,
                                  authority_label(lease.grant), result);
    }
    return result;
  } catch (const std::bad_alloc&) {
    return kConfig;
  } catch (...) {
    return kConfig;
  }
}

int32_t nrq_cap_env_exists(void* handle, const char* name) {
  if (name == nullptr) return kInvalid;
  try {
    Lease lease;
    const int32_t status = begin_operation(handle, "env.exists", name, lease);
    if (status != kOk) return status;
    const int32_t result = nrq_env_has(name);
    if (result < 0) {
      (void)emit_capability_event("capability.operation_failed", "failure",
                                  "backend_error", "env.exists", name,
                                  authority_label(lease.grant), result);
    }
    return result;
  } catch (const std::bad_alloc&) {
    return kConfig;
  } catch (...) {
    return kConfig;
  }
}

int32_t nrq_cap_env_set(void* handle, const char* name, const char* value) {
  if (name == nullptr || value == nullptr) return kInvalid;
  try {
    Lease lease;
    const int32_t status = begin_operation(handle, "env.set", name, lease);
    if (status != kOk) return status;
    const int32_t result = nrq_env_set(name, value);
    if (result != 0) {
      (void)emit_capability_event("capability.operation_failed", "failure",
                                  "backend_error", "env.set", name,
                                  authority_label(lease.grant), result);
    }
    return result;
  } catch (const std::bad_alloc&) {
    return kConfig;
  } catch (...) {
    return kConfig;
  }
}

int32_t nrq_cap_env_remove(void* handle, const char* name) {
  if (name == nullptr) return kInvalid;
  try {
    Lease lease;
    const int32_t status = begin_operation(handle, "env.remove", name, lease);
    if (status != kOk) return status;
    const int32_t result = nrq_env_remove(name);
    if (result != 0) {
      (void)emit_capability_event("capability.operation_failed", "failure",
                                  "backend_error", "env.remove", name,
                                  authority_label(lease.grant), result);
    }
    return result;
  } catch (const std::bad_alloc&) {
    return kConfig;
  } catch (...) {
    return kConfig;
  }
}

// Network authority is keyed by the exact "host:port" destination string
// requested at bind time. Only connection establishment is authorized; the
// returned stream handle is an ordinary runtime socket.
int32_t nrq_cap_net_tcp_connect(void* handle, const char* host, uint16_t port,
                                int32_t timeout_ms, void** out_handle,
                                int32_t* out_detail) {
  if (out_handle == nullptr) return kInvalid;
  *out_handle = nullptr;
  if (out_detail != nullptr) *out_detail = 0;
  if (host == nullptr) return kInvalid;
  try {
    Lease lease;
    const std::string destination = network_resource(host, port);
    const int32_t status = begin_operation(
        handle, "net.tcp_connect", std::string_view(destination), lease);
    if (status != kOk) return status;
    const int32_t result =
        nrq_net_tcp_connect(host, port, timeout_ms, out_handle, out_detail);
    if (result != 0) {
      (void)emit_capability_event("capability.operation_failed", "failure",
                                  "backend_error", "net.tcp_connect",
                                  destination.c_str(),
                                  authority_label(lease.grant), result);
    }
    return result;
  } catch (const std::bad_alloc&) {
    return kConfig;
  } catch (...) {
    return kConfig;
  }
}

// Verified TLS client connection is gated by the same net.connect authority
// class as plain TCP, but requires a grant bound to operation "tls.connect"
// for the exact host:port destination. The TLS provider still performs chain
// and hostname verification; this layer never weakens it.
int32_t nrq_cap_tls_connect(void* handle, const char* host, uint16_t port,
                            int32_t timeout_ms, int32_t verify_mode,
                            const char* ca_pem, int64_t ca_len,
                            void** out_handle, int32_t* out_detail) {
  if (out_handle == nullptr) return kInvalid;
  *out_handle = nullptr;
  if (out_detail != nullptr) *out_detail = 0;
  if (host == nullptr || host[0] == '\0') return kInvalid;
  try {
    Lease lease;
    const std::string destination = network_resource(host, port);
    const int32_t status = begin_operation(
        handle, "tls.connect", std::string_view(destination), lease);
    if (status != kOk) return status;
    const int32_t result = nrq_tls_connect(
        host, port, timeout_ms, verify_mode, ca_pem, ca_len, out_handle,
        out_detail);
    if (result != 0) {
      (void)emit_capability_event("capability.operation_failed", "failure",
                                  "backend_error", "tls.connect",
                                  destination.c_str(),
                                  authority_label(lease.grant), result);
    }
    return result;
  } catch (const std::bad_alloc&) {
    return kConfig;
  } catch (...) {
    return kConfig;
  }
}

// Process execution authority is keyed by the exact program string bound at
// acquisition. The child is launched directly (no shell) with captured
// stdout/stderr and a bounded run; the authority covers this launch only, not
// any subprocesses the child starts.
int32_t nrq_cap_process_run(void* handle, const char* program,
                            int32_t* out_exit_code, void** out_stdout,
                            void** out_stderr) {
  if (out_exit_code != nullptr) *out_exit_code = 0;
  if (out_stdout != nullptr) *out_stdout = nullptr;
  if (out_stderr != nullptr) *out_stderr = nullptr;
  if (program == nullptr) return kInvalid;
  try {
  Lease lease;
  const int32_t status = begin_operation(handle, "process.run", program, lease);
  if (status != kOk) return status;
  const auto failed = [&](int32_t failure_code) {
    (void)emit_capability_event("capability.operation_failed", "failure",
                                "backend_error", "process.run", program,
                                authority_label(lease.grant), failure_code);
    return failure_code;
  };
  void* command = nullptr;
  int32_t code = nrq_process_command_create(program, &command);
  if (code != 0) return failed(code);
  nrq_process_command_set_stdio(command, 1, 1);  // capture stdout
  nrq_process_command_set_stdio(command, 2, 1);  // capture stderr
  void* process = nullptr;
  code = nrq_process_spawn(command, &process);
  nrq_process_command_free(command);
  if (code != 0) return failed(code);
  code = nrq_process_wait(process);
  if (code != 0) {
    nrq_process_free(process);
    return failed(code);
  }
  int32_t running = 0;
  int64_t exit_value = 0;
  int32_t abnormal = 0;
  code = nrq_process_status(process, &running, &exit_value, &abnormal);
  if (code != 0) {
    nrq_process_free(process);
    return failed(code);
  }
  void* stdout_buffer = nullptr;
  void* stderr_buffer = nullptr;
  code = nrq_process_stdout_text(process, &stdout_buffer);
  if (code == 0) code = nrq_process_stderr_text(process, &stderr_buffer);
  nrq_process_free(process);
  if (code != 0) {
    if (stdout_buffer != nullptr) nrq_process_free_bytes(stdout_buffer);
    if (stderr_buffer != nullptr) nrq_process_free_bytes(stderr_buffer);
    return failed(code);
  }
  if (out_exit_code != nullptr) out_exit_code[0] = static_cast<int32_t>(exit_value);
  if (out_stdout != nullptr) {
    *out_stdout = stdout_buffer;
  } else if (stdout_buffer != nullptr) {
    nrq_process_free_bytes(stdout_buffer);
  }
  if (out_stderr != nullptr) {
    *out_stderr = stderr_buffer;
  } else if (stderr_buffer != nullptr) {
    nrq_process_free_bytes(stderr_buffer);
  }
  return kOk;
  } catch (const std::bad_alloc&) {
    return kConfig;
  } catch (...) {
    return kConfig;
  }
}


// Polls the authority lease from the caller's thread without emitting
// per-poll audit events. A revoke from another thread is therefore observed
// promptly even while the child is running. Expiry is monotonic.
int32_t live_authority_status(const Lease& lease) {
  if (!lease.active || !lease.grant || !lease.root) return kInvalid;
  std::lock_guard<std::mutex> lock(lease.root->mutex);
  return status_locked(*lease.grant);
}

// Isolated execution authority covers the full runtime-owned boundary of the
// single root process and its tree. Unlike the synchronous historical
// nrq_cap_process_run, the activation stays live and is polled; revocation,
// release or expiry terminates the isolated tree and the call fails with the
// corresponding authority status. Captured output and status are still
// released deterministically. No authority handle is inherited by the child.
int32_t nrq_cap_process_run_isolated(void* handle, const char* program,
                                     void* policy, int32_t* out_exit_code,
                                     void** out_stdout, void** out_stderr) {
  if (out_exit_code != nullptr) *out_exit_code = 0;
  if (out_stdout != nullptr) *out_stdout = nullptr;
  if (out_stderr != nullptr) *out_stderr = nullptr;
  if (program == nullptr || policy == nullptr) return kInvalid;
  try {
  Lease lease;
  const int32_t status =
      begin_operation(handle, "process.run.isolated", program, lease);
  if (status != kOk) return status;
  const auto failed = [&](int32_t failure_code) {
    (void)emit_capability_event("capability.operation_failed", "failure",
                                "backend_error", "process.run.isolated",
                                program, authority_label(lease.grant),
                                failure_code);
    return failure_code;
  };
  void* command = nullptr;
  int32_t code = nrq_process_command_create(program, &command);
  if (code != 0) return failed(code);
  nrq_process_command_set_stdio(command, 1, 1);  // capture stdout
  nrq_process_command_set_stdio(command, 2, 1);  // capture stderr
  void* process = nullptr;
  code = nrq_process_spawn_isolated(command, policy, &process);
  nrq_process_command_free(command);
  if (code != 0) return failed(code);

  int32_t authority = kOk;
  for (;;) {
    int32_t timed_out = 0;
    code = nrq_process_wait_timeout(process, 10, &timed_out);
    if (code != 0) break;
    if (timed_out == 0) break;
    authority = live_authority_status(lease);
    if (authority != kOk) {
      int32_t requested = 0;
      (void)nirq::isolation::terminate_for_revocation(process, &requested);
      (void)nrq_process_wait(process);
      break;
    }
  }
  if (code == 0 && authority == kOk) {
    // A final check closes the race between normal exit and revocation.
    authority = live_authority_status(lease);
  }
  if (code == 0 && authority != kOk) {
    nrq_process_free(process);
    return failed(authority);
  }
  if (code != 0) {
    nrq_process_free(process);
    return failed(code);
  }
  int32_t running = 0;
  int64_t exit_value = 0;
  int32_t abnormal = 0;
  code = nrq_process_status(process, &running, &exit_value, &abnormal);
  if (code != 0) {
    nrq_process_free(process);
    return failed(code);
  }
  void* stdout_buffer = nullptr;
  void* stderr_buffer = nullptr;
  code = nrq_process_stdout_text(process, &stdout_buffer);
  if (code == 0) code = nrq_process_stderr_text(process, &stderr_buffer);
  nrq_process_free(process);
  if (code != 0) {
    if (stdout_buffer != nullptr) nrq_process_free_bytes(stdout_buffer);
    if (stderr_buffer != nullptr) nrq_process_free_bytes(stderr_buffer);
    return failed(code);
  }
  if (out_exit_code != nullptr) {
    out_exit_code[0] = static_cast<int32_t>(exit_value);
  }
  if (out_stdout != nullptr) {
    *out_stdout = stdout_buffer;
  } else if (stdout_buffer != nullptr) {
    nrq_process_free_bytes(stdout_buffer);
  }
  if (out_stderr != nullptr) {
    *out_stderr = stderr_buffer;
  } else if (stderr_buffer != nullptr) {
    nrq_process_free_bytes(stderr_buffer);
  }
  return kOk;
  } catch (const std::bad_alloc&) {
    return kConfig;
  } catch (...) {
    return kConfig;
  }
}

int32_t nrq_cap_process_run_secure(void* handle, const char* program,
                                   const void* platform_policy,
                                   const void* isolation_policy,
                                   int32_t* out_exit_code, void** out_stdout,
                                   void** out_stderr) {
  if (out_exit_code != nullptr) *out_exit_code = 0;
  if (out_stdout != nullptr) *out_stdout = nullptr;
  if (out_stderr != nullptr) *out_stderr = nullptr;
  if (program == nullptr || platform_policy == nullptr) return kInvalid;
  try {
  Lease lease;
  const int32_t status =
      begin_operation(handle, "process.run.secure", program, lease);
  if (status != kOk) return status;
  const auto failed = [&](int32_t failure_code) {
    (void)emit_capability_event("capability.operation_failed", "failure",
                                "backend_error", "process.run.secure",
                                program, authority_label(lease.grant),
                                failure_code);
    return failure_code;
  };
  void* command = nullptr;
  int32_t code = nrq_process_command_create(program, &command);
  if (code != 0) return failed(code);
  nrq_process_command_set_stdio(command, 1, 1);  // capture stdout
  nrq_process_command_set_stdio(command, 2, 1);  // capture stderr
  void* process = nullptr;
  if (isolation_policy != nullptr) {
    code = nrq_platform_process_spawn_isolated(
        command, platform_policy, isolation_policy, &process);
  } else {
    code = nrq_platform_process_spawn(command, platform_policy, &process);
  }
  nrq_process_command_free(command);
  if (code != 0) return failed(code);

  int32_t authority = kOk;
  for (;;) {
    int32_t timed_out = 0;
    code = nrq_process_wait_timeout(process, 10, &timed_out);
    if (code != 0) break;
    if (timed_out == 0) break;
    authority = live_authority_status(lease);
    if (authority != kOk) {
      int32_t requested = 0;
      (void)nirq::isolation::terminate_for_revocation(process, &requested);
      (void)nrq_process_wait(process);
      break;
    }
  }
  if (code == 0 && authority == kOk) {
    // A final check closes the race between normal exit and revocation.
    authority = live_authority_status(lease);
  }
  if (code == 0 && authority != kOk) {
    nrq_process_free(process);
    return failed(authority);
  }
  if (code != 0) {
    nrq_process_free(process);
    return failed(code);
  }
  int32_t running = 0;
  int64_t exit_value = 0;
  int32_t abnormal = 0;
  code = nrq_process_status(process, &running, &exit_value, &abnormal);
  if (code != 0) {
    nrq_process_free(process);
    return failed(code);
  }
  void* stdout_buffer = nullptr;
  void* stderr_buffer = nullptr;
  code = nrq_process_stdout_text(process, &stdout_buffer);
  if (code == 0) code = nrq_process_stderr_text(process, &stderr_buffer);
  nrq_process_free(process);
  if (code != 0) {
    if (stdout_buffer != nullptr) nrq_process_free_bytes(stdout_buffer);
    if (stderr_buffer != nullptr) nrq_process_free_bytes(stderr_buffer);
    return failed(code);
  }
  if (out_exit_code != nullptr) {
    out_exit_code[0] = static_cast<int32_t>(exit_value);
  }
  if (out_stdout != nullptr) {
    *out_stdout = stdout_buffer;
  } else if (stdout_buffer != nullptr) {
    nrq_process_free_bytes(stdout_buffer);
  }
  if (out_stderr != nullptr) {
    *out_stderr = stderr_buffer;
  } else if (stderr_buffer != nullptr) {
    nrq_process_free_bytes(stderr_buffer);
  }
  return kOk;
  } catch (const std::bad_alloc&) {
    return kConfig;
  } catch (...) {
    return kConfig;
  }
}

int32_t nrq_cap_audit_configure(void* handle, const char* log_path,
                                const char* record_key_hex,
                                const char* anchor_path,
                                const char* anchor_key_hex,
                                int64_t max_records, int32_t max_archives,
                                int32_t sync_mode, int32_t required_mode) {
  if (log_path == nullptr || log_path[0] == '\0' ||
      record_key_hex == nullptr) {
    return kInvalid;
  }
  try {
    Lease lease;
    const int32_t status = begin_operation(handle, "audit.configure", log_path,
                                           lease);
    if (status != kOk) return status;
    if (lease.grant->kind != OperationKind::AuditConfigure) {
      return kWrongOperation;
    }
    std::vector<uint8_t> record_key;
    std::vector<uint8_t> anchor_key;
    SecretVectorWipe record_wipe{record_key};
    SecretVectorWipe anchor_wipe{anchor_key};
    const KeyDecode record_decode = decode_hex_key(record_key_hex, record_key);
    if (record_decode != KeyDecode::Ok) {
      const int32_t failure =
          record_decode == KeyDecode::Invalid ? NRQ_AUDIT_ERR_INVALID : kConfig;
      (void)emit_capability_event(
          "capability.operation_failed", "failure",
          record_decode == KeyDecode::Invalid ? "audit_key_invalid"
                                              : "audit_key_allocation_failed",
          "audit.configure", log_path, authority_label(lease.grant), failure);
      return failure;
    }
    const bool has_anchor = anchor_path != nullptr && anchor_path[0] != '\0';
    if (has_anchor) {
      const KeyDecode anchor_decode = decode_hex_key(anchor_key_hex, anchor_key);
      if (anchor_decode != KeyDecode::Ok) {
        const int32_t failure = anchor_decode == KeyDecode::Invalid
                                    ? NRQ_AUDIT_ERR_INVALID
                                    : kConfig;
        (void)emit_capability_event(
            "capability.operation_failed", "failure",
            anchor_decode == KeyDecode::Invalid
                ? "audit_anchor_key_invalid"
                : "audit_anchor_key_allocation_failed",
            "audit.configure", log_path, authority_label(lease.grant),
            failure);
        return failure;
      }
    }
    const int32_t configured = nrq_audit_configure(
        log_path, record_key.data(), record_key.size(),
        has_anchor ? anchor_key.data() : nullptr,
        has_anchor ? anchor_key.size() : 0, has_anchor ? anchor_path : nullptr,
        max_records, max_archives, sync_mode, required_mode);
    if (configured != 0) {
      (void)emit_capability_event("capability.operation_failed", "failure",
                                  "audit_configure_failed", "audit.configure",
                                  log_path, authority_label(lease.grant),
                                  configured);
    }
    return configured;
  } catch (const std::bad_alloc&) {
    return kConfig;
  } catch (...) {
    return kConfig;
  }
}

int32_t nrq_cap_audit_read(void* handle, const char* log_path,
                           void** out_text, size_t* out_len) {
  if (out_text == nullptr || out_len == nullptr || log_path == nullptr ||
      log_path[0] == '\0') {
    return kInvalid;
  }
  *out_text = nullptr;
  *out_len = 0;
  try {
    Lease lease;
    const int32_t status =
        begin_operation(handle, "audit.read", log_path, lease);
    if (status != kOk) return status;
    if (lease.grant->kind != OperationKind::AuditRead) return kWrongOperation;
    char* text = nullptr;
    size_t length = 0;
    const int32_t read_status =
        nirq::audit::read_log_file(log_path, &text, &length);
    if (read_status != 0) {
      (void)emit_capability_event("capability.operation_failed", "failure",
                                  "audit_read_failed", "audit.read", log_path,
                                  authority_label(lease.grant), read_status);
      return read_status;
    }
    *out_text = text;
    *out_len = length;
    return kOk;
  } catch (const std::bad_alloc&) {
    return kConfig;
  } catch (...) {
    return kConfig;
  }
}

int32_t nrq_cap_audit_status(void* handle, uint32_t* flags, uint64_t* records,
                             uint64_t* dropped_mandatory,
                             uint64_t* dropped_optional, int32_t* last_error,
                             uint64_t* anchor_seq, uint32_t* rotation_count) {
  try {
    Lease lease;
    const int32_t status =
        begin_operation(handle, "audit.status", "status", lease);
    if (status != kOk) return status;
    if (lease.grant->kind != OperationKind::AuditStatus) return kWrongOperation;
    return nrq_audit_status_scalars(flags, records, dropped_mandatory,
                                    dropped_optional, last_error, anchor_seq,
                                    rotation_count);
  } catch (const std::bad_alloc&) {
    return kConfig;
  } catch (...) {
    return kConfig;
  }
}

int32_t nrq_cap_ipc_server_create(void* handle, const char* endpoint_name,
                                  const void* trust, uint32_t max_sessions,
                                  uint64_t session_timeout_ms,
                                  uint32_t max_payload_bytes,
                                  void** out_server) {
  if (out_server == nullptr) return kInvalid;
  *out_server = nullptr;
  if (endpoint_name == nullptr) return kInvalid;
  try {
    Lease lease;
    const int32_t status =
        begin_operation(handle, "ipc.listen", endpoint_name, lease);
    if (status != kOk) return status;
    int32_t rc = nrq_ipc_server_create(endpoint_name, trust, max_sessions,
                                       session_timeout_ms, max_payload_bytes,
                                       out_server);
    if (rc != 0) {
      (void)emit_capability_event("capability.operation_failed", "failure",
                                  "backend_error", "ipc.listen", endpoint_name,
                                  authority_label(lease.grant), rc);
    }
    return rc;
  } catch (const std::bad_alloc&) {
    return kConfig;
  } catch (...) {
    return kConfig;
  }
}

int32_t nrq_cap_ipc_connect(void* handle, const char* endpoint_name,
                            const void* trust, int64_t timeout_ms,
                            void** out_session) {
  if (out_session == nullptr) return kInvalid;
  *out_session = nullptr;
  if (endpoint_name == nullptr) return kInvalid;
  try {
    Lease lease;
    const int32_t status =
        begin_operation(handle, "ipc.connect", endpoint_name, lease);
    if (status != kOk) return status;
    int32_t rc =
        nrq_ipc_connect(endpoint_name, trust, timeout_ms, out_session);
    if (rc != 0) {
      (void)emit_capability_event("capability.operation_failed", "failure",
                                  "backend_error", "ipc.connect", endpoint_name,
                                  authority_label(lease.grant), rc);
    }
    return rc;
  } catch (const std::bad_alloc&) {
    return kConfig;
  } catch (...) {
    return kConfig;
  }
}

}  // extern "C"
