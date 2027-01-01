#include "nirqoba/SupplyChain/Digest.h"

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <system_error>

#include "nirqoba/NVE/ProofCrypto.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace nirq::supplychain {
namespace {

namespace fs = std::filesystem;

std::atomic<std::uint64_t> g_temp_counter{0};

std::uint64_t process_id() {
#ifdef _WIN32
  return static_cast<std::uint64_t>(GetCurrentProcessId());
#else
  return static_cast<std::uint64_t>(getpid());
#endif
}

#ifdef _WIN32
using NativeFile = HANDLE;
const NativeFile kInvalidFile = INVALID_HANDLE_VALUE;
#else
using NativeFile = int;
constexpr NativeFile kInvalidFile = -1;
#endif

void close_native(NativeFile file) {
#ifdef _WIN32
  CloseHandle(file);
#else
  close(file);
#endif
}

// Opens a regular, non-reparse file once and keeps the handle/fd for all
// subsequent metadata and content reads so checks and reads use one object.
bool open_regular_for_read(const fs::path& path, NativeFile& out) {
  out = kInvalidFile;
#ifdef _WIN32
  HANDLE handle = CreateFileW(
      path.wstring().c_str(), GENERIC_READ,
      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT,
      nullptr);
  if (handle == INVALID_HANDLE_VALUE || handle == nullptr) return false;
  BY_HANDLE_FILE_INFORMATION info{};
  if (!GetFileInformationByHandle(handle, &info) ||
      (info.dwFileAttributes &
       (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) != 0 ||
      GetFileType(handle) != FILE_TYPE_DISK) {
    CloseHandle(handle);
    return false;
  }
  out = handle;
  return true;
#else
  const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0) return false;
  struct stat st{};
  if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
    close(fd);
    return false;
  }
  out = fd;
  return true;
#endif
}

bool native_file_size(NativeFile file, std::uint64_t& out) {
#ifdef _WIN32
  LARGE_INTEGER size{};
  if (!GetFileSizeEx(file, &size) || size.QuadPart < 0) return false;
  out = static_cast<std::uint64_t>(size.QuadPart);
  return true;
#else
  struct stat st{};
  if (fstat(file, &st) != 0 || st.st_size < 0) return false;
  out = static_cast<std::uint64_t>(st.st_size);
  return true;
#endif
}

// Reads one chunk; returns false on I/O error and sets *at_eof when no bytes
// were produced.
bool read_chunk(NativeFile file, char* buffer, std::size_t capacity,
                std::size_t& got, bool& at_eof) {
  got = 0;
  at_eof = false;
#ifdef _WIN32
  DWORD read = 0;
  if (!ReadFile(file, buffer, static_cast<DWORD>(capacity), &read, nullptr)) {
    return false;
  }
  got = static_cast<std::size_t>(read);
  at_eof = read == 0;
  return true;
#else
  ssize_t read = 0;
  do {
    read = ::read(file, buffer, capacity);
  } while (read < 0 && errno == EINTR);
  if (read < 0) return false;
  got = static_cast<std::size_t>(read);
  at_eof = read == 0;
  return true;
#endif
}

bool create_staged_file(const fs::path& staged, NativeFile& out) {
#ifdef _WIN32
  HANDLE handle = CreateFileW(
      staged.wstring().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
      FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
  if (handle == INVALID_HANDLE_VALUE || handle == nullptr) return false;
  out = handle;
  return true;
#else
  const int fd = open(staged.c_str(),
                      O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
                      0666);
  if (fd < 0) return false;
  out = fd;
  return true;
#endif
}

bool write_all_native(NativeFile file, const char* data, std::size_t length) {
  std::size_t written = 0;
  while (written < length) {
    const std::size_t remaining = length - written;
#ifdef _WIN32
    const DWORD chunk = static_cast<DWORD>(
        remaining > 0xffffffffu ? 0xffffffffu : remaining);
    DWORD put = 0;
    if (!WriteFile(file, data + written, chunk, &put, nullptr)) return false;
#else
    const std::size_t chunk = remaining > 0x7fffffffu ? 0x7fffffffu : remaining;
    ssize_t put = 0;
    do {
      put = ::write(file, data + written, chunk);
    } while (put < 0 && errno == EINTR);
    if (put < 0) return false;
#endif
    if (put == 0) return false;
    written += static_cast<std::size_t>(put);
  }
  return true;
}

bool flush_native(NativeFile file) {
#ifdef _WIN32
  return FlushFileBuffers(file) != 0;
#else
  return fsync(file) == 0;
#endif
}

}  // namespace

bool digest_bytes(std::string_view bytes, FileDigest& out) {
  nirq::nve::proof::Sha256 hasher;
  hasher.update(bytes);
  out.sha256 = hasher.hex_digest();
  out.size_bytes = static_cast<std::uint64_t>(bytes.size());
  return out.sha256.size() == 64;
}

bool is_plain_regular_file(const std::filesystem::path& path) {
  std::error_code ec;
  const fs::file_status link_status = fs::symlink_status(path, ec);
  if (ec || !fs::is_regular_file(link_status)) return false;
#ifdef _WIN32
  const DWORD attributes = GetFileAttributesW(path.wstring().c_str());
  if (attributes == INVALID_FILE_ATTRIBUTES) return false;
  if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) return false;
#endif
  return true;
}

bool digest_file(const std::filesystem::path& path, FileDigest& out,
                 std::string& error) {
  out = FileDigest{};
  NativeFile file = kInvalidFile;
  if (!open_regular_for_read(path, file)) {
    if (is_plain_regular_file(path)) {
      error = "cannot open '" + path.generic_string() + "' for digesting";
    } else {
      error = "not a plain regular file: '" + path.generic_string() + "'";
    }
    return false;
  }
  nirq::nve::proof::Sha256 hasher;
  char buffer[65536];
  std::uint64_t total = 0;
  for (;;) {
    std::size_t got = 0;
    bool at_eof = false;
    if (!read_chunk(file, buffer, sizeof(buffer), got, at_eof)) {
      close_native(file);
      error = "read failed while digesting '" + path.generic_string() + "'";
      return false;
    }
    if (at_eof) break;
    if (got > UINT64_MAX - total) {
      close_native(file);
      error = "read failed while digesting '" + path.generic_string() + "'";
      return false;
    }
    hasher.update(buffer, got);
    total += static_cast<std::uint64_t>(got);
  }
  close_native(file);
  out.sha256 = hasher.hex_digest();
  out.size_bytes = total;
  return out.sha256.size() == 64;
}

bool read_bounded_file(const std::filesystem::path& path,
                       std::size_t max_bytes, std::string& out,
                       std::string& error) {
  out.clear();
  NativeFile file = kInvalidFile;
  if (!open_regular_for_read(path, file)) {
    if (is_plain_regular_file(path)) {
      error = "cannot open '" + path.generic_string() + "'";
    } else {
      error = "not a plain regular file: '" + path.generic_string() + "'";
    }
    return false;
  }
  std::uint64_t file_size = 0;
  if (!native_file_size(file, file_size)) {
    close_native(file);
    error = "cannot determine size of '" + path.generic_string() + "'";
    return false;
  }
  if (file_size > static_cast<std::uint64_t>(max_bytes)) {
    close_native(file);
    error = "file exceeds the length limit: '" + path.generic_string() + "'";
    return false;
  }
  std::string data;
  try {
    data.reserve(static_cast<std::size_t>(file_size));
  } catch (const std::bad_alloc&) {
    close_native(file);
    error = "cannot allocate buffer for '" + path.generic_string() + "'";
    return false;
  }
  char buffer[65536];
  std::size_t total = 0;
  for (;;) {
    std::size_t got = 0;
    bool at_eof = false;
    if (!read_chunk(file, buffer, sizeof(buffer), got, at_eof)) {
      close_native(file);
      error = "short read from '" + path.generic_string() + "'";
      return false;
    }
    if (at_eof) break;
    if (total > max_bytes || got > max_bytes - total) {
      close_native(file);
      error = "file exceeds the length limit: '" + path.generic_string() + "'";
      return false;
    }
    try {
      data.append(buffer, got);
    } catch (const std::bad_alloc&) {
      close_native(file);
      error = "cannot allocate buffer for '" + path.generic_string() + "'";
      return false;
    }
    total += got;
  }
  close_native(file);
  if (total != static_cast<std::size_t>(file_size)) {
    error = total < static_cast<std::size_t>(file_size)
                ? "short read from '" + path.generic_string() + "'"
                : "file changed while reading '" + path.generic_string() + "'";
    return false;
  }
  out.swap(data);
  return true;
}

bool write_file_exclusive(const std::filesystem::path& path,
                          std::string_view content, std::string& error) {
  if (path.empty()) {
    error = "empty output path";
    return false;
  }
  NativeFile file = kInvalidFile;
  if (!create_staged_file(path, file)) {
    error = "cannot create '" + path.generic_string() + "' exclusively";
    return false;
  }
  if (!write_all_native(file, content.data(), content.size())) {
    close_native(file);
    std::error_code remove_ec;
    fs::remove(path, remove_ec);
    error = "cannot write '" + path.generic_string() + "'";
    return false;
  }
  close_native(file);
  return true;
}

bool write_file_atomic(const std::filesystem::path& path,
                       std::string_view content, std::string& error) {
  if (path.empty()) {
    error = "empty output path";
    return false;
  }
  fs::path staged;
  NativeFile file = kInvalidFile;
  for (int attempt = 0; attempt < 32; ++attempt) {
    const std::uint64_t counter = g_temp_counter.fetch_add(1);
    staged = path.parent_path() /
             (path.filename().string() + "." +
              std::to_string(process_id()) + "." +
              std::to_string(counter) + ".tmp");
    if (create_staged_file(staged, file)) break;
    if (attempt == 31) {
      error = "cannot create staging file for '" + path.generic_string() + "'";
      return false;
    }
  }
  if (!write_all_native(file, content.data(), content.size()) ||
      !flush_native(file)) {
    close_native(file);
    std::error_code remove_ec;
    fs::remove(staged, remove_ec);
    error = "cannot write staging file for '" + path.generic_string() + "'";
    return false;
  }
#ifdef _WIN32
  CloseHandle(file);
  if (!MoveFileExW(staged.wstring().c_str(), path.wstring().c_str(),
                   MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
    const DWORD code = GetLastError();
    std::error_code remove_ec;
    fs::remove(staged, remove_ec);
    error = "cannot atomically replace '" + path.generic_string() +
            "' (system error " +
            std::to_string(static_cast<unsigned long>(code)) + ")";
    return false;
  }
#else
  if (close(file) != 0) {
    std::error_code remove_ec;
    fs::remove(staged, remove_ec);
    error = "cannot write staging file for '" + path.generic_string() + "'";
    return false;
  }
  if (std::rename(staged.c_str(), path.c_str()) != 0) {
    std::error_code remove_ec;
    fs::remove(staged, remove_ec);
    error = "cannot atomically replace '" + path.generic_string() + "'";
    return false;
  }
#endif
  return true;
}

}  // namespace nirq::supplychain
