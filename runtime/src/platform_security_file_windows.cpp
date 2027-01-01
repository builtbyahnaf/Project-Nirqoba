// runtime/src/platform_security_file_windows.cpp
// Windows handle-based filesystem identity, reparse rejection and secure
// temporary-file ownership for S10.
#include "platform_security_internal.h"

#ifndef _WIN32
#  error "platform_security_file_windows.cpp is Windows-only."
#endif

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <bcrypt.h>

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

using nirq::win32::utf8_path_to_wide;
using nirq::win32::utf8_to_wide;
using nirq::win32::wide_to_utf8;

struct FileHandle {
  HANDLE handle = INVALID_HANDLE_VALUE;
  bool closed = false;
};

std::mutex& file_registry_mutex() {
  static std::mutex* mutex = new std::mutex();
  return *mutex;
}

std::unordered_map<void*, std::shared_ptr<FileHandle>>& file_registry() {
  static auto* map = new std::unordered_map<void*, std::shared_ptr<FileHandle>>();
  return *map;
}

std::shared_ptr<FileHandle> lookup_file(void* key) {
  if (key == nullptr) return nullptr;
  std::lock_guard<std::mutex> lock(file_registry_mutex());
  auto it = file_registry().find(key);
  return it == file_registry().end() ? nullptr : it->second;
}

int32_t register_file(HANDLE native, void** out) {
  if (native == nullptr || native == INVALID_HANDLE_VALUE || out == nullptr) {
    return -NRQ_PLATFORM_ERR_INVALID;
  }
  auto entry = std::make_shared<FileHandle>();
  entry->handle = native;
  void* key = entry.get();
  std::lock_guard<std::mutex> lock(file_registry_mutex());
  file_registry().emplace(key, entry);
  *out = key;
  return 0;
}

void close_native(FileHandle& file) {
  if (file.handle != nullptr && file.handle != INVALID_HANDLE_VALUE) {
    CloseHandle(file.handle);
  }
  file.handle = INVALID_HANDLE_VALUE;
  file.closed = true;
}

bool has_dotdot_component(const std::wstring& path) {
  size_t start = 0;
  while (start <= path.size()) {
    size_t end = start;
    while (end < path.size() && path[end] != L'\\' && path[end] != L'/') {
      ++end;
    }
    if (end - start == 2 && path[start] == L'.' && path[start + 1] == L'.') {
      return true;
    }
    if (end == path.size()) break;
    start = end + 1;
  }
  return false;
}

bool has_device_prefix(const std::wstring& path) {
  if (path.size() < 4) return false;
  if (path[0] != L'\\' || path[1] != L'\\') return false;
  if (path[2] == L'.') return true;
  if (path[2] == L'?' && path.size() >= 13 &&
      _wcsnicmp(path.c_str() + 4, L"GLOBALROOT", 10) == 0) {
    return true;
  }
  return false;
}

bool path_has_reparse_component(const std::wstring& full) {
  // Check every existing directory component and the final component without
  // following a reparse point. GetFileAttributesW reports the reparse attribute
  // on the link itself.
  for (size_t i = 0; i < full.size(); ++i) {
    const bool at_end = i + 1 == full.size();
    if (!at_end && full[i] != L'\\' && full[i] != L'/') continue;
    const size_t length = at_end ? full.size() : i;
    if (length <= 3) continue;  // Drive root.
    const std::wstring prefix = full.substr(0, length);
    const DWORD attrs = GetFileAttributesW(prefix.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES &&
        (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
      return true;
    }
  }
  return false;
}

bool make_full_path(const std::wstring& input, std::wstring& out) {
  if (input.empty()) return false;
  std::vector<wchar_t> buffer(32768);
  const DWORD length = GetFullPathNameW(
      input.c_str(), static_cast<DWORD>(buffer.size()), buffer.data(), nullptr);
  if (length == 0 || length >= buffer.size()) return false;
  out.assign(buffer.data(), length);
  return true;
}

int32_t wide_path_check(const std::wstring& input, uint32_t flags,
                        std::wstring& full) {
  if (input.empty() || has_device_prefix(input) ||
      has_dotdot_component(input)) {
    return -NRQ_PLATFORM_ERR_INVALID;
  }
  if (!make_full_path(input, full)) return -NRQ_PLATFORM_ERR_INVALID;
  if ((flags & NRQ_PLATFORM_OPEN_REJECT_REPARSE) != 0 &&
      path_has_reparse_component(full)) {
    return -NRQ_PLATFORM_ERR_REPARSE;
  }
  return 0;
}

int32_t identity_from_handle(HANDLE handle, NrqPlatformFileIdentity* out) {
  if (out == nullptr) return -NRQ_PLATFORM_ERR_INVALID;
  BY_HANDLE_FILE_INFORMATION info{};
  if (!GetFileInformationByHandle(handle, &info)) {
    return -NRQ_PLATFORM_ERR_STATE;
  }
  NrqPlatformFileIdentity id{};
  id.struct_size = sizeof(id);
  id.attributes = info.dwFileAttributes;
  id.volume_serial = static_cast<uint64_t>(info.dwVolumeSerialNumber);
  id.file_index = (static_cast<uint64_t>(info.nFileIndexHigh) << 32) |
                  static_cast<uint64_t>(info.nFileIndexLow);
  id.size = (static_cast<uint64_t>(info.nFileSizeHigh) << 32) |
            static_cast<uint64_t>(info.nFileSizeLow);
  id.last_write_100ns = (static_cast<uint64_t>(info.ftLastWriteTime.dwHighDateTime)
                         << 32) |
                        static_cast<uint64_t>(info.ftLastWriteTime.dwLowDateTime);
  *out = id;
  return 0;
}

bool identities_equal(const NrqPlatformFileIdentity& a,
                      const NrqPlatformFileIdentity& b) {
  return a.volume_serial == b.volume_serial &&
         a.file_index == b.file_index && a.size == b.size &&
         a.last_write_100ns == b.last_write_100ns;
}

int32_t open_secure_native(const char* path, uint32_t flags, void** out_file,
                           NrqPlatformFileIdentity* out_identity,
                           std::wstring* out_full_path = nullptr) {
  if (path == nullptr || path[0] == '\0' || out_file == nullptr) {
    return -NRQ_PLATFORM_ERR_INVALID;
  }
  *out_file = nullptr;
  const uint32_t allowed_flags =
      NRQ_PLATFORM_OPEN_REJECT_REPARSE | NRQ_PLATFORM_OPEN_REQUIRE_REGULAR |
      NRQ_PLATFORM_OPEN_WRITE | NRQ_PLATFORM_OPEN_CREATE_NEW |
      NRQ_PLATFORM_OPEN_TEMP;
  if ((flags & ~allowed_flags) != 0) return -NRQ_PLATFORM_ERR_INVALID;
  if ((flags & NRQ_PLATFORM_OPEN_TEMP) != 0 &&
      (flags & NRQ_PLATFORM_OPEN_CREATE_NEW) == 0) {
    return -NRQ_PLATFORM_ERR_INVALID;
  }
  const std::wstring wide_input = utf8_path_to_wide(path);
  std::wstring full;
  const int32_t lexical = wide_path_check(wide_input, flags, full);
  if (lexical != 0) return lexical;
  // Secure opens always reject reparse points in existing components, even if
  // the caller omitted the explicit flag.
  if (path_has_reparse_component(full)) return -NRQ_PLATFORM_ERR_REPARSE;

  const bool write = (flags & NRQ_PLATFORM_OPEN_WRITE) != 0 ||
                     (flags & NRQ_PLATFORM_OPEN_TEMP) != 0;
  const bool create_new = (flags & NRQ_PLATFORM_OPEN_CREATE_NEW) != 0;
  const bool temp = (flags & NRQ_PLATFORM_OPEN_TEMP) != 0;
  DWORD access = GENERIC_READ | (write ? GENERIC_WRITE : 0);
  if (temp) access |= DELETE;
  DWORD sharing = FILE_SHARE_READ;
  DWORD disposition = create_new ? CREATE_NEW : OPEN_EXISTING;
  DWORD attributes = FILE_ATTRIBUTE_NORMAL;
  if (temp) attributes |= FILE_ATTRIBUTE_TEMPORARY;
  HANDLE handle = CreateFileW(
      full.c_str(), access, sharing, nullptr, disposition,
      attributes | FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN,
      nullptr);
  if (handle == INVALID_HANDLE_VALUE || handle == nullptr) {
    return -NRQ_PLATFORM_ERR_DENIED;
  }
  BY_HANDLE_FILE_INFORMATION info{};
  if (!GetFileInformationByHandle(handle, &info)) {
    CloseHandle(handle);
    return -NRQ_PLATFORM_ERR_STATE;
  }
  if ((info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
    CloseHandle(handle);
    return -NRQ_PLATFORM_ERR_REPARSE;
  }
  if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
    CloseHandle(handle);
    return -NRQ_PLATFORM_ERR_DENIED;
  }
  if (temp) {
    // Mark delete-on-close using the existing handle flags. The handle owns the
    // temporary path and removes it when the last duplicate closes or the
    // process exits.
    FILE_DISPOSITION_INFO disposition_info{};
    disposition_info.DeleteFile = TRUE;
    if (!SetFileInformationByHandle(handle, FileDispositionInfo,
                                    &disposition_info,
                                    sizeof(disposition_info))) {
      // Fall back to FILE_FLAG_DELETE_ON_CLOSE semantics via SetFileInformation
      // failures are rare; if this fails, close and report rather than leak.
      CloseHandle(handle);
      return -NRQ_PLATFORM_ERR_STATE;
    }
  }
  NrqPlatformFileIdentity identity{};
  identity.struct_size = sizeof(identity);
  const int32_t id_status = identity_from_handle(handle, &identity);
  if (id_status != 0) {
    CloseHandle(handle);
    return id_status;
  }
  void* key = nullptr;
  const int32_t reg = register_file(handle, &key);
  if (reg != 0) {
    CloseHandle(handle);
    return reg;
  }
  if (out_identity != nullptr) *out_identity = identity;
  if (out_full_path != nullptr) *out_full_path = full;
  *out_file = key;
  return 0;
}

int32_t emit_file_open_result(int32_t status, const char* operation) {
  if (status == 0) {
    const int32_t emit = nirq::platform_security::emit_event(
        "runtime.platform_file_opened", "success", "opened", operation,
        "file", "platform", 0);
    if (nirq::platform_security::audit_blocks(emit)) {
      return -NRQ_PLATFORM_ERR_AUDIT;
    }
    return 0;
  }
  (void)nirq::platform_security::emit_event(
      "runtime.platform_file_denied", "denied", "open_failed", operation,
      "file", "platform", status);
  return status;
}

}  // namespace

extern "C" {

int32_t nrq_platform_file_open_secure(const char* path, uint32_t flags,
                                      void** out_file,
                                      NrqPlatformFileIdentity* out_identity) {
  if (out_file == nullptr) return -NRQ_PLATFORM_ERR_INVALID;
  *out_file = nullptr;
  if (out_identity != nullptr) {
    std::memset(out_identity, 0, sizeof(*out_identity));
    out_identity->struct_size = sizeof(*out_identity);
  }
  void* file = nullptr;
  NrqPlatformFileIdentity identity{};
  identity.struct_size = sizeof(identity);
  int32_t status =
      open_secure_native(path, flags, &file, &identity, nullptr);
  if (status == 0) status = emit_file_open_result(0, "file.open_secure");
  if (status == -NRQ_PLATFORM_ERR_AUDIT) {
    nrq_platform_file_free(file);
    return status;
  }
  if (status != 0) return emit_file_open_result(status, "file.open_secure");
  if (out_identity != nullptr) *out_identity = identity;
  *out_file = file;
  return 0;
}

int32_t nrq_platform_file_open_verified(
    const char* path, const NrqPlatformFileIdentity* expected,
    void** out_file) {
  if (expected == nullptr || out_file == nullptr ||
      expected->struct_size != sizeof(NrqPlatformFileIdentity)) {
    return -NRQ_PLATFORM_ERR_INVALID;
  }
  *out_file = nullptr;
  void* file = nullptr;
  NrqPlatformFileIdentity identity{};
  identity.struct_size = sizeof(identity);
  int32_t status = open_secure_native(
      path, NRQ_PLATFORM_OPEN_REJECT_REPARSE |
                NRQ_PLATFORM_OPEN_REQUIRE_REGULAR,
      &file, &identity, nullptr);
  if (status != 0) {
    return emit_file_open_result(status, "file.open_verified");
  }
  if (!identities_equal(identity, *expected)) {
    nrq_platform_file_free(file);
    return emit_file_open_result(-NRQ_PLATFORM_ERR_STALE,
                                 "file.open_verified");
  }
  status = emit_file_open_result(0, "file.open_verified");
  if (status != 0) {
    nrq_platform_file_free(file);
    return status;
  }
  *out_file = file;
  return 0;
}

int32_t nrq_platform_file_identity(void* file,
                                   NrqPlatformFileIdentity* out_identity) {
  auto entry = lookup_file(file);
  if (!entry || entry->closed) {
    (void)nirq::platform_security::emit_event(
        "runtime.platform_handle_denied", "denied", "stale_file",
        "file.identity", "file-handle", "platform",
        -NRQ_PLATFORM_ERR_STALE);
    return -NRQ_PLATFORM_ERR_STALE;
  }
  return identity_from_handle(entry->handle, out_identity);
}

int32_t nrq_platform_file_identity_path(
    const char* path, NrqPlatformFileIdentity* out_identity) {
  if (out_identity == nullptr) return -NRQ_PLATFORM_ERR_INVALID;
  void* file = nullptr;
  NrqPlatformFileIdentity identity{};
  identity.struct_size = sizeof(identity);
  int32_t status = open_secure_native(
      path, NRQ_PLATFORM_OPEN_REJECT_REPARSE |
                NRQ_PLATFORM_OPEN_REQUIRE_REGULAR,
      &file, &identity, nullptr);
  if (status != 0) return status;
  nrq_platform_file_free(file);
  *out_identity = identity;
  return 0;
}

}  // extern "C"