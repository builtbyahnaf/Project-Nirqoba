// runtime/src/audit_storage_windows.cpp
// Windows file primitives for the S5 audit sink. Uses CreateFileW, WriteFile,
// FlushFileBuffers, MoveFileExW and FILE_SHARE read semantics so in-process and
// cross-process writers cannot interleave while readers can inspect the log.
#ifndef _WIN32
#  error "audit_storage_windows.cpp is the Windows-only audit storage implementation."
#endif

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <atomic>
#include <cstdint>
#include <new>
#include <string>

#include "audit_storage.h"
#include "nirqoba/runtime/audit.h"
#include "win32_utf.h"

namespace nirq::audit::storage {
namespace {

bool to_wide(const std::string& utf8, std::wstring& out) {
  if (utf8.empty()) return false;
  out = nirq::win32::utf8_path_to_wide(utf8.c_str());
  return !out.empty();
}

// Opens and validates one existing handle as a plain disk file so callers
// cannot be redirected through a symbolic link, junction or device.
bool handle_is_plain_file(HANDLE handle) {
  BY_HANDLE_FILE_INFORMATION info{};
  if (!GetFileInformationByHandle(handle, &info)) return false;
  if ((info.dwFileAttributes &
       (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) != 0) {
    return false;
  }
  return GetFileType(handle) == FILE_TYPE_DISK;
}

std::wstring temp_path_for(const std::wstring& target) {
  static std::atomic<uint64_t> counter{0};
  const uint64_t tick = static_cast<uint64_t>(GetTickCount64());
  const uint64_t value = counter.fetch_add(1, std::memory_order_relaxed);
  return target + L".tmp." + std::to_wstring(GetCurrentProcessId()) + L"." +
         std::to_wstring(tick) + L"." + std::to_wstring(value);
}

}  // namespace

int32_t open_append(const std::string& utf8_path, void** out_handle) {
  if (out_handle == nullptr) return NRQ_AUDIT_ERR_INVALID;
  *out_handle = nullptr;
  std::wstring wide;
  if (!to_wide(utf8_path, wide)) return NRQ_AUDIT_ERR_INVALID;
  HANDLE handle = CreateFileW(
      wide.c_str(), FILE_APPEND_DATA | SYNCHRONIZE, FILE_SHARE_READ, nullptr,
      OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT,
      nullptr);
  if (handle == INVALID_HANDLE_VALUE) {
    const DWORD error = GetLastError();
    if (error == ERROR_SHARING_VIOLATION || error == ERROR_LOCK_VIOLATION) {
      return NRQ_AUDIT_ERR_LOCKED;
    }
    return NRQ_AUDIT_ERR_STORAGE;
  }
  if (!handle_is_plain_file(handle)) {
    CloseHandle(handle);
    return NRQ_AUDIT_ERR_STORAGE;
  }
  *out_handle = reinterpret_cast<void*>(handle);
  return NRQ_AUDIT_OK;
}

int32_t write_all(void* handle, const uint8_t* data, std::size_t length) {
  if (handle == nullptr) return NRQ_AUDIT_ERR_INVALID;
  if (length != 0 && data == nullptr) return NRQ_AUDIT_ERR_INVALID;
  HANDLE file = reinterpret_cast<HANDLE>(handle);
  std::size_t written_total = 0;
  while (written_total < length) {
    const std::size_t remaining = length - written_total;
    const DWORD chunk =
        static_cast<DWORD>(remaining > 0x7fffffffu ? 0x7fffffffu : remaining);
    DWORD written = 0;
    if (!WriteFile(file, data + written_total, chunk, &written, nullptr)) {
      return NRQ_AUDIT_ERR_STORAGE;
    }
    if (written == 0) return NRQ_AUDIT_ERR_STORAGE;
    written_total += written;
  }
  return NRQ_AUDIT_OK;
}

int32_t sync_file(void* handle) {
  if (handle == nullptr) return NRQ_AUDIT_ERR_INVALID;
  HANDLE file = reinterpret_cast<HANDLE>(handle);
  return FlushFileBuffers(file) ? NRQ_AUDIT_OK : NRQ_AUDIT_ERR_STORAGE;
}

int32_t close_file(void* handle) {
  if (handle == nullptr) return NRQ_AUDIT_OK;
  HANDLE file = reinterpret_cast<HANDLE>(handle);
  const BOOL ok = CloseHandle(file);
  return ok ? NRQ_AUDIT_OK : NRQ_AUDIT_ERR_STORAGE;
}

int32_t read_file(const std::string& utf8_path, std::string& out) {
  out.clear();
  std::wstring wide;
  if (!to_wide(utf8_path, wide)) return NRQ_AUDIT_ERR_INVALID;
  HANDLE handle = CreateFileW(
      wide.c_str(), GENERIC_READ,
      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT,
      nullptr);
  if (handle == INVALID_HANDLE_VALUE) return NRQ_AUDIT_ERR_STORAGE;
  if (!handle_is_plain_file(handle)) {
    CloseHandle(handle);
    return NRQ_AUDIT_ERR_STORAGE;
  }
  LARGE_INTEGER size{};
  if (!GetFileSizeEx(handle, &size) || size.QuadPart < 0 ||
      size.QuadPart > 64 * 1024 * 1024) {
    CloseHandle(handle);
    return NRQ_AUDIT_ERR_STORAGE;
  }
  try {
    out.resize(static_cast<std::size_t>(size.QuadPart));
  } catch (const std::bad_alloc&) {
    CloseHandle(handle);
    out.clear();
    return NRQ_AUDIT_ERR_STORAGE;
  }
  std::size_t total = 0;
  while (total < out.size()) {
    const std::size_t remaining = out.size() - total;
    const DWORD chunk =
        static_cast<DWORD>(remaining > 0x7fffffffu ? 0x7fffffffu : remaining);
    DWORD read_bytes = 0;
    if (!ReadFile(handle, &out[total], chunk, &read_bytes, nullptr)) {
      CloseHandle(handle);
      out.clear();
      return NRQ_AUDIT_ERR_STORAGE;
    }
    if (read_bytes == 0) {
      CloseHandle(handle);
      out.clear();
      return NRQ_AUDIT_ERR_STORAGE;
    }
    total += read_bytes;
  }
  CloseHandle(handle);
  return NRQ_AUDIT_OK;
}

int32_t atomic_write_file(const std::string& utf8_path, const std::string& data,
                          bool durable) {
  std::wstring target;
  if (!to_wide(utf8_path, target)) return NRQ_AUDIT_ERR_INVALID;
  const DWORD target_attributes = GetFileAttributesW(target.c_str());
  if (target_attributes != INVALID_FILE_ATTRIBUTES &&
      (target_attributes &
       (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) != 0) {
    return NRQ_AUDIT_ERR_STORAGE;
  }
  const std::wstring temp = temp_path_for(target);
  HANDLE handle = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (handle == INVALID_HANDLE_VALUE) return NRQ_AUDIT_ERR_STORAGE;
  std::size_t written_total = 0;
  bool ok = true;
  while (written_total < data.size()) {
    const std::size_t remaining = data.size() - written_total;
    const DWORD chunk =
        static_cast<DWORD>(remaining > 0x7fffffffu ? 0x7fffffffu : remaining);
    DWORD written = 0;
    if (!WriteFile(handle, data.data() + written_total, chunk, &written,
                   nullptr) ||
        written == 0) {
      ok = false;
      break;
    }
    written_total += written;
  }
  if (ok && durable && !FlushFileBuffers(handle)) ok = false;
  CloseHandle(handle);
  if (!ok) {
    DeleteFileW(temp.c_str());
    return NRQ_AUDIT_ERR_STORAGE;
  }
  if (!MoveFileExW(temp.c_str(), target.c_str(),
                   MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    DeleteFileW(temp.c_str());
    return NRQ_AUDIT_ERR_STORAGE;
  }
  return NRQ_AUDIT_OK;
}

int32_t file_exists(const std::string& utf8_path, bool& exists) {
  exists = false;
  std::wstring wide;
  if (!to_wide(utf8_path, wide)) return NRQ_AUDIT_ERR_INVALID;
  const DWORD attributes = GetFileAttributesW(wide.c_str());
  if (attributes == INVALID_FILE_ATTRIBUTES) {
    const DWORD error = GetLastError();
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) {
      return NRQ_AUDIT_OK;
    }
    return NRQ_AUDIT_ERR_STORAGE;
  }
  exists = true;
  return NRQ_AUDIT_OK;
}

int32_t truncate_file(const std::string& utf8_path, uint64_t size) {
  std::wstring wide;
  if (!to_wide(utf8_path, wide)) return NRQ_AUDIT_ERR_INVALID;
  HANDLE handle = CreateFileW(
      wide.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT,
      nullptr);
  if (handle == INVALID_HANDLE_VALUE) return NRQ_AUDIT_ERR_STORAGE;
  if (!handle_is_plain_file(handle)) {
    CloseHandle(handle);
    return NRQ_AUDIT_ERR_STORAGE;
  }
  LARGE_INTEGER offset{};
  offset.QuadPart = static_cast<LONGLONG>(size);
  bool ok = SetFilePointerEx(handle, offset, nullptr, FILE_BEGIN) != 0 &&
            SetEndOfFile(handle) != 0;
  if (ok) ok = FlushFileBuffers(handle) != 0;
  CloseHandle(handle);
  return ok ? NRQ_AUDIT_OK : NRQ_AUDIT_ERR_STORAGE;
}

int32_t remove_file(const std::string& utf8_path) {
  std::wstring wide;
  if (!to_wide(utf8_path, wide)) return NRQ_AUDIT_ERR_INVALID;
  if (DeleteFileW(wide.c_str())) return NRQ_AUDIT_OK;
  const DWORD error = GetLastError();
  if (error == ERROR_FILE_NOT_FOUND) return NRQ_AUDIT_OK;
  return NRQ_AUDIT_ERR_STORAGE;
}

int32_t rename_replace(const std::string& from_path, const std::string& to_path) {
  std::wstring from;
  std::wstring to;
  if (!to_wide(from_path, from) || !to_wide(to_path, to)) {
    return NRQ_AUDIT_ERR_INVALID;
  }
  return MoveFileExW(from.c_str(), to.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)
             ? NRQ_AUDIT_OK
             : NRQ_AUDIT_ERR_STORAGE;
}

}  // namespace nirq::audit::storage
