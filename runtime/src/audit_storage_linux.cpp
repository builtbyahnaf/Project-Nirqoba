// runtime/src/audit_storage_linux.cpp
// POSIX/Linux file primitives for the S5 audit sink. This mirrors the Windows
// storage semantics but is not qualified in this milestone.
#ifndef _WIN32
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <new>
#include <string>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include "audit_storage.h"
#include "nirqoba/runtime/audit.h"

namespace nirq::audit::storage {
namespace {

bool fd_is_regular(int fd) {
  struct stat info {};
  return ::fstat(fd, &info) == 0 && S_ISREG(info.st_mode);
}

std::string temp_path_for(const std::string& target) {
  static std::atomic<uint64_t> counter{0};
  const uint64_t value = counter.fetch_add(1, std::memory_order_relaxed);
  return target + ".tmp." +
         std::to_string(static_cast<long long>(::getpid())) + "." +
         std::to_string(value);
}

int32_t write_fd_all(int fd, const uint8_t* data, std::size_t length) {
  std::size_t total = 0;
  while (total < length) {
    const ssize_t written = ::write(fd, data + total, length - total);
    if (written < 0) {
      if (errno == EINTR) continue;
      return NRQ_AUDIT_ERR_STORAGE;
    }
    if (written == 0) return NRQ_AUDIT_ERR_STORAGE;
    total += static_cast<std::size_t>(written);
  }
  return NRQ_AUDIT_OK;
}

}  // namespace

int32_t open_append(const std::string& utf8_path, void** out_handle) {
  if (out_handle == nullptr) return NRQ_AUDIT_ERR_INVALID;
  *out_handle = nullptr;
  if (utf8_path.empty()) return NRQ_AUDIT_ERR_INVALID;
  const int fd = ::open(utf8_path.c_str(),
                        O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC | O_NOFOLLOW,
                        0600);
  if (fd < 0) return NRQ_AUDIT_ERR_STORAGE;
  if (!fd_is_regular(fd)) {
    ::close(fd);
    return NRQ_AUDIT_ERR_STORAGE;
  }
  if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
    const int error = errno;
    ::close(fd);
    return (error == EWOULDBLOCK || error == EAGAIN) ? NRQ_AUDIT_ERR_LOCKED
                                                       : NRQ_AUDIT_ERR_STORAGE;
  }
  *out_handle = reinterpret_cast<void*>(static_cast<intptr_t>(fd));
  return NRQ_AUDIT_OK;
}

int32_t write_all(void* handle, const uint8_t* data, std::size_t length) {
  if (handle == nullptr) return NRQ_AUDIT_ERR_INVALID;
  if (length != 0 && data == nullptr) return NRQ_AUDIT_ERR_INVALID;
  const int fd = static_cast<int>(reinterpret_cast<intptr_t>(handle));
  return write_fd_all(fd, data, length);
}

int32_t sync_file(void* handle) {
  if (handle == nullptr) return NRQ_AUDIT_ERR_INVALID;
  const int fd = static_cast<int>(reinterpret_cast<intptr_t>(handle));
  return ::fsync(fd) == 0 ? NRQ_AUDIT_OK : NRQ_AUDIT_ERR_STORAGE;
}

int32_t close_file(void* handle) {
  if (handle == nullptr) return NRQ_AUDIT_OK;
  const int fd = static_cast<int>(reinterpret_cast<intptr_t>(handle));
  return ::close(fd) == 0 ? NRQ_AUDIT_OK : NRQ_AUDIT_ERR_STORAGE;
}

int32_t read_file(const std::string& utf8_path, std::string& out) {
  out.clear();
  const int fd = ::open(utf8_path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0) return NRQ_AUDIT_ERR_STORAGE;
  struct stat info {};
  if (::fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size < 0 ||
      info.st_size > 64 * 1024 * 1024) {
    ::close(fd);
    return NRQ_AUDIT_ERR_STORAGE;
  }
  try {
    out.resize(static_cast<std::size_t>(info.st_size));
  } catch (const std::bad_alloc&) {
    ::close(fd);
    out.clear();
    return NRQ_AUDIT_ERR_STORAGE;
  }
  std::size_t total = 0;
  while (total < out.size()) {
    const ssize_t got = ::read(fd, &out[total], out.size() - total);
    if (got < 0) {
      if (errno == EINTR) continue;
      ::close(fd);
      out.clear();
      return NRQ_AUDIT_ERR_STORAGE;
    }
    if (got == 0) {
      ::close(fd);
      out.clear();
      return NRQ_AUDIT_ERR_STORAGE;
    }
    total += static_cast<std::size_t>(got);
  }
  ::close(fd);
  return NRQ_AUDIT_OK;
}

int32_t atomic_write_file(const std::string& utf8_path, const std::string& data,
                          bool durable) {
  struct stat target_info {};
  if (::lstat(utf8_path.c_str(), &target_info) == 0) {
    if (!S_ISREG(target_info.st_mode)) return NRQ_AUDIT_ERR_STORAGE;
  } else if (errno != ENOENT) {
    return NRQ_AUDIT_ERR_STORAGE;
  }
  std::string temp;
  int fd = -1;
  for (int attempt = 0; attempt < 32; ++attempt) {
    temp = temp_path_for(utf8_path);
    fd = ::open(temp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd >= 0) break;
  }
  if (fd < 0) return NRQ_AUDIT_ERR_STORAGE;
  int32_t status = write_fd_all(
      fd, reinterpret_cast<const uint8_t*>(data.data()), data.size());
  if (status == NRQ_AUDIT_OK && durable && ::fsync(fd) != 0) {
    status = NRQ_AUDIT_ERR_STORAGE;
  }
  if (::close(fd) != 0 && status == NRQ_AUDIT_OK) {
    status = NRQ_AUDIT_ERR_STORAGE;
  }
  if (status == NRQ_AUDIT_OK && ::rename(temp.c_str(), utf8_path.c_str()) != 0) {
    status = NRQ_AUDIT_ERR_STORAGE;
  }
  if (status != NRQ_AUDIT_OK) ::unlink(temp.c_str());
  return status;
}

int32_t file_exists(const std::string& utf8_path, bool& exists) {
  exists = false;
  struct stat info {};
  if (::lstat(utf8_path.c_str(), &info) == 0) {
    exists = true;
    return NRQ_AUDIT_OK;
  }
  if (errno == ENOENT) return NRQ_AUDIT_OK;
  return NRQ_AUDIT_ERR_STORAGE;
}

int32_t truncate_file(const std::string& utf8_path, uint64_t size) {
  const int fd = ::open(utf8_path.c_str(), O_WRONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0) return NRQ_AUDIT_ERR_STORAGE;
  if (!fd_is_regular(fd)) {
    ::close(fd);
    return NRQ_AUDIT_ERR_STORAGE;
  }
  const int rc = ::ftruncate(fd, static_cast<off_t>(size));
  const int close_rc = ::close(fd);
  return (rc == 0 && close_rc == 0) ? NRQ_AUDIT_OK : NRQ_AUDIT_ERR_STORAGE;
}

int32_t remove_file(const std::string& utf8_path) {
  if (::unlink(utf8_path.c_str()) == 0 || errno == ENOENT) return NRQ_AUDIT_OK;
  return NRQ_AUDIT_ERR_STORAGE;
}

int32_t rename_replace(const std::string& from_path, const std::string& to_path) {
  return ::rename(from_path.c_str(), to_path.c_str()) == 0
             ? NRQ_AUDIT_OK
             : NRQ_AUDIT_ERR_STORAGE;
}

}  // namespace nirq::audit::storage
#endif
