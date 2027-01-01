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

namespace {

using nirq::win32::utf8_to_wide;
using nirq::win32::wide_to_utf8;
using nirq::win32::win32_error_text;

int32_t win_error(DWORD error) {
  return static_cast<int32_t>(error == ERROR_SUCCESS ? ERROR_GEN_FAILURE : error);
}

bool sha256_bytes(const void* data, size_t len, char out_hex[65]) {
  BCRYPT_ALG_HANDLE alg = nullptr;
  BCRYPT_HASH_HANDLE hash = nullptr;
  uint8_t digest[32] = {};
  bool ok = false;
  if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0 &&
      BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) >= 0 &&
      BCryptHashData(hash, static_cast<PUCHAR>(const_cast<void*>(data)),
                     static_cast<ULONG>(len), 0) >= 0 &&
      BCryptFinishHash(hash, digest, sizeof(digest), 0) >= 0) {
    static constexpr char kHex[] = "0123456789abcdef";
    for (size_t i = 0; i < sizeof(digest); ++i) {
      out_hex[i * 2] = kHex[digest[i] >> 4];
      out_hex[i * 2 + 1] = kHex[digest[i] & 0x0f];
    }
    out_hex[64] = '\0';
    ok = true;
  }
  if (hash != nullptr) BCryptDestroyHash(hash);
  if (alg != nullptr) BCryptCloseAlgorithmProvider(alg, 0);
  return ok;
}

bool sha256_string(const std::string& text, char out_hex[65]) {
  return sha256_bytes(text.data(), text.size(), out_hex);
}

bool sha256_file(const std::wstring& path, int64_t* out_size,
                 char out_hex[65]) {
  HANDLE file = CreateFileW(path.c_str(), GENERIC_READ,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            nullptr, OPEN_EXISTING,
                            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN,
                            nullptr);
  if (file == INVALID_HANDLE_VALUE) return false;
  BCRYPT_ALG_HANDLE alg = nullptr;
  BCRYPT_HASH_HANDLE hash = nullptr;
  std::vector<uint8_t> buffer(64 * 1024);
  LARGE_INTEGER size{};
  int64_t total = 0;
  bool ok = GetFileSizeEx(file, &size) != 0;
  if (ok) total = static_cast<int64_t>(size.QuadPart);
  if (ok && BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0 &&
      BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) >= 0) {
    for (;;) {
      DWORD read = 0;
      if (!ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()),
                    &read, nullptr)) {
        ok = false;
        break;
      }
      if (read == 0) break;
      if (BCryptHashData(hash, buffer.data(), read, 0) < 0) {
        ok = false;
        break;
      }
    }
    uint8_t digest[32] = {};
    if (ok && BCryptFinishHash(hash, digest, sizeof(digest), 0) >= 0) {
      static constexpr char kHex[] = "0123456789abcdef";
      for (size_t i = 0; i < sizeof(digest); ++i) {
        out_hex[i * 2] = kHex[digest[i] >> 4];
        out_hex[i * 2 + 1] = kHex[digest[i] & 0x0f];
      }
      out_hex[64] = '\0';
    } else {
      ok = false;
    }
  } else {
    ok = false;
  }
  if (hash != nullptr) BCryptDestroyHash(hash);
  if (alg != nullptr) BCryptCloseAlgorithmProvider(alg, 0);
  CloseHandle(file);
  if (ok && out_size != nullptr) *out_size = total;
  return ok;
}

uint32_t integrity_from_rid(DWORD rid) {
  if (rid < SECURITY_MANDATORY_LOW_RID) return NRQ_PLATFORM_INTEGRITY_UNTRUSTED;
  if (rid < SECURITY_MANDATORY_MEDIUM_RID) return NRQ_PLATFORM_INTEGRITY_LOW;
  if (rid < SECURITY_MANDATORY_HIGH_RID) return NRQ_PLATFORM_INTEGRITY_MEDIUM;
  if (rid < SECURITY_MANDATORY_SYSTEM_RID) return NRQ_PLATFORM_INTEGRITY_HIGH;
  return NRQ_PLATFORM_INTEGRITY_SYSTEM;
}

uint32_t token_integrity(HANDLE token) {
  DWORD needed = 0;
  GetTokenInformation(token, TokenIntegrityLevel, nullptr, 0, &needed);
  if (needed == 0) return NRQ_PLATFORM_INTEGRITY_UNKNOWN;
  std::vector<uint8_t> buffer(needed);
  if (!GetTokenInformation(token, TokenIntegrityLevel, buffer.data(), needed,
                           &needed)) {
    return NRQ_PLATFORM_INTEGRITY_UNKNOWN;
  }
  const auto* label =
      reinterpret_cast<const TOKEN_MANDATORY_LABEL*>(buffer.data());
  if (label->Label.Sid == nullptr) return NRQ_PLATFORM_INTEGRITY_UNKNOWN;
  const UCHAR* count_ptr = GetSidSubAuthorityCount(label->Label.Sid);
  if (count_ptr == nullptr) return NRQ_PLATFORM_INTEGRITY_UNKNOWN;
  const UCHAR count = *count_ptr;
  if (count == 0) return NRQ_PLATFORM_INTEGRITY_UNKNOWN;
  const PDWORD rid =
      GetSidSubAuthority(label->Label.Sid, static_cast<DWORD>(count - 1));
  if (rid == nullptr) return NRQ_PLATFORM_INTEGRITY_UNKNOWN;
  return integrity_from_rid(*rid);
}

bool token_user_string(HANDLE token, char out[NRQ_PLATFORM_IDENTITY_USER_CHARS]) {
  DWORD needed = 0;
  GetTokenInformation(token, TokenUser, nullptr, 0, &needed);
  if (needed == 0) return false;
  std::vector<uint8_t> buffer(needed);
  if (!GetTokenInformation(token, TokenUser, buffer.data(), needed, &needed)) {
    return false;
  }
  const auto* user = reinterpret_cast<const TOKEN_USER*>(buffer.data());
  if (user->User.Sid == nullptr) return false;
  LPWSTR sid_text = nullptr;
  if (!ConvertSidToStringSidW(user->User.Sid, &sid_text)) return false;
  const std::string utf8 = wide_to_utf8(sid_text);
  LocalFree(sid_text);
  if (utf8.empty() || utf8.size() >= NRQ_PLATFORM_IDENTITY_USER_CHARS) return false;
  std::memset(out, 0, NRQ_PLATFORM_IDENTITY_USER_CHARS);
  std::memcpy(out, utf8.data(), utf8.size());
  return true;
}

bool fill_identity(HANDLE process, DWORD pid, NrqPlatformIdentity* out) {
  if (process == nullptr || out == nullptr) return false;
  NrqPlatformIdentity id{};
  id.struct_size = sizeof(id);
  id.platform = NRQ_PLATFORM_WINDOWS;
  id.pid = static_cast<uint64_t>(pid);

  FILETIME creation{}, exit_time{}, kernel{}, user{};
  if (!GetProcessTimes(process, &creation, &exit_time, &kernel, &user)) {
    return false;
  }
  id.process_creation_time =
      (static_cast<uint64_t>(creation.dwHighDateTime) << 32) |
      static_cast<uint64_t>(creation.dwLowDateTime);

  std::wstring image(32768, L'\0');
  DWORD image_len = static_cast<DWORD>(image.size());
  if (!QueryFullProcessImageNameW(process, 0, image.data(), &image_len) ||
      image_len == 0) {
    return false;
  }
  image.resize(image_len);
  const std::string image_utf8 = wide_to_utf8(image);
  if (!sha256_string(image_utf8, id.executable_hash)) return false;

  HANDLE image_file = CreateFileW(
      image.c_str(), GENERIC_READ,
      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (image_file == INVALID_HANDLE_VALUE) return false;
  BY_HANDLE_FILE_INFORMATION info{};
  const bool got_info = GetFileInformationByHandle(image_file, &info) != 0;
  CloseHandle(image_file);
  if (!got_info) return false;
  id.image_volume_serial =
      static_cast<uint64_t>(info.dwVolumeSerialNumber);
  id.image_file_index =
      (static_cast<uint64_t>(info.nFileIndexHigh) << 32) |
      static_cast<uint64_t>(info.nFileIndexLow);
  int64_t image_size = 0;
  if (!sha256_file(image, &image_size, id.image_hash)) return false;
  id.image_size = static_cast<uint64_t>(image_size < 0 ? 0 : image_size);

  HANDLE token = nullptr;
  if (!OpenProcessToken(process, TOKEN_QUERY, &token)) return false;
  id.integrity_level = token_integrity(token);
  TOKEN_ELEVATION elevation{};
  DWORD elevation_len = sizeof(elevation);
  if (GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation),
                          &elevation_len) &&
      elevation.TokenIsElevated != 0) {
    id.flags |= NRQ_PLATFORM_TOKEN_ELEVATED;
  }
  const bool got_user = token_user_string(token, id.user_id);
  CloseHandle(token);
  if (!got_user) return false;

  *out = id;
  return true;
}

bool identity_fields_equal(const NrqPlatformIdentity& a,
                           const NrqPlatformIdentity& b) {
  return a.platform == b.platform && a.pid == b.pid &&
         a.process_creation_time == b.process_creation_time &&
         a.image_volume_serial == b.image_volume_serial &&
         a.image_file_index == b.image_file_index &&
         a.image_size == b.image_size &&
         a.integrity_level == b.integrity_level &&
         a.flags == b.flags &&
         std::strcmp(a.user_id, b.user_id) == 0 &&
         std::strcmp(a.executable_hash, b.executable_hash) == 0 &&
         std::strcmp(a.image_hash, b.image_hash) == 0;
}

bool valid_identity(const NrqPlatformIdentity* id) {
  return id != nullptr && id->struct_size == sizeof(NrqPlatformIdentity) &&
         id->pid != 0 && id->process_creation_time != 0 &&
         id->user_id[0] != '\0' && id->image_hash[0] != '\0';
}

struct TokenHandle {
  // Serializes per-token operations so a concurrent free cannot close the
  // native handle while another operation is still using it.
  std::mutex mutex;
  HANDLE handle = nullptr;
  uint32_t features = 0;
};

std::mutex& token_registry_mutex() {
  static std::mutex* mutex = new std::mutex();
  return *mutex;
}

std::unordered_map<void*, std::shared_ptr<TokenHandle>>& token_registry() {
  static auto* map = new std::unordered_map<void*, std::shared_ptr<TokenHandle>>();
  return *map;
}

std::shared_ptr<TokenHandle> lookup_token(void* handle) {
  std::lock_guard<std::mutex> lock(token_registry_mutex());
  auto it = token_registry().find(handle);
  return it == token_registry().end() ? nullptr : it->second;
}

int32_t register_token(HANDLE native, uint32_t features, void** out) {
  if (native == nullptr || out == nullptr) return -NRQ_PLATFORM_ERR_INVALID;
  try {
    auto entry = std::make_shared<TokenHandle>();
    entry->handle = native;
    entry->features = features;
    void* key = entry.get();
    std::lock_guard<std::mutex> lock(token_registry_mutex());
    const auto inserted = token_registry().emplace(key, std::move(entry));
    if (!inserted.second) return -NRQ_PLATFORM_ERR_STATE;
    *out = key;
    return 0;
  } catch (const std::bad_alloc&) {
    return -NRQ_PLATFORM_ERR_STATE;
  }
}

// Builds a restricted primary token from an open token handle. The caller's
// user SID is supplied as the restricting SID so access checks are evaluated
// against both the normal and restricted SID lists; DISABLE_MAX_PRIVILEGE removes
// privileges that are not enabled by default and LUA_TOKEN marks the token as
// a least-privilege token.
bool create_restricted_native(HANDLE source, HANDLE* out) {
  *out = nullptr;
  DWORD needed = 0;
  GetTokenInformation(source, TokenUser, nullptr, 0, &needed);
  if (needed == 0) return false;
  std::vector<uint8_t> buffer(needed);
  if (!GetTokenInformation(source, TokenUser, buffer.data(), needed,
                           &needed)) {
    return false;
  }
  const auto* user = reinterpret_cast<const TOKEN_USER*>(buffer.data());
  SID_AND_ATTRIBUTES restricting[1]{};
  restricting[0].Sid = user->User.Sid;
  restricting[0].Attributes = 0;
  HANDLE restricted = nullptr;
  const DWORD flags = DISABLE_MAX_PRIVILEGE | LUA_TOKEN;
  if (!CreateRestrictedToken(source, flags, 0, nullptr, 0, nullptr, 1,
                             restricting, &restricted)) {
    return false;
  }
  *out = restricted;
  return true;
}

bool set_low_integrity(HANDLE token) {
  PSID low_sid = nullptr;
  SID_IDENTIFIER_AUTHORITY authority = SECURITY_MANDATORY_LABEL_AUTHORITY;
  if (!AllocateAndInitializeSid(&authority, 1, SECURITY_MANDATORY_LOW_RID, 0,
                                0, 0, 0, 0, 0, 0, &low_sid)) {
    return false;
  }
  TOKEN_MANDATORY_LABEL label{};
  label.Label.Attributes = SE_GROUP_INTEGRITY;
  label.Label.Sid = low_sid;
  const BOOL set = SetTokenInformation(
      token, TokenIntegrityLevel, &label,
      sizeof(label) + static_cast<DWORD>(GetLengthSid(low_sid)));
  FreeSid(low_sid);
  return set != 0;
}

}  // namespace

namespace nirq::platform_security {
uint32_t platform_supported_features() {
  return NRQ_PLATFORM_FEATURE_RESTRICTED_TOKEN |
         NRQ_PLATFORM_FEATURE_LOW_INTEGRITY |
         NRQ_PLATFORM_FEATURE_STRIP_SENSITIVE_ENV |
         NRQ_PLATFORM_FEATURE_CLEAR_ENV |
         NRQ_PLATFORM_FEATURE_REQUIRE_ABS_IMAGE |
         NRQ_PLATFORM_FEATURE_STRICT_HANDLE_LIST;
}

bool identity_from_native_handle(void* native_process, uint64_t pid,
                                 NrqPlatformIdentity* out_identity) {
  if (native_process == nullptr || native_process == INVALID_HANDLE_VALUE ||
      out_identity == nullptr) {
    return false;
  }
  return fill_identity(static_cast<HANDLE>(native_process), static_cast<DWORD>(pid),
                       out_identity);
}

int32_t create_launch_token(uint32_t features, void** out_native_handle,
                            uint32_t* out_applied, bool* out_restricted) {
  if (out_native_handle == nullptr) return -NRQ_PLATFORM_ERR_INVALID;
  *out_native_handle = nullptr;
  if (out_applied != nullptr) *out_applied = 0;
  if (out_restricted != nullptr) *out_restricted = false;
  const uint32_t allowed =
      NRQ_PLATFORM_FEATURE_RESTRICTED_TOKEN | NRQ_PLATFORM_FEATURE_LOW_INTEGRITY;
  if ((features & ~allowed) != 0) return -NRQ_PLATFORM_ERR_POLICY;
  if (features == 0) return 0;

  HANDLE source = nullptr;
  if (!OpenProcessToken(GetCurrentProcess(),
                        TOKEN_QUERY | TOKEN_DUPLICATE |
                            TOKEN_ASSIGN_PRIMARY | TOKEN_ADJUST_DEFAULT |
                            TOKEN_ADJUST_PRIVILEGES | TOKEN_ADJUST_GROUPS,
                        &source)) {
    return -NRQ_PLATFORM_ERR_DENIED;
  }
  HANDLE launch = nullptr;
  uint32_t applied = 0;
  bool restricted = false;
  if ((features & NRQ_PLATFORM_FEATURE_RESTRICTED_TOKEN) != 0) {
    if (!create_restricted_native(source, &launch)) {
      CloseHandle(source);
      return -NRQ_PLATFORM_ERR_DENIED;
    }
    applied |= NRQ_PLATFORM_FEATURE_RESTRICTED_TOKEN;
    restricted = true;
  } else {
    if (!DuplicateTokenEx(source, TOKEN_QUERY | TOKEN_DUPLICATE |
                                      TOKEN_ASSIGN_PRIMARY |
                                      TOKEN_ADJUST_DEFAULT |
                                      TOKEN_ADJUST_PRIVILEGES |
                                      TOKEN_ADJUST_GROUPS,
                          nullptr, SecurityImpersonation, TokenPrimary,
                          &launch)) {
      CloseHandle(source);
      return -NRQ_PLATFORM_ERR_DENIED;
    }
  }
  CloseHandle(source);
  if ((features & NRQ_PLATFORM_FEATURE_LOW_INTEGRITY) != 0) {
    if (!set_low_integrity(launch)) {
      CloseHandle(launch);
      return -NRQ_PLATFORM_ERR_DENIED;
    }
    applied |= NRQ_PLATFORM_FEATURE_LOW_INTEGRITY;
  }
  *out_native_handle = launch;
  if (out_applied != nullptr) *out_applied = applied;
  if (out_restricted != nullptr) *out_restricted = restricted;
  return 0;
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

int32_t nrq_platform_identity_self(NrqPlatformIdentity* out_identity) {
  if (out_identity == nullptr) return -NRQ_PLATFORM_ERR_INVALID;
  if (!fill_identity(GetCurrentProcess(), GetCurrentProcessId(),
                     out_identity)) {
    (void)nirq::platform_security::emit_event(
        "runtime.platform_identity_rejected", "denied", "query_failed",
        "platform.identity", "process-identity", "platform",
        -NRQ_PLATFORM_ERR_STATE);
    return -NRQ_PLATFORM_ERR_STATE;
  }
  (void)nirq::platform_security::emit_event(
      "runtime.platform_identity_verified", "success", "captured",
      "platform.identity", "process-identity", "platform", 0);
  return 0;
}

int32_t nrq_platform_identity_query(uint64_t pid,
                                    NrqPlatformIdentity* out_identity) {
  if (out_identity == nullptr || pid == 0 || pid > 0xffffffffULL) {
    return -NRQ_PLATFORM_ERR_INVALID;
  }
  HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                               static_cast<DWORD>(pid));
  if (process == nullptr) {
    const DWORD error = GetLastError();
    const int32_t code = error == ERROR_INVALID_PARAMETER
                             ? -NRQ_PLATFORM_ERR_STALE
                             : -NRQ_PLATFORM_ERR_DENIED;
    (void)nirq::platform_security::emit_event(
        "runtime.platform_identity_rejected", "denied", "open_failed",
        "platform.identity", "process-identity", "platform", code);
    return code;
  }
  const bool ok = fill_identity(process, static_cast<DWORD>(pid), out_identity);
  CloseHandle(process);
  if (!ok) {
    (void)nirq::platform_security::emit_event(
        "runtime.platform_identity_rejected", "denied", "query_failed",
        "platform.identity", "process-identity", "platform",
        -NRQ_PLATFORM_ERR_DENIED);
    return -NRQ_PLATFORM_ERR_DENIED;
  }
  (void)nirq::platform_security::emit_event(
      "runtime.platform_identity_verified", "success", "captured",
      "platform.identity", "process-identity", "platform", 0);
  return 0;
}

int32_t nrq_platform_identity_revalidate(
    const NrqPlatformIdentity* identity) {
  if (!valid_identity(identity)) return -NRQ_PLATFORM_ERR_INVALID;
  HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION |
                                   SYNCHRONIZE,
                               FALSE, static_cast<DWORD>(identity->pid));
  if (process == nullptr) {
    const DWORD error = GetLastError();
    const int32_t code = error == ERROR_INVALID_PARAMETER
                             ? -NRQ_PLATFORM_ERR_STALE
                             : -NRQ_PLATFORM_ERR_DENIED;
    (void)nirq::platform_security::emit_event(
        "runtime.platform_identity_rejected", "denied", "open_failed",
        "platform.identity", "process-identity", "platform", code);
    return code;
  }
  if (WaitForSingleObject(process, 0) == WAIT_OBJECT_0) {
    CloseHandle(process);
    (void)nirq::platform_security::emit_event(
        "runtime.platform_identity_rejected", "denied", "exited",
        "platform.identity", "process-identity", "platform",
        -NRQ_PLATFORM_ERR_STALE);
    return -NRQ_PLATFORM_ERR_STALE;
  }
  NrqPlatformIdentity current{};
  const bool ok = fill_identity(process, static_cast<DWORD>(identity->pid),
                                &current);
  CloseHandle(process);
  if (!ok || !identity_fields_equal(*identity, current)) {
    (void)nirq::platform_security::emit_event(
        "runtime.platform_identity_rejected", "denied",
        ok ? "identity_mismatch" : "query_failed", "platform.identity",
        "process-identity", "platform", -NRQ_PLATFORM_ERR_STALE);
    return -NRQ_PLATFORM_ERR_STALE;
  }
  (void)nirq::platform_security::emit_event(
      "runtime.platform_identity_verified", "success", "revalidated",
      "platform.identity", "process-identity", "platform", 0);
  return 0;
}

int32_t nrq_platform_identity_equal(const NrqPlatformIdentity* a,
                                    const NrqPlatformIdentity* b) {
  if (a == nullptr || b == nullptr ||
      a->struct_size != sizeof(NrqPlatformIdentity) ||
      b->struct_size != sizeof(NrqPlatformIdentity)) {
    return -NRQ_PLATFORM_ERR_INVALID;
  }
  return identity_fields_equal(*a, *b) ? 1 : 0;
}

int32_t nrq_platform_token_current(void** out_token) {
  if (out_token == nullptr) return -NRQ_PLATFORM_ERR_INVALID;
  *out_token = nullptr;
  HANDLE token = nullptr;
  if (!OpenProcessToken(GetCurrentProcess(),
                        TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ADJUST_PRIVILEGES |
                            TOKEN_ADJUST_DEFAULT,
                        &token)) {
    return win_error(GetLastError());
  }
  const int32_t rc = register_token(token, 0, out_token);
  if (rc != 0) {
    CloseHandle(token);
    return rc;
  }
  const int32_t emit = nirq::platform_security::emit_event(
      "runtime.platform_token_created", "success", "opened",
      "platform.token", "platform-token", "platform", 0);
  if (nirq::platform_security::audit_blocks(emit)) {
    nrq_platform_token_free(*out_token);
    *out_token = nullptr;
    return -NRQ_PLATFORM_ERR_AUDIT;
  }
  return 0;
}

int32_t nrq_platform_token_duplicate(void* handle, uint32_t desired_access,
                                     void** out_token) {
  if (out_token == nullptr) return -NRQ_PLATFORM_ERR_INVALID;
  *out_token = nullptr;
  auto source = lookup_token(handle);
  if (!source) return -NRQ_PLATFORM_ERR_DENIED;
  const DWORD access =
      desired_access == 0
          ? (TOKEN_QUERY | TOKEN_DUPLICATE | TOKEN_ASSIGN_PRIMARY |
             TOKEN_ADJUST_PRIVILEGES | TOKEN_ADJUST_DEFAULT | TOKEN_ADJUST_GROUPS)
          : static_cast<DWORD>(desired_access);
  HANDLE duplicate = nullptr;
  {
    std::lock_guard<std::mutex> lock(source->mutex);
    if (source->handle == nullptr) return -NRQ_PLATFORM_ERR_DENIED;
    if (!DuplicateTokenEx(source->handle, access, nullptr,
                          SecurityImpersonation, TokenPrimary, &duplicate)) {
      return -NRQ_PLATFORM_ERR_DENIED;
    }
  }
  uint32_t flags = 0;
  if (IsTokenRestricted(duplicate)) flags |= NRQ_PLATFORM_TOKEN_RESTRICTED;
  const int32_t rc = register_token(duplicate, flags, out_token);
  if (rc != 0) {
    CloseHandle(duplicate);
    return rc;
  }
  const int32_t emit = nirq::platform_security::emit_event(
      "runtime.platform_token_created", "success", "duplicated",
      "platform.token", "platform-token", "platform", 0);
  if (nirq::platform_security::audit_blocks(emit)) {
    nrq_platform_token_free(*out_token);
    *out_token = nullptr;
    return -NRQ_PLATFORM_ERR_AUDIT;
  }
  return 0;
}

int32_t nrq_platform_token_restrict(void* handle, uint32_t features,
                                    void** out_restricted) {
  if (out_restricted == nullptr) return -NRQ_PLATFORM_ERR_INVALID;
  *out_restricted = nullptr;
  if ((features &
       ~(NRQ_PLATFORM_FEATURE_RESTRICTED_TOKEN |
         NRQ_PLATFORM_FEATURE_LOW_INTEGRITY)) != 0) {
    return -NRQ_PLATFORM_ERR_INVALID;
  }
  auto source = lookup_token(handle);
  if (!source) return -NRQ_PLATFORM_ERR_DENIED;
  HANDLE restricted = nullptr;
  {
    std::lock_guard<std::mutex> lock(source->mutex);
    if (source->handle == nullptr) return -NRQ_PLATFORM_ERR_DENIED;
    if (!create_restricted_native(source->handle, &restricted)) {
      const DWORD error = GetLastError();
      (void)nirq::platform_security::emit_event(
          "runtime.platform_policy_denied", "denied",
          "token_restriction_failed", "platform.token", "platform-token",
          "platform");
      return win_error(error);
    }
  }
  uint32_t applied = NRQ_PLATFORM_FEATURE_RESTRICTED_TOKEN;
  if ((features & NRQ_PLATFORM_FEATURE_LOW_INTEGRITY) != 0) {
    if (!set_low_integrity(restricted)) {
      const DWORD error = GetLastError();
      CloseHandle(restricted);
      return win_error(error);
    }
    applied |= NRQ_PLATFORM_FEATURE_LOW_INTEGRITY;
  }
  const int32_t rc = register_token(restricted, applied, out_restricted);
  if (rc != 0) CloseHandle(restricted);
  if (rc == 0) {
    const int32_t emit = nirq::platform_security::emit_event(
        "runtime.platform_token_restricted", "success", "restricted",
        "platform.token", "platform-token", "platform",
        static_cast<int64_t>(applied));
    if (nirq::platform_security::audit_blocks(emit)) {
      nrq_platform_token_free(*out_restricted);
      *out_restricted = nullptr;
      return -NRQ_PLATFORM_ERR_AUDIT;
    }
  }
  return rc;
}

int32_t nrq_platform_token_query(void* handle, uint32_t* out_flags,
                                 uint32_t* out_integrity,
                                 uint32_t* out_privilege_count,
                                 uint32_t* out_group_count) {
  auto token = lookup_token(handle);
  if (!token) return -NRQ_PLATFORM_ERR_DENIED;
  std::lock_guard<std::mutex> lock(token->mutex);
  if (token->handle == nullptr) return -NRQ_PLATFORM_ERR_DENIED;
  uint32_t flags = 0;
  if (IsTokenRestricted(token->handle)) flags |= NRQ_PLATFORM_TOKEN_RESTRICTED;
  TOKEN_ELEVATION elevation{};
  DWORD elevation_len = sizeof(elevation);
  if (GetTokenInformation(token->handle, TokenElevation, &elevation,
                          sizeof(elevation), &elevation_len) &&
      elevation.TokenIsElevated != 0) {
    flags |= NRQ_PLATFORM_TOKEN_ELEVATED;
  }
  const uint32_t integrity = token_integrity(token->handle);
  if (integrity == NRQ_PLATFORM_INTEGRITY_LOW ||
      integrity == NRQ_PLATFORM_INTEGRITY_UNTRUSTED) {
    flags |= NRQ_PLATFORM_TOKEN_LOW_INTEGRITY;
  }
  DWORD privilege_count = 0;
  DWORD needed = 0;
  GetTokenInformation(token->handle, TokenPrivileges, nullptr, 0, &needed);
  if (needed > 0) {
    std::vector<uint8_t> buffer(needed);
    if (GetTokenInformation(token->handle, TokenPrivileges, buffer.data(),
                            needed, &needed)) {
      privilege_count =
          reinterpret_cast<const TOKEN_PRIVILEGES*>(buffer.data())->PrivilegeCount;
    }
  }
  DWORD group_count = 0;
  needed = 0;
  GetTokenInformation(token->handle, TokenGroups, nullptr, 0, &needed);
  if (needed > 0) {
    std::vector<uint8_t> buffer(needed);
    if (GetTokenInformation(token->handle, TokenGroups, buffer.data(), needed,
                            &needed)) {
      group_count = reinterpret_cast<const TOKEN_GROUPS*>(buffer.data())->GroupCount;
    }
  }
  if (out_flags != nullptr) *out_flags = flags;
  if (out_integrity != nullptr) *out_integrity = integrity;
  if (out_privilege_count != nullptr) {
    *out_privilege_count = privilege_count;
  }
  if (out_group_count != nullptr) *out_group_count = group_count;
  return 0;
}

int32_t nrq_platform_token_remove_privilege(void* handle, const char* name,
                                            int32_t* out_changed) {
  if (out_changed != nullptr) *out_changed = 0;
  if (name == nullptr || *name == '\0') return -NRQ_PLATFORM_ERR_INVALID;
  auto token = lookup_token(handle);
  if (!token) return -NRQ_PLATFORM_ERR_DENIED;
  std::lock_guard<std::mutex> lock(token->mutex);
  if (token->handle == nullptr) return -NRQ_PLATFORM_ERR_DENIED;
  const std::wstring wide_name = utf8_to_wide(name);
  if (wide_name.empty()) return -NRQ_PLATFORM_ERR_INVALID;
  LUID luid{};
  if (!LookupPrivilegeValueW(nullptr, wide_name.c_str(), &luid)) {
    return -NRQ_PLATFORM_ERR_INVALID;
  }
  // Check current privileges first so an absent privilege is reported as
  // unchanged rather than as an adjustment failure.
  DWORD needed = 0;
  GetTokenInformation(token->handle, TokenPrivileges, nullptr, 0, &needed);
  bool present = false;
  if (needed > 0) {
    std::vector<uint8_t> buffer(needed);
    if (GetTokenInformation(token->handle, TokenPrivileges, buffer.data(),
                            needed, &needed)) {
      const auto* privileges =
          reinterpret_cast<const TOKEN_PRIVILEGES*>(buffer.data());
      for (DWORD i = 0; i < privileges->PrivilegeCount; ++i) {
        if (privileges->Privileges[i].Luid.LowPart == luid.LowPart &&
            privileges->Privileges[i].Luid.HighPart == luid.HighPart) {
          present = true;
          break;
        }
      }
    }
  }
  if (!present) return 0;
  TOKEN_PRIVILEGES change{};
  change.PrivilegeCount = 1;
  change.Privileges[0].Luid = luid;
  change.Privileges[0].Attributes = SE_PRIVILEGE_REMOVED;
  if (!AdjustTokenPrivileges(token->handle, FALSE, &change, 0, nullptr,
                             nullptr)) {
    return win_error(GetLastError());
  }
  const DWORD error = GetLastError();
  if (error == ERROR_NOT_ALL_ASSIGNED) return 0;
  if (out_changed != nullptr) *out_changed = 1;
  (void)nirq::platform_security::emit_event(
      "runtime.platform_privilege_removed", "success", "privilege_removed",
      "platform.token", "platform-token", "platform", 0);
  return 0;
}

int32_t nrq_platform_token_free(void* handle) {
  if (handle == nullptr) return 0;
  std::shared_ptr<TokenHandle> token;
  {
    std::lock_guard<std::mutex> lock(token_registry_mutex());
    auto it = token_registry().find(handle);
    if (it == token_registry().end()) return 0;  // Idempotent free.
    token = it->second;
    token_registry().erase(it);
  }
  if (token) {
    std::lock_guard<std::mutex> lock(token->mutex);
    if (token->handle != nullptr) {
      CloseHandle(token->handle);
      token->handle = nullptr;
    }
  }
  return 0;
}

}  // extern "C"