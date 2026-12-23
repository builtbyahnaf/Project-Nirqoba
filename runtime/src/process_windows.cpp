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
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <map>
#include <mutex>
#include <new>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "win32_utf.h"

namespace {

using nirq::win32::duplicate_utf8;
using nirq::win32::utf8_path_to_wide;
using nirq::win32::utf8_to_wide;
using nirq::win32::wide_to_utf8;
using nirq::win32::win32_error_text;

constexpr size_t kMaxCapturedStreamBytes = 16u * 1024u * 1024u;
constexpr uint64_t kMaxSpoolBacklogBytes = 16u * 1024u * 1024u;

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
    HANDLE stdin_handle = nullptr;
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
};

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
                                std::vector<wchar_t>& block) {
    std::map<std::wstring, std::wstring, bool (*)(const std::wstring&,
                                                  const std::wstring&)>
        environment(env_name_less);
    if (command.inherit_env) {
        wchar_t* raw = GetEnvironmentStringsW();
        if (raw == nullptr) return status_from(GetLastError());
        const wchar_t* cursor = raw;
        while (*cursor != L'\0') {
            std::wstring name;
            std::wstring value;
            if (parse_env_entry(cursor, name, value)) {
                environment[name] = value;
            }
            cursor += std::wcslen(cursor) + 1;
        }
        FreeEnvironmentStringsW(raw);
    }
    for (const EnvOp& op : command.env_ops) {
        if (op.remove) {
            environment.erase(op.name);
        } else {
            environment[op.name] = op.value;
        }
    }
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

StreamHandle setup_stream(int32_t mode, bool is_stdin, int32_t which,
                          const std::wstring* output_path, DWORD& error) {
    StreamHandle result;
    error = ERROR_SUCCESS;
    if (mode == 3 && is_stdin) {
        error = ERROR_INVALID_PARAMETER;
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
                const size_t room =
                    backlog < kMaxSpoolBacklogBytes
                        ? static_cast<size_t>(kMaxSpoolBacklogBytes - backlog)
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
        const size_t room = output.size() < kMaxCapturedStreamBytes
                                ? kMaxCapturedStreamBytes - output.size()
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

int32_t update_status_locked(Process* process, bool block, bool* running) {
    *running = false;
    if (process->exited) return 0;
    if (process->process_handle == nullptr) {
        process->exited = true;
        return 0;
    }
    const DWORD wait_result =
        WaitForSingleObject(process->process_handle, block ? INFINITE : 0);
    if (wait_result == WAIT_TIMEOUT) {
        *running = true;
        return 0;
    }
    if (wait_result == WAIT_FAILED) {
        return status_from(GetLastError());
    }
    DWORD code = 0;
    int32_t result = 0;
    if (GetExitCodeProcess(process->process_handle, &code)) {
        process->exit_code = static_cast<int64_t>(static_cast<uint32_t>(code));
        process->abnormal = (static_cast<uint32_t>(code) & 0x80000000u) != 0;
    } else {
        result = status_from(GetLastError());
    }
    close_handle(process->process_handle);
    {
        std::lock_guard<std::mutex> stdin_lock(process->stdin_mutex);
        if (process->stdin_handle != nullptr) {
            close_handle(process->stdin_handle);
        }
    }
    if (process->stdout_thread_started) {
        process->stdout_thread.join();
        process->stdout_thread_started = false;
    }
    if (process->stderr_thread_started) {
        process->stderr_thread.join();
        process->stderr_thread_started = false;
    }
    if (process->stdout_handle != nullptr) {
        close_handle(process->stdout_handle);
    }
    if (process->stderr_handle != nullptr) {
        close_handle(process->stderr_handle);
    }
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
    if (out_process == nullptr) return ERROR_INVALID_PARAMETER;
    *out_process = nullptr;
    if (handle == nullptr) return ERROR_INVALID_PARAMETER;
    const auto* command = static_cast<const Command*>(handle);

    std::wstring command_line;
    std::vector<wchar_t> environment_block;
    std::vector<wchar_t> mutable_command;
    std::vector<HANDLE> inherit_list;
    std::vector<BYTE> attribute_buffer;
    SIZE_T attribute_size = 0;
    bool attributes_initialized = false;

    try {
        command_line = quote_windows_arg(command->program);
        for (const std::wstring& arg : command->args) {
            command_line.push_back(L' ');
            command_line += quote_windows_arg(arg);
        }
        const int32_t env_status =
            build_environment_block(*command, environment_block);
        if (env_status != 0) return env_status;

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
        return status_from(error);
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
        return status_from(error);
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
    const BOOL created = CreateProcessW(
        nullptr, mutable_command.data(), nullptr, nullptr, TRUE,
        CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT,
        environment_block.data(), working_dir, &startup.StartupInfo, &info);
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
        cleanup_stream(stdin_setup);
        cleanup_stream(stdout_setup);
        cleanup_stream(stderr_setup);
        return status_from(create_error);
    }

    Process* process = new (std::nothrow) Process();
    if (process == nullptr) {
        TerminateProcess(info.hProcess, 1);
        WaitForSingleObject(info.hProcess, INFINITE);
        CloseHandle(info.hProcess);
        CloseHandle(info.hThread);
        cleanup_stream(stdin_setup);
        cleanup_stream(stdout_setup);
        cleanup_stream(stderr_setup);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    CloseHandle(info.hThread);
    process->process_handle = info.hProcess;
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
        TerminateProcess(process->process_handle, 1);
        bool running = false;
        update_status_locked(process, true, &running);
        nrq_process_free(process);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    *out_process = process;
    return 0;
}

int32_t nrq_process_wait(void* handle) {
    if (handle == nullptr) return ERROR_INVALID_PARAMETER;
    auto* process = static_cast<Process*>(handle);
    std::lock_guard<std::mutex> lock(process->state_mutex);
    bool running = false;
    return update_status_locked(process, true, &running);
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
    const int32_t status = update_status_locked(process, false, &running);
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
        return status_from(GetLastError());
    }
    if (out_requested != nullptr) *out_requested = 1;
    return 0;
}

int32_t nrq_process_write_stdin(void* handle, const void* data, int64_t len) {
    if (handle == nullptr || len < 0 || (len > 0 && data == nullptr)) {
        return ERROR_INVALID_PARAMETER;
    }
    auto* process = static_cast<Process*>(handle);
    // stdin_mutex is separate from state_mutex so a blocked writer never
    // prevents terminate/status/wait from reaping the child and closing the
    // pipe, which unblocks the writer.
    std::lock_guard<std::mutex> lock(process->stdin_mutex);
    if (process->stdin_handle == nullptr) return ERROR_INVALID_HANDLE;
    const auto* bytes = static_cast<const uint8_t*>(data);
    int64_t total = 0;
    while (total < len) {
        const size_t remaining = static_cast<size_t>(len - total);
        const DWORD request =
            static_cast<DWORD>(std::min<size_t>(remaining, 0x7fffffffu));
        DWORD written = 0;
        if (!WriteFile(process->stdin_handle, bytes + total, request, &written,
                       nullptr)) {
            DWORD error = GetLastError();
            if (error == ERROR_NO_DATA || error == ERROR_PIPE_NOT_CONNECTED) {
                error = ERROR_BROKEN_PIPE;
            }
            return status_from(error);
        }
        if (written == 0) return ERROR_WRITE_FAULT;
        total += static_cast<int64_t>(written);
    }
    return 0;
}

int32_t nrq_process_close_stdin(void* handle) {
    if (handle == nullptr) return ERROR_INVALID_PARAMETER;
    auto* process = static_cast<Process*>(handle);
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
    std::lock_guard<std::mutex> lock(process->state_mutex);
    int32_t result = 0;
    if (!process->exited) {
        if (process->process_handle != nullptr) {
            TerminateProcess(process->process_handle, 1);
        }
        bool running = false;
        result = update_status_locked(process, true, &running);
    }
    return result;
}

void nrq_process_free(void* handle) {
    if (handle == nullptr) return;
    auto* process = static_cast<Process*>(handle);
    nrq_process_close(process);
    close_handle(process->stdout_spool.handle);
    close_handle(process->stderr_spool.handle);
    delete process;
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

int32_t nrq_process_error_message(int32_t code, void** out_str) {
    if (out_str == nullptr) return ERROR_INVALID_PARAMETER;
    *out_str = nullptr;
    char* copy = duplicate_utf8(win32_error_text(static_cast<DWORD>(code)));
    if (copy == nullptr) return ERROR_NOT_ENOUGH_MEMORY;
    *out_str = copy;
    return 0;
}

}  // extern "C"
