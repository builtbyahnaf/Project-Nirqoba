// runtime/src/audit_storage_linux.cpp
// POSIX/Linux file primitives for the S5 audit sink. This mirrors the Windows
// storage semantics but is not qualified in this milestone.
#ifndef _WIN32
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include "audit_storage.h"
#include "nirqoba/runtime/audit.h"

namespace nirq::audit::storage {
namespace {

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
                        O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
  if (fd < 0) return NRQ_AUDIT_ERR_STORAGE;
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
  const int fd = ::open(utf8_path.c_str(), O_RDONLY | O_CLOEXEC);
  if (fd < 0) return NRQ_AUDIT_ERR_STORAGE;
  struct stat info {};
  if (::fstat(fd, &info) != 0 || info.st_size < 0 ||
      info.st_size > 64 * 1024 * 1024) {
    ::close(fd);
    return NRQ_AUDIT_ERR_STORAGE;
  }
  out.resize(static_cast<std::size_t>(info.st_size));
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
  const std::string temp = utf8_path + ".tmp." +
                           std::to_string(static_cast<long long>(::getpid()));
  const int fd = ::open(temp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC,
                        0600);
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
  if (::stat(utf8_path.c_str(), &info) == 0) {
    exists = true;
    return NRQ_AUDIT_OK;
  }
  if (errno == ENOENT) return NRQ_AUDIT_OK;
  return NRQ_AUDIT_ERR_STORAGE;
}

int32_t truncate_file(const std::string& utf8_path, uint64_t size) {
  if (::truncate(utf8_path.c_str(), static_cast<off_t>(size)) != 0) {
    return NRQ_AUDIT_ERR_STORAGE;
  }
  return NRQ_AUDIT_OK;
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
