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
  // Serializes per-handle operations so a concurrent close/free cannot close
  // the native handle while another operation is still using it.
  std::mutex mutex;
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
  // Reject every Win32 device and extended namespace (\\.\ and \\?\),
  // including pipe, UNC and GLOBALROOT forms, before normalization.
  return (path[2] == L'.' || path[2] == L'?') &&
         (path[3] == L'\\' || path[3] == L'/');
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
  return a.attributes == b.attributes &&
         a.volume_serial == b.volume_serial &&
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
  if (!entry) {
    (void)nirq::platform_security::emit_event(
        "runtime.platform_handle_denied", "denied", "stale_file",
        "file.identity", "file-handle", "platform",
        -NRQ_PLATFORM_ERR_STALE);
    return -NRQ_PLATFORM_ERR_STALE;
  }
  std::lock_guard<std::mutex> lock(entry->mutex);
  if (entry->closed) {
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

int32_t nrq_platform_file_read(void* file, void* buffer, int64_t max_bytes,
                               int64_t* out_read) {
  if (out_read != nullptr) *out_read = 0;
  if (buffer == nullptr || max_bytes <= 0 || out_read == nullptr) {
    return -NRQ_PLATFORM_ERR_INVALID;
  }
  auto entry = lookup_file(file);
  if (!entry) return -NRQ_PLATFORM_ERR_STALE;
  std::lock_guard<std::mutex> lock(entry->mutex);
  if (entry->closed) return -NRQ_PLATFORM_ERR_STALE;
  int64_t total = 0;
  while (total < max_bytes) {
    const DWORD request = static_cast<DWORD>(
        (max_bytes - total) > 0x7fffffffLL ? 0x7fffffffLL
                                           : (max_bytes - total));
    DWORD read = 0;
    if (!ReadFile(entry->handle, static_cast<uint8_t*>(buffer) + total,
                  request, &read, nullptr)) {
      return -NRQ_PLATFORM_ERR_STATE;
    }
    total += static_cast<int64_t>(read);
    if (read == 0 || static_cast<DWORD>(request) != request) break;
    if (total == max_bytes) break;
  }
  *out_read = total;
  return 0;
}

int32_t nrq_platform_file_write(void* file, const void* data, int64_t len) {
  if (len < 0 || (data == nullptr && len > 0)) {
    return -NRQ_PLATFORM_ERR_INVALID;
  }
  auto entry = lookup_file(file);
  if (!entry) return -NRQ_PLATFORM_ERR_STALE;
  std::lock_guard<std::mutex> lock(entry->mutex);
  if (entry->closed) return -NRQ_PLATFORM_ERR_STALE;
  int64_t written_total = 0;
  while (written_total < len) {
    const DWORD request = static_cast<DWORD>(
        (len - written_total) > 0x7fffffffLL ? 0x7fffffffLL
                                             : (len - written_total));
    DWORD written = 0;
    if (!WriteFile(entry->handle,
                   static_cast<const uint8_t*>(data) + written_total,
                   request, &written, nullptr)) {
      return -NRQ_PLATFORM_ERR_STATE;
    }
    if (written == 0) return -NRQ_PLATFORM_ERR_STATE;
    written_total += static_cast<int64_t>(written);
  }
  return 0;
}

int32_t nrq_platform_file_duplicate(void* file, int32_t inheritable,
                                    void** out_duplicate) {
  if (out_duplicate == nullptr) return -NRQ_PLATFORM_ERR_INVALID;
  *out_duplicate = nullptr;
  auto entry = lookup_file(file);
  if (!entry) return -NRQ_PLATFORM_ERR_STALE;
  HANDLE duplicate = INVALID_HANDLE_VALUE;
  {
    std::lock_guard<std::mutex> lock(entry->mutex);
    if (entry->closed) return -NRQ_PLATFORM_ERR_STALE;
    if (!DuplicateHandle(GetCurrentProcess(), entry->handle,
                         GetCurrentProcess(), &duplicate, 0, inheritable != 0,
                         DUPLICATE_SAME_ACCESS)) {
      return -NRQ_PLATFORM_ERR_DENIED;
    }
  }
  void* key = nullptr;
  const int32_t status = register_file(duplicate, &key);
  if (status != 0) CloseHandle(duplicate);
  if (status == 0) *out_duplicate = key;
  return status;
}

int32_t nrq_platform_file_is_inheritable(void* file,
                                         int32_t* out_inheritable) {
  if (out_inheritable == nullptr) return -NRQ_PLATFORM_ERR_INVALID;
  *out_inheritable = 0;
  auto entry = lookup_file(file);
  if (!entry) return -NRQ_PLATFORM_ERR_STALE;
  std::lock_guard<std::mutex> lock(entry->mutex);
  if (entry->closed) return -NRQ_PLATFORM_ERR_STALE;
  DWORD flags = 0;
  if (!GetHandleInformation(entry->handle, &flags)) {
    return -NRQ_PLATFORM_ERR_STATE;
  }
  *out_inheritable = (flags & HANDLE_FLAG_INHERIT) != 0 ? 1 : 0;
  return 0;
}

int32_t nrq_platform_file_close(void* file) {
  auto entry = lookup_file(file);
  if (!entry) {
    (void)nirq::platform_security::emit_event(
        "runtime.platform_handle_denied", "denied", "unknown_file",
        "file.close", "file-handle", "platform",
        -NRQ_PLATFORM_ERR_STALE);
    return -NRQ_PLATFORM_ERR_STALE;
  }
  {
    std::lock_guard<std::mutex> lock(entry->mutex);
    if (!entry->closed) close_native(*entry);
  }
  return 0;
}

int32_t nrq_platform_file_free(void* file) {
  if (file == nullptr) return 0;
  std::shared_ptr<FileHandle> entry;
  {
    std::lock_guard<std::mutex> lock(file_registry_mutex());
    auto it = file_registry().find(file);
    if (it == file_registry().end()) {
      (void)nirq::platform_security::emit_event(
          "runtime.platform_handle_denied", "denied", "unknown_file",
          "file.free", "file-handle", "platform",
          -NRQ_PLATFORM_ERR_STALE);
      return -NRQ_PLATFORM_ERR_STALE;
    }
    entry = it->second;
    file_registry().erase(it);
  }
  if (entry) {
    std::lock_guard<std::mutex> lock(entry->mutex);
    if (!entry->closed) close_native(*entry);
  }
  return 0;
}

int32_t nrq_platform_temp_file_create(const char* directory, uint32_t flags,
                                      void** out_file,
                                      char* out_path_utf8,
                                      size_t out_path_capacity) {
  if (out_file == nullptr) return -NRQ_PLATFORM_ERR_INVALID;
  *out_file = nullptr;
  if (out_path_utf8 == nullptr && out_path_capacity != 0) {
    return -NRQ_PLATFORM_ERR_INVALID;
  }
  if (out_path_utf8 != nullptr && out_path_capacity == 0) {
    return -NRQ_PLATFORM_ERR_INVALID;
  }
  const uint32_t allowed_flags =
      NRQ_PLATFORM_OPEN_REJECT_REPARSE | NRQ_PLATFORM_OPEN_REQUIRE_REGULAR |
      NRQ_PLATFORM_OPEN_TEMP;
  if ((flags & ~allowed_flags) != 0) return -NRQ_PLATFORM_ERR_INVALID;

  std::wstring directory_wide;
  if (directory == nullptr || directory[0] == '\0') {
    std::vector<wchar_t> temp_path(32768);
    const DWORD length = GetTempPathW(
        static_cast<DWORD>(temp_path.size()), temp_path.data());
    if (length == 0 || length >= temp_path.size()) {
      return -NRQ_PLATFORM_ERR_STATE;
    }
    directory_wide.assign(temp_path.data(), length);
  } else {
    directory_wide = utf8_path_to_wide(directory);
  }
  std::wstring full_dir;
  const int32_t dir_status =
      wide_path_check(directory_wide, NRQ_PLATFORM_OPEN_REJECT_REPARSE,
                      full_dir);
  if (dir_status != 0) return dir_status;
  const DWORD dir_attrs = GetFileAttributesW(full_dir.c_str());
  if (dir_attrs == INVALID_FILE_ATTRIBUTES ||
      (dir_attrs & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
      (dir_attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
    return -NRQ_PLATFORM_ERR_DENIED;
  }
  while (!full_dir.empty() && full_dir.back() == L'\\') full_dir.pop_back();

  static constexpr char kHex[] = "0123456789abcdef";
  for (int attempt = 0; attempt < 64; ++attempt) {
    uint8_t random[16] = {};
    if (BCryptGenRandom(nullptr, random, sizeof(random),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) < 0) {
      return -NRQ_PLATFORM_ERR_STATE;
    }
    std::wstring name = L"nrq-";
    for (size_t i = 0; i < sizeof(random); ++i) {
      name.push_back(static_cast<wchar_t>(kHex[random[i] >> 4]));
      name.push_back(static_cast<wchar_t>(kHex[random[i] & 0x0f]));
    }
    name += L".tmp";
    const std::wstring candidate = full_dir + L"\\" + name;
    if (path_has_reparse_component(candidate)) {
      return -NRQ_PLATFORM_ERR_REPARSE;
    }
    const std::string candidate_utf8 = wide_to_utf8(candidate);
    void* file = nullptr;
    NrqPlatformFileIdentity identity{};
    identity.struct_size = sizeof(identity);
    const int32_t status = open_secure_native(
        candidate_utf8.c_str(),
        NRQ_PLATFORM_OPEN_REJECT_REPARSE | NRQ_PLATFORM_OPEN_REQUIRE_REGULAR |
            NRQ_PLATFORM_OPEN_CREATE_NEW | NRQ_PLATFORM_OPEN_TEMP,
        &file, &identity, nullptr);
    if (status == -NRQ_PLATFORM_ERR_DENIED) continue;
    if (status != 0) return status;
    if (out_path_utf8 != nullptr) {
      if (candidate_utf8.size() + 1 > out_path_capacity) {
        nrq_platform_file_free(file);
        return -NRQ_PLATFORM_ERR_INVALID;
      }
      std::memcpy(out_path_utf8, candidate_utf8.c_str(),
                  candidate_utf8.size() + 1);
    }
    const int32_t emit = emit_file_open_result(0, "file.temp_create");
    if (emit != 0) {
      nrq_platform_file_free(file);
      return emit;
    }
    *out_file = file;
    return 0;
  }
  return -NRQ_PLATFORM_ERR_STATE;
}

int32_t nrq_platform_path_validate(const char* path, uint32_t flags) {
  if (path == nullptr || path[0] == '\0') {
    return -NRQ_PLATFORM_ERR_INVALID;
  }
  if ((flags & ~NRQ_PLATFORM_OPEN_REJECT_REPARSE) != 0) {
    return -NRQ_PLATFORM_ERR_INVALID;
  }
  const std::wstring wide = utf8_path_to_wide(path);
  std::wstring full;
  return wide_path_check(wide, flags, full);
}

}  // extern "C"