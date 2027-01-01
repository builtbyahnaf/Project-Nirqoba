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
  const UCHAR count = *GetSidSubAuthorityCount(label->Label.Sid);
  if (count == 0) return NRQ_PLATFORM_INTEGRITY_UNKNOWN;
  return integrity_from_rid(
      *GetSidSubAuthority(label->Label.Sid, static_cast<DWORD>(count - 1)));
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
         std::strcmp(a.user_id, b.user_id) == 0 &&
         std::strcmp(a.executable_hash, b.executable_hash) == 0 &&
         std::strcmp(a.image_hash, b.image_hash) == 0;
}

bool valid_identity(const NrqPlatformIdentity* id) {
  return id != nullptr && id->struct_size == sizeof(NrqPlatformIdentity) &&
         id->pid != 0 && id->process_creation_time != 0 &&
         id->user_id[0] != '\0' && id->image_hash[0] != '\0';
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
}  // extern "C"