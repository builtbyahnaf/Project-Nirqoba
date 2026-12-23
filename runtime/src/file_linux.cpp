// runtime/src/file_linux.cpp
// Linux/POSIX implementation of File I/O for the runtime.
//
// Mirrors file_windows.cpp: paths are UTF-8 byte strings passed straight to
// POSIX calls, resources are referenced by generation-checked tokens so a
// stale handle is rejected rather than closed twice, and failures report the
// same Win32 error codes as the Windows implementation.

#include "nirqoba/runtime/file.h"

#include "nirqoba/runtime/allocator.h"

#include "runtime_buffers.h"
#include "runtime_shutdown.h"
#include "posix_errno_win32.h"
#include "win32_errors_linux.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <memory>
#include <mutex>
#include <string>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>
#include <vector>

static const char kEmptyString[] = "";
using nirq::posix::win32_from_errno;
using nirq::posix::win32_from_last_errno;

namespace {
struct FileResource {
    explicit FileResource(int value) : fd(value) {}
    int fd = -1;
    std::mutex operation_mutex;
};

// A token carries a slot index in its low half and a generation in its high
// half. Closing a handle clears the slot; reusing that slot increments the
// generation, so a stale token from before the close can never name the new
// resource.
struct FileSlot {
    std::shared_ptr<FileResource> resource;
    uint32_t generation = 0;
};

std::mutex file_resource_mutex;
std::vector<FileSlot> file_slots;
uint32_t next_file_generation = 1;

bool decode_file_token(void* token, uint32_t& index, uint32_t& generation) {
    const uintptr_t raw = reinterpret_cast<uintptr_t>(token);
    const uint32_t encoded_index = static_cast<uint32_t>(raw & 0xffffffffu);
    generation = static_cast<uint32_t>(raw >> 32);
    if (encoded_index == 0 || generation == 0) return false;
    index = encoded_index - 1;
    return true;
}

std::shared_ptr<FileResource> find_file_resource(void* token) {
    uint32_t index = 0;
    uint32_t generation = 0;
    if (!decode_file_token(token, index, generation)) return nullptr;
    std::lock_guard<std::mutex> lock(file_resource_mutex);
    if (index >= file_slots.size()) return nullptr;
    FileSlot& slot = file_slots[index];
    if (slot.generation != generation) return nullptr;
    return slot.resource;
}

// Writes every byte to `fd` while blocking SIGPIPE for this thread, so a file
// API writing to a closed FIFO/socket reports EPIPE instead of terminating the
// process. A SIGPIPE that was already pending before the write belongs to
// another part of the program and is preserved.
// Reads a regular file to EOF into `out`. `size_hint` (from fstat) is only a
// reservation hint: pseudo-filesystems report st_size == 0 even when readable
// content is available, and a file may change while being read. Returns false
// on a read or allocation error so callers do not return a silent partial read.
bool read_regular_file(int fd, size_t size_hint, std::string& out) {
    out.clear();
    try {
        if (size_hint > 0) out.reserve(size_hint);
        char buffer[8192];
        for (;;) {
            const ssize_t got = ::read(fd, buffer, sizeof(buffer));
            if (got > 0) {
                out.append(buffer, static_cast<size_t>(got));
                continue;
            }
            if (got == 0) return true;
            if (errno == EINTR) continue;
            return false;
        }
    } catch (...) {
        return false;
    }
}

bool write_all_fd(int fd, const void* data, size_t len, int32_t& error) {
    sigset_t blocked;
    sigset_t pending_before;
    sigset_t previous;
    sigemptyset(&blocked);
    sigaddset(&blocked, SIGPIPE);
    sigemptyset(&pending_before);
    const bool has_pending_before =
        (::sigpending(&pending_before) == 0 &&
         sigismember(&pending_before, SIGPIPE) == 1);
    const bool masked =
        (::pthread_sigmask(SIG_BLOCK, &blocked, &previous) == 0);

    const auto* bytes = static_cast<const uint8_t*>(data);
    size_t total = 0;
    bool ok = true;
    bool saw_epipe = false;
    error = 0;
    while (total < len) {
        const ssize_t written = ::write(fd, bytes + total, len - total);
        if (written > 0) {
            total += static_cast<size_t>(written);
            continue;
        }
        if (written < 0 && errno == EINTR) continue;
        int err = errno;
        if (written == 0) {
            error = ERROR_WRITE_FAULT;
        } else {
            if (err == EPIPE) saw_epipe = true;
            error = win32_from_errno(err);
        }
        ok = false;
        break;
    }
    if (masked) {
        if (saw_epipe && !has_pending_before) {
            // Consume only the SIGPIPE raised by our failed write before
            // unblocking.
            struct timespec zero = {0, 0};
            while (::sigtimedwait(&blocked, nullptr, &zero) < 0 &&
                   errno == EINTR) {
            }
        }
        ::pthread_sigmask(SIG_SETMASK, &previous, nullptr);
    }
    return ok;
}

int32_t open_error(int error) {
    return error != 0 ? error : ERROR_GEN_FAILURE;
}
}  // namespace

namespace nirq::runtime {

void release_file_resources(bool wait) noexcept {
    std::vector<std::shared_ptr<FileResource>> doomed;
    {
        std::unique_lock<std::mutex> lock(file_resource_mutex, std::defer_lock);
        if (wait) lock.lock();
        else if (!lock.try_lock()) return;
        doomed.reserve(file_slots.size());
        for (auto& slot : file_slots)
            if (slot.resource) doomed.push_back(std::move(slot.resource));
        file_slots.clear();
    }
    for (auto& resource : doomed) {
        std::lock_guard<std::mutex> operation_lock(resource->operation_mutex);
        if (resource->fd >= 0) {
            ::close(resource->fd);
            resource->fd = -1;
        }
    }
}

}  // namespace nirq::runtime

extern "C" {

const char* nrq_file_read_text(const char* path) {
    if (!path || path[0] == '\0') return kEmptyString;

    const int fd = ::open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return kEmptyString;

    struct stat info {};
    if (::fstat(fd, &info) != 0 || info.st_size < 0) {
        ::close(fd);
        return kEmptyString;
    }
    if (!S_ISREG(info.st_mode)) {
        // Non-regular objects (pipes, devices) have no reliable size; preserve
        // the previous bounded read using st_size rather than looping forever
        // on streams such as /dev/zero.
        const size_t bytes_to_read = static_cast<size_t>(info.st_size);
        char* buffer =
            nirq::runtime::allocate_process_string(bytes_to_read + 1);
        if (!buffer) {
            ::close(fd);
            return kEmptyString;
        }
        buffer[bytes_to_read] = '\0';
        size_t total_read = 0;
        while (total_read < bytes_to_read) {
            const ssize_t chunk = ::read(fd, buffer + total_read,
                                         bytes_to_read - total_read);
            if (chunk < 0) {
                if (errno == EINTR) continue;
                ::close(fd);
                return kEmptyString;
            }
            if (chunk == 0) break;
            total_read += static_cast<size_t>(chunk);
        }
        buffer[total_read] = '\0';
        ::close(fd);
        return buffer;
    }

    std::string content;
    const bool ok =
        read_regular_file(fd, static_cast<size_t>(info.st_size), content);
    ::close(fd);
    if (!ok) return kEmptyString;

    // The returned string is borrowed by the language, so its lifetime is the
    // process. Allocate it from the runtime-owned arena; the OS reclaims the
    // arena at termination.
    char* buffer =
        nirq::runtime::allocate_process_string(content.size() + 1);
    if (!buffer) return kEmptyString;
    if (!content.empty()) std::memcpy(buffer, content.data(), content.size());
    buffer[content.size()] = '\0';
    return buffer;
}

namespace {

std::atomic<uint64_t> live_owned_texts{0};

// A read failure must still produce a non-null owned-text value, even when
// the deterministic allocator cannot provide the one-byte empty buffer.  This
// sentinel is process-lifetime storage and is intentionally not counted as a
// live allocation; nrq_file_text_release recognizes it and leaves it alone.
char kOwnedTextAllocationFailure[] = "";

// Reads the file into a deterministic allocation of exactly the requested size.
// A failure path still returns an owned empty string, because the language-level
// destructor always runs and must always have something valid to release.
char* empty_owned_text() {
    char* buffer = static_cast<char*>(nrq_memory_allocate(1, 1));
    if (!buffer) return kOwnedTextAllocationFailure;
    buffer[0] = '\0';
    live_owned_texts.fetch_add(1, std::memory_order_relaxed);
    return buffer;
}

char* read_owned_text(const char* path) {
    if (!path || path[0] == '\0') return empty_owned_text();

    const int fd = ::open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return empty_owned_text();

    struct stat info {};
    if (::fstat(fd, &info) != 0 || info.st_size < 0) {
        ::close(fd);
        return empty_owned_text();
    }

    std::string content;
    if (S_ISREG(info.st_mode)) {
        const bool ok =
            read_regular_file(fd, static_cast<size_t>(info.st_size), content);
        if (!ok) {
            ::close(fd);
            return empty_owned_text();
        }
    } else {
        const size_t bytes_to_read = static_cast<size_t>(info.st_size);
        if (bytes_to_read == 0) {
            ::close(fd);
            return empty_owned_text();
        }
        try {
            content.resize(bytes_to_read);
        } catch (...) {
            ::close(fd);
            return kOwnedTextAllocationFailure;
        }
        size_t total_read = 0;
        while (total_read < bytes_to_read) {
            const ssize_t chunk = ::read(fd, content.data() + total_read,
                                         bytes_to_read - total_read);
            if (chunk < 0) {
                if (errno == EINTR) continue;
                ::close(fd);
                return empty_owned_text();
            }
            if (chunk == 0) break;
            total_read += static_cast<size_t>(chunk);
        }
        content.resize(total_read);
    }
    ::close(fd);
    if (content.empty()) return empty_owned_text();

    char* buffer =
        static_cast<char*>(nrq_memory_allocate(content.size() + 1, 1));
    if (!buffer) return kOwnedTextAllocationFailure;
    live_owned_texts.fetch_add(1, std::memory_order_relaxed);
    std::memcpy(buffer, content.data(), content.size());
    buffer[content.size()] = '\0';
    return buffer;
}

}  // namespace

char* nrq_file_read_text_owned(const char* path) {
    return read_owned_text(path);
}

char* nrq_owned_text_allocate(int64_t bytes) {
    if (bytes <= 0) return nullptr;
    char* buffer = static_cast<char*>(
        nrq_memory_allocate(static_cast<size_t>(bytes), 1));
    if (!buffer) return nullptr;
    live_owned_texts.fetch_add(1, std::memory_order_relaxed);
    buffer[0] = '\0';
    return buffer;
}

void nrq_file_text_release(char* text) {
    if (!text || text == kOwnedTextAllocationFailure) return;
    nrq_memory_deallocate_checked(text);
    live_owned_texts.fetch_sub(1, std::memory_order_relaxed);
}

int32_t nrq_file_text_live_count(void) {
    return static_cast<int32_t>(live_owned_texts.load(std::memory_order_relaxed));
}

int32_t nrq_file_write_text(const char* path, const char* text) {
    if (!path || path[0] == '\0') return ERROR_INVALID_PARAMETER;
    if (!text) text = kEmptyString;

    const int fd = ::open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
    if (fd < 0) return win32_from_last_errno();

    const size_t len = std::strlen(text);
    int32_t write_error = 0;
    const bool ok = write_all_fd(fd, text, len, write_error);
    const int close_result = ::close(fd);
    if (!ok) return write_error;
    if (close_result != 0) return open_error(win32_from_last_errno());
    return 0;
}

int32_t nrq_file_append_text(const char* path, const char* text) {
    if (!path || path[0] == '\0') return ERROR_INVALID_PARAMETER;
    if (!text) text = kEmptyString;

    const int fd = ::open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC,
                          0666);
    if (fd < 0) return win32_from_last_errno();

    const size_t len = std::strlen(text);
    int32_t write_error = 0;
    const bool ok = write_all_fd(fd, text, len, write_error);
    const int close_result = ::close(fd);
    if (!ok) return write_error;
    if (close_result != 0) return open_error(win32_from_last_errno());
    return 0;
}

int32_t nrq_file_exists(const char* path) {
    if (!path || path[0] == '\0') return 0;
    struct stat info {};
    if (::stat(path, &info) != 0) return 0;
    return S_ISDIR(info.st_mode) ? 0 : 1;
}

void* nrq_file_open_handle(const char* path, int32_t writable) {
    if (!path || !*path) return nullptr;
    // The Nirqoba standard library and its fixtures use the Windows null
    // device name; map it to the POSIX equivalent instead of creating a file
    // literally named `NUL` in the working directory.
    std::string resolved_path(path);
    std::string device_name = resolved_path;
    if (!device_name.empty() && device_name.back() == ':')
        device_name.pop_back();
    for (char& ch : device_name) {
        if (ch >= 'A' && ch <= 'Z')
            ch = static_cast<char>(ch - 'A' + 'a');
    }
    if (device_name == "nul") resolved_path = "/dev/null";
    const int flags = (writable ? (O_RDWR | O_CREAT) : O_RDONLY) | O_CLOEXEC;
    const int fd = ::open(resolved_path.c_str(), flags, 0666);
    if (fd < 0) return nullptr;
    try {
        auto resource = std::make_shared<FileResource>(fd);
        std::lock_guard<std::mutex> lock(file_resource_mutex);
        size_t index = 0;
        while (index < file_slots.size() && file_slots[index].resource) ++index;
        if (index == file_slots.size()) file_slots.emplace_back();
        if (next_file_generation == 0) next_file_generation = 1;
        FileSlot& slot = file_slots[index];
        slot.generation = next_file_generation++;
        slot.resource = std::move(resource);
        const uint64_t raw = (static_cast<uint64_t>(slot.generation) << 32) |
                             (static_cast<uint64_t>(index) + 1);
        return reinterpret_cast<void*>(static_cast<uintptr_t>(raw));
    } catch (...) {
        ::close(fd);
        return nullptr;
    }
}

int32_t nrq_file_close_handle(void* opaque) {
    if (!opaque) return 0;
    uint32_t index = 0;
    uint32_t generation = 0;
    if (!decode_file_token(opaque, index, generation)) return ERROR_INVALID_HANDLE;
    std::shared_ptr<FileResource> resource;
    {
        std::lock_guard<std::mutex> lock(file_resource_mutex);
        if (index >= file_slots.size()) return ERROR_INVALID_HANDLE;
        FileSlot& slot = file_slots[index];
        if (slot.generation != generation || !slot.resource)
            return ERROR_INVALID_HANDLE;
        resource = std::move(slot.resource);
    }
    std::lock_guard<std::mutex> operation_lock(resource->operation_mutex);
    if (resource->fd < 0) return ERROR_INVALID_HANDLE;
    const int result = ::close(resource->fd);
    const int32_t error = result == 0 ? 0 : win32_from_last_errno();
    resource->fd = -1;
    return error;
}

int32_t nrq_file_write_handle(void* opaque, const char* text) {
    if (!opaque) return ERROR_INVALID_HANDLE;
    std::shared_ptr<FileResource> resource = find_file_resource(opaque);
    if (!resource) return ERROR_INVALID_HANDLE;
    std::lock_guard<std::mutex> operation_lock(resource->operation_mutex);
    if (resource->fd < 0) return ERROR_INVALID_HANDLE;
    if (!text) text = kEmptyString;
    int32_t error = 0;
    if (!write_all_fd(resource->fd, text, std::strlen(text), error)) {
        return error;
    }
    return 0;
}

int64_t nrq_file_read_handle(void* opaque, void* destination, size_t capacity) {
    if (!opaque || (!destination && capacity != 0))
        return -ERROR_INVALID_PARAMETER;
    if (capacity == 0) return 0;
    std::shared_ptr<FileResource> resource = find_file_resource(opaque);
    if (!resource) return -ERROR_INVALID_HANDLE;
    std::lock_guard<std::mutex> operation_lock(resource->operation_mutex);
    if (resource->fd < 0) return -ERROR_INVALID_HANDLE;
    const size_t request = std::min<size_t>(capacity, 0x7fffffffu);
    for (;;) {
        const ssize_t got = ::read(resource->fd, destination, request);
        if (got >= 0) return static_cast<int64_t>(got);
        if (errno == EINTR) continue;
        return -static_cast<int64_t>(win32_from_last_errno());
    }
}

}  // extern "C"

namespace {
thread_local int32_t nrq_last_file_error = ERROR_SUCCESS;

void remember_file_error(int32_t error) {
    if (error == 0) error = ERROR_GEN_FAILURE;
    nrq_last_file_error = error;
}
}  // namespace

int32_t nrq_file_last_error(void) {
    return nrq_last_file_error;
}

int32_t nrq_file_remove(const char* path) {
    if (!path || path[0] == '\0') {
        remember_file_error(ERROR_INVALID_PARAMETER);
        return ERROR_INVALID_PARAMETER;
    }
    if (::unlink(path) == 0) return 0;
    int error = win32_from_last_errno();
    // A directory is removed with rmdir rather than unlink.
    if (error == ERROR_FILE_NOT_FOUND || error == ERROR_ACCESS_DENIED ||
        error == ERROR_DIRECTORY) {
        if (::rmdir(path) == 0) return 0;
        error = win32_from_last_errno();
    }
    remember_file_error(error);
    return error;
}

int32_t nrq_file_rename(const char* from, const char* to) {
    if (!from || !to || from[0] == '\0' || to[0] == '\0') {
        remember_file_error(ERROR_INVALID_PARAMETER);
        return ERROR_INVALID_PARAMETER;
    }
    if (::rename(from, to) == 0) return 0;
    const int32_t error = win32_from_last_errno();
    remember_file_error(error);
    return error;
}

int32_t nrq_file_mkdir(const char* path) {
    if (!path || path[0] == '\0') {
        remember_file_error(ERROR_INVALID_PARAMETER);
        return ERROR_INVALID_PARAMETER;
    }
    if (::mkdir(path, 0777) == 0) return 0;
    // CreateDirectoryW reports an existing file or directory as
    // ERROR_ALREADY_EXISTS rather than ERROR_FILE_EXISTS.
    const int32_t error =
        errno == EEXIST ? ERROR_ALREADY_EXISTS : win32_from_last_errno();
    remember_file_error(error);
    return error;
}

namespace {

int32_t count_directory_entries(const char* path, int64_t want_index,
                                int64_t* out_count, char** out_name) {
    DIR* directory = ::opendir(path);
    if (directory == nullptr) return win32_from_last_errno();
    int64_t count = 0;
    for (;;) {
        errno = 0;
        struct dirent* entry = ::readdir(directory);
        if (entry == nullptr) {
            const int error = errno;
            ::closedir(directory);
            if (out_count != nullptr) *out_count = count;
            if (error != 0) return win32_from_errno(error);
            return 0;
        }
        if (std::strcmp(entry->d_name, ".") == 0 ||
            std::strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        if (want_index >= 0 && count == want_index && out_name != nullptr) {
            const size_t length = std::strlen(entry->d_name);
            char* name =
                nrq_owned_text_allocate(static_cast<int64_t>(length) + 1);
            if (name) {
                std::memcpy(name, entry->d_name, length);
                name[length] = '\0';
            }
            *out_name = name;
        }
        ++count;
    }
}

}  // namespace

int32_t nrq_file_list_count(const char* path) {
    if (!path || path[0] == '\0') {
        remember_file_error(ERROR_INVALID_PARAMETER);
        return -1;
    }
    int64_t count = 0;
    const int32_t error = count_directory_entries(path, -1, &count, nullptr);
    if (error != 0) {
        remember_file_error(error);
        return -1;
    }
    return static_cast<int32_t>(count);
}

char* nrq_file_list_name(const char* path, int64_t index) {
    if (index < 0 || !path || path[0] == '\0') {
        return nrq_owned_text_allocate(1);
    }
    char* name = nullptr;
    const int32_t error =
        count_directory_entries(path, index, nullptr, &name);
    if (error != 0) {
        remember_file_error(error);
        return nrq_owned_text_allocate(1);
    }
    return name ? name : nrq_owned_text_allocate(1);
}

int64_t nrq_file_size(const char* path) {
    if (!path || path[0] == '\0') {
        remember_file_error(ERROR_INVALID_PARAMETER);
        return -1;
    }
    struct stat info {};
    if (::stat(path, &info) != 0) {
        remember_file_error(win32_from_last_errno());
        return -1;
    }
    return static_cast<int64_t>(info.st_size);
}

int64_t nrq_file_modified_time(const char* path) {
    if (!path || path[0] == '\0') {
        remember_file_error(ERROR_INVALID_PARAMETER);
        return -1;
    }
    struct stat info {};
    if (::stat(path, &info) != 0) {
        remember_file_error(win32_from_last_errno());
        return -1;
    }
    return nirq::posix::timespec_to_unix_ms(info.st_mtim);
}
