// runtime/src/io_linux.cpp
// Linux/POSIX implementation of nrq_print_*, nrq_runtime_init and
// nrq_runtime_shutdown.
//
// The Windows runtime writes through WriteFile to keep stdout independent of
// the C stdio layer. Linux does the same with write() on descriptors 1 and 2.

#include "nirqoba/runtime/io.h"
#include "nirqoba/runtime/fatal.h"
#include "nirqoba/runtime/file.h"

#include "audit_internal.h"
#include "runtime_buffers.h"
#include "runtime_shutdown.h"
#include "win32_errors_linux.h"
#include "posix_errno_win32.h"

#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <mutex>
#include <unistd.h>

namespace {

bool descriptor_valid(int fd) {
    return ::fcntl(fd, F_GETFD) != -1;
}

// Writes every byte of `data`, returning 0 or a Win32 error code.
// Blocks SIGPIPE for this thread during write() so a broken pipe yields EPIPE
// instead of terminating the process, without altering the process-wide signal
// disposition (which child processes would inherit).
int32_t write_all(int fd, const char* data, size_t size) {
    sigset_t blocked;
    sigemptyset(&blocked);
    sigaddset(&blocked, SIGPIPE);
    sigset_t pending_before;
    sigemptyset(&pending_before);
    const bool has_pending_before =
        (::sigpending(&pending_before) == 0 &&
         sigismember(&pending_before, SIGPIPE) == 1);
    sigset_t previous;
    const bool masked =
        (::pthread_sigmask(SIG_BLOCK, &blocked, &previous) == 0);

    int32_t status = 0;
    bool saw_epipe = false;
    size_t written = 0;
    while (written < size) {
        const ssize_t chunk = ::write(fd, data + written, size - written);
        if (chunk > 0) {
            written += static_cast<size_t>(chunk);
            continue;
        }
        if (chunk < 0 && errno == EINTR) continue;
        if (chunk == 0) {
            status = ERROR_WRITE_FAULT;
            break;
        }
        const int err = errno;
        if (err == EPIPE) saw_epipe = true;
        status = nirq::posix::win32_from_errno(err);
        break;
    }

    if (masked) {
        if (saw_epipe && !has_pending_before) {
            // Consume the SIGPIPE raised by our failed write before unblocking.
            struct timespec zero = {0, 0};
            while (::sigtimedwait(&blocked, nullptr, &zero) < 0 &&
                   errno == EINTR) {
            }
        }
        ::pthread_sigmask(SIG_SETMASK, &previous, nullptr);
    }
    return status;
}

// One lock per standard stream shared by the raw writer and every print
// helper, so bytes from different calls never interleave and a print's payload
// and trailing newline are published as one unit. Descriptors are validated on
// every call under the lock.
std::mutex& stdout_stream_mutex() {
    static std::mutex mutex;
    return mutex;
}

std::mutex& stderr_stream_mutex() {
    static std::mutex mutex;
    return mutex;
}

// Writes a buffer in chunks that fit POSIX's ssize_t limit, looping until every
// byte has reached the descriptor.
int32_t write_all_chunked(int fd, const char* data, size_t size) {
    size_t total = 0;
    while (total < size) {
        const size_t remaining = size - total;
        const size_t chunk = remaining > 0x7fffffffu ? 0x7fffffffu : remaining;
        const int32_t status = write_all(fd, data + total, chunk);
        if (status != 0) return status;
        total += chunk;
    }
    return 0;
}

// Complete-write helper for the standard-stream API. Keeps writing until every
// byte has reached the descriptor. Each stream has its own mutex so one call's
// bytes are contiguous; stdout and stderr do not block each other.
int32_t write_standard_stream(int fd, std::mutex& stream_mutex,
                              const char* data, int64_t len) {
    if (len < 0) return ERROR_INVALID_PARAMETER;
    if (len == 0) return 0;
    if (data == nullptr) return ERROR_INVALID_PARAMETER;
    std::lock_guard<std::mutex> guard(stream_mutex);
    if (fd < 0 || !descriptor_valid(fd)) return ERROR_INVALID_HANDLE;
    return write_all_chunked(fd, data, static_cast<size_t>(len));
}

// Writes up to two pieces to stdout under one lock. A closed stdout descriptor
// is a no-op for the print helpers, while real write failures propagate.
int32_t write_stdout_parts(const char* first, size_t first_len,
                           const char* second, size_t second_len) {
    std::lock_guard<std::mutex> guard(stdout_stream_mutex());
    if (!descriptor_valid(1)) return 0;
    if (first != nullptr && first_len > 0) {
        const int32_t status = write_all_chunked(1, first, first_len);
        if (status != 0) return status;
    }
    if (second != nullptr && second_len > 0) {
        return write_all_chunked(1, second, second_len);
    }
    return 0;
}

int32_t write_stdout_bytes(const char* data, size_t len) {
    return write_stdout_parts(data, len, nullptr, 0);
}

int32_t write_stdout_line(const char* data, size_t len) {
    return write_stdout_parts(data, len, "\n", 1);
}

}  // namespace

extern "C" {

int32_t nrq_io_write_stdout(const char* data, int64_t len) {
    return write_standard_stream(1, stdout_stream_mutex(), data, len);
}

int32_t nrq_io_write_stderr(const char* data, int64_t len) {
    return write_standard_stream(2, stderr_stream_mutex(), data, len);
}

int32_t nrq_print_string(const char* utf8, size_t byte_len) {
    if (utf8 == nullptr && byte_len > 0) return ERROR_INVALID_PARAMETER;
    return write_stdout_line(utf8, byte_len);
}

int32_t nrq_print_cstr(const char* utf8) {
    if (utf8 == nullptr) return nrq_print_string("", 0);
    size_t len = 0;
    while (utf8[len] != '\0') ++len;
    return nrq_print_string(utf8, len);
}

int32_t nrq_print_int(int64_t val) {
    char buf[32];
    int len = 0;
    uint64_t uval;
    if (val < 0) {
        buf[len++] = '-';
        uval = static_cast<uint64_t>(-(val + 1)) + 1;
    } else {
        uval = static_cast<uint64_t>(val);
    }
    char digits[24];
    int dcount = 0;
    do {
        digits[dcount++] = static_cast<char>('0' + (uval % 10));
        uval /= 10;
    } while (uval > 0);
    while (dcount > 0) buf[len++] = digits[--dcount];
    buf[len++] = '\n';
    return write_stdout_bytes(buf, static_cast<size_t>(len));
}

// A pointer prints as its address and is never dereferenced. A null pointer
// prints as NULL so absence is distinguishable from a legitimate address.
int32_t nrq_print_pointer(const void* value) {
    if (value == nullptr) return nrq_print_string("NULL", 4);
    return nrq_print_uint(
        static_cast<uint64_t>(reinterpret_cast<uintptr_t>(value)));
}

int32_t nrq_print_uint(uint64_t val) {
    char buf[32];
    int len = 0;
    char digits[24];
    int dcount = 0;
    do {
        digits[dcount++] = static_cast<char>('0' + (val % 10));
        val /= 10;
    } while (val > 0);
    while (dcount > 0) buf[len++] = digits[--dcount];
    buf[len++] = '\n';
    return write_stdout_bytes(buf, static_cast<size_t>(len));
}

int32_t nrq_print_f64(double val) {
    char buf[64];
    int n = std::snprintf(buf, sizeof(buf) - 2, "%.15g", val);
    if (n < 0) n = 0;
    // snprintf(buf, sizeof(buf) - 2, ...) can store at most sizeof(buf) - 3
    // characters plus its terminator; clamp any non-conforming/truncated
    // return before appending the newline.
    const int max_body = static_cast<int>(sizeof(buf)) - 3;
    if (n > max_body) n = max_body;
    buf[n++] = '\n';
    return write_stdout_bytes(buf, static_cast<size_t>(n));
}

int32_t nrq_print_f32(float val) {
    return nrq_print_f64(static_cast<double>(val));
}

int32_t nrq_print_bool(int32_t val) {
    if (val != 0) return write_stdout_line("true", 4);
    return write_stdout_line("false", 5);
}

int32_t nrq_print_char(uint32_t cp) {
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
        return ERROR_INVALID_PARAMETER;
    }
    char buf[8];
    int len = 0;
    if (cp <= 0x7F) {
        buf[len++] = static_cast<char>(cp);
    } else if (cp <= 0x7FF) {
        buf[len++] = static_cast<char>(0xC0 | ((cp >> 6) & 0x1F));
        buf[len++] = static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp <= 0xFFFF) {
        buf[len++] = static_cast<char>(0xE0 | ((cp >> 12) & 0x0F));
        buf[len++] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        buf[len++] = static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp <= 0x10FFFF) {
        buf[len++] = static_cast<char>(0xF0 | ((cp >> 18) & 0x07));
        buf[len++] = static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        buf[len++] = static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        buf[len++] = static_cast<char>(0x80 | (cp & 0x3F));
    }
    return write_stdout_line(buf, static_cast<size_t>(len));
}

void nrq_runtime_init(void) {
    // Runtime lifecycle evidence is best effort; see io_windows.cpp.
    (void)nirq::audit::emit_trusted(
        nirq::audit::Component::Runtime, "runtime.init", "success", "process_start",
        "runtime.init", nullptr, nullptr, nullptr);
}

void nrq_runtime_shutdown(void) {
    // `system.exit` reaches shutdown from an arbitrary language call site, and
    // the normal entry return reaches it too. Only one thread walks the
    // registries at a time. A second caller returns instead of waiting: the
    // first shutdown joins every joinable user thread, so a worker that calls
    // shutdown while it is being joined must not block on this mutex.
    static std::mutex shutdown_mutex;
    std::unique_lock<std::mutex> shutdown_lock(shutdown_mutex, std::try_to_lock);
    if (!shutdown_lock.owns_lock()) return;

    // Flush and close the structured audit sink before native resources retire,
    // then best-effort zeroize its key rings.
    nirq::audit::shutdown();

    // Retire waiting resources before joining threads: a joinable thread
    // parked in a cancel/future/sync wait is woken first, so shutdown reports a
    // destroyed-waiter fatal error instead of blocking in join forever.
    nirq::runtime::release_input_resources(true);
    nirq::runtime::release_timer_resources(true);
    nirq::runtime::release_event_resources(true);
    nirq::runtime::release_cancel_resources(true);
    nirq::runtime::release_future_resources(true);
    nirq::runtime::release_mutex_resources(true);
    nirq::runtime::shutdown_scheduler(true);
    nirq::runtime::release_thread_resources(true);
    nirq::runtime::drain_gc_finalizers(true);
    nirq::runtime::release_file_resources(true);
    nirq::runtime::release_mapping_resources(true);
}

// Termination path for system.exit. It must not wait for an operation lock held
// by another thread; the OS reclaims anything still busy.
extern "C" void nrq_runtime_shutdown_for_exit(void) {
    nirq::runtime::shutdown_scheduler(false);
    nirq::runtime::release_thread_resources(false);
    nirq::runtime::release_input_resources(false);
    nirq::runtime::release_timer_resources(false);
    nirq::runtime::release_event_resources(false);
    nirq::runtime::release_cancel_resources(false);
    nirq::runtime::release_future_resources(false);
    nirq::runtime::release_file_resources(false);
    nirq::runtime::release_mapping_resources(false);
    nirq::runtime::release_mutex_resources(false);
}

// Console input: reads one line from stdin descriptor 0, stripping trailing
// '\r' and '\n'. Writes byte count to *out_bytes_read. Returns 0 on success or
// a Win32 error code on failure.
int32_t nrq_read_line(char* out_buf, size_t max_bytes, size_t* out_bytes_read) {
    if (!out_buf || max_bytes == 0) return ERROR_INVALID_PARAMETER;
    if (!descriptor_valid(0)) {
        if (out_bytes_read) *out_bytes_read = 0;
        out_buf[0] = '\0';
        return ERROR_INVALID_HANDLE;
    }
    size_t total = 0;
    int32_t status = 0;
    while (total < max_bytes - 1) {
        char c = 0;
        ssize_t got = 0;
        do {
            got = ::read(0, &c, 1);
        } while (got < 0 && errno == EINTR);
        if (got == 0) break;  // EOF is a successful short read
        if (got < 0) {
            status = nirq::posix::win32_from_errno(errno);
            break;
        }
        if (c == '\n') break;
        if (c == '\r') continue;
        out_buf[total++] = c;
    }
    out_buf[total] = '\0';
    if (out_bytes_read) *out_bytes_read = total;
    return status;
}

char* nrq_input_line(const char* prompt) {
    if (prompt != nullptr) {
        size_t prompt_bytes = 0;
        while (prompt[prompt_bytes] != '\0') ++prompt_bytes;
        if (prompt_bytes > 0) write_stdout_bytes(prompt, prompt_bytes);
    }

    size_t capacity = 256;
    char* buffer = static_cast<char*>(std::malloc(capacity));
    if (!buffer) return nrq_owned_text_allocate(1);
    buffer[0] = '\0';
    size_t length = 0;

    for (;;) {
        char chunk[1024];
        size_t got = 0;
        const int32_t status = nrq_read_line(chunk, sizeof(chunk), &got);
        if (length + got + 1 > capacity) {
            size_t wanted = capacity;
            while (wanted < length + got + 1) wanted *= 2;
            char* grown = static_cast<char*>(std::realloc(buffer, wanted));
            if (!grown) {
                std::free(buffer);
                return nrq_owned_text_allocate(1);
            }
            buffer = grown;
            capacity = wanted;
        }
        std::memcpy(buffer + length, chunk, got);
        length += got;
        buffer[length] = '\0';
        if (status != 0 || got + 1 < sizeof(chunk)) break;
    }

    char* owned = nrq_owned_text_allocate(static_cast<int64_t>(length) + 1);
    if (owned) {
        std::memcpy(owned, buffer, length);
        owned[length] = '\0';
    }
    std::free(buffer);
    return owned;
}

}  // extern "C"
