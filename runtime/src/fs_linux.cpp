// runtime/src/fs_linux.cpp
// Linux/POSIX filesystem runtime hooks behind `lib/std/fs.nrqba`.
//
// Every path crosses the boundary as UTF-8 bytes and is passed directly to the
// POSIX calls. Failures are translated into the same Win32 error codes the
// Windows implementation returns (see posix_errno_win32.h), so `Result.Err`
// and `fs.error_message` behave identically on both systems. Directory listings
// are sorted so callers observe deterministic order independent of the on-disk
// enumeration order.

#include "nirqoba/runtime/fs_ops.h"

#include "posix_errno_win32.h"
#include "win32_errors_linux.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <new>
#include <string>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {

using nirq::posix::duplicate_cstr;
using nirq::posix::timespec_to_unix_ms;
using nirq::posix::win32_error_text;
using nirq::posix::win32_from_errno;
using nirq::posix::win32_from_last_errno;

int32_t status_from_errno(int error) {
    const int32_t code = win32_from_errno(error);
    return code != 0 ? code : ERROR_GEN_FAILURE;
}

int32_t status_from_last_errno() {
    return status_from_errno(errno);
}

int32_t nonzero_error(int32_t error) {
    return error != 0 ? error : ERROR_GEN_FAILURE;
}

char* duplicate_utf8(const std::string& text) {
    return duplicate_cstr(text.data(), text.size());
}

bool valid_utf8(const char* text) {
    if (text == nullptr) return true;
    const auto* bytes = reinterpret_cast<const unsigned char*>(text);
    size_t index = 0;
    while (bytes[index] != 0) {
        const unsigned char lead = bytes[index];
        size_t length = 0;
        if (lead < 0x80) {
            length = 1;
        } else if ((lead & 0xE0) == 0xC0) {
            if (lead < 0xC2) return false;
            length = 2;
        } else if ((lead & 0xF0) == 0xE0) {
            length = 3;
        } else if ((lead & 0xF8) == 0xF0) {
            if (lead > 0xF4) return false;
            length = 4;
        } else {
            return false;
        }
        for (size_t i = 1; i < length; ++i) {
            if ((bytes[index + i] & 0xC0) != 0x80) return false;
        }
        index += length;
    }
    return true;
}

std::string join_child_path(const std::string& directory, const char* child) {
    std::string out = directory;
    if (!out.empty() && out.back() != '/') out.push_back('/');
    out += child;
    return out;
}

// POSIX resolves a trailing slash on a symlink and would hide the link itself
// from lstat/unlink/rmdir. Trim separators (except the root) before inspecting
// or removing the path.
std::string trim_trailing_separators(const std::string& path) {
    std::string out(path);
    while (out.size() > 1 && out.back() == '/') out.pop_back();
    return out;
}

int32_t portable_attributes(const struct stat& info, const char* path) {
    int32_t out = 0;
    if ((info.st_mode & (S_IWUSR | S_IWGRP | S_IWOTH)) == 0) out |= 1;
    const char* base = std::strrchr(path != nullptr ? path : "", '/');
    base = base != nullptr ? base + 1 : (path != nullptr ? path : "");
    if (base[0] == '.' && base[1] != '\0') out |= 2;
    if (S_ISDIR(info.st_mode)) {
        out |= 8;
    } else if (S_ISREG(info.st_mode)) {
        out |= 16;
    }
    if (S_ISLNK(info.st_mode)) out |= 32;
    return out;
}

// Creates `path` and every missing parent component. Existing directories are
// accepted; an existing file in the path is reported as ERROR_ALREADY_EXISTS.
int32_t create_directory_tree(const std::string& raw_path) {
    if (raw_path.empty()) return ERROR_INVALID_PARAMETER;
    std::string path = raw_path;
    // Collapse repeated separators while preserving a leading root slash.
    std::string normalized;
    normalized.reserve(path.size());
    bool previous_slash = false;
    for (char ch : path) {
        if (ch == '/') {
            if (!previous_slash) normalized.push_back('/');
            previous_slash = true;
        } else {
            normalized.push_back(ch);
            previous_slash = false;
        }
    }
    while (normalized.size() > 1 && normalized.back() == '/') {
        normalized.pop_back();
    }
    if (normalized.empty()) return ERROR_INVALID_PARAMETER;

    const bool absolute = normalized[0] == '/';
    size_t index = absolute ? 1 : 0;
    while (index <= normalized.size()) {
        if (index == normalized.size() || normalized[index] == '/') {
            if (index > 0) {
                const std::string prefix = normalized.substr(0, index);
                if (!prefix.empty() && prefix != "/") {
                    struct stat info {};
                    if (::lstat(prefix.c_str(), &info) == 0) {
                        if (!S_ISDIR(info.st_mode)) {
                            return ERROR_ALREADY_EXISTS;
                        }
                    } else {
                        if (::mkdir(prefix.c_str(), 0777) != 0) {
                            const int saved = errno;
                            if (saved == EEXIST) {
                                struct stat again {};
                                if (::lstat(prefix.c_str(), &again) != 0 ||
                                    !S_ISDIR(again.st_mode)) {
                                    return ERROR_ALREADY_EXISTS;
                                }
                            } else {
                                return status_from_errno(saved);
                            }
                        }
                    }
                }
            }
        }
        ++index;
    }
    // The root directory itself is always a directory when reachable.
    if (absolute && normalized == "/") {
        struct stat info {};
        if (::stat("/", &info) != 0) return status_from_last_errno();
    }
    return 0;
}

struct NrqDirList {
    std::vector<std::string> entries;
};

constexpr int32_t kOpenRead = 1;
constexpr int32_t kOpenWrite = 2;
constexpr int32_t kOpenAppend = 4;
constexpr int32_t kOpenCreate = 8;
constexpr int32_t kOpenTruncate = 16;
constexpr int32_t kOpenExclusive = 32;

struct NrqFile {
    int fd;
    bool readable;
    bool writable;
    bool append;
    bool locked;
};

std::atomic<uint64_t> g_temp_counter{0};

bool valid_temp_fragment(const char* fragment, std::string* out) {
    out->clear();
    if (fragment == nullptr || fragment[0] == '\0') return true;
    if (!valid_utf8(fragment)) return false;
    const std::string text = fragment;
    for (unsigned char ch : text) {
        if (ch < 0x20) return false;
        switch (ch) {
            case '<': case '>': case ':': case '"': case '/':
            case '\\': case '|': case '?': case '*':
                return false;
            default:
                break;
        }
    }
    *out = text;
    return true;
}

int32_t temp_directory(std::string* out) {
    const char* environment = std::getenv("TMPDIR");
    if ((environment == nullptr || environment[0] == '\0')) {
        environment = "/tmp";
    }
    std::string path = environment;
    while (path.size() > 1 && path.back() == '/') path.pop_back();
    if (path.empty()) return ERROR_PATH_NOT_FOUND;
    *out = path;
    return 0;
}

int32_t create_temp_entry(const char* prefix, const char* suffix,
                          bool directory, void** out_path) {
    if (out_path == nullptr) return ERROR_INVALID_PARAMETER;
    *out_path = nullptr;
    std::string text_prefix;
    std::string text_suffix;
    if (!valid_temp_fragment(prefix, &text_prefix) ||
        !valid_temp_fragment(suffix, &text_suffix)) {
        return ERROR_INVALID_PARAMETER;
    }
    if (text_prefix.size() + text_suffix.size() > 180) {
        return ERROR_FILENAME_EXCED_RANGE;
    }
    std::string temp_root;
    const int32_t root_status = temp_directory(&temp_root);
    if (root_status != 0) return root_status;

    const unsigned long process_id = static_cast<unsigned long>(::getpid());
    for (int attempt = 0; attempt < 256; ++attempt) {
        const uint64_t counter = g_temp_counter.fetch_add(1);
        std::string name = text_prefix;
        name += "nrq";
        name += std::to_string(process_id);
        name += "-";
        name += std::to_string(counter);
        name += text_suffix;
        const std::string candidate = join_child_path(temp_root, name.c_str());
        if (directory) {
            if (::mkdir(candidate.c_str(), 0700) == 0) {
                char* copy = duplicate_utf8(candidate);
                if (copy == nullptr) {
                    ::rmdir(candidate.c_str());
                    return ERROR_NOT_ENOUGH_MEMORY;
                }
                *out_path = copy;
                return 0;
            }
            const int error = errno;
            if (error == EEXIST) continue;
            return status_from_errno(error);
        }
        const int fd = ::open(candidate.c_str(),
                              O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
        if (fd >= 0) {
            ::close(fd);
            char* copy = duplicate_utf8(candidate);
            if (copy == nullptr) {
                ::unlink(candidate.c_str());
                return ERROR_NOT_ENOUGH_MEMORY;
            }
            *out_path = copy;
            return 0;
        }
        const int error = errno;
        if (error == EEXIST) continue;
        return status_from_errno(error);
    }
    return ERROR_ALREADY_EXISTS;
}

int32_t write_all_fd(int fd, const void* data, int64_t len) {
    const auto* bytes = static_cast<const uint8_t*>(data);
    int64_t total = 0;
    while (total < len) {
        const size_t remaining = static_cast<size_t>(len - total);
        const ssize_t written = ::write(fd, bytes + total, remaining);
        if (written > 0) {
            total += static_cast<int64_t>(written);
            continue;
        }
        if (written < 0 && errno == EINTR) continue;
        if (written == 0) return ERROR_WRITE_FAULT;
        return status_from_last_errno();
    }
    return 0;
}

int32_t remove_tree(const std::string& raw_directory) {
    const std::string directory = trim_trailing_separators(raw_directory);
    struct stat root_info {};
    if (::lstat(directory.c_str(), &root_info) != 0) {
        return status_from_last_errno();
    }
    if (S_ISLNK(root_info.st_mode)) {
        if (::unlink(directory.c_str()) == 0) return 0;
        return status_from_last_errno();
    }
    if (!S_ISDIR(root_info.st_mode)) {
        return ERROR_DIRECTORY;
    }

    DIR* dir = ::opendir(directory.c_str());
    if (dir == nullptr) return status_from_last_errno();
    std::vector<std::string> children;
    for (;;) {
        errno = 0;
        struct dirent* entry = ::readdir(dir);
        if (entry == nullptr) {
            const int error = errno;
            if (error != 0) {
                ::closedir(dir);
                return status_from_errno(error);
            }
            break;
        }
        if (std::strcmp(entry->d_name, ".") == 0 ||
            std::strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        children.push_back(join_child_path(directory, entry->d_name));
    }
    ::closedir(dir);

    for (const std::string& child : children) {
        struct stat info {};
        if (::lstat(child.c_str(), &info) != 0) return status_from_last_errno();
        if (S_ISDIR(info.st_mode)) {
            const int32_t nested = remove_tree(child);
            if (nested != 0) return nested;
        } else {
            if (::unlink(child.c_str()) != 0) {
                int error = errno;
                if (error == EACCES || error == EPERM || error == EROFS) {
                    // A read-only entry or directory: make it writable and retry.
                    ::chmod(child.c_str(), 0600);
                    if (::unlink(child.c_str()) == 0) continue;
                    error = errno;
                    if (error == EACCES || error == EPERM) {
                        struct stat dir_info {};
                        if (::stat(directory.c_str(), &dir_info) == 0) {
                            ::chmod(directory.c_str(),
                                    dir_info.st_mode | S_IRWXU);
                        }
                        if (::unlink(child.c_str()) == 0) continue;
                        error = errno;
                    }
                }
                return status_from_errno(error);
            }
        }
    }

    if (::rmdir(directory.c_str()) == 0) return 0;
    int error = errno;
    if (error == EACCES || error == EPERM) {
        ::chmod(directory.c_str(), 0700);
        if (::rmdir(directory.c_str()) == 0) return 0;
        error = errno;
    }
    return status_from_errno(error);
}

int32_t copy_file_contents(const char* src, const char* dst, bool overwrite) {
    const int source = ::open(src, O_RDONLY | O_CLOEXEC);
    if (source < 0) return status_from_last_errno();
    struct stat info {};
    if (::fstat(source, &info) != 0) {
        const int32_t error = status_from_last_errno();
        ::close(source);
        return error;
    }
    if (S_ISDIR(info.st_mode)) {
        ::close(source);
        return ERROR_ACCESS_DENIED;
    }
    const int dst_flags = O_WRONLY | O_CREAT | O_CLOEXEC |
                          (overwrite ? O_TRUNC : O_EXCL);
    const int destination = ::open(dst, dst_flags, 0666);
    if (destination < 0) {
        const int error = errno;
        ::close(source);
        if (!overwrite && error == EEXIST) return ERROR_FILE_EXISTS;
        return status_from_errno(error);
    }
    int32_t result = 0;
    unsigned char buffer[65536];
    for (;;) {
        const ssize_t got = ::read(source, buffer, sizeof(buffer));
        if (got > 0) {
            const int32_t write_error =
                write_all_fd(destination, buffer, got);
            if (write_error != 0) {
                result = write_error;
                break;
            }
            continue;
        }
        if (got < 0 && errno == EINTR) continue;
        if (got < 0) result = status_from_last_errno();
        break;
    }
    if (::close(destination) != 0 && result == 0) {
        result = status_from_last_errno();
    }
    ::close(source);
    return result;
}

}  // namespace

extern "C" {

int32_t nrq_fs_read_bytes(const char* path, void** out_data, int64_t* out_len) {
    if (path == nullptr || out_data == nullptr || out_len == nullptr) {
        return ERROR_INVALID_PARAMETER;
    }
    *out_data = nullptr;
    *out_len = 0;
    if (path[0] == '\0') return ERROR_INVALID_PARAMETER;

    const int fd = ::open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return status_from_last_errno();
    struct stat info {};
    if (::fstat(fd, &info) != 0) {
        const int32_t error = status_from_last_errno();
        ::close(fd);
        return error;
    }
    if (info.st_size < 0 ||
        static_cast<uint64_t>(info.st_size) >
            static_cast<uint64_t>(static_cast<size_t>(-1))) {
        ::close(fd);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    if (info.st_size == 0) {
        ::close(fd);
        return 0;
    }
    const size_t byte_count = static_cast<size_t>(info.st_size);
    void* buffer = std::malloc(byte_count);
    if (buffer == nullptr) {
        ::close(fd);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    size_t total = 0;
    auto* bytes = static_cast<uint8_t*>(buffer);
    while (total < byte_count) {
        const ssize_t chunk =
            ::read(fd, bytes + total, byte_count - total);
        if (chunk > 0) {
            total += static_cast<size_t>(chunk);
            continue;
        }
        if (chunk < 0 && errno == EINTR) continue;
        if (chunk < 0) {
            const int32_t error = status_from_last_errno();
            std::free(buffer);
            ::close(fd);
            return error;
        }
        std::free(buffer);
        ::close(fd);
        return ERROR_READ_FAULT;
    }
    ::close(fd);
    *out_data = buffer;
    *out_len = static_cast<int64_t>(byte_count);
    return 0;
}

uint8_t nrq_fs_byte_at(const void* data, int64_t index) {
    if (data == nullptr || index < 0) return 0;
    const auto* bytes = static_cast<const uint8_t*>(data);
    return bytes[static_cast<size_t>(index)];
}

void nrq_fs_free_bytes(void* data) {
    if (data != nullptr) std::free(data);
}

int32_t nrq_fs_write_bytes(const char* path, const void* data, int64_t len) {
    if (path == nullptr || path[0] == '\0' || len < 0 ||
        (len > 0 && data == nullptr)) {
        return ERROR_INVALID_PARAMETER;
    }
    const int fd = ::open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    if (fd < 0) return status_from_last_errno();
    int32_t write_status = write_all_fd(fd, data, len);
    const int close_result = ::close(fd);
    if (write_status != 0) return write_status;
    if (close_result != 0) {
        write_status = status_from_last_errno();
        return nonzero_error(write_status);
    }
    return 0;
}

int32_t nrq_fs_write_atomic(const char* path, const void* data, int64_t len) {
    if (path == nullptr || path[0] == '\0' || len < 0 ||
        (len > 0 && data == nullptr)) {
        return ERROR_INVALID_PARAMETER;
    }
    const std::string target(path);
    if (target.empty() || target.back() == '/') {
        return ERROR_INVALID_PARAMETER;
    }
    const size_t separator = target.find_last_of('/');
    std::string directory;
    if (separator == std::string::npos) {
        directory = ".";
    } else if (separator == 0) {
        directory = "/";
    } else {
        directory = target.substr(0, separator);
    }

    struct stat existing {};
    const bool has_existing = ::stat(target.c_str(), &existing) == 0;
    const mode_t existing_mode =
        (has_existing && S_ISREG(existing.st_mode))
            ? (existing.st_mode & 07777)
            : static_cast<mode_t>(0666);

    const unsigned long process_id = static_cast<unsigned long>(::getpid());
    std::string temp_path;
    int fd = -1;
    for (int attempt = 0; attempt < 256; ++attempt) {
        const uint64_t counter = g_temp_counter.fetch_add(1);
        std::string temp_name = ".nrq-tmp-";
        temp_name += std::to_string(process_id);
        temp_name += "-";
        temp_name += std::to_string(counter);
        temp_path = join_child_path(directory, temp_name.c_str());
        fd = ::open(temp_path.c_str(),
                    O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, existing_mode);
        if (fd >= 0) break;
        if (errno == EEXIST) continue;
        return status_from_last_errno();
    }
    if (fd < 0) return ERROR_ALREADY_EXISTS;

    int32_t status = write_all_fd(fd, data, len);
    if (status == 0) {
        while (::fsync(fd) != 0) {
            if (errno == EINTR) continue;
            status = status_from_last_errno();
            break;
        }
    }
    if (status == 0 && has_existing) {
        while (::fchmod(fd, existing_mode) != 0) {
            if (errno == EINTR) continue;
            status = status_from_last_errno();
            break;
        }
    }
    if (::close(fd) != 0 && status == 0) {
        status = status_from_last_errno();
    }
    if (status != 0) {
        ::unlink(temp_path.c_str());
        return status;
    }
    if (::rename(temp_path.c_str(), target.c_str()) != 0) {
        status = status_from_last_errno();
        ::unlink(temp_path.c_str());
        return status;
    }
    const int directory_fd =
        ::open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (directory_fd >= 0) {
        while (::fsync(directory_fd) != 0 && errno == EINTR) {
        }
        ::close(directory_fd);
    }
    return 0;
}

int32_t nrq_fs_exists(const char* path) {
    if (path == nullptr || path[0] == '\0') return 0;
    struct stat info {};
    return ::stat(path, &info) == 0 ? 1 : 0;
}

int32_t nrq_fs_same_file(const char* first, const char* second,
                         int32_t* out_same) {
    if (out_same != nullptr) *out_same = 0;
    if (first == nullptr || second == nullptr || out_same == nullptr ||
        first[0] == '\0' || second[0] == '\0') {
        return ERROR_INVALID_PARAMETER;
    }
    struct stat first_info {};
    struct stat second_info {};
    if (::stat(first, &first_info) != 0) return status_from_last_errno();
    if (::stat(second, &second_info) != 0) return status_from_last_errno();
    if (first_info.st_dev == second_info.st_dev &&
        first_info.st_ino == second_info.st_ino) {
        *out_same = 1;
    }
    return 0;
}

int32_t nrq_fs_link_count(const char* path, int64_t* out_links) {
    if (out_links != nullptr) *out_links = 0;
    if (path == nullptr || path[0] == '\0' || out_links == nullptr) {
        return ERROR_INVALID_PARAMETER;
    }
    struct stat info {};
    if (::stat(path, &info) != 0) return status_from_last_errno();
    *out_links = static_cast<int64_t>(info.st_nlink);
    return 0;
}

int32_t nrq_fs_byte_size(const char* path, int64_t* out_size) {
    if (path == nullptr || out_size == nullptr) return ERROR_INVALID_PARAMETER;
    *out_size = 0;
    if (path[0] == '\0') return ERROR_INVALID_PARAMETER;
    struct stat info {};
    if (::stat(path, &info) != 0) return status_from_last_errno();
    if (S_ISDIR(info.st_mode)) return ERROR_DIRECTORY;
    *out_size = static_cast<int64_t>(info.st_size);
    return 0;
}

int32_t nrq_fs_read_text_copy(const char* path, void** out_str) {
    if (out_str == nullptr) return ERROR_INVALID_PARAMETER;
    *out_str = nullptr;
    void* raw = nullptr;
    int64_t len = 0;
    const int32_t rc = nrq_fs_read_bytes(path, &raw, &len);
    if (rc != 0) return rc;
    auto* text = static_cast<char*>(std::malloc(static_cast<size_t>(len) + 1));
    if (text == nullptr) {
        nrq_fs_free_bytes(raw);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    if (len > 0 && raw != nullptr) {
        std::memcpy(text, raw, static_cast<size_t>(len));
    }
    text[len] = '\0';
    nrq_fs_free_bytes(raw);
    *out_str = text;
    return 0;
}

const char* nrq_fs_cstr_view(const void* buf) {
    return (buf != nullptr) ? static_cast<const char*>(buf) : "";
}

int32_t nrq_fs_is_file(const char* path) {
    if (path == nullptr || path[0] == '\0') return 0;
    struct stat info {};
    if (::stat(path, &info) != 0) return 0;
    return S_ISDIR(info.st_mode) ? 0 : 1;
}

int32_t nrq_fs_is_dir(const char* path) {
    if (path == nullptr || path[0] == '\0') return 0;
    struct stat info {};
    if (::stat(path, &info) != 0) return 0;
    return S_ISDIR(info.st_mode) ? 1 : 0;
}

int32_t nrq_fs_create_dir(const char* path) {
    if (path == nullptr || path[0] == '\0') return ERROR_INVALID_PARAMETER;
    if (::mkdir(path, 0777) != 0) {
        if (errno == EEXIST) return ERROR_ALREADY_EXISTS;
        return status_from_last_errno();
    }
    return 0;
}

int32_t nrq_fs_create_dir_all(const char* path) {
    if (path == nullptr || path[0] == '\0') return ERROR_INVALID_PARAMETER;
    return create_directory_tree(path);
}

int32_t nrq_fs_remove_file(const char* path) {
    if (path == nullptr || path[0] == '\0') return ERROR_INVALID_PARAMETER;
    const std::string lookup = trim_trailing_separators(path);
    // Windows refuses to delete a file whose read-only attribute is set; POSIX
    // unlink would succeed whenever the parent directory is writable. Check the
    // portable read-only bit first so std.fs has one contract on every host.
    struct stat info {};
    if (::lstat(lookup.c_str(), &info) == 0 &&
        (info.st_mode & (S_IWUSR | S_IWGRP | S_IWOTH)) == 0) {
        return ERROR_ACCESS_DENIED;
    }
    if (::unlink(lookup.c_str()) != 0) {
        if (errno == EISDIR) return ERROR_ACCESS_DENIED;
        return status_from_last_errno();
    }
    return 0;
}

int32_t nrq_fs_remove_dir(const char* path) {
    if (path == nullptr || path[0] == '\0') return ERROR_INVALID_PARAMETER;
    const std::string lookup = trim_trailing_separators(path);
    // A Windows directory junction is a reparse point that rmdir removes
    // without touching its target. The POSIX equivalent is a symbolic link,
    // which rmdir rejects, so unlink links directly.
    struct stat info {};
    if (::lstat(lookup.c_str(), &info) == 0 && S_ISLNK(info.st_mode)) {
        if (::unlink(lookup.c_str()) != 0) return status_from_last_errno();
        return 0;
    }
    if (::rmdir(lookup.c_str()) != 0) return status_from_last_errno();
    return 0;
}

int32_t nrq_fs_rename(const char* src, const char* dst) {
    if (src == nullptr || dst == nullptr || src[0] == '\0' || dst[0] == '\0') {
        return ERROR_INVALID_PARAMETER;
    }
    if (::rename(src, dst) != 0) return status_from_last_errno();
    return 0;
}

int32_t nrq_fs_list_dir_open(const char* path, void** out_list,
                             int64_t* out_count) {
    if (out_list != nullptr) *out_list = nullptr;
    if (out_count != nullptr) *out_count = 0;
    if (path == nullptr || path[0] == '\0' || out_list == nullptr ||
        out_count == nullptr) {
        return ERROR_INVALID_PARAMETER;
    }
    struct stat info {};
    if (::stat(path, &info) != 0) return status_from_last_errno();
    if (!S_ISDIR(info.st_mode)) return ERROR_DIRECTORY;

    DIR* dir = ::opendir(path);
    if (dir == nullptr) return status_from_last_errno();
    auto* list = new (std::nothrow) NrqDirList();
    if (list == nullptr) {
        ::closedir(dir);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    try {
        for (;;) {
            errno = 0;
            struct dirent* entry = ::readdir(dir);
            if (entry == nullptr) {
                const int error = errno;
                if (error != 0) {
                    ::closedir(dir);
                    delete list;
                    return status_from_errno(error);
                }
                break;
            }
            if (std::strcmp(entry->d_name, ".") == 0 ||
                std::strcmp(entry->d_name, "..") == 0) {
                continue;
            }
            list->entries.push_back(entry->d_name);
        }
    } catch (...) {
        ::closedir(dir);
        delete list;
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    ::closedir(dir);
    std::sort(list->entries.begin(), list->entries.end());
    *out_list = list;
    *out_count = static_cast<int64_t>(list->entries.size());
    return 0;
}

const char* nrq_fs_list_dir_entry(const void* list_ptr, int64_t index) {
    if (list_ptr == nullptr || index < 0) return "";
    const auto* list = static_cast<const NrqDirList*>(list_ptr);
    if (static_cast<size_t>(index) >= list->entries.size()) return "";
    return list->entries[static_cast<size_t>(index)].c_str();
}

void nrq_fs_list_dir_free(void* list_ptr) {
    delete static_cast<NrqDirList*>(list_ptr);
}

int32_t nrq_fs_current_dir(void** out_path) {
    if (out_path == nullptr) return ERROR_INVALID_PARAMETER;
    *out_path = nullptr;
    std::string buffer;
    size_t size = 256;
    for (;;) {
        try {
            buffer.resize(size);
        } catch (...) {
            return ERROR_NOT_ENOUGH_MEMORY;
        }
        errno = 0;
        if (::getcwd(buffer.data(), buffer.size()) != nullptr) {
            buffer.resize(std::strlen(buffer.c_str()));
            break;
        }
        if (errno != ERANGE) return status_from_last_errno();
        if (size >= (1u << 20)) return ERROR_INSUFFICIENT_BUFFER;
        size *= 2;
    }
    char* copy = duplicate_utf8(buffer);
    if (copy == nullptr) return ERROR_NOT_ENOUGH_MEMORY;
    *out_path = copy;
    return 0;
}

int32_t nrq_fs_copy_file(const char* src, const char* dst, int32_t overwrite) {
    if (src == nullptr || dst == nullptr || src[0] == '\0' ||
        dst[0] == '\0') {
        return ERROR_INVALID_PARAMETER;
    }
    return copy_file_contents(src, dst, overwrite != 0);
}

int32_t nrq_fs_move_file(const char* src, const char* dst, int32_t overwrite) {
    if (src == nullptr || dst == nullptr || src[0] == '\0' ||
        dst[0] == '\0') {
        return ERROR_INVALID_PARAMETER;
    }
    if (overwrite != 0) {
        if (::rename(src, dst) != 0) return status_from_last_errno();
        return 0;
    }
#if defined(__linux__)
    if (::renameat2(AT_FDCWD, src, AT_FDCWD, dst, RENAME_NOREPLACE) == 0) {
        return 0;
    }
    const int rename_error = errno;
    if (rename_error == EEXIST) return ERROR_ALREADY_EXISTS;
    if (rename_error != ENOSYS && rename_error != EINVAL) {
        return status_from_errno(rename_error);
    }
#endif
    struct stat info {};
    if (::lstat(dst, &info) == 0) return ERROR_ALREADY_EXISTS;
    if (::rename(src, dst) != 0) {
        if (errno == EEXIST) return ERROR_ALREADY_EXISTS;
        return status_from_last_errno();
    }
    return 0;
}

int32_t nrq_fs_append_bytes(const char* path, const void* data, int64_t len) {
    if (path == nullptr || path[0] == '\0' || len < 0 ||
        (len > 0 && data == nullptr)) {
        return ERROR_INVALID_PARAMETER;
    }
    const int fd =
        ::open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0666);
    if (fd < 0) return status_from_last_errno();
    int32_t write_status = write_all_fd(fd, data, len);
    const int close_result = ::close(fd);
    if (write_status != 0) return write_status;
    if (close_result != 0) {
        write_status = status_from_last_errno();
        return nonzero_error(write_status);
    }
    return 0;
}

int32_t nrq_fs_append_text(const char* path, const char* text, int64_t len) {
    if (text == nullptr && len > 0) return ERROR_INVALID_PARAMETER;
    return nrq_fs_append_bytes(path, text, len);
}

int32_t nrq_fs_remove_dir_all(const char* path) {
    if (path == nullptr || path[0] == '\0') return ERROR_INVALID_PARAMETER;
    return remove_tree(path);
}

int32_t nrq_fs_stats(const char* path, int64_t* out_size,
                     int64_t* out_modified_ms, int64_t* out_created_ms,
                     int32_t* out_attributes) {
    if (out_size != nullptr) *out_size = 0;
    if (out_modified_ms != nullptr) *out_modified_ms = 0;
    if (out_created_ms != nullptr) *out_created_ms = 0;
    if (out_attributes != nullptr) *out_attributes = 0;
    if (path == nullptr || path[0] == '\0') return ERROR_INVALID_PARAMETER;
    // lstat follows a symlink when the path ends in `/`, which would hide the
    // reparse attribute the archive extractor checks on intermediate prefixes
    // sliced as `link/`. Describe the link itself by trimming trailing
    // separators (except the root) before calling lstat.
    const std::string lookup = trim_trailing_separators(path);
    struct stat info {};
    if (::lstat(lookup.c_str(), &info) != 0) return status_from_last_errno();
    if (out_size != nullptr) {
        *out_size = S_ISDIR(info.st_mode) ? 0 : static_cast<int64_t>(info.st_size);
    }
    if (out_modified_ms != nullptr) {
        *out_modified_ms = timespec_to_unix_ms(info.st_mtim);
    }
    if (out_created_ms != nullptr) {
        *out_created_ms = timespec_to_unix_ms(info.st_ctim);
    }
    if (out_attributes != nullptr) {
        *out_attributes = portable_attributes(info, lookup.c_str());
    }
    return 0;
}

int32_t nrq_fs_modified_time(const char* path, int64_t* out_ms) {
    if (out_ms == nullptr) return ERROR_INVALID_PARAMETER;
    *out_ms = 0;
    return nrq_fs_stats(path, nullptr, out_ms, nullptr, nullptr);
}

int32_t nrq_fs_set_readonly(const char* path, int32_t readonly) {
    if (path == nullptr || path[0] == '\0') return ERROR_INVALID_PARAMETER;
    struct stat info {};
    if (::stat(path, &info) != 0) return status_from_last_errno();
    mode_t mode = info.st_mode;
    if (readonly != 0) {
        mode &= static_cast<mode_t>(~(S_IWUSR | S_IWGRP | S_IWOTH));
    } else {
        mode |= S_IWUSR;
    }
    if (::chmod(path, mode) != 0) return status_from_last_errno();
    return 0;
}

int32_t nrq_fs_error_message(int32_t code, void** out_str) {
    if (out_str == nullptr) return ERROR_INVALID_PARAMETER;
    *out_str = nullptr;
    const std::string text = win32_error_text(code);
    char* copy = duplicate_utf8(text);
    if (copy == nullptr) return ERROR_NOT_ENOUGH_MEMORY;
    *out_str = copy;
    return 0;
}

int32_t nrq_fs_temp_dir(void** out_path) {
    if (out_path == nullptr) return ERROR_INVALID_PARAMETER;
    *out_path = nullptr;
    std::string root;
    const int32_t root_status = temp_directory(&root);
    if (root_status != 0) return root_status;
    char* copy = duplicate_utf8(root);
    if (copy == nullptr) return ERROR_NOT_ENOUGH_MEMORY;
    *out_path = copy;
    return 0;
}

int32_t nrq_fs_create_temp_file(const char* prefix, const char* suffix,
                                void** out_path) {
    return create_temp_entry(prefix, suffix, false, out_path);
}

int32_t nrq_fs_create_temp_dir(const char* prefix, void** out_path) {
    return create_temp_entry(prefix, "", true, out_path);
}

int32_t nrq_fs_open(const char* path, int32_t mode, void** out_file) {
    if (out_file == nullptr) return ERROR_INVALID_PARAMETER;
    *out_file = nullptr;
    if (path == nullptr || path[0] == '\0') return ERROR_INVALID_PARAMETER;

    const bool read = (mode & kOpenRead) != 0;
    const bool write = (mode & kOpenWrite) != 0;
    const bool append = (mode & kOpenAppend) != 0;
    const bool create = (mode & kOpenCreate) != 0;
    const bool truncate = (mode & kOpenTruncate) != 0;
    const bool exclusive = (mode & kOpenExclusive) != 0;
    const bool write_intent = write || append;
    if (!read && !write_intent) return ERROR_INVALID_PARAMETER;
    if (exclusive && !create) return ERROR_INVALID_PARAMETER;
    if (truncate && !write_intent) return ERROR_INVALID_PARAMETER;

    int flags = 0;
    if (read && write_intent) {
        flags = O_RDWR;
    } else if (write_intent) {
        flags = O_WRONLY;
    } else {
        flags = O_RDONLY;
    }
    flags |= O_CLOEXEC;
    if (exclusive) {
        flags |= O_CREAT | O_EXCL;
    } else if (create) {
        flags |= O_CREAT;
        if (truncate) flags |= O_TRUNC;
    } else if (truncate) {
        flags |= O_TRUNC;
    }
    if (append) flags |= O_APPEND;

    const int fd = ::open(path, flags, 0666);
    if (fd < 0) {
        if (exclusive && errno == EEXIST) return ERROR_FILE_EXISTS;
        return status_from_last_errno();
    }
    auto* file = new (std::nothrow) NrqFile{fd, read, write_intent, append,
                                           false};
    if (file == nullptr) {
        ::close(fd);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    *out_file = file;
    return 0;
}

int32_t nrq_fs_file_read_chunk(void* file_ptr, int64_t max_bytes,
                               void** out_data, int64_t* out_len) {
    if (out_data != nullptr) *out_data = nullptr;
    if (out_len != nullptr) *out_len = 0;
    if (file_ptr == nullptr || out_data == nullptr || out_len == nullptr) {
        return ERROR_INVALID_PARAMETER;
    }
    if (max_bytes <= 0) return ERROR_INVALID_PARAMETER;
    const auto* file = static_cast<const NrqFile*>(file_ptr);
    if (!file->readable) return ERROR_ACCESS_DENIED;

    const uint64_t wanted = std::min<uint64_t>(
        static_cast<uint64_t>(max_bytes), 0x7fffffffu);
    const size_t request = static_cast<size_t>(wanted);
    auto* buffer = static_cast<uint8_t*>(std::malloc(request));
    if (buffer == nullptr) return ERROR_NOT_ENOUGH_MEMORY;
    ssize_t got = 0;
    for (;;) {
        got = ::read(file->fd, buffer, request);
        if (got >= 0) break;
        if (errno == EINTR) continue;
        const int32_t error = status_from_last_errno();
        std::free(buffer);
        return error;
    }
    if (got == 0) {
        std::free(buffer);
        return 0;
    }
    *out_data = buffer;
    *out_len = static_cast<int64_t>(got);
    return 0;
}

int32_t nrq_fs_file_write(void* file_ptr, const void* data, int64_t len) {
    if (file_ptr == nullptr || len < 0 || (len > 0 && data == nullptr)) {
        return ERROR_INVALID_PARAMETER;
    }
    auto* file = static_cast<NrqFile*>(file_ptr);
    if (!file->writable) return ERROR_ACCESS_DENIED;
    return write_all_fd(file->fd, data, len);
}

int32_t nrq_fs_file_seek(void* file_ptr, int64_t offset, int32_t origin,
                         int64_t* out_pos) {
    if (out_pos != nullptr) *out_pos = 0;
    if (file_ptr == nullptr) return ERROR_INVALID_PARAMETER;
    int whence = SEEK_SET;
    if (origin == 1) {
        whence = SEEK_CUR;
    } else if (origin == 2) {
        whence = SEEK_END;
    } else if (origin != 0) {
        return ERROR_INVALID_PARAMETER;
    }
    auto* file = static_cast<NrqFile*>(file_ptr);
    if (origin == 0 && offset < 0) return ERROR_NEGATIVE_SEEK;
    off_t position = 0;
    for (;;) {
        position = ::lseek(file->fd, static_cast<off_t>(offset), whence);
        if (position >= 0) break;
        if (errno == EINTR) continue;
        if (errno == EINVAL) return ERROR_NEGATIVE_SEEK;
        return status_from_last_errno();
    }
    if (out_pos != nullptr) *out_pos = static_cast<int64_t>(position);
    return 0;
}

int32_t nrq_fs_file_tell(void* file_ptr, int64_t* out_pos) {
    if (out_pos != nullptr) *out_pos = 0;
    if (file_ptr == nullptr || out_pos == nullptr) {
        return ERROR_INVALID_PARAMETER;
    }
    auto* file = static_cast<NrqFile*>(file_ptr);
    off_t position = 0;
    for (;;) {
        position = ::lseek(file->fd, 0, SEEK_CUR);
        if (position >= 0) break;
        if (errno == EINTR) continue;
        return status_from_last_errno();
    }
    *out_pos = static_cast<int64_t>(position);
    return 0;
}

int32_t nrq_fs_file_size(void* file_ptr, int64_t* out_size) {
    if (out_size != nullptr) *out_size = 0;
    if (file_ptr == nullptr || out_size == nullptr) {
        return ERROR_INVALID_PARAMETER;
    }
    auto* file = static_cast<NrqFile*>(file_ptr);
    struct stat info {};
    if (::fstat(file->fd, &info) != 0) return status_from_last_errno();
    *out_size = static_cast<int64_t>(info.st_size);
    return 0;
}

int32_t nrq_fs_file_flush(void* file_ptr) {
    if (file_ptr == nullptr) return ERROR_INVALID_PARAMETER;
    auto* file = static_cast<NrqFile*>(file_ptr);
    while (::fsync(file->fd) != 0) {
        if (errno == EINTR) continue;
        return status_from_last_errno();
    }
    return 0;
}

int32_t nrq_fs_file_same(void* first_ptr, void* second_ptr, int32_t* out_same) {
    if (out_same != nullptr) *out_same = 0;
    if (first_ptr == nullptr || second_ptr == nullptr || out_same == nullptr) {
        return ERROR_INVALID_PARAMETER;
    }
    const auto* first = static_cast<const NrqFile*>(first_ptr);
    const auto* second = static_cast<const NrqFile*>(second_ptr);
    struct stat first_info {};
    struct stat second_info {};
    if (::fstat(first->fd, &first_info) != 0) return status_from_last_errno();
    if (::fstat(second->fd, &second_info) != 0) return status_from_last_errno();
    if (first_info.st_dev == second_info.st_dev &&
        first_info.st_ino == second_info.st_ino) {
        *out_same = 1;
    }
    return 0;
}

int32_t nrq_fs_file_truncate(void* file_ptr, int64_t size) {
    if (file_ptr == nullptr || size < 0) return ERROR_INVALID_PARAMETER;
    auto* file = static_cast<NrqFile*>(file_ptr);
    if (!file->writable) return ERROR_ACCESS_DENIED;
    while (::ftruncate(file->fd, static_cast<off_t>(size)) != 0) {
        if (errno == EINTR) continue;
        return status_from_last_errno();
    }
    return 0;
}

int32_t nrq_fs_file_lock(void* file_ptr, int32_t exclusive) {
    if (file_ptr == nullptr) return ERROR_INVALID_PARAMETER;
    auto* file = static_cast<NrqFile*>(file_ptr);
    const bool want_exclusive = exclusive != 0;
    if (want_exclusive && !file->writable) return ERROR_ACCESS_DENIED;
    if (!want_exclusive && !file->readable) return ERROR_ACCESS_DENIED;
    if (file->locked) return ERROR_LOCK_VIOLATION;
    const int operation = want_exclusive ? LOCK_EX : LOCK_SH;
    for (;;) {
        if (::flock(file->fd, operation) == 0) break;
        if (errno == EINTR) continue;
        return status_from_last_errno();
    }
    file->locked = true;
    return 0;
}

int32_t nrq_fs_file_try_lock(void* file_ptr, int32_t exclusive,
                             int32_t* out_acquired) {
    if (out_acquired != nullptr) *out_acquired = 0;
    if (file_ptr == nullptr || out_acquired == nullptr) {
        return ERROR_INVALID_PARAMETER;
    }
    auto* file = static_cast<NrqFile*>(file_ptr);
    const bool want_exclusive = exclusive != 0;
    if (want_exclusive && !file->writable) return ERROR_ACCESS_DENIED;
    if (!want_exclusive && !file->readable) return ERROR_ACCESS_DENIED;
    if (file->locked) return ERROR_LOCK_VIOLATION;
    const int operation = (want_exclusive ? LOCK_EX : LOCK_SH) | LOCK_NB;
    for (;;) {
        if (::flock(file->fd, operation) == 0) {
            file->locked = true;
            *out_acquired = 1;
            return 0;
        }
        if (errno == EINTR) continue;
        if (errno == EWOULDBLOCK || errno == EAGAIN) return 0;
        return status_from_last_errno();
    }
}

int32_t nrq_fs_file_unlock(void* file_ptr) {
    if (file_ptr == nullptr) return ERROR_INVALID_PARAMETER;
    auto* file = static_cast<NrqFile*>(file_ptr);
    if (!file->locked) return 0;
    for (;;) {
        if (::flock(file->fd, LOCK_UN) == 0) break;
        if (errno == EINTR) continue;
        return status_from_last_errno();
    }
    file->locked = false;
    return 0;
}

int32_t nrq_fs_file_close(void* file_ptr) {
    if (file_ptr == nullptr) return ERROR_INVALID_PARAMETER;
    auto* file = static_cast<NrqFile*>(file_ptr);
    int32_t error = 0;
    if (::close(file->fd) != 0) error = status_from_last_errno();
    delete file;
    return error == 0 ? 0 : nonzero_error(error);
}

}  // extern "C"
