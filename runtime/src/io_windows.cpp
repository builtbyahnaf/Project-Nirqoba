// runtime/src/io_windows.cpp
// Windows x64 implementation of nrq_print_*, nrq_runtime_init and nrq_runtime_shutdown.

#ifndef _WIN32
#  error "io_windows.cpp is the Windows-only runtime I/O implementation."
#endif

#include "nirqoba/runtime/io.h"
#include "nirqoba/runtime/fatal.h"
#include "nirqoba/runtime/file.h"

#include "audit_internal.h"
#include "runtime_buffers.h"
#include "runtime_shutdown.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

// One lock per standard stream shared by the raw writer and every print
// helper, so bytes from different calls never interleave and a print's payload
// and trailing newline are published as one unit. The handle is resolved on
// every call rather than cached: SetStdHandle (redirection, tests, host
// embedding) can replace it while the runtime is running.
static std::mutex& stdout_stream_mutex() {
    static std::mutex mutex;
    return mutex;
}

static std::mutex& stderr_stream_mutex() {
    static std::mutex mutex;
    return mutex;
}

static int32_t write_all(HANDLE handle, const char* data, DWORD size) {
    DWORD written = 0;
    while (written < size) {
        DWORD chunk = 0;
        if (!WriteFile(handle, data + written, size - written, &chunk, nullptr)) {
            return static_cast<int32_t>(GetLastError());
        }
        // A successful write with zero progress cannot make progress on retry;
        // report a write fault instead of looping forever.
        if (chunk == 0) return ERROR_WRITE_FAULT;
        written += chunk;
    }
    return 0;
}

// Writes every byte of a buffer whose length may exceed a DWORD (or whose
// producer passes a size_t straight from a language string).
static int32_t write_all_chunked(HANDLE handle, const char* data, size_t size) {
    size_t total = 0;
    while (total < size) {
        const size_t remaining = size - total;
        const DWORD chunk = static_cast<DWORD>(remaining > 0x7fffffffu
                                                   ? 0x7fffffffu
                                                   : remaining);
        const int32_t status = write_all(handle, data + total, chunk);
        if (status != 0) return status;
        total += static_cast<size_t>(chunk);
    }
    return 0;
}

// Complete-write helper for the standard-stream API. `WriteFile` may write less
// than requested (especially for pipes and very large buffers), so keep writing
// until every byte has reached the handle. Each stream has its own mutex so a
// call's bytes are contiguous; stdout and stderr do not block each other.
static int32_t write_standard_stream(DWORD which, std::mutex& stream_mutex,
                                     const char* data, int64_t len) {
    if (len < 0) return ERROR_INVALID_PARAMETER;
    if (len == 0) return 0;
    if (data == nullptr) return ERROR_INVALID_PARAMETER;
    std::lock_guard<std::mutex> guard(stream_mutex);
    HANDLE handle = GetStdHandle(which);
    if (handle == nullptr || handle == INVALID_HANDLE_VALUE) {
        return ERROR_INVALID_HANDLE;
    }
    return write_all_chunked(handle, data, static_cast<size_t>(len));
}

// Writes up to two pieces to stdout under one lock. A missing stdout handle is
// a no-op for the print helpers (GUI hosts without a console), while real
// write failures propagate as Win32 error codes.
static int32_t write_stdout_parts(const char* first, size_t first_len,
                                  const char* second, size_t second_len) {
    std::lock_guard<std::mutex> guard(stdout_stream_mutex());
    HANDLE handle = GetStdHandle(STD_OUTPUT_HANDLE);
    if (handle == nullptr || handle == INVALID_HANDLE_VALUE) return 0;
    if (first != nullptr && first_len > 0) {
        const int32_t status = write_all_chunked(handle, first, first_len);
        if (status != 0) return status;
    }
    if (second != nullptr && second_len > 0) {
        return write_all_chunked(handle, second, second_len);
    }
    return 0;
}

static int32_t write_stdout_bytes(const char* data, size_t len) {
    return write_stdout_parts(data, len, nullptr, 0);
}

static int32_t write_stdout_line(const char* data, size_t len) {
    return write_stdout_parts(data, len, "\n", 1);
}

extern "C" {

int32_t nrq_io_write_stdout(const char* data, int64_t len) {
    return write_standard_stream(STD_OUTPUT_HANDLE, stdout_stream_mutex(), data,
                                 len);
}

int32_t nrq_io_write_stderr(const char* data, int64_t len) {
    return write_standard_stream(STD_ERROR_HANDLE, stderr_stream_mutex(), data,
                                 len);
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

    while (dcount > 0) {
        buf[len++] = digits[--dcount];
    }
    buf[len++] = '\n';

    return write_stdout_bytes(buf, static_cast<size_t>(len));
}

// §8.6: a pointer prints as its address and is never dereferenced. A null pointer
// prints as NULL so absence is distinguishable from a legitimate address.
int32_t nrq_print_pointer(const void* value) {
    if (value == nullptr) return nrq_print_string("NULL", 4);
    return nrq_print_uint(static_cast<uint64_t>(reinterpret_cast<uintptr_t>(value)));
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

    while (dcount > 0) {
        buf[len++] = digits[--dcount];
    }
    buf[len++] = '\n';

    return write_stdout_bytes(buf, static_cast<size_t>(len));
}

int32_t nrq_print_f64(double val) {
    char buf[64];
    int n = snprintf(buf, sizeof(buf) - 2, "%.15g", val);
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
    if (val != 0) {
        return write_stdout_line("true", 4);
    } else {
        return write_stdout_line("false", 5);
    }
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
    // Runtime lifecycle evidence is best effort: an unconfigured sink is
    // counted in status, and required-mode failures are surfaced when a
    // protected operation runs rather than aborting process startup.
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
    // then best-effort zeroize its key rings. This is a no-op when auditing was
    // never configured.
    nirq::audit::shutdown();

    // Output uses unbuffered WriteFile calls, so there is nothing to flush.
    // FlushFileBuffers on an anonymous pipe blocks until the reader drains it,
    // which deadlocked any parent that waited for this process before reading
    // its stdout. Shutdown now retires runtime-owned buffers only.
    // Program code normally closes native resources explicitly. A live handle
    // still owned at return is nevertheless released here, so process exit is
    // not the owner of last resort. Registries are cleared before their handles
    // are closed, making a stale token invalid rather than race-prone.
    //
    // Cancel, future and sync resources are retired before thread join. A
    // joinable thread parked in one of those waits has to be woken before the
    // shutdown thread waits for it, otherwise join would block forever. Waking
    // a destroyed waiter is a fatal error by contract, so the embedded runtime
    // rejects a live waiter at shutdown deterministically instead of hanging.
    // Timers and events are retired before cancel tokens: timer waits poll a
    // cancellation token and event waits borrow the token's native signal, so
    // waking and draining those waiters first leaves every token idle for the
    // cancel registry to retire.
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

    // `file.read_text` strings are process-lifetime values. They are not
    // released here: the language can copy, return, aggregate and share the
    // pointer without a release point, so freeing the arena at entry return
    // would make a still-reachable alias dangle. The OS reclaims the arena at
    // process termination, after deferred cleanup and static destructors.
    // `release_process_strings()` remains an internal test/forced-teardown hook
    // and must only be used when no string can still be observed.
}

// Termination path for system.exit. It must not wait for an operation lock held
// by another thread: ExitProcess is already stopping the process, and a blocked
// read/recv may never release its lock. Registries that can be acquired are
// retired; the rest are reclaimed by the OS.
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

// Console input: reads one line from stdin using Win32 ReadFile.
// Strips trailing '\r' and '\n'. Writes byte count to *out_bytes_read.
// Returns 0 on success or Win32 error code on failure.
int32_t nrq_read_line(char* out_buf, size_t max_bytes, size_t* out_bytes_read) {
    if (!out_buf || max_bytes == 0) return ERROR_INVALID_PARAMETER;
    HANDLE h = GetStdHandle(STD_INPUT_HANDLE);
    if (h == INVALID_HANDLE_VALUE || h == nullptr) {
        if (out_bytes_read) *out_bytes_read = 0;
        out_buf[0] = '\0';
        return ERROR_INVALID_HANDLE;
    }

    // Read byte by byte until '\n', EOF, buffer exhaustion, or a read error.
    // EOF (`bytes_read == 0` on success) is a successful short read; a failed
    // ReadFile propagates its Win32 error code instead of looking like EOF.
    size_t total = 0;
    int32_t status = 0;
    while (total < max_bytes - 1) {
        char c;
        DWORD bytes_read = 0;
        BOOL ok = ReadFile(h, &c, 1, &bytes_read, nullptr);
        if (!ok) {
            const DWORD error = GetLastError();
            // A closed pipe writer and an explicit end-of-file condition are
            // normal EOF for line input, not read failures.
            if (error == ERROR_BROKEN_PIPE || error == ERROR_HANDLE_EOF) break;
            status = static_cast<int32_t>(error);
            if (status == 0) status = ERROR_READ_FAULT;
            break;
        }
        if (bytes_read == 0) break;  // EOF
        if (c == '\n') break;        // end of line
        if (c == '\r') continue;     // strip carriage return
        out_buf[total++] = c;
    }
    out_buf[total] = '\0';
    if (out_bytes_read) *out_bytes_read = total;
    return status;
}

// Reads one line, however long, by pulling fixed-size chunks until the reader
// reports a short chunk (newline or end of input). Only the finished text is
// handed to the language, so an abandoned read leaves nothing counted behind.
char* nrq_input_line(const char* prompt) {
    if (prompt != nullptr) {
        size_t prompt_bytes = 0;
        while (prompt[prompt_bytes] != '\0') ++prompt_bytes;
        if (prompt_bytes > 0) write_stdout_bytes(prompt, prompt_bytes);
    }

    size_t capacity = 256;
    char* buffer = static_cast<char*>(std::malloc(capacity));
    // An empty line is still a live owned string, so the failure and empty
    // paths allocate one byte rather than returning null.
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

    // The owned text carries its own NUL terminator: allocate one byte more
    // than the content so `length + 1` consumers always see it.
    char* owned = nrq_owned_text_allocate(static_cast<int64_t>(length) + 1);
    if (owned) {
        std::memcpy(owned, buffer, length);
        owned[length] = '\0';
    }
    std::free(buffer);
    return owned;
}

}  // extern "C"
