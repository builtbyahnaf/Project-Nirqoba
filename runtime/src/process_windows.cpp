// runtime/src/process_windows.cpp
// Windows process execution runtime behind `lib/std/process.nrqoba`.
//
// Processes launch through CreateProcessW with an explicitly quoted argv-style
// command line, so no shell interprets arguments. Only the child-side handles
// needed for stdio are inherited (PROC_THREAD_ATTRIBUTE_HANDLE_LIST), pipes are
// drained by dedicated reader threads to prevent full-pipe deadlocks, and each
// handle and thread is released by wait/close/free or by Process Drop.

#include "nirqoba/runtime/process.h"

#ifndef _WIN32
#  error "process_windows.cpp is the Windows-only runtime process implementation."
#endif

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#include "isolation_internal.h"
#include "platform_security_internal.h"
#include "win32_utf.h"

namespace {

using nirq::win32::duplicate_utf8;
using nirq::win32::utf8_path_to_wide;
using nirq::win32::utf8_to_wide;
using nirq::win32::wide_to_utf8;
using nirq::win32::win32_error_text;

constexpr size_t kMaxCapturedStreamBytes = 16u * 1024u * 1024u;
constexpr uint64_t kMaxSpoolBacklogBytes = 16u * 1024u * 1024u;

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
// Test-only fault injection for mode-3 spool failures: bit 1 fails spool
// creation at spawn, bit 2 fails spool writes on the reader thread.
std::atomic<int32_t> debug_fail_spool{0};
#endif

int32_t status_from(DWORD error) {
    const DWORD normalized = error != ERROR_SUCCESS ? error : ERROR_GEN_FAILURE;
    return static_cast<int32_t>(normalized);
}

bool env_name_less(const std::wstring& a, const std::wstring& b) {
    const size_t limit = a.size() < b.size() ? a.size() : b.size();
    for (size_t i = 0; i < limit; ++i) {
        wchar_t ca = a[i];
        wchar_t cb = b[i];
        if (ca >= L'A' && ca <= L'Z') ca = static_cast<wchar_t>(ca + 32);
        if (cb >= L'A' && cb <= L'Z') cb = static_cast<wchar_t>(cb + 32);
        if (ca != cb) return ca < cb;
    }
    return a.size() < b.size();
}

struct EnvOp {
    std::wstring name;
    std::wstring value;
    bool remove = false;
};

struct Command {
    std::wstring program;
    std::vector<std::wstring> args;
    bool has_working_dir = false;
    std::wstring working_dir;
    bool inherit_env = true;
    std::vector<EnvOp> env_ops;
    int32_t stdio[3] = {0, 0, 0};
    std::wstring output_file[3];
};

struct SpoolFile {
    HANDLE handle = INVALID_HANDLE_VALUE;
};

struct Process {
    HANDLE process_handle = nullptr;
    // Every child is assigned to its own Job Object with
    // JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE so descendants stay contained and can
    // be terminated together. The handle stays open until the process is
    // reaped, then closing it kills whatever descendants remain.
    HANDLE job_handle = nullptr;
    HANDLE stdin_handle = nullptr;
    HANDLE stdin_stop_event = nullptr;
    HANDLE stdin_io_event = nullptr;
    HANDLE stdout_handle = nullptr;
    HANDLE stderr_handle = nullptr;
    std::thread stdout_thread;
    std::thread stderr_thread;
    bool stdout_thread_started = false;
    bool stderr_thread_started = false;
    std::mutex state_mutex;
    std::mutex stdin_mutex;
    std::mutex output_mutex;
    std::string stdout_buffer;
    std::string stderr_buffer;
    bool stdout_streaming = false;
    bool stderr_streaming = false;
    std::atomic<bool> stdout_truncated{false};
    std::atomic<bool> stderr_truncated{false};
    std::mutex stream_mutex;
    std::condition_variable stream_cv;
    SpoolFile stdout_spool;
    SpoolFile stderr_spool;
    uint64_t stdout_produced = 0;
    uint64_t stdout_consumed = 0;
    uint64_t stderr_produced = 0;
    uint64_t stderr_consumed = 0;
    bool stdout_eof = false;
    bool stderr_eof = false;
    int32_t stdout_stream_error = 0;
    int32_t stderr_stream_error = 0;
    bool exited = false;
    int64_t exit_code = 0;
    bool abnormal = false;

    // S7 isolation state. Defaults preserve the historical non-isolated path.
    bool isolated = false;
    uint64_t output_limit_bytes = kMaxCapturedStreamBytes;
    uint64_t wall_timeout_ms = 0;
    uint64_t max_memory_bytes = 0;
    uint64_t max_cpu_time_ms = 0;
    uint32_t max_processes = 0;
    int32_t env_mode = NRQ_ISO_ENV_CLEAR;
    int32_t network_mode = NRQ_ISO_NETWORK_ALLOW;
    bool has_fs_roots = false;
    uint64_t root_process_id = 0;
    std::atomic<bool> wall_timed_out{false};
    std::atomic<int32_t> termination_reason{NRQ_ISO_REASON_NONE};
    HANDLE watchdog_stop_event = nullptr;
    std::thread watchdog_thread;
    bool watchdog_thread_started = false;
    std::string audit_resource;

    // S10 platform-security state. Defaults keep ordinary launches unchanged.
    bool platform_managed = false;
    bool platform_restricted = false;
    uint32_t platform_features = 0;
};

// Live Process handles are owned through shared_ptr entries in this registry.
// S10 entry points resolve a caller-supplied handle through the registry before
// touching it, so stale or arbitrary pointers are rejected instead of
// dereferenced while a concurrent free can still release the object safely.
std::mutex& process_registry_mutex() {
    static std::mutex* mutex = new std::mutex();
    return *mutex;
}

std::unordered_map<void*, std::shared_ptr<Process>>& process_registry() {
    static auto* map =
        new std::unordered_map<void*, std::shared_ptr<Process>>();
    return *map;
}

void register_process(const std::shared_ptr<Process>& owner) {
    std::lock_guard<std::mutex> lock(process_registry_mutex());
    process_registry()[owner.get()] = owner;
}

std::shared_ptr<Process> lookup_process(void* handle) {
    if (handle == nullptr) return nullptr;
    std::lock_guard<std::mutex> lock(process_registry_mutex());
    auto it = process_registry().find(handle);
    return it == process_registry().end() ? nullptr : it->second;
}

bool valid_env_name(const std::wstring& name) {
    if (name.empty()) return false;
    for (wchar_t ch : name) {
        if (ch == L'=') return false;
    }
    return true;
}

std::wstring quote_windows_arg(const std::wstring& arg) {
    if (arg.empty()) return L"\"\"";
    bool needs_quotes = false;
    for (wchar_t ch : arg) {
        if (ch == L' ' || ch == L'\t' || ch == L'"' || ch == L'\n' ||
            ch == L'\v') {
            needs_quotes = true;
            break;
        }
    }
    if (!needs_quotes) return arg;

    std::wstring out;
    out.push_back(L'"');
    size_t backslashes = 0;
    for (wchar_t ch : arg) {
        if (ch == L'\\') {
            ++backslashes;
            continue;
        }
        if (ch == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
            out.push_back(L'"');
            backslashes = 0;
            continue;
        }
        out.append(backslashes, L'\\');
        backslashes = 0;
        out.push_back(ch);
    }
    out.append(backslashes * 2, L'\\');
    out.push_back(L'"');
    return out;
}

bool parse_env_entry(const wchar_t* entry, std::wstring& name,
                     std::wstring& value) {
    if (entry == nullptr || entry[0] == L'\0') return false;
    const wchar_t* separator = nullptr;
    if (entry[0] == L'=') {
        separator = std::wcschr(entry + 1, L'=');
    } else {
        separator = std::wcschr(entry, L'=');
    }
    if (separator == nullptr) return false;
    name.assign(entry, static_cast<size_t>(separator - entry));
    value.assign(separator + 1);
    return true;
}

int32_t build_environment_block(const Command& command,
                                std::vector<wchar_t>& block,
                                bool strip_sensitive = false,
                                uint32_t* out_filtered = nullptr,
                                uint32_t* out_denied = nullptr) {
    std::map<std::wstring, std::wstring, bool (*)(const std::wstring&,
                                                  const std::wstring&)>
        environment(env_name_less);
    uint32_t filtered = 0;
    uint32_t denied = 0;
    const auto sensitive_name = [](const std::wstring& name) {
        const std::string utf8 = wide_to_utf8(name);
        return nirq::platform_security::env_name_is_sensitive(utf8);
    };
    if (command.inherit_env) {
        wchar_t* raw = GetEnvironmentStringsW();
        if (raw == nullptr) return status_from(GetLastError());
        const wchar_t* cursor = raw;
        while (*cursor != L'\0') {
            std::wstring name;
            std::wstring value;
            if (parse_env_entry(cursor, name, value)) {
                if (strip_sensitive && sensitive_name(name)) {
                    ++filtered;
                } else {
                    environment[name] = value;
                }
            }
            cursor += L'\0' + std::wcslen(cursor) + 1;
        }
        FreeEnvironmentStringsW(raw);
    }
    for (const EnvOp& op : command.env_ops) {
        if (strip_sensitive && sensitive_name(op.name)) {
            // Sensitive names may not be re-added through the command once
            // filtering is enabled; any previous inherited value stays absent.
            environment.erase(op.name);
            if (!op.remove) ++denied;
            continue;
        }
        if (op.remove) {
            environment.erase(op.name);
        } else {
            environment[op.name] = op.value;
        }
    }
    if (out_filtered != nullptr) *out_filtered = filtered;
    if (out_denied != nullptr) *out_denied = denied;
    block.clear();
    for (const auto& pair : environment) {
        block.insert(block.end(), pair.first.begin(), pair.first.end());
        block.push_back(L'=');
        block.insert(block.end(), pair.second.begin(), pair.second.end());
        block.push_back(L'\0');
    }
    block.push_back(L'\0');
    if (block.size() == 1) block.push_back(L'\0');
    return 0;
}

struct StreamHandle {
    HANDLE child = nullptr;
    HANDLE parent = nullptr;
    HANDLE spool = nullptr;
    bool child_owned = false;
};

void close_handle(HANDLE& handle) {
    if (handle != nullptr && handle != INVALID_HANDLE_VALUE) {
        CloseHandle(handle);
    }
    handle = nullptr;
}

void cleanup_stream(StreamHandle& stream) {
    if (stream.child_owned) close_handle(stream.child);
    if (stream.parent != nullptr) close_handle(stream.parent);
    if (stream.spool != nullptr) close_handle(stream.spool);
}

bool create_spool_file(HANDLE& out, DWORD& error) {
    out = nullptr;
    error = ERROR_SUCCESS;
#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
    if ((debug_fail_spool.load(std::memory_order_acquire) & 1) != 0) {
        error = ERROR_DISK_FULL;
        return false;
    }
#endif
    wchar_t temp_path[MAX_PATH + 1];
    const DWORD path_length = GetTempPathW(MAX_PATH, temp_path);
    if (path_length == 0 || path_length > MAX_PATH) {
        error = GetLastError();
        if (error == ERROR_SUCCESS) error = ERROR_BUFFER_OVERFLOW;
        return false;
    }
    wchar_t temp_file[MAX_PATH + 1];
    if (GetTempFileNameW(temp_path, L"nrq", 0, temp_file) == 0) {
        error = GetLastError();
        return false;
    }
    HANDLE handle = CreateFileW(
        temp_file, GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE,
        nullptr);
    if (handle == INVALID_HANDLE_VALUE || handle == nullptr) {
        error = GetLastError();
        if (error == ERROR_SUCCESS) error = ERROR_GEN_FAILURE;
        DeleteFileW(temp_file);
        return false;
    }
    out = handle;
    return true;
}

bool append_spool_locked(SpoolFile& spool, uint64_t& produced,
                         const char* data, size_t length, int32_t& error) {
#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
    if ((debug_fail_spool.load(std::memory_order_acquire) & 2) != 0) {
        error = ERROR_DISK_FULL;
        return false;
    }
#endif
    if (spool.handle == nullptr || spool.handle == INVALID_HANDLE_VALUE) {
        error = ERROR_INVALID_HANDLE;
        return false;
    }
    size_t offset = 0;
    while (offset < length) {
        OVERLAPPED overlapped{};
        const uint64_t position = produced;
        overlapped.Offset = static_cast<DWORD>(position & 0xFFFFFFFFu);
        overlapped.OffsetHigh = static_cast<DWORD>(position >> 32);
        DWORD written = 0;
        const size_t remaining = length - offset;
        const DWORD request = static_cast<DWORD>(
            std::min<size_t>(remaining, 0x7fffffffu));
        if (!WriteFile(spool.handle, data + offset, request, &written,
                       &overlapped)) {
            error = status_from(GetLastError());
            return false;
        }
        if (written == 0) {
            error = ERROR_WRITE_FAULT;
            return false;
        }
        produced += static_cast<uint64_t>(written);
        offset += static_cast<size_t>(written);
    }
    return true;
}

void reset_spool_locked(SpoolFile& spool, uint64_t& produced,
                        uint64_t& consumed) {
    produced = 0;
    consumed = 0;
    if (spool.handle == nullptr || spool.handle == INVALID_HANDLE_VALUE) {
        return;
    }
    // Best effort: stale bytes beyond produced are never read, and future
    // writes overwrite from offset 0, so reclamation failure cannot grow the
    // spool without bound.
    LARGE_INTEGER zero{};
    if (SetFilePointerEx(spool.handle, zero, nullptr, FILE_BEGIN)) {
        SetEndOfFile(spool.handle);
    }
}

HANDLE open_nul_device(bool input) {
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    return CreateFileW(L"NUL", input ? GENERIC_READ : GENERIC_WRITE,
                       FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING,
                       FILE_ATTRIBUTE_NORMAL, nullptr);
}

bool make_inheritable_copy(HANDLE source, HANDLE& child, bool& owned) {
    child = nullptr;
    owned = false;
    if (source == nullptr || source == INVALID_HANDLE_VALUE) return false;
    HANDLE duplicated = nullptr;
    if (DuplicateHandle(GetCurrentProcess(), source, GetCurrentProcess(),
                        &duplicated, 0, TRUE, DUPLICATE_SAME_ACCESS)) {
        child = duplicated;
        owned = true;
        return true;
    }
    if (SetHandleInformation(source, HANDLE_FLAG_INHERIT,
                             HANDLE_FLAG_INHERIT)) {
        child = source;
        owned = false;
        return true;
    }
    return false;
}

// Piped stdin uses a named pipe whose parent end is opened with
// FILE_FLAG_OVERLAPPED. That makes a blocked stdin write wait on an event
// instead of an uninterruptible synchronous WriteFile, so close/reap can stop
// it without deadlocking on stdin_mutex and timed writes can cancel cleanly.
// The child end stays a normal synchronous read handle.
bool create_stdin_pipe(StreamHandle& out, DWORD& error) {
    static std::atomic<uint64_t> counter{0};
    error = ERROR_SUCCESS;
    for (int attempt = 0; attempt < 16; ++attempt) {
        wchar_t name[128];
        const uint64_t id = counter.fetch_add(1, std::memory_order_relaxed);
        if (std::swprintf(name, 128, L"\\\\.\\pipe\\nrqba-stdin-%lu-%llu",
                          static_cast<unsigned long>(GetCurrentProcessId()),
                          static_cast<unsigned long long>(id)) < 0) {
            error = ERROR_GEN_FAILURE;
            return false;
        }
        SECURITY_ATTRIBUTES sa{};
        sa.nLength = sizeof(sa);
        sa.bInheritHandle = TRUE;
        HANDLE server = CreateNamedPipeW(
            name, PIPE_ACCESS_INBOUND,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1, 4096, 4096, 0,
            &sa);
        if (server == INVALID_HANDLE_VALUE || server == nullptr) {
            error = GetLastError();
            if (error == ERROR_ACCESS_DENIED || error == ERROR_PIPE_BUSY ||
                error == ERROR_FILE_EXISTS) {
                continue;
            }
            return false;
        }
        HANDLE client = CreateFileW(
            name, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, nullptr);
        if (client == INVALID_HANDLE_VALUE || client == nullptr) {
            error = GetLastError();
            CloseHandle(server);
            if (error == ERROR_PIPE_BUSY) continue;
            return false;
        }
        // The client open already connected to this listening instance;
        // ConnectNamedPipe just moves the server end to the connected state.
        if (!ConnectNamedPipe(server, nullptr)) {
            const DWORD connect_error = GetLastError();
            if (connect_error != ERROR_PIPE_CONNECTED) {
                error = connect_error;
                CloseHandle(client);
                CloseHandle(server);
                return false;
            }
        }
        out.child = server;
        out.parent = client;
        out.child_owned = true;
        return true;
    }
    error = ERROR_PIPE_BUSY;
    return false;
}

DWORD normalize_stdin_error(DWORD error) {
    if (error == ERROR_NO_DATA || error == ERROR_PIPE_NOT_CONNECTED ||
        error == ERROR_BROKEN_PIPE || error == ERROR_OPERATION_ABORTED) {
        return ERROR_BROKEN_PIPE;
    }
    return error;
}

StreamHandle setup_stream(int32_t mode, bool is_stdin, int32_t which,
                          const std::wstring* output_path, DWORD& error) {
    StreamHandle result;
    error = ERROR_SUCCESS;
    if (mode == 3 && is_stdin) {
        error = ERROR_INVALID_PARAMETER;
        return result;
    }
    if (mode == 1 && is_stdin) {
        if (!create_stdin_pipe(result, error)) {
            result = StreamHandle();
        }
        return result;
    }
    if (mode == 1 || mode == 3) {
        HANDLE read_end = nullptr;
        HANDLE write_end = nullptr;
        SECURITY_ATTRIBUTES sa{};
        sa.nLength = sizeof(sa);
        sa.bInheritHandle = TRUE;
        if (!CreatePipe(&read_end, &write_end, &sa, 0)) {
            error = GetLastError();
            return result;
        }
        if (is_stdin) {
            result.child = read_end;
            result.parent = write_end;
        } else {
            result.child = write_end;
            result.parent = read_end;
        }
        result.child_owned = true;
        SetHandleInformation(result.parent, HANDLE_FLAG_INHERIT, 0);
        if (mode == 3) {
            if (!create_spool_file(result.spool, error)) {
                cleanup_stream(result);
                result = StreamHandle();
            }
        }
        return result;
    }
    if (mode == 4) {
        if (is_stdin || output_path == nullptr || output_path->empty()) {
            error = ERROR_INVALID_PARAMETER;
            return result;
        }
        SECURITY_ATTRIBUTES sa{};
        sa.nLength = sizeof(sa);
        sa.bInheritHandle = TRUE;
        HANDLE file = CreateFileW(
            output_path->c_str(), GENERIC_WRITE,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, &sa,
            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE || file == nullptr) {
            error = GetLastError();
            if (error == ERROR_SUCCESS) error = ERROR_GEN_FAILURE;
            return result;
        }
        result.child = file;
        result.child_owned = true;
        return result;
    }
    if (mode == 2) {
        result.child = open_nul_device(is_stdin);
        if (result.child == INVALID_HANDLE_VALUE ||
            result.child == nullptr) {
            error = GetLastError();
            result.child = nullptr;
            return result;
        }
        result.child_owned = true;
        return result;
    }
    const DWORD which_id = is_stdin
                               ? STD_INPUT_HANDLE
                               : (which == 1 ? STD_OUTPUT_HANDLE
                                             : STD_ERROR_HANDLE);
    const HANDLE source = GetStdHandle(which_id);
    if (make_inheritable_copy(source, result.child, result.child_owned)) {
        return result;
    }
    // No usable parent stream: redirect to NUL so the child still has a valid
    // standard handle.
    result.child = open_nul_device(is_stdin);
    if (result.child == INVALID_HANDLE_VALUE || result.child == nullptr) {
        error = GetLastError();
        result.child = nullptr;
        return result;
    }
    result.child_owned = true;
    return result;
}

void reader_loop(HANDLE handle, Process* process, bool is_stderr) {
    if (handle == nullptr) return;
    const bool streaming = is_stderr ? process->stderr_streaming
                                     : process->stdout_streaming;
    char buffer[8192];
    int32_t read_error = 0;
    for (;;) {
        DWORD got = 0;
        const BOOL ok = ReadFile(handle, buffer, sizeof(buffer), &got, nullptr);
        if (!ok) {
            const DWORD error = GetLastError();
            if (streaming && error != ERROR_BROKEN_PIPE &&
                error != ERROR_HANDLE_EOF) {
                read_error = status_from(error);
            }
            break;
        }
        if (got == 0) break;
        if (streaming) {
            std::lock_guard<std::mutex> lock(process->stream_mutex);
            int32_t& stream_error = is_stderr ? process->stderr_stream_error
                                              : process->stdout_stream_error;
            if (stream_error == 0) {
                const uint64_t produced = is_stderr
                                              ? process->stderr_produced
                                              : process->stdout_produced;
                const uint64_t consumed = is_stderr
                                              ? process->stderr_consumed
                                              : process->stdout_consumed;
                const uint64_t backlog =
                    produced >= consumed ? produced - consumed : 0;
                const uint64_t output_limit = process->output_limit_bytes;
                const size_t room =
                    backlog < output_limit
                        ? static_cast<size_t>(output_limit - backlog)
                        : 0;
                const size_t take =
                    std::min(room, static_cast<size_t>(got));
                if (take > 0) {
                    if (is_stderr) {
                        append_spool_locked(process->stderr_spool,
                                            process->stderr_produced, buffer,
                                            take, stream_error);
                    } else {
                        append_spool_locked(process->stdout_spool,
                                            process->stdout_produced, buffer,
                                            take, stream_error);
                    }
                }
                if (take < static_cast<size_t>(got)) {
                    if (is_stderr) {
                        process->stderr_truncated.store(true);
                    } else {
                        process->stdout_truncated.store(true);
                    }
                }
            }
            process->stream_cv.notify_all();
            continue;
        }
        std::lock_guard<std::mutex> lock(process->output_mutex);
        std::string& output =
            is_stderr ? process->stderr_buffer : process->stdout_buffer;
        const size_t room = output.size() < process->output_limit_bytes
                                ? static_cast<size_t>(process->output_limit_bytes -
                                                       output.size())
                                : 0;
        const size_t take = std::min(room, static_cast<size_t>(got));
        if (take > 0) output.append(buffer, take);
        if (take < static_cast<size_t>(got)) {
            if (is_stderr) {
                process->stderr_truncated.store(true);
            } else {
                process->stdout_truncated.store(true);
            }
        }
    }
    if (streaming) {
        std::lock_guard<std::mutex> lock(process->stream_mutex);
        int32_t& stream_error = is_stderr ? process->stderr_stream_error
                                          : process->stdout_stream_error;
        if (stream_error == 0 && read_error != 0) stream_error = read_error;
        if (is_stderr) {
            process->stderr_eof = true;
        } else {
            process->stdout_eof = true;
        }
        process->stream_cv.notify_all();
    }
}

// Joins one reader thread without an unbounded hang. Normally the child's job
// close terminates every descendant holding the pipe so ReadFile returns EOF
// immediately; if an external handle still keeps the pipe open, the pending
// synchronous read is cancelled and the parent end closed before joining.
void join_reader_thread(std::thread& thread, bool& started, HANDLE& pipe_handle) {
    if (!started) return;
    HANDLE native = static_cast<HANDLE>(thread.native_handle());
    if (WaitForSingleObject(native, 2000) == WAIT_TIMEOUT) {
        for (int attempt = 0; attempt < 3; ++attempt) {
            CancelSynchronousIo(native);
            close_handle(pipe_handle);
            if (WaitForSingleObject(native, 2000) != WAIT_TIMEOUT) break;
        }
    }
    thread.join();
    started = false;
}

// Reaps a process that has already been signaled. Keeps process_handle open
// until nrq_process_free so concurrent waiters waiting on the handle are never
// racing a close; sets `exited` once pipes and reader threads are released.
int32_t finish_reap_locked(Process* process) {
    DWORD code = 0;
    int32_t result = 0;
    if (GetExitCodeProcess(process->process_handle, &code)) {
        process->exit_code = static_cast<int64_t>(static_cast<uint32_t>(code));
        process->abnormal = (static_cast<uint32_t>(code) & 0x80000000u) != 0;
    } else {
        result = status_from(GetLastError());
    }
    if (process->watchdog_thread_started) {
        if (process->watchdog_stop_event != nullptr) {
            SetEvent(process->watchdog_stop_event);
        }
        process->watchdog_thread.join();
        process->watchdog_thread_started = false;
    }
    if (process->isolated &&
        process->termination_reason.load(std::memory_order_acquire) ==
            NRQ_ISO_REASON_NONE) {
        int32_t reason = NRQ_ISO_REASON_EXITED;
        if (process->wall_timed_out.load(std::memory_order_acquire)) {
            reason = NRQ_ISO_REASON_WALL_TIMEOUT;
        } else if (process->max_cpu_time_ms > 0 &&
                   (static_cast<uint32_t>(code) == 0xC0000044u)) {
            // Windows terminates a job that exceeds its user-time limit with
            // STATUS_QUOTA_EXCEEDED. Only classify this when a CPU limit was
            // actually configured; a CPU-limit classification is otherwise
            // misleading for unrelated quota failures.
            reason = NRQ_ISO_REASON_CPU_LIMIT;
        }
        process->termination_reason.store(reason, std::memory_order_release);
    }
    // Terminate any still-running descendants and release the job. Closing a
    // job with KILL_ON_JOB_CLOSE also kills anything left in it, which closes
    // inherited write ends so the reader threads observe EOF.
    if (process->job_handle != nullptr) {
        TerminateJobObject(process->job_handle, 1);
        close_handle(process->job_handle);
    }
    // Unblock any pending stdin write before taking stdin_mutex: the writer
    // holds that mutex while waiting on overlapped I/O and releases it as soon
    // as the stop event is signaled.
    if (process->stdin_stop_event != nullptr) {
        SetEvent(process->stdin_stop_event);
    }
    {
        std::lock_guard<std::mutex> stdin_lock(process->stdin_mutex);
        close_handle(process->stdin_handle);
    }
    join_reader_thread(process->stdout_thread, process->stdout_thread_started,
                       process->stdout_handle);
    join_reader_thread(process->stderr_thread, process->stderr_thread_started,
                       process->stderr_handle);
    close_handle(process->stdout_handle);
    close_handle(process->stderr_handle);
    process->exited = true;
    return result;
}

int32_t copy_buffer_to_malloc(const std::string& source, bool null_terminate,
                              void** out_data, int64_t* out_len) {
    if (null_terminate) {
        const size_t bytes = source.size() + 1;
        char* copy = static_cast<char*>(std::malloc(bytes));
        if (copy == nullptr) return ERROR_NOT_ENOUGH_MEMORY;
        if (!source.empty()) std::memcpy(copy, source.data(), source.size());
        copy[source.size()] = '\0';
        *out_data = copy;
        return 0;
    }
    *out_data = nullptr;
    if (out_len != nullptr) *out_len = 0;
    if (source.empty()) return 0;
    void* copy = std::malloc(source.size());
    if (copy == nullptr) return ERROR_NOT_ENOUGH_MEMORY;
    std::memcpy(copy, source.data(), source.size());
    *out_data = copy;
    if (out_len != nullptr) *out_len = static_cast<int64_t>(source.size());
    return 0;
}

int32_t copy_process_output(void* handle, bool is_stderr,
                            void** out_data, int64_t* out_len) {
    if (handle == nullptr || out_data == nullptr || out_len == nullptr) {
        return ERROR_INVALID_PARAMETER;
    }
    auto* process = static_cast<Process*>(handle);
    std::lock_guard<std::mutex> lock(process->output_mutex);
    return copy_buffer_to_malloc(
        is_stderr ? process->stderr_buffer : process->stdout_buffer, false,
        out_data, out_len);
}

int32_t copy_process_output_text(void* handle, bool is_stderr,
                                 void** out_str) {
    if (handle == nullptr || out_str == nullptr) {
        return ERROR_INVALID_PARAMETER;
    }
    auto* process = static_cast<Process*>(handle);
    std::lock_guard<std::mutex> lock(process->output_mutex);
    return copy_buffer_to_malloc(
        is_stderr ? process->stderr_buffer : process->stdout_buffer, true,
        out_str, nullptr);
}

// ---------------------------------------------------------------------------
// S7 isolation helpers
// ---------------------------------------------------------------------------

bool wide_has_dotdot(const std::wstring& path) {
    size_t start = 0;
    while (start <= path.size()) {
        size_t end = path.size();
        for (size_t i = start; i < path.size(); ++i) {
            if (path[i] == L'/' || path[i] == L'\\') {
                end = i;
                break;
            }
        }
        if (end - start == 2 && path[start] == L'.' && path[start + 1] == L'.') {
            return true;
        }
        if (end == path.size()) break;
        start = end + 1;
    }
    return false;
}

bool normalize_wide_absolute(const std::wstring& input, std::wstring& out) {
    out.clear();
    if (input.empty()) return false;
    const DWORD needed = GetFullPathNameW(input.c_str(), 0, nullptr, nullptr);
    if (needed == 0) return false;
    std::vector<wchar_t> buffer(static_cast<size_t>(needed) + 1);
    const DWORD written = GetFullPathNameW(input.c_str(),
                                           static_cast<DWORD>(buffer.size()),
                                           buffer.data(), nullptr);
    if (written == 0 || written >= buffer.size()) return false;
    out.assign(buffer.data(), written);
    while (out.size() > 3 &&
           (out.back() == L'\\' || out.back() == L'/')) {
        out.pop_back();
    }
    return true;
}

bool wide_path_has_reparse(const std::wstring& absolute) {
    if (absolute.size() < 3) return false;
    if (!((absolute[0] >= L'A' && absolute[0] <= L'Z') ||
          (absolute[0] >= L'a' && absolute[0] <= L'z')) ||
        absolute[1] != L':' ||
        (absolute[2] != L'\\' && absolute[2] != L'/')) {
        return false;
    }
    size_t search = 3;
    for (;;) {
        const size_t separator = absolute.find_first_of(L"\\/", search);
        if (separator == std::wstring::npos) break;
        const std::wstring prefix = absolute.substr(0, separator);
        if (prefix.size() > 2) {
            const DWORD attributes = GetFileAttributesW(prefix.c_str());
            if (attributes != INVALID_FILE_ATTRIBUTES) {
                if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
                    return true;
                }
            } else {
                const DWORD error = GetLastError();
                if (error == ERROR_FILE_NOT_FOUND ||
                    error == ERROR_PATH_NOT_FOUND) {
                    return false;
                }
            }
        }
        search = separator + 1;
    }
    const DWORD attributes = GetFileAttributesW(absolute.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES &&
        (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        return true;
    }
    return false;
}

bool path_matches_root(const std::wstring& path, const std::wstring& root) {
    if (root.empty() || path.size() < root.size()) return false;
    if (_wcsnicmp(path.c_str(), root.c_str(), root.size()) != 0) return false;
    if (path.size() == root.size()) return true;
    if (root.back() == L'\\' || root.back() == L'/') return true;
    const wchar_t next = path[root.size()];
    return next == L'\\' || next == L'/';
}

bool path_within_roots(const std::wstring& absolute,
                       const nirq::isolation::Policy& policy,
                       int32_t required_mode) {
    for (const auto& root : policy.roots) {
        if ((root.mode & required_mode) == 0) continue;
        std::wstring wide_root;
        std::wstring normalized_root;
        try {
            wide_root = utf8_path_to_wide(root.path.c_str());
        } catch (...) {
            continue;
        }
        if (!normalize_wide_absolute(wide_root, normalized_root)) continue;
        if (wide_path_has_reparse(normalized_root)) continue;
        if (wide_path_has_reparse(absolute)) continue;
        if (path_matches_root(absolute, normalized_root)) return true;
    }
    return false;
}

bool resolve_program_for_policy(const std::wstring& program,
                                std::wstring& absolute) {
    if (program.find(L'/') != std::wstring::npos ||
        program.find(L'\\') != std::wstring::npos) {
        return normalize_wide_absolute(program, absolute);
    }
    std::vector<wchar_t> buffer(32768);
    const DWORD written = SearchPathW(nullptr, program.c_str(), L".exe",
                                      static_cast<DWORD>(buffer.size()),
                                      buffer.data(), nullptr);
    if (written > 0 && written < buffer.size()) {
        std::wstring found(buffer.data(), written);
        return normalize_wide_absolute(found, absolute);
    }
    return normalize_wide_absolute(program, absolute);
}

bool validate_launch_paths(const Command& command,
                           const nirq::isolation::Policy& policy,
                           std::string& reason) {
    if (policy.roots.empty()) return true;
    if (wide_has_dotdot(command.program) ||
        (command.has_working_dir && wide_has_dotdot(command.working_dir))) {
        reason = "path_traversal";
        return false;
    }
    for (int stream = 1; stream <= 2; ++stream) {
        if (command.stdio[stream] == 4 &&
            wide_has_dotdot(command.output_file[stream])) {
            reason = "path_traversal";
            return false;
        }
    }
    std::wstring program_path;
    if (!resolve_program_for_policy(command.program, program_path) ||
        !path_within_roots(program_path, policy, NRQ_ISO_FS_READ)) {
        reason = "program_outside_roots";
        return false;
    }
    if (command.has_working_dir) {
        std::wstring working_path;
        if (!normalize_wide_absolute(command.working_dir, working_path) ||
            !path_within_roots(working_path, policy, NRQ_ISO_FS_READ)) {
            reason = "working_directory_outside_roots";
            return false;
        }
    }
    for (int stream = 1; stream <= 2; ++stream) {
        if (command.stdio[stream] != 4) continue;
        std::wstring output_path;
        if (!normalize_wide_absolute(command.output_file[stream],
                                     output_path) ||
            !path_within_roots(output_path, policy, NRQ_ISO_FS_WRITE)) {
            reason = "output_path_outside_roots";
            return false;
        }
    }
    return true;
}

void watchdog_loop(HANDLE stop_event, HANDLE job, HANDLE process_handle,
                   Process* process, uint64_t timeout_ms) {
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::milliseconds(timeout_ms);
    for (;;) {
        const auto now = std::chrono::steady_clock::now();
        if (now >= deadline) break;
        const int64_t remaining =
            std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now)
                .count();
        const DWORD wait_ms = static_cast<DWORD>(
            remaining > 0x7fffffff ? 0x7fffffff : (remaining > 0 ? remaining : 1));
        const DWORD result = WaitForSingleObject(stop_event, wait_ms);
        if (result == WAIT_OBJECT_0) return;
        if (result == WAIT_FAILED) return;
    }
    if (WaitForSingleObject(stop_event, 0) == WAIT_OBJECT_0) return;
    if (process_handle != nullptr &&
        WaitForSingleObject(process_handle, 0) == WAIT_OBJECT_0) {
        return;
    }
    process->wall_timed_out.store(true);
    process->termination_reason.store(NRQ_ISO_REASON_WALL_TIMEOUT);
    if (job != nullptr) {
        TerminateJobObject(job, 124);
    } else if (process_handle != nullptr) {
        TerminateProcess(process_handle, 124);
    }
    (void)nirq::isolation::emit_event(
        "runtime.isolation_limit_exceeded", "denied", "wall_timeout",
        "process.isolated", process->audit_resource.c_str(), "isolation", 124);
}

int32_t spawn_command(const Command* input,
                      const nirq::isolation::Policy* policy,
                      const nirq::platform_security::Policy* platform_policy,
                      void** out_process) {
    if (out_process == nullptr) return ERROR_INVALID_PARAMETER;
    *out_process = nullptr;
    if (input == nullptr) return ERROR_INVALID_PARAMETER;
    const bool isolated = policy != nullptr;
    const bool platform = platform_policy != nullptr;
    uint32_t platform_effective = 0;

    struct PlatformLaunchGuard {
        bool active = false;
        bool committed = false;
        int32_t code = 0;
        const char* reason = "launch_failed";
        ~PlatformLaunchGuard() {
            if (active && !committed) {
                (void)nirq::platform_security::emit_event(
                    "runtime.platform_process_launch_failed", "failure",
                    reason, "process.secure", "process-program", "platform",
                    code);
            }
        }
    } platform_guard;
    struct ScopedHandle {
        HANDLE handle = nullptr;
        ~ScopedHandle() {
            if (handle != nullptr && handle != INVALID_HANDLE_VALUE) {
                CloseHandle(handle);
            }
        }
        void reset(HANDLE value) {
            if (handle != nullptr && handle != INVALID_HANDLE_VALUE) {
                CloseHandle(handle);
            }
            handle = value;
        }
        HANDLE release() {
            HANDLE value = handle;
            handle = nullptr;
            return value;
        }
    } image_guard, token_guard;

    if (platform) {
        const int32_t valid =
            nirq::platform_security::validate_policy(*platform_policy);
        if (valid != 0) {
            (void)nirq::platform_security::emit_event(
                valid == -NRQ_PLATFORM_ERR_UNSUPPORTED
                    ? "runtime.platform_policy_required_unavailable"
                    : "runtime.platform_policy_denied",
                "denied",
                valid == -NRQ_PLATFORM_ERR_UNSUPPORTED
                    ? "required_unavailable"
                    : "policy_invalid",
                "process.secure", "process-program", "platform", valid);
            return valid;
        }
        platform_effective =
            nirq::platform_security::effective_for(*platform_policy);
        platform_guard.active = true;
        platform_guard.code = 0;
        const int32_t emit_status =
            nirq::platform_security::emit_event(
                "runtime.platform_process_launch", "transition", "launching",
                "process.secure", "process-program", "platform",
                static_cast<int64_t>(platform_effective));
        if (nirq::platform_security::audit_blocks(emit_status)) {
            platform_guard.code = -NRQ_PLATFORM_ERR_AUDIT;
            platform_guard.reason = "audit_required";
            return -NRQ_PLATFORM_ERR_AUDIT;
        }
    }

    Command local_command;
    const Command* command = input;
    bool local_copy = false;
    std::string audit_resource;
    try {
        if (isolated) {
            local_command = *input;
            local_command.inherit_env =
                policy->env_mode == NRQ_ISO_ENV_INHERIT;
            command = &local_command;
            local_copy = true;
        }
        if (platform &&
            (platform_effective & NRQ_PLATFORM_FEATURE_CLEAR_ENV) != 0) {
            if (!local_copy) {
                local_command = *command;
                command = &local_command;
                local_copy = true;
            }
            local_command.inherit_env = false;
        }
        audit_resource = wide_to_utf8(command->program);
    } catch (...) {
        platform_guard.code = ERROR_NOT_ENOUGH_MEMORY;
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    if (isolated) {
        const int32_t valid = nirq::isolation::validate_policy(*policy);
        if (valid != 0) {
            (void)nirq::isolation::emit_event(
                "runtime.isolation_policy_denied", "denied", "policy_invalid",
                "process.isolated", audit_resource.c_str(), "isolation",
                valid);
            return valid;
        }
        std::string reason;
        if (!validate_launch_paths(*command, *policy, reason)) {
            (void)nirq::isolation::emit_event(
                "runtime.isolation_policy_denied", "denied", reason.c_str(),
                "process.isolated", audit_resource.c_str(), "isolation", 0);
            return -NRQ_ISO_ERR_DENIED;
        }
        const int32_t emit_status = nirq::isolation::emit_event(
            "runtime.isolation_launch", "transition", "launching",
            "process.isolated", audit_resource.c_str(), "isolation", 0);
        if (nirq::isolation::audit_blocks(emit_status)) {
            return -NRQ_ISO_ERR_AUDIT;
        }
    }

    std::wstring command_line;
    std::wstring launch_program = command->program;
    std::vector<wchar_t> environment_block;
    std::vector<wchar_t> mutable_command;
    std::vector<HANDLE> inherit_list;
    std::vector<BYTE> attribute_buffer;
    SIZE_T attribute_size = 0;
    bool attributes_initialized = false;
    bool token_restricted = false;

    try {
        if (platform) {
            std::wstring resolved;
            if (!resolve_program_for_policy(command->program, resolved) ||
                resolved.empty()) {
                platform_guard.reason = "image_resolution_failed";
                return -NRQ_PLATFORM_ERR_POLICY;
            }
            if (wide_path_has_reparse(resolved)) {
                platform_guard.reason = "image_reparse";
                (void)nirq::platform_security::emit_event(
                    "runtime.platform_file_denied", "denied", "reparse",
                    "process.secure", "process-image", "platform",
                    -NRQ_PLATFORM_ERR_REPARSE);
                return -NRQ_PLATFORM_ERR_REPARSE;
            }
            HANDLE image = CreateFileW(
                resolved.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                OPEN_EXISTING,
                FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN,
                nullptr);
            if (image == INVALID_HANDLE_VALUE || image == nullptr) {
                const DWORD error = GetLastError();
                platform_guard.reason = "image_open_failed";
                platform_guard.code = status_from(error);
                (void)nirq::platform_security::emit_event(
                    "runtime.platform_file_denied", "denied",
                    "image_open_failed", "process.secure", "process-image",
                    "platform", platform_guard.code);
                return platform_guard.code;
            }
            BY_HANDLE_FILE_INFORMATION image_info{};
            if (!GetFileInformationByHandle(image, &image_info) ||
                (image_info.dwFileAttributes &
                 FILE_ATTRIBUTE_REPARSE_POINT) != 0 ||
                (image_info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
                CloseHandle(image);
                const bool is_reparse =
                    (image_info.dwFileAttributes &
                     FILE_ATTRIBUTE_REPARSE_POINT) != 0;
                platform_guard.reason =
                    is_reparse ? "image_reparse" : "image_not_regular";
                return is_reparse ? -NRQ_PLATFORM_ERR_REPARSE
                                  : -NRQ_PLATFORM_ERR_POLICY;
            }
            image_guard.reset(image);
            launch_program = resolved;
        }

        command_line = quote_windows_arg(launch_program);
        for (const std::wstring& arg : command->args) {
            command_line.push_back(L' ');
            command_line += quote_windows_arg(arg);
        }
        const bool strip_sensitive =
            platform &&
            (platform_effective & NRQ_PLATFORM_FEATURE_STRIP_SENSITIVE_ENV) != 0;
        uint32_t filtered_env = 0;
        uint32_t denied_env = 0;
        const int32_t env_status = build_environment_block(
            *command, environment_block, strip_sensitive, &filtered_env,
            &denied_env);
        if (env_status != 0) return env_status;
        if (filtered_env > 0) {
            const int32_t emit = nirq::platform_security::emit_event(
                "runtime.platform_environment_filtered", "success", "filtered",
                "process.secure", "environment", "platform",
                static_cast<int64_t>(filtered_env));
            if (nirq::platform_security::audit_blocks(emit)) {
                platform_guard.reason = "audit_required";
                return -NRQ_PLATFORM_ERR_AUDIT;
            }
        }
        if (denied_env > 0) {
            const int32_t emit = nirq::platform_security::emit_event(
                "runtime.platform_environment_denied", "denied",
                "sensitive_name", "process.secure", "environment",
                "platform", static_cast<int64_t>(denied_env));
            if (nirq::platform_security::audit_blocks(emit)) {
                platform_guard.reason = "audit_required";
                return -NRQ_PLATFORM_ERR_AUDIT;
            }
        }

        if (platform &&
            (platform_effective &
             (NRQ_PLATFORM_FEATURE_RESTRICTED_TOKEN |
              NRQ_PLATFORM_FEATURE_LOW_INTEGRITY)) != 0) {
            void* native_token = nullptr;
            uint32_t applied = 0;
            bool restricted = false;
            const int32_t token_status = nirq::platform_security::create_launch_token(
                platform_effective &
                    (NRQ_PLATFORM_FEATURE_RESTRICTED_TOKEN |
                     NRQ_PLATFORM_FEATURE_LOW_INTEGRITY),
                &native_token, &applied, &restricted);
            if (token_status != 0) {
                platform_guard.reason = "token_creation_failed";
                platform_guard.code = token_status;
                (void)nirq::platform_security::emit_event(
                    "runtime.platform_policy_denied", "denied",
                    "token_creation_failed", "process.secure", "token",
                    "platform", token_status);
                return token_status;
            }
            token_restricted = restricted;
            token_guard.reset(static_cast<HANDLE>(native_token));
        }

        inherit_list.reserve(3);
        mutable_command.assign(command_line.begin(), command_line.end());
        mutable_command.push_back(L'\0');

        InitializeProcThreadAttributeList(nullptr, 1, 0, &attribute_size);
        if (attribute_size == 0) return ERROR_GEN_FAILURE;
        attribute_buffer.resize(attribute_size);
    } catch (...) {
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    auto* attributes = reinterpret_cast<PPROC_THREAD_ATTRIBUTE_LIST>(
        attribute_buffer.data());
    if (!InitializeProcThreadAttributeList(attributes, 1, 0,
                                           &attribute_size)) {
        return status_from(GetLastError());
    }
    attributes_initialized = true;

    auto fail_before_spawn = [&](DWORD error, StreamHandle& in,
                                 StreamHandle& out, StreamHandle& err) {
        if (attributes_initialized) DeleteProcThreadAttributeList(attributes);
        cleanup_stream(in);
        cleanup_stream(out);
        cleanup_stream(err);
        const int32_t code = status_from(error);
        if (isolated) {
            (void)nirq::isolation::emit_event(
                "runtime.isolation_launch_failed", "failure", "stdio_setup",
                "process.isolated", audit_resource.c_str(), "isolation", code);
        }
        return code;
    };

    DWORD stream_error = ERROR_SUCCESS;
    StreamHandle stdin_setup, stdout_setup, stderr_setup;
    stdin_setup = setup_stream(command->stdio[0], true, 0, nullptr,
                               stream_error);
    if (stream_error != ERROR_SUCCESS) {
        return fail_before_spawn(stream_error, stdin_setup, stdout_setup,
                                 stderr_setup);
    }
    stdout_setup = setup_stream(command->stdio[1], false, 1,
                                &command->output_file[1], stream_error);
    if (stream_error != ERROR_SUCCESS) {
        return fail_before_spawn(stream_error, stdin_setup, stdout_setup,
                                 stderr_setup);
    }
    stderr_setup = setup_stream(command->stdio[2], false, 2,
                                &command->output_file[2], stream_error);
    if (stream_error != ERROR_SUCCESS) {
        return fail_before_spawn(stream_error, stdin_setup, stdout_setup,
                                 stderr_setup);
    }

    inherit_list.push_back(stdin_setup.child);
    if (stdout_setup.child != stdin_setup.child) {
        inherit_list.push_back(stdout_setup.child);
    }
    if (stderr_setup.child != stdin_setup.child &&
        stderr_setup.child != stdout_setup.child) {
        inherit_list.push_back(stderr_setup.child);
    }

    if (!UpdateProcThreadAttribute(attributes, 0,
                                   PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                   inherit_list.data(),
                                   inherit_list.size() * sizeof(HANDLE),
                                   nullptr, nullptr)) {
        const DWORD error = GetLastError();
        if (attributes_initialized) DeleteProcThreadAttributeList(attributes);
        cleanup_stream(stdin_setup);
        cleanup_stream(stdout_setup);
        cleanup_stream(stderr_setup);
        const int32_t code = status_from(error);
        if (isolated) {
            (void)nirq::isolation::emit_event(
                "runtime.isolation_launch_failed", "failure",
                "handle_list_failed", "process.isolated",
                audit_resource.c_str(), "isolation", code);
        }
        return code;
    }

    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    DWORD job_error = ERROR_SUCCESS;
    if (job == nullptr) {
        job_error = GetLastError();
    } else {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION job_limits{};
        ULONG_PTR limit_flags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (isolated) {
            limit_flags |= JOB_OBJECT_LIMIT_ACTIVE_PROCESS;
            job_limits.BasicLimitInformation.ActiveProcessLimit =
                policy->max_processes;
            if (policy->memory_bytes > 0) {
                limit_flags |= JOB_OBJECT_LIMIT_PROCESS_MEMORY |
                               JOB_OBJECT_LIMIT_JOB_MEMORY;
                job_limits.ProcessMemoryLimit =
                    static_cast<SIZE_T>(policy->memory_bytes);
                job_limits.JobMemoryLimit =
                    static_cast<SIZE_T>(policy->memory_bytes);
            }
            if (policy->cpu_time_ms > 0) {
                const uint64_t max_ticks = 0x7fffffffffffffffull;
                const uint64_t ticks =
                    policy->cpu_time_ms > max_ticks / 10000u
                        ? max_ticks
                        : policy->cpu_time_ms * 10000u;
                limit_flags |= JOB_OBJECT_LIMIT_PROCESS_TIME |
                               JOB_OBJECT_LIMIT_JOB_TIME;
                job_limits.BasicLimitInformation.PerProcessUserTimeLimit.QuadPart =
                    static_cast<LONGLONG>(ticks);
                job_limits.BasicLimitInformation.PerJobUserTimeLimit.QuadPart =
                    static_cast<LONGLONG>(ticks);
            }
        }
        job_limits.BasicLimitInformation.LimitFlags = limit_flags;
        if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation,
                                     &job_limits, sizeof(job_limits))) {
            job_error = GetLastError();
            CloseHandle(job);
            job = nullptr;
        } else if (isolated) {
            JOBOBJECT_BASIC_UI_RESTRICTIONS ui{};
            ui.UIRestrictionsClass =
                JOB_OBJECT_UILIMIT_HANDLES | JOB_OBJECT_UILIMIT_READCLIPBOARD |
                JOB_OBJECT_UILIMIT_WRITECLIPBOARD |
                JOB_OBJECT_UILIMIT_SYSTEMPARAMETERS |
                JOB_OBJECT_UILIMIT_DISPLAYSETTINGS |
                JOB_OBJECT_UILIMIT_DESKTOP | JOB_OBJECT_UILIMIT_EXITWINDOWS;
            if (!SetInformationJobObject(job, JobObjectBasicUIRestrictions, &ui,
                                         sizeof(ui))) {
                job_error = GetLastError();
                CloseHandle(job);
                job = nullptr;
            }
        }
    }
    if (job == nullptr) {
        DeleteProcThreadAttributeList(attributes);
        cleanup_stream(stdin_setup);
        cleanup_stream(stdout_setup);
        cleanup_stream(stderr_setup);
        const int32_t code = status_from(job_error);
        if (isolated) {
            (void)nirq::isolation::emit_event(
                "runtime.isolation_launch_failed", "failure",
                "job_policy_failed", "process.isolated",
                audit_resource.c_str(), "isolation", code);
        }
        return code;
    }

    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(STARTUPINFOEXW);
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = stdin_setup.child;
    startup.StartupInfo.hStdOutput = stdout_setup.child;
    startup.StartupInfo.hStdError = stderr_setup.child;
    startup.lpAttributeList = attributes;

    PROCESS_INFORMATION info{};
    const wchar_t* working_dir =
        command->has_working_dir ? command->working_dir.c_str() : nullptr;
    const DWORD create_flags = CREATE_UNICODE_ENVIRONMENT |
                               EXTENDED_STARTUPINFO_PRESENT |
                               CREATE_SUSPENDED;
    BOOL created = FALSE;
    if (token_guard.handle != nullptr) {
        created = CreateProcessAsUserW(
            token_guard.handle,
            platform ? launch_program.c_str() : nullptr,
            mutable_command.data(), nullptr, nullptr, TRUE, create_flags,
            environment_block.data(), working_dir, &startup.StartupInfo,
            &info);
    } else {
        created = CreateProcessW(
            platform ? launch_program.c_str() : nullptr,
            mutable_command.data(), nullptr, nullptr, TRUE, create_flags,
            environment_block.data(), working_dir, &startup.StartupInfo,
            &info);
    }
    const DWORD create_error = created ? ERROR_SUCCESS : GetLastError();
    DeleteProcThreadAttributeList(attributes);
    attributes_initialized = false;

    if (stdin_setup.child_owned) {
        close_handle(stdin_setup.child);
        stdin_setup.child_owned = false;
    }
    if (stdout_setup.child_owned) {
        close_handle(stdout_setup.child);
        stdout_setup.child_owned = false;
    }
    if (stderr_setup.child_owned) {
        close_handle(stderr_setup.child);
        stderr_setup.child_owned = false;
    }

    if (!created) {
        close_handle(job);
        cleanup_stream(stdin_setup);
        cleanup_stream(stdout_setup);
        cleanup_stream(stderr_setup);
        const int32_t code = status_from(create_error);
        if (isolated) {
            (void)nirq::isolation::emit_event(
                "runtime.isolation_launch_failed", "failure",
                "create_process_failed", "process.isolated",
                audit_resource.c_str(), "isolation", code);
        }
        return code;
    }

    if (!AssignProcessToJobObject(job, info.hProcess)) {
        const DWORD assign_error = GetLastError();
        TerminateProcess(info.hProcess, 1);
        WaitForSingleObject(info.hProcess, INFINITE);
        CloseHandle(info.hProcess);
        CloseHandle(info.hThread);
        close_handle(job);
        cleanup_stream(stdin_setup);
        cleanup_stream(stdout_setup);
        cleanup_stream(stderr_setup);
        const int32_t code = status_from(assign_error);
        if (isolated) {
            (void)nirq::isolation::emit_event(
                "runtime.isolation_launch_failed", "failure",
                "job_assign_failed", "process.isolated",
                audit_resource.c_str(), "isolation", code);
        }
        return code;
    }
    if (ResumeThread(info.hThread) == static_cast<DWORD>(-1)) {
        const DWORD resume_error = GetLastError();
        TerminateJobObject(job, 1);
        WaitForSingleObject(info.hProcess, INFINITE);
        CloseHandle(info.hProcess);
        CloseHandle(info.hThread);
        close_handle(job);
        cleanup_stream(stdin_setup);
        cleanup_stream(stdout_setup);
        cleanup_stream(stderr_setup);
        const int32_t code = status_from(resume_error);
        if (isolated) {
            (void)nirq::isolation::emit_event(
                "runtime.isolation_launch_failed", "failure",
                "resume_failed", "process.isolated", audit_resource.c_str(),
                "isolation", code);
        }
        return code;
    }

    std::shared_ptr<Process> process_owner(
        new (std::nothrow) Process());
    Process* process = process_owner.get();
    if (process == nullptr) {
        TerminateJobObject(job, 1);
        WaitForSingleObject(info.hProcess, INFINITE);
        CloseHandle(info.hProcess);
        CloseHandle(info.hThread);
        close_handle(job);
        cleanup_stream(stdin_setup);
        cleanup_stream(stdout_setup);
        cleanup_stream(stderr_setup);
        if (isolated) {
            (void)nirq::isolation::emit_event(
                "runtime.isolation_launch_failed", "failure",
                "out_of_memory", "process.isolated", audit_resource.c_str(),
                "isolation", ERROR_NOT_ENOUGH_MEMORY);
        }
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    register_process(process_owner);
    process->root_process_id = GetProcessId(info.hProcess);
    CloseHandle(info.hThread);
    process->process_handle = info.hProcess;
    process->job_handle = job;
    process->stdin_handle = stdin_setup.parent;
    process->stdout_handle = stdout_setup.parent;
    process->stderr_handle = stderr_setup.parent;
    stdin_setup.parent = nullptr;
    stdout_setup.parent = nullptr;
    stderr_setup.parent = nullptr;
    process->stdout_streaming = command->stdio[1] == 3;
    process->stderr_streaming = command->stdio[2] == 3;
    process->stdout_spool.handle = stdout_setup.spool;
    process->stderr_spool.handle = stderr_setup.spool;
    stdout_setup.spool = nullptr;
    stderr_setup.spool = nullptr;
    process->isolated = isolated;
    process->platform_managed = platform;
    process->platform_features = platform_effective;
    process->platform_restricted = token_restricted;
    if (isolated) {
        process->output_limit_bytes = policy->max_output_bytes;
        process->wall_timeout_ms = policy->wall_timeout_ms;
        process->max_memory_bytes = policy->memory_bytes;
        process->max_cpu_time_ms = policy->cpu_time_ms;
        process->max_processes = policy->max_processes;
        process->env_mode = policy->env_mode;
        process->network_mode = policy->network_mode;
        process->has_fs_roots = !policy->roots.empty();
        process->audit_resource = audit_resource;
    }

    if (process->stdin_handle != nullptr) {
        process->stdin_stop_event =
            CreateEventW(nullptr, TRUE, FALSE, nullptr);
        process->stdin_io_event =
            CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (process->stdin_stop_event == nullptr ||
            process->stdin_io_event == nullptr) {
            const DWORD event_error = GetLastError();
            nrq_process_close(process);
            nrq_process_free(process);
            if (isolated) {
                (void)nirq::isolation::emit_event(
                    "runtime.isolation_launch_failed", "failure",
                    "stdio_event_failed", "process.isolated",
                    audit_resource.c_str(), "isolation",
                    status_from(event_error));
            }
            return status_from(event_error);
        }
    }

    try {
        if (process->stdout_handle != nullptr) {
            process->stdout_thread = std::thread(
                reader_loop, process->stdout_handle, process, false);
            process->stdout_thread_started = true;
        }
        if (process->stderr_handle != nullptr) {
            process->stderr_thread = std::thread(
                reader_loop, process->stderr_handle, process, true);
            process->stderr_thread_started = true;
        }
    } catch (...) {
        nrq_process_close(process);
        nrq_process_free(process);
        if (isolated) {
            (void)nirq::isolation::emit_event(
                "runtime.isolation_launch_failed", "failure",
                "reader_thread_failed", "process.isolated",
                audit_resource.c_str(), "isolation", ERROR_NOT_ENOUGH_MEMORY);
        }
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    if (isolated && policy->wall_timeout_ms > 0) {
        process->watchdog_stop_event =
            CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (process->watchdog_stop_event == nullptr) {
            const DWORD event_error = GetLastError();
            nrq_process_close(process);
            nrq_process_free(process);
            if (isolated) {
                (void)nirq::isolation::emit_event(
                    "runtime.isolation_launch_failed", "failure",
                    "watchdog_event_failed", "process.isolated",
                    audit_resource.c_str(), "isolation",
                    status_from(event_error));
            }
            return status_from(event_error);
        }
        try {
            process->watchdog_thread = std::thread(
                watchdog_loop, process->watchdog_stop_event,
                process->job_handle, process->process_handle, process,
                policy->wall_timeout_ms);
            process->watchdog_thread_started = true;
        } catch (...) {
            nrq_process_close(process);
            nrq_process_free(process);
            if (isolated) {
                (void)nirq::isolation::emit_event(
                    "runtime.isolation_launch_failed", "failure",
                    "watchdog_thread_failed", "process.isolated",
                    audit_resource.c_str(), "isolation",
                    ERROR_NOT_ENOUGH_MEMORY);
            }
            return ERROR_NOT_ENOUGH_MEMORY;
        }
    }

    if (isolated) {
        const int32_t emit_status = nirq::isolation::emit_event(
            "runtime.isolation_launch", "success", "launched",
            "process.isolated", audit_resource.c_str(), "isolation",
            static_cast<int64_t>(process->root_process_id));
        if (nirq::isolation::audit_blocks(emit_status)) {
            nrq_process_close(process);
            nrq_process_free(process);
            return -NRQ_ISO_ERR_AUDIT;
        }
    }

    if (platform) {
        const int32_t emit_status = nirq::platform_security::emit_event(
            "runtime.platform_process_launch", "success", "launched",
            "process.secure", "process-program", "platform",
            static_cast<int64_t>(platform_effective));
        if (nirq::platform_security::audit_blocks(emit_status)) {
            platform_guard.code = -NRQ_PLATFORM_ERR_AUDIT;
            platform_guard.reason = "audit_required";
            nrq_process_close(process);
            nrq_process_free(process);
            return -NRQ_PLATFORM_ERR_AUDIT;
        }
        platform_guard.committed = true;
    }

    *out_process = process;
    return 0;
}

}  // namespace

extern "C" {

int32_t nrq_process_command_create(const char* program, void** out_command) {
    if (out_command == nullptr) return ERROR_INVALID_PARAMETER;
    *out_command = nullptr;
    if (program == nullptr || program[0] == '\0') {
        return ERROR_INVALID_PARAMETER;
    }
    try {
        std::wstring wide = utf8_to_wide(program);
        if (wide.empty()) return ERROR_INVALID_PARAMETER;
        auto* command = new Command();
        command->program = std::move(wide);
        *out_command = command;
    } catch (...) {
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    return 0;
}

int32_t nrq_process_command_add_arg(void* handle, const char* arg) {
    if (handle == nullptr || arg == nullptr) return ERROR_INVALID_PARAMETER;
    auto* command = static_cast<Command*>(handle);
    try {
        command->args.push_back(utf8_to_wide(arg));
    } catch (...) {
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    return 0;
}

int32_t nrq_process_command_set_working_directory(void* handle,
                                                  const char* directory) {
    if (handle == nullptr) return ERROR_INVALID_PARAMETER;
    auto* command = static_cast<Command*>(handle);
    if (directory == nullptr || directory[0] == '\0') {
        command->has_working_dir = false;
        command->working_dir.clear();
        return 0;
    }
    try {
        std::wstring wide = utf8_path_to_wide(directory);
        if (wide.empty()) return ERROR_INVALID_PARAMETER;
        command->working_dir = std::move(wide);
        command->has_working_dir = true;
    } catch (...) {
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    return 0;
}

void nrq_process_command_set_inherit_environment(void* handle,
                                                 int32_t inherit) {
    if (handle == nullptr) return;
    static_cast<Command*>(handle)->inherit_env = inherit != 0;
}

int32_t nrq_process_command_set_env(void* handle, const char* name,
                                    const char* value) {
    if (handle == nullptr || name == nullptr || value == nullptr) {
        return ERROR_INVALID_PARAMETER;
    }
    auto* command = static_cast<Command*>(handle);
    try {
        std::wstring wide_name = utf8_to_wide(name);
        if (!valid_env_name(wide_name)) return ERROR_INVALID_PARAMETER;
        EnvOp op;
        op.name = std::move(wide_name);
        op.value = utf8_to_wide(value);
        op.remove = false;
        command->env_ops.push_back(std::move(op));
    } catch (...) {
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    return 0;
}

int32_t nrq_process_command_remove_env(void* handle, const char* name) {
    if (handle == nullptr || name == nullptr) {
        return ERROR_INVALID_PARAMETER;
    }
    auto* command = static_cast<Command*>(handle);
    try {
        std::wstring wide_name = utf8_to_wide(name);
        if (!valid_env_name(wide_name)) return ERROR_INVALID_PARAMETER;
        EnvOp op;
        op.name = std::move(wide_name);
        op.remove = true;
        command->env_ops.push_back(std::move(op));
    } catch (...) {
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    return 0;
}

int32_t nrq_process_command_set_stdio(void* handle, int32_t stream,
                                      int32_t mode) {
    if (handle == nullptr) return ERROR_INVALID_PARAMETER;
    if (stream < 0 || stream > 2 || mode < 0 || mode > 3) {
        return ERROR_INVALID_PARAMETER;
    }
    if (mode == 3 && stream == 0) return ERROR_INVALID_PARAMETER;
    auto* command = static_cast<Command*>(handle);
    command->stdio[stream] = mode;
    command->output_file[stream].clear();
    return 0;
}

int32_t nrq_process_command_set_output_file(void* handle, int32_t stream,
                                            const char* path) {
    if (handle == nullptr || path == nullptr || path[0] == '\0') {
        return ERROR_INVALID_PARAMETER;
    }
    if (stream != 1 && stream != 2) return ERROR_INVALID_PARAMETER;
    auto* command = static_cast<Command*>(handle);
    try {
        std::wstring wide = utf8_path_to_wide(path);
        if (wide.empty()) return ERROR_INVALID_PARAMETER;
        command->output_file[stream] = std::move(wide);
        command->stdio[stream] = 4;
    } catch (...) {
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    return 0;
}

void nrq_process_command_free(void* handle) {
    delete static_cast<Command*>(handle);
}

int32_t nrq_process_spawn(void* handle, void** out_process) {
    if (handle == nullptr) return ERROR_INVALID_PARAMETER;
    return spawn_command(static_cast<const Command*>(handle), nullptr, nullptr,
                         out_process);
}

int32_t nrq_process_spawn_isolated(void* handle, void* policy, void** out_process) {
    if (handle == nullptr || policy == nullptr) return -NRQ_ISO_ERR_INVALID;
    return spawn_command(static_cast<const Command*>(handle),
                         static_cast<const nirq::isolation::Policy*>(policy),
                         nullptr, out_process);
}

int32_t nrq_platform_process_spawn(void* command, const void* policy,
                                   void** out_process) {
    if (command == nullptr || policy == nullptr) {
        return -NRQ_PLATFORM_ERR_INVALID;
    }
    return spawn_command(
        static_cast<const Command*>(command), nullptr,
        static_cast<const nirq::platform_security::Policy*>(policy),
        out_process);
}

int32_t nrq_platform_process_spawn_isolated(void* command,
                                            const void* platform_policy,
                                            const void* isolation_policy,
                                            void** out_process) {
    if (command == nullptr || platform_policy == nullptr ||
        isolation_policy == nullptr) {
        return -NRQ_PLATFORM_ERR_INVALID;
    }
    return spawn_command(
        static_cast<const Command*>(command),
        static_cast<const nirq::isolation::Policy*>(isolation_policy),
        static_cast<const nirq::platform_security::Policy*>(platform_policy),
        out_process);
}

int32_t nrq_platform_identity_from_process(
    void* process, NrqPlatformIdentity* out_identity) {
    if (out_identity == nullptr) return -NRQ_PLATFORM_ERR_INVALID;
    std::memset(out_identity, 0, sizeof(*out_identity));
    auto owner = lookup_process(process);
    if (!owner) {
        (void)nirq::platform_security::emit_event(
            "runtime.platform_handle_denied", "denied", "unknown_process",
            "platform.identity", "process-handle", "platform",
            -NRQ_PLATFORM_ERR_DENIED);
        return -NRQ_PLATFORM_ERR_DENIED;
    }
    if (WaitForSingleObject(owner->process_handle, 0) == WAIT_OBJECT_0) {
        (void)nirq::platform_security::emit_event(
            "runtime.platform_identity_rejected", "denied", "exited",
            "platform.identity", "process-identity", "platform",
            -NRQ_PLATFORM_ERR_STALE);
        return -NRQ_PLATFORM_ERR_STALE;
    }
    NrqPlatformIdentity identity{};
    if (!nirq::platform_security::identity_from_native_handle(
            owner->process_handle, owner->root_process_id, &identity)) {
        (void)nirq::platform_security::emit_event(
            "runtime.platform_identity_rejected", "denied", "query_failed",
            "platform.identity", "process-identity", "platform",
            -NRQ_PLATFORM_ERR_STATE);
        return -NRQ_PLATFORM_ERR_STATE;
    }
    *out_identity = identity;
    (void)nirq::platform_security::emit_event(
        "runtime.platform_identity_verified", "success", "captured",
        "platform.identity", "process-identity", "platform", 0);
    return 0;
}

int32_t nrq_platform_process_applied_features(void* process,
                                              uint32_t* out_features) {
    if (out_features == nullptr) return -NRQ_PLATFORM_ERR_INVALID;
    *out_features = 0;
    auto owner = lookup_process(process);
    if (!owner) {
        (void)nirq::platform_security::emit_event(
            "runtime.platform_handle_denied", "denied", "unknown_process",
            "platform.features", "process-handle", "platform",
            -NRQ_PLATFORM_ERR_DENIED);
        return -NRQ_PLATFORM_ERR_DENIED;
    }
    *out_features = owner->platform_features;
    return 0;
}

int32_t nrq_platform_process_is_restricted(void* process) {
    auto owner = lookup_process(process);
    if (!owner) {
        (void)nirq::platform_security::emit_event(
            "runtime.platform_handle_denied", "denied", "unknown_process",
            "platform.restricted", "process-handle", "platform",
            -NRQ_PLATFORM_ERR_DENIED);
        return -NRQ_PLATFORM_ERR_DENIED;
    }
    return owner->platform_restricted ? 1 : 0;
}

int32_t nrq_process_wait_timeout(void* handle, int64_t timeout_ms,
                                 int32_t* out_timed_out) {
    if (out_timed_out != nullptr) *out_timed_out = 0;
    if (handle == nullptr) return ERROR_INVALID_PARAMETER;
    if (timeout_ms < -1) return ERROR_INVALID_PARAMETER;
    auto* process = static_cast<Process*>(handle);
    HANDLE process_handle = nullptr;
    {
        std::lock_guard<std::mutex> lock(process->state_mutex);
        if (process->exited) return 0;
        process_handle = process->process_handle;
        if (process_handle == nullptr) {
            process->exited = true;
            return 0;
        }
    }
    // Wait outside state_mutex so status/terminate/close from another thread
    // are never blocked behind a waiting thread. process_handle stays open
    // until nrq_process_free, so releasing the lock cannot invalidate it.
    const DWORD wait_ms =
        timeout_ms < 0
            ? INFINITE
            : static_cast<DWORD>(std::min<int64_t>(timeout_ms,
                                                   static_cast<int64_t>(0x7fffffffu)));
    const DWORD wait_result = WaitForSingleObject(process_handle, wait_ms);
    if (wait_result == WAIT_TIMEOUT) {
        if (out_timed_out != nullptr) *out_timed_out = 1;
        return 0;
    }
    if (wait_result == WAIT_FAILED) return status_from(GetLastError());
    std::lock_guard<std::mutex> lock(process->state_mutex);
    if (process->exited) return 0;
    return finish_reap_locked(process);
}

int32_t nrq_process_wait(void* handle) {
    return nrq_process_wait_timeout(handle, -1, nullptr);
}

int32_t nrq_process_status(void* handle, int32_t* out_running,
                           int64_t* out_code, int32_t* out_abnormal) {
    if (out_running != nullptr) *out_running = 0;
    if (out_code != nullptr) *out_code = 0;
    if (out_abnormal != nullptr) *out_abnormal = 0;
    if (handle == nullptr) return ERROR_INVALID_PARAMETER;
    auto* process = static_cast<Process*>(handle);
    std::lock_guard<std::mutex> lock(process->state_mutex);
    bool running = false;
    int32_t status = 0;
    if (!process->exited) {
        if (process->process_handle == nullptr) {
            process->exited = true;
        } else {
            const DWORD wait_result =
                WaitForSingleObject(process->process_handle, 0);
            if (wait_result == WAIT_TIMEOUT) {
                running = true;
            } else if (wait_result == WAIT_FAILED) {
                status = status_from(GetLastError());
            } else {
                status = finish_reap_locked(process);
            }
        }
    }
    if (status != 0) return status;
    if (out_running != nullptr) *out_running = running ? 1 : 0;
    if (!running && process->exited) {
        if (out_code != nullptr) *out_code = process->exit_code;
        if (out_abnormal != nullptr) *out_abnormal = process->abnormal ? 1 : 0;
    }
    return 0;
}

int32_t nrq_process_is_running(void* handle) {
    int32_t running = 0;
    if (nrq_process_status(handle, &running, nullptr, nullptr) != 0) return 0;
    return running != 0 ? 1 : 0;
}

int32_t nrq_process_terminate(void* handle, int32_t* out_requested) {
    if (out_requested != nullptr) *out_requested = 0;
    if (handle == nullptr) return ERROR_INVALID_PARAMETER;
    auto* process = static_cast<Process*>(handle);
    std::lock_guard<std::mutex> lock(process->state_mutex);
    if (process->exited || process->process_handle == nullptr) return 0;
    const DWORD wait_result = WaitForSingleObject(process->process_handle, 0);
    if (wait_result == WAIT_OBJECT_0) return 0;
    if (wait_result == WAIT_FAILED) return status_from(GetLastError());
    if (!TerminateProcess(process->process_handle, 1)) {
        const DWORD error = GetLastError();
        if (error == ERROR_ACCESS_DENIED &&
            WaitForSingleObject(process->process_handle, 0) == WAIT_OBJECT_0) {
            return 0;
        }
        return status_from(error);
    }
    if (process->isolated &&
        process->termination_reason.load(std::memory_order_acquire) ==
            NRQ_ISO_REASON_NONE) {
        process->termination_reason.store(NRQ_ISO_REASON_TERMINATED,
                                          std::memory_order_release);
    }
    if (out_requested != nullptr) *out_requested = 1;
    return 0;
}

int32_t nrq_process_terminate_tree(void* handle, int32_t* out_requested) {
    if (out_requested != nullptr) *out_requested = 0;
    if (handle == nullptr) return ERROR_INVALID_PARAMETER;
    auto* process = static_cast<Process*>(handle);
    std::lock_guard<std::mutex> lock(process->state_mutex);
    if (process->exited) return 0;
    if (process->job_handle == nullptr) {
        // Defensive fallback: every spawned process has a job, but if one is
        // absent only the direct child can be terminated.
        if (process->process_handle == nullptr) return 0;
        if (!TerminateProcess(process->process_handle, 1)) {
            const DWORD error = GetLastError();
            if (error == ERROR_ACCESS_DENIED &&
                WaitForSingleObject(process->process_handle, 0) == WAIT_OBJECT_0) {
                return 0;
            }
            return status_from(error);
        }
        if (out_requested != nullptr) *out_requested = 1;
        return 0;
    }
    if (!TerminateJobObject(process->job_handle, 1)) {
        return status_from(GetLastError());
    }
    if (process->isolated &&
        process->termination_reason.load(std::memory_order_acquire) ==
            NRQ_ISO_REASON_NONE) {
        process->termination_reason.store(NRQ_ISO_REASON_TERMINATED,
                                          std::memory_order_release);
    }
    if (out_requested != nullptr) *out_requested = 1;
    return 0;
}

int32_t write_stdin_impl(void* handle, const void* data, int64_t len,
                         int64_t timeout_ms, int64_t* out_written,
                         int32_t* out_timed_out) {
    if (out_written != nullptr) *out_written = 0;
    if (out_timed_out != nullptr) *out_timed_out = 0;
    if (handle == nullptr || len < 0 || (len > 0 && data == nullptr) ||
        timeout_ms < -1) {
        return ERROR_INVALID_PARAMETER;
    }
    auto* process = static_cast<Process*>(handle);
    // stdin_mutex is separate from state_mutex so terminate/status/wait never
    // block behind a writer. While held across a blocked write, the wait below
    // watches stdin_stop_event, which reap/close signal without taking the
    // mutex; the writer then cancels its own I/O and releases the mutex.
    std::lock_guard<std::mutex> lock(process->stdin_mutex);
    if (process->stdin_handle == nullptr) return ERROR_INVALID_HANDLE;
    if (len == 0) return 0;
    const auto* bytes = static_cast<const uint8_t*>(data);
    int64_t total = 0;
    const auto deadline =
        timeout_ms >= 0
            ? std::chrono::steady_clock::now() +
                  std::chrono::milliseconds(timeout_ms)
            : std::chrono::steady_clock::time_point::max();
    HANDLE wait_handles[2] = {process->stdin_io_event,
                              process->stdin_stop_event};
    while (total < len) {
        if (WaitForSingleObject(process->stdin_stop_event, 0) ==
            WAIT_OBJECT_0) {
            if (out_written != nullptr) *out_written = total;
            return ERROR_BROKEN_PIPE;
        }
        ResetEvent(process->stdin_io_event);
        OVERLAPPED overlapped{};
        overlapped.hEvent = process->stdin_io_event;
        const size_t remaining = static_cast<size_t>(len - total);
        const DWORD request =
            static_cast<DWORD>(std::min<size_t>(remaining, 0x7fffffffu));
        DWORD written = 0;
        if (!WriteFile(process->stdin_handle, bytes + total, request, &written,
                       &overlapped)) {
            const DWORD error = GetLastError();
            if (error != ERROR_IO_PENDING) {
                if (out_written != nullptr) *out_written = total;
                return status_from(normalize_stdin_error(error));
            }
            DWORD wait_ms = INFINITE;
            if (timeout_ms >= 0) {
                const auto now = std::chrono::steady_clock::now();
                if (now >= deadline) {
                    wait_ms = 0;
                } else {
                    const int64_t left_ms =
                        std::chrono::duration_cast<std::chrono::milliseconds>(
                            deadline - now)
                            .count();
                    wait_ms = static_cast<DWORD>(
                        std::min<int64_t>(left_ms + 1, 0x7fffffffu));
                }
            }
            const DWORD wait_result =
                WaitForMultipleObjects(2, wait_handles, FALSE, wait_ms);
            if (wait_result == WAIT_TIMEOUT) {
                // Cancel this request and always wait for completion before
                // returning, so the stack buffer is never in flight after the
                // call. Bytes written by the cancelled request may exceed the
                // observed count; out_written is a lower bound.
                CancelIoEx(process->stdin_handle, &overlapped);
                DWORD ignored = 0;
                GetOverlappedResult(process->stdin_handle, &overlapped,
                                    &ignored, TRUE);
                if (out_written != nullptr) *out_written = total;
                if (out_timed_out != nullptr) *out_timed_out = 1;
                return 0;
            }
            if (wait_result != WAIT_OBJECT_0 &&
                wait_result != WAIT_OBJECT_0 + 1) {
                CancelIoEx(process->stdin_handle, &overlapped);
                DWORD ignored = 0;
                GetOverlappedResult(process->stdin_handle, &overlapped,
                                    &ignored, TRUE);
                if (out_written != nullptr) *out_written = total;
                return ERROR_GEN_FAILURE;
            }
            const bool stopped =
                WaitForSingleObject(process->stdin_stop_event, 0) ==
                WAIT_OBJECT_0;
            DWORD completed = 0;
            if (!GetOverlappedResult(process->stdin_handle, &overlapped,
                                     &completed, FALSE)) {
                const DWORD result_error = GetLastError();
                if (result_error == ERROR_IO_INCOMPLETE) {
                    CancelIoEx(process->stdin_handle, &overlapped);
                    GetOverlappedResult(process->stdin_handle, &overlapped,
                                        &completed, TRUE);
                    if (out_written != nullptr) *out_written = total;
                    if (stopped) return ERROR_BROKEN_PIPE;
                    const DWORD cancel_error =
                        normalize_stdin_error(GetLastError());
                    return status_from(cancel_error);
                }
                if (out_written != nullptr) *out_written = total;
                if (stopped) return ERROR_BROKEN_PIPE;
                return status_from(normalize_stdin_error(result_error));
            }
            total += static_cast<int64_t>(completed);
            if (completed == 0) {
                if (out_written != nullptr) *out_written = total;
                return ERROR_WRITE_FAULT;
            }
            if (stopped) {
                if (out_written != nullptr) *out_written = total;
                return ERROR_BROKEN_PIPE;
            }
            continue;
        }
        total += static_cast<int64_t>(written);
        if (written == 0) {
            if (out_written != nullptr) *out_written = total;
            return ERROR_WRITE_FAULT;
        }
    }
    if (out_written != nullptr) *out_written = total;
    return 0;
}

int32_t nrq_process_write_stdin(void* handle, const void* data, int64_t len) {
    return write_stdin_impl(handle, data, len, -1, nullptr, nullptr);
}

int32_t nrq_process_write_stdin_timeout(void* handle, const void* data,
                                        int64_t len, int64_t timeout_ms,
                                        int64_t* out_written,
                                        int32_t* out_timed_out) {
    return write_stdin_impl(handle, data, len, timeout_ms, out_written,
                            out_timed_out);
}

int32_t nrq_process_close_stdin(void* handle) {
    if (handle == nullptr) return ERROR_INVALID_PARAMETER;
    auto* process = static_cast<Process*>(handle);
    // Signal stop before taking stdin_mutex: a writer holds that mutex while
    // blocked in overlapped I/O, observes the stop event, cancels its request
    // and releases the mutex promptly.
    if (process->stdin_stop_event != nullptr) {
        SetEvent(process->stdin_stop_event);
    }
    std::lock_guard<std::mutex> lock(process->stdin_mutex);
    if (process->stdin_handle == nullptr) return 0;
    if (!CloseHandle(process->stdin_handle)) {
        return status_from(GetLastError());
    }
    process->stdin_handle = nullptr;
    return 0;
}

int32_t nrq_process_read_stream(void* handle, int32_t stream,
                                int64_t max_bytes, int32_t nonblocking,
                                void** out_data, int64_t* out_len,
                                int32_t* out_eof) {
    if (out_data != nullptr) *out_data = nullptr;
    if (out_len != nullptr) *out_len = 0;
    if (out_eof != nullptr) *out_eof = 0;
    if (handle == nullptr || out_data == nullptr || out_len == nullptr ||
        out_eof == nullptr || (stream != 1 && stream != 2) ||
        max_bytes <= 0) {
        return ERROR_INVALID_PARAMETER;
    }
    auto* process = static_cast<Process*>(handle);
    const bool is_stderr = stream == 2;
    if (!(is_stderr ? process->stderr_streaming
                    : process->stdout_streaming)) {
        return ERROR_INVALID_HANDLE;
    }
    std::unique_lock<std::mutex> lock(process->stream_mutex);

    if (!nonblocking) {
        process->stream_cv.wait(lock, [&]() {
            const uint64_t now_produced =
                is_stderr ? process->stderr_produced
                          : process->stdout_produced;
            const uint64_t now_consumed =
                is_stderr ? process->stderr_consumed
                          : process->stdout_consumed;
            const bool now_eof =
                is_stderr ? process->stderr_eof : process->stdout_eof;
            const int32_t now_error = is_stderr
                                          ? process->stderr_stream_error
                                          : process->stdout_stream_error;
            return now_produced > now_consumed || now_eof ||
                   now_error != 0;
        });
    }

    const uint64_t current_produced =
        is_stderr ? process->stderr_produced : process->stdout_produced;
    uint64_t& current_consumed =
        is_stderr ? process->stderr_consumed : process->stdout_consumed;
    const bool current_eof =
        is_stderr ? process->stderr_eof : process->stdout_eof;
    const int32_t current_error = is_stderr ? process->stderr_stream_error
                                            : process->stdout_stream_error;
    const uint64_t available = current_produced - current_consumed;
    if (available == 0) {
        if (current_error != 0) return current_error;
        if (current_eof) {
            *out_eof = 1;
            return 0;
        }
        return 0;
    }

    const uint64_t requested =
        static_cast<uint64_t>(max_bytes) < available
            ? static_cast<uint64_t>(max_bytes)
            : available;
    const size_t take = static_cast<size_t>(requested);
    const SpoolFile& current_spool =
        is_stderr ? process->stderr_spool : process->stdout_spool;
    if (current_spool.handle == nullptr ||
        current_spool.handle == INVALID_HANDLE_VALUE) {
        return ERROR_INVALID_HANDLE;
    }
    void* buffer = std::malloc(take);
    if (buffer == nullptr) return ERROR_NOT_ENOUGH_MEMORY;
    size_t got_total = 0;
    while (got_total < take) {
        OVERLAPPED overlapped{};
        const uint64_t position = current_consumed + got_total;
        overlapped.Offset = static_cast<DWORD>(position & 0xFFFFFFFFu);
        overlapped.OffsetHigh = static_cast<DWORD>(position >> 32);
        DWORD got = 0;
        const DWORD request = static_cast<DWORD>(
            std::min<size_t>(take - got_total, 0x7fffffffu));
        if (!ReadFile(current_spool.handle,
                      static_cast<char*>(buffer) + got_total, request, &got,
                      &overlapped)) {
            const int32_t error = status_from(GetLastError());
            std::free(buffer);
            return error;
        }
        if (got == 0) {
            std::free(buffer);
            return ERROR_READ_FAULT;
        }
        got_total += static_cast<size_t>(got);
    }
    current_consumed += static_cast<uint64_t>(take);
    *out_data = buffer;
    *out_len = static_cast<int64_t>(take);
    if (current_eof && current_consumed == current_produced) {
        *out_eof = 1;
    } else if (current_consumed == current_produced && !current_eof &&
               current_error == 0) {
        reset_spool_locked(is_stderr ? process->stderr_spool
                                     : process->stdout_spool,
                           is_stderr ? process->stderr_produced
                                     : process->stdout_produced,
                           current_consumed);
    }
    return 0;
}

int32_t nrq_process_stream_truncated(void* handle, int32_t stream,
                                     int32_t* out_truncated) {
    if (out_truncated != nullptr) *out_truncated = 0;
    if (handle == nullptr || out_truncated == nullptr ||
        (stream != 1 && stream != 2)) {
        return ERROR_INVALID_PARAMETER;
    }
    auto* process = static_cast<Process*>(handle);
    const bool truncated = stream == 2
                               ? process->stderr_truncated.load()
                               : process->stdout_truncated.load();
    *out_truncated = truncated ? 1 : 0;
    return 0;
}

int32_t nrq_process_stdout_bytes(void* handle, void** out_data,
                                 int64_t* out_len) {
    return copy_process_output(handle, false, out_data, out_len);
}

int32_t nrq_process_stderr_bytes(void* handle, void** out_data,
                                 int64_t* out_len) {
    return copy_process_output(handle, true, out_data, out_len);
}

int32_t nrq_process_stdout_text(void* handle, void** out_str) {
    return copy_process_output_text(handle, false, out_str);
}

int32_t nrq_process_stderr_text(void* handle, void** out_str) {
    return copy_process_output_text(handle, true, out_str);
}

uint8_t nrq_process_byte_at(const void* data, int64_t index) {
    if (data == nullptr || index < 0) return 0;
    return static_cast<const uint8_t*>(data)[static_cast<size_t>(index)];
}

const char* nrq_process_cstr_view(const void* buf) {
    return buf != nullptr ? static_cast<const char*>(buf) : "";
}

void nrq_process_free_bytes(void* data) {
    if (data != nullptr) std::free(data);
}

int32_t nrq_process_close(void* handle) {
    if (handle == nullptr) return ERROR_INVALID_PARAMETER;
    auto* process = static_cast<Process*>(handle);
    {
        std::lock_guard<std::mutex> lock(process->state_mutex);
        if (process->exited) return 0;
        // Closing the job terminates every process still in it (including the
        // direct child) because the job has KILL_ON_JOB_CLOSE, or explicitly
        // here before waiting. This also releases any descendant that keeps a
        // capture pipe open.
        if (process->isolated &&
            process->termination_reason.load(std::memory_order_acquire) ==
                NRQ_ISO_REASON_NONE) {
            process->termination_reason.store(NRQ_ISO_REASON_TERMINATED,
                                              std::memory_order_release);
        }
        if (process->job_handle != nullptr) {
            TerminateJobObject(process->job_handle, 1);
        } else if (process->process_handle != nullptr) {
            TerminateProcess(process->process_handle, 1);
        }
    }
    return nrq_process_wait(handle);
}

void nrq_process_free(void* handle) {
    if (handle == nullptr) return;
    std::shared_ptr<Process> owner;
    {
        std::lock_guard<std::mutex> lock(process_registry_mutex());
        auto it = process_registry().find(handle);
        if (it == process_registry().end()) return;
        owner = it->second;
        process_registry().erase(it);
    }
    auto* process = static_cast<Process*>(handle);
    nrq_process_close(process);
    if (process->watchdog_thread_started) {
        if (process->watchdog_stop_event != nullptr) {
            SetEvent(process->watchdog_stop_event);
        }
        process->watchdog_thread.join();
        process->watchdog_thread_started = false;
    }
    if (process->job_handle != nullptr) {
        TerminateJobObject(process->job_handle, 1);
        close_handle(process->job_handle);
    }
    close_handle(process->process_handle);
    close_handle(process->stdin_handle);
    close_handle(process->stdin_stop_event);
    close_handle(process->stdin_io_event);
    close_handle(process->watchdog_stop_event);
    close_handle(process->stdout_spool.handle);
    close_handle(process->stderr_spool.handle);
    if (process->isolated) {
        (void)nirq::isolation::emit_event(
            "runtime.isolation_cleanup", "success", "released",
            "process.isolated", process->audit_resource.c_str(), "isolation",
            process->exit_code);
    }
    // The shared_ptr owner releases the Process after all S10 lookups have
    // dropped their references. Unknown or already-freed handles are ignored.
    // Platform resource release itself is tracked through OS handle ownership;
    // runtime.platform_cleanup remains a reserved catalog name.
}

int32_t nrq_process_current_executable(void** out_path) {
    if (out_path == nullptr) return ERROR_INVALID_PARAMETER;
    *out_path = nullptr;
    DWORD size = 260;
    std::wstring buffer;
    for (;;) {
        try {
            buffer.resize(size);
        } catch (...) {
            return ERROR_NOT_ENOUGH_MEMORY;
        }
        SetLastError(ERROR_SUCCESS);
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), size);
        if (length == 0) {
            return status_from(GetLastError());
        }
        if (length < size) {
            buffer.resize(length);
            break;
        }
        if (size >= 32768) return ERROR_INSUFFICIENT_BUFFER;
        size = std::min<DWORD>(size * 2, 32768);
    }
    char* copy = duplicate_utf8(wide_to_utf8(buffer));
    if (copy == nullptr) return ERROR_NOT_ENOUGH_MEMORY;
    *out_path = copy;
    return 0;
}

int32_t nrq_isolation_process_info(void* handle,
                                           NrqIsolationBoundaryInfo* out_info) {
    if (handle == nullptr || out_info == nullptr) return -NRQ_ISO_ERR_INVALID;
    auto* process = static_cast<Process*>(handle);
    if (!process->isolated) return -NRQ_ISO_ERR_INVALID;
    int32_t running = 0;
    int64_t exit_code = 0;
    int32_t abnormal = 0;
    const int32_t status =
        nrq_process_status(handle, &running, &exit_code, &abnormal);
    if (status != 0) return status;
    std::memset(out_info, 0, sizeof(*out_info));
    out_info->struct_size = sizeof(NrqIsolationBoundaryInfo);
    std::lock_guard<std::mutex> lock(process->state_mutex);
    out_info->root_process_id = process->root_process_id;
    out_info->exit_code = exit_code;
    out_info->running = running;
    out_info->max_processes = process->max_processes;
    out_info->max_memory_bytes = process->max_memory_bytes;
    out_info->max_cpu_time_ms = process->max_cpu_time_ms;
    out_info->wall_timeout_ms = process->wall_timeout_ms;
    out_info->max_output_bytes = process->output_limit_bytes;
    int32_t reason = process->termination_reason.load();
    if (running == 0 && reason == NRQ_ISO_REASON_NONE) {
        reason = process->wall_timed_out.load()
                     ? NRQ_ISO_REASON_WALL_TIMEOUT
                     : NRQ_ISO_REASON_EXITED;
    }
    out_info->termination_reason = reason;
    uint32_t flags = NRQ_ISO_INFO_ISOLATED | NRQ_ISO_INFO_HARD_LIMITS;
    if (process->env_mode == NRQ_ISO_ENV_CLEAR) {
        flags |= NRQ_ISO_INFO_ENV_CLEARED;
    }
    if (process->network_mode == NRQ_ISO_NETWORK_DENY) {
        flags |= NRQ_ISO_INFO_NETWORK_DENIED;
    }
    if (process->has_fs_roots) flags |= NRQ_ISO_INFO_FS_ROOTS;
    const bool truncated = process->stdout_truncated.load() ||
                           process->stderr_truncated.load();
    if (truncated) {
        flags |= NRQ_ISO_INFO_OUTPUT_TRUNCATED;
        out_info->output_truncated = 1;
        if (reason == NRQ_ISO_REASON_OUTPUT_TRUNCATED ||
            (running == 0 && reason == NRQ_ISO_REASON_EXITED)) {
            out_info->termination_reason = NRQ_ISO_REASON_OUTPUT_TRUNCATED;
        }
    }
    if (reason == NRQ_ISO_REASON_WALL_TIMEOUT) {
        flags |= NRQ_ISO_INFO_WALL_TIMED_OUT;
    }
    if (reason == NRQ_ISO_REASON_CAPABILITY_REVOKED) {
        flags |= NRQ_ISO_INFO_REVOKED;
    }
    out_info->flags = flags;
    return 0;
}

int32_t nrq_process_error_message(int32_t code, void** out_str) {
    if (out_str == nullptr) return ERROR_INVALID_PARAMETER;
    *out_str = nullptr;
    char* copy = duplicate_utf8(win32_error_text(static_cast<DWORD>(code)));
    if (copy == nullptr) return ERROR_NOT_ENOUGH_MEMORY;
    *out_str = copy;
    return 0;
}

}  // extern "C"

namespace nirq::isolation {

bool terminate_for_revocation(void* handle, int32_t* out_requested) {
    if (out_requested != nullptr) *out_requested = 0;
    if (handle == nullptr) return false;
    auto* process = static_cast<Process*>(handle);
    std::lock_guard<std::mutex> lock(process->state_mutex);
    if (process->exited || process->process_handle == nullptr) return false;
    if (process->termination_reason.load(std::memory_order_acquire) ==
        NRQ_ISO_REASON_NONE) {
        process->termination_reason.store(NRQ_ISO_REASON_CAPABILITY_REVOKED,
                                          std::memory_order_release);
    }
    bool terminated = false;
    if (process->job_handle != nullptr) {
        terminated = TerminateJobObject(process->job_handle, 125) != 0;
    } else {
        terminated = TerminateProcess(process->process_handle, 125) != 0;
    }
    if (terminated && out_requested != nullptr) *out_requested = 1;
    (void)emit_event("runtime.isolation_capability_revoked", "denied",
                     "revoked", "process.isolated",
                     process->audit_resource.c_str(), "isolation", 125);
    return terminated;
}

}  // namespace nirq::isolation

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
extern "C" void nrq_debug_process_set_fail_spool(int32_t mode) {
    debug_fail_spool.store(mode, std::memory_order_release);
}
#endif
