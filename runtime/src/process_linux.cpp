// runtime/src/process_linux.cpp
// Linux/POSIX process execution runtime behind `lib/std/process.nrqoba`.
//
// Processes launch through fork + execveat with an explicit argv vector, so no
// shell ever interprets arguments. Pipes are used for captured streams and are
// drained by dedicated reader threads to prevent full-pipe deadlocks. In the
// parent the executable is resolved against PATH, opened once with O_PATH and
// validated with fstat()/faccessat() on that descriptor; the child executes
// that same opened object with execveat(fd, "", ..., AT_EMPTY_PATH) so no
// separate path lookup or permission check can race the launch.

#include "nirqoba/runtime/process.h"

#include "env_sync.h"
#include "isolation_internal.h"
#include "posix_errno_win32.h"
#include "win32_errors_linux.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <poll.h>
#include <string>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <utility>
#include <vector>

extern char** environ;

namespace {

constexpr size_t kMaxCapturedStreamBytes = 16u * 1024u * 1024u;
constexpr uint64_t kMaxSpoolBacklogBytes = 16u * 1024u * 1024u;

int32_t status_from(int error) {
    return error != 0 ? error : ERROR_GEN_FAILURE;
}

bool valid_utf8(const char* text) {
    if (text == nullptr) return false;
    const auto* bytes = reinterpret_cast<const unsigned char*>(text);
    size_t index = 0;
    while (bytes[index] != 0) {
        const unsigned char lead = bytes[index];
        size_t length = 0;
        if (lead < 0x80) {
            length = 1;
        } else if ((lead & 0xE0) == 0xC0) {
            length = 2;
            if (lead < 0xC2) return false;
        } else if ((lead & 0xF0) == 0xE0) {
            length = 3;
        } else if ((lead & 0xF8) == 0xF0) {
            length = 4;
            if (lead > 0xF4) return false;
        } else {
            return false;
        }
        for (size_t i = 1; i < length; ++i) {
            if ((bytes[index + i] & 0xC0) != 0x80) return false;
        }
        if (length == 3) {
            const unsigned cp = ((lead & 0x0Fu) << 12) |
                                ((bytes[index + 1] & 0x3Fu) << 6) |
                                (bytes[index + 2] & 0x3Fu);
            if (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
        } else if (length == 4) {
            const unsigned cp = ((lead & 0x07u) << 18) |
                                ((bytes[index + 1] & 0x3Fu) << 12) |
                                ((bytes[index + 2] & 0x3Fu) << 6) |
                                (bytes[index + 3] & 0x3Fu);
            if (cp < 0x10000 || cp > 0x10FFFF) return false;
        }
        index += length;
    }
    return true;
}

bool valid_env_name(const std::string& name) {
    if (name.empty()) return false;
    return name.find('=') == std::string::npos;
}

struct EnvOp {
    std::string name;
    std::string value;
    bool remove = false;
};

struct Command {
    std::string program;
    std::vector<std::string> args;
    bool has_working_dir = false;
    std::string working_dir;
    bool inherit_env = true;
    std::vector<EnvOp> env_ops;
    int32_t stdio[3] = {0, 0, 0};
    std::string output_file[3];
};

struct SpoolFile {
    int fd = -1;
};

struct Process {
    pid_t pid = -1;
    int stdin_fd = -1;
    int stdout_fd = -1;
    int stderr_fd = -1;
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
    bool terminated = false;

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
    std::atomic<bool> watchdog_stop{false};
    std::thread watchdog_thread;
    bool watchdog_thread_started = false;
    std::string audit_resource;
};

void close_fd(int& fd) {
    if (fd >= 0) {
        ::close(fd);
        fd = -1;
    }
}

bool create_spool_file(SpoolFile& out, int32_t& error) {
    error = 0;
    std::string directory;
    {
        std::lock_guard<std::mutex> lock(nirq::runtime::environment_mutex());
        const char* temp_dir = std::getenv("TMPDIR");
        directory =
            (temp_dir != nullptr && temp_dir[0] != '\0') ? temp_dir : "/tmp";
    }
    if (directory.back() == '/') directory.pop_back();
    std::string pattern = directory + "/nrq_process_XXXXXX";
    std::vector<char> path(pattern.begin(), pattern.end());
    path.push_back('\0');
    const int fd = ::mkstemp(path.data());
    if (fd < 0) {
        error = nirq::posix::win32_from_last_errno();
        return false;
    }
    ::unlink(path.data());
    const int flags = ::fcntl(fd, F_GETFD);
    if (flags < 0 || ::fcntl(fd, F_SETFD, flags | FD_CLOEXEC) < 0) {
        error = nirq::posix::win32_from_last_errno();
        ::close(fd);
        return false;
    }
    out.fd = fd;
    return true;
}

bool append_spool_locked(SpoolFile& spool, uint64_t& produced,
                         const char* data, size_t length, int32_t& error) {
    if (spool.fd < 0) {
        error = ERROR_INVALID_HANDLE;
        return false;
    }
    size_t offset = 0;
    while (offset < length) {
        const uint64_t position = produced;
        const ssize_t written = ::pwrite(
            spool.fd, data + offset, length - offset,
            static_cast<off_t>(position));
        if (written < 0) {
            if (errno == EINTR) continue;
            error = nirq::posix::win32_from_last_errno();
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
    if (spool.fd < 0) return;
    // Best effort: stale bytes beyond produced are never read, and future
    // writes overwrite from offset 0, so reclamation failure cannot grow the
    // spool without bound.
    if (::ftruncate(spool.fd, 0) != 0) {
        // Ignore: a failed truncate leaves the old size but not correctness.
    }
}

int32_t build_environment(const Command& command,
                          std::vector<std::string>& entries) {
    std::map<std::string, std::string> environment;
    if (command.inherit_env) {
        std::lock_guard<std::mutex> lock(nirq::runtime::environment_mutex());
        if (environ != nullptr) {
            for (char** entry = environ; *entry != nullptr; ++entry) {
                const char* text = *entry;
                if (text == nullptr || text[0] == '\0') continue;
                const char* separator = std::strchr(text, '=');
                if (separator == nullptr || separator == text) continue;
                environment[std::string(text, separator - text)] =
                    std::string(separator + 1);
            }
        }
    }
    for (const EnvOp& op : command.env_ops) {
        if (op.remove) {
            environment.erase(op.name);
        } else {
            environment[op.name] = op.value;
        }
    }
    entries.clear();
    entries.reserve(environment.size());
    for (const auto& pair : environment) {
        entries.push_back(pair.first + "=" + pair.second);
    }
    return 0;
}

// Returns the child's PATH from its prepared environment. The parent's PATH is
// deliberately not consulted: when environment inheritance is disabled (or
// PATH was removed), lookup uses the documented default search path instead of
// leaking the parent's search configuration.
std::string environment_path(const std::vector<std::string>& entries) {
    for (const std::string& entry : entries) {
        if (entry.compare(0, 5, "PATH=") == 0) return entry.substr(5);
    }
    return "/usr/local/bin:/usr/bin:/bin";
}

// Resolves a PATH entry against the directory the child will actually run in.
// Absolute entries are used verbatim; relative entries (including "." and the
// empty entry) are anchored to `working_dir` when one was configured, so the
// file opened and validated here is the same file the child working directory
// implies. When no working directory is configured the parent's CWD is the
// child's CWD and relative entries resolve naturally there.
std::string resolve_path_directory(const std::string& directory,
                                   const std::string& working_dir) {
    const std::string normalized = directory.empty() ? "." : directory;
    if (!normalized.empty() && normalized[0] == '/') return normalized;
    if (working_dir.empty()) return normalized;
    if (normalized == ".") return working_dir;
    if (working_dir.back() == '/') return working_dir + normalized;
    return working_dir + "/" + normalized;
}

enum class CandidateResult {
    kOk,     // opened and validated; out_fd refers to the executable
    kSkip,   // not present/regular; try the next PATH entry
    kError,  // report status if no later candidate matches
};

// Moves an opened executable descriptor above the standard streams so it can
// never collide with the child's inherited stdin/stdout/stderr (a parent with
// closed standard descriptors could otherwise hand out fd 0..2 here).
int32_t relocate_above_stdio(int& fd) {
    if (fd > 2) return 0;
    const int moved = ::fcntl(fd, F_DUPFD_CLOEXEC, 3);
    const int error = errno;
    ::close(fd);
    fd = moved;
    if (moved < 0) {
        errno = error;
        return nirq::posix::win32_from_errno(error);
    }
    return 0;
}

// Opens one candidate executable without following a swap after validation.
// O_PATH needs no read permission on the file itself, so execute-only binaries
// (mode 0111) remain launchable; fstat() and faccessat() inspect that exact
// opened object instead of re-looking up the path. The returned descriptor is
// O_PATH | O_CLOEXEC and is what the child passes to execveat().
int32_t inspect_candidate(const std::string& candidate, bool explicit_path,
                          int& out_fd, CandidateResult& result) {
    out_fd = -1;
    int fd = ::open(candidate.c_str(), O_PATH | O_CLOEXEC);
    if (fd < 0) {
        const int32_t error = nirq::posix::win32_from_last_errno();
        if (explicit_path) {
            result = CandidateResult::kError;
            return error;
        }
        result = CandidateResult::kSkip;
        return 0;
    }
    struct stat info {};
    if (::fstat(fd, &info) != 0) {
        const int32_t error = nirq::posix::win32_from_last_errno();
        ::close(fd);
        if (explicit_path) {
            result = CandidateResult::kError;
            return error;
        }
        result = CandidateResult::kSkip;
        return 0;
    }
    if (!S_ISREG(info.st_mode)) {
        ::close(fd);
        // execve() on a directory or other non-regular file reports EACCES
        // (Access is denied); a PATH entry that is not a regular file used to
        // be skipped by the stat() check, so keep that behavior for bare names.
        if (explicit_path) {
            result = CandidateResult::kError;
            return ERROR_ACCESS_DENIED;
        }
        result = CandidateResult::kSkip;
        return 0;
    }
    // AT_EMPTY_PATH checks the opened descriptor, not the path. This mirrors
    // access(X_OK) (real UID/GID); the kernel re-checks execute permission on
    // this same inode inside execveat().
    if (::faccessat(fd, "", X_OK, AT_EMPTY_PATH) != 0) {
        const int32_t error = nirq::posix::win32_from_last_errno();
        ::close(fd);
        result = CandidateResult::kError;
        return error;
    }
    const int32_t relocate_error = relocate_above_stdio(fd);
    if (relocate_error != 0) {
        result = CandidateResult::kError;
        return relocate_error;
    }
    out_fd = fd;
    result = CandidateResult::kOk;
    return 0;
}

// Resolves `program`: names containing a slash are used as-is; bare names are
// searched only against the child's PATH (no implicit parent-CWD entry; an
// explicit "." or empty PATH entry still searches the child's working
// directory). The candidate is opened and validated once; `out_fd` is that
// opened object, not a path, so the launch cannot be redirected by replacing
// the file or its permissions after this lookup.
int32_t open_program(const std::string& program,
                     const std::vector<std::string>& env_entries,
                     const std::string& working_dir, int& out_fd) {
    out_fd = -1;
    if (program.find('/') != std::string::npos) {
        CandidateResult result = CandidateResult::kError;
        return inspect_candidate(program, true, out_fd, result);
    }
    const std::string path = environment_path(env_entries);
    int32_t fallback_error = ERROR_FILE_NOT_FOUND;
    size_t start = 0;
    while (start <= path.size()) {
        const size_t end = path.find(':', start);
        const std::string raw_directory =
            end == std::string::npos ? path.substr(start)
                                     : path.substr(start, end - start);
        const std::string directory =
            resolve_path_directory(raw_directory, working_dir);
        const std::string candidate = directory + "/" + program;
        int fd = -1;
        CandidateResult result = CandidateResult::kSkip;
        const int32_t status = inspect_candidate(candidate, false, fd, result);
        if (result == CandidateResult::kOk) {
            out_fd = fd;
            return 0;
        }
        if (result == CandidateResult::kError) {
            fallback_error = status;
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return fallback_error;
}

struct StreamSetup {
    int child_fd = -1;   // descriptor the child inherits as stdio
    int parent_fd = -1;  // descriptor kept by the parent (pipe end), -1 if none
    SpoolFile spool;     // bounded-memory spill file for mode 3 streams
    bool child_owned = false;
};

int open_dev_null(bool input) {
    return ::open("/dev/null", (input ? O_RDONLY : O_WRONLY) | O_CLOEXEC);
}

int32_t setup_stream(int32_t mode, bool is_stdin, int which,
                     const std::string* output_path, StreamSetup& out) {
    out = StreamSetup();
    if (mode == 3 && is_stdin) return ERROR_INVALID_PARAMETER;
    if (mode == 1 || mode == 3) {
        int fds[2] = {-1, -1};
        if (::pipe2(fds, O_CLOEXEC) != 0) {
            return nirq::posix::win32_from_last_errno();
        }
        if (is_stdin) {
            out.child_fd = fds[0];
            out.parent_fd = fds[1];
        } else {
            out.child_fd = fds[1];
            out.parent_fd = fds[0];
        }
        out.child_owned = true;
        if (mode == 3) {
            int32_t created = 0;
            if (!create_spool_file(out.spool, created)) {
                close_fd(out.child_fd);
                close_fd(out.parent_fd);
                out = StreamSetup();
                return status_from(created);
            }
        }
        return 0;
    }
    if (mode == 4) {
        if (is_stdin || output_path == nullptr || output_path->empty()) {
            return ERROR_INVALID_PARAMETER;
        }
        const int fd = ::open(output_path->c_str(),
                              O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666);
        if (fd < 0) {
            return nirq::posix::win32_from_last_errno();
        }
        out.child_fd = fd;
        out.child_owned = true;
        return 0;
    }
    if (mode == 2) {
        out.child_fd = open_dev_null(is_stdin);
        if (out.child_fd < 0) {
            return nirq::posix::win32_from_last_errno();
        }
        out.child_owned = true;
        return 0;
    }
    // Inherit the parent's corresponding standard stream.
    out.child_fd = which;
    out.parent_fd = -1;
    out.child_owned = false;
    return 0;
}

void cleanup_stream(StreamSetup& stream) {
    if (stream.child_owned) close_fd(stream.child_fd);
    close_fd(stream.parent_fd);
    close_fd(stream.spool.fd);
}

void reader_loop(int fd, Process* process, bool is_stderr) {
    if (fd < 0) return;
    const bool streaming = is_stderr ? process->stderr_streaming
                                     : process->stdout_streaming;
    char buffer[8192];
    int32_t read_error = 0;
    for (;;) {
        const ssize_t got = ::read(fd, buffer, sizeof(buffer));
        if (got > 0) {
            if (streaming) {
                std::lock_guard<std::mutex> lock(process->stream_mutex);
                int32_t& stream_error = is_stderr
                                            ? process->stderr_stream_error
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
                    const size_t room = backlog < output_limit
                                            ? static_cast<size_t>(output_limit -
                                                                  backlog)
                                            : 0;
                    const size_t take =
                        std::min(room, static_cast<size_t>(got));
                    if (take > 0) {
                        if (is_stderr) {
                            append_spool_locked(process->stderr_spool,
                                                process->stderr_produced,
                                                buffer, take, stream_error);
                        } else {
                            append_spool_locked(process->stdout_spool,
                                                process->stdout_produced,
                                                buffer, take, stream_error);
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
                                    ? static_cast<size_t>(
                                          process->output_limit_bytes -
                                          output.size())
                                    : 0;
            const size_t take =
                std::min(room, static_cast<size_t>(got));
            if (take > 0) output.append(buffer, take);
            if (take < static_cast<size_t>(got)) {
                if (is_stderr) {
                    process->stderr_truncated.store(true);
                } else {
                    process->stdout_truncated.store(true);
                }
            }
            continue;
        }
        if (got < 0 && errno == EINTR) continue;
        if (got < 0 && streaming) {
            read_error = nirq::posix::win32_from_last_errno();
        }
        break;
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
    if (process->pid <= 0) {
        process->exited = true;
        return 0;
    }
    int status = 0;
    for (;;) {
        const pid_t got = ::waitpid(process->pid, &status, block ? 0 : WNOHANG);
        if (got == 0) {
            *running = true;
            return 0;
        }
        if (got < 0) {
            if (errno == EINTR) continue;
            if (errno == ECHILD) {
                process->exited = true;
                process->pid = -1;
                return 0;
            }
            return status_from(nirq::posix::win32_from_last_errno());
        }
        break;
    }
    if (WIFEXITED(status)) {
        process->exit_code = WEXITSTATUS(status);
        process->abnormal = false;
    } else if (WIFSIGNALED(status)) {
        if (process->terminated) {
            process->exit_code = 1;
            process->abnormal = false;
        } else {
            process->exit_code = 128 + WTERMSIG(status);
            process->abnormal = true;
        }
    } else {
        process->exit_code = 0;
        process->abnormal = false;
    }
    process->pid = -1;
    if (process->watchdog_thread_started) {
        process->watchdog_stop.store(true, std::memory_order_release);
        process->watchdog_thread.join();
        process->watchdog_thread_started = false;
    }
    if (process->isolated &&
        process->termination_reason.load(std::memory_order_acquire) ==
            NRQ_ISO_REASON_NONE) {
        process->termination_reason.store(
            process->wall_timed_out.load(std::memory_order_acquire)
                ? NRQ_ISO_REASON_WALL_TIMEOUT
                : NRQ_ISO_REASON_EXITED,
            std::memory_order_release);
    }
    {
        std::lock_guard<std::mutex> stdin_lock(process->stdin_mutex);
        close_fd(process->stdin_fd);
    }
    if (process->stdout_thread_started) {
        process->stdout_thread.join();
        process->stdout_thread_started = false;
    }
    if (process->stderr_thread_started) {
        process->stderr_thread.join();
        process->stderr_thread_started = false;
    }
    close_fd(process->stdout_fd);
    close_fd(process->stderr_fd);
    process->exited = true;
    return 0;
}

// Writes all bytes to `fd` while suppressing SIGPIPE for this thread, so a
// closed child stdin reports ERROR_BROKEN_PIPE instead of killing the parent.
bool write_all_no_sigpipe(int fd, const void* data, size_t len,
                          int32_t& error) {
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
        ::pthread_sigmask(SIG_BLOCK, &blocked, &previous) == 0;
    const auto* bytes = static_cast<const uint8_t*>(data);
    size_t total = 0;
    bool ok = true;
    error = 0;
    while (total < len) {
        const ssize_t written = ::write(fd, bytes + total, len - total);
        if (written > 0) {
            total += static_cast<size_t>(written);
            continue;
        }
        if (written < 0 && errno == EINTR) continue;
        if (written == 0) {
            error = ERROR_WRITE_FAULT;
        } else if (errno == EPIPE) {
            error = ERROR_BROKEN_PIPE;
        } else {
            error = nirq::posix::win32_from_last_errno();
        }
        ok = false;
        break;
    }
    if (masked) {
        if (!ok && error == ERROR_BROKEN_PIPE && !has_pending_before) {
            // Consume only the SIGPIPE raised by our failed write before
            // unblocking; a signal that was already pending belongs to another
            // part of the program and must be preserved.
            struct timespec zero {};
            zero.tv_sec = 0;
            zero.tv_nsec = 0;
            while (::sigtimedwait(&blocked, nullptr, &zero) < 0 &&
                   errno == EINTR) {
            }
        }
        ::pthread_sigmask(SIG_SETMASK, &previous, nullptr);
    }
    return ok;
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
// S7 isolation helpers (Linux source mirror)
// ---------------------------------------------------------------------------

bool linux_has_dotdot(const std::string& path) {
    size_t start = 0;
    while (start <= path.size()) {
        size_t end = path.find('/', start);
        if (end == std::string::npos) end = path.size();
        if (end - start == 2 && path[start] == '.' && path[start + 1] == '.') {
            return true;
        }
        if (end == path.size()) break;
        start = end + 1;
    }
    return false;
}

bool linux_normalize_absolute(const std::string& input, std::string& out) {
    out.clear();
    if (input.empty()) return false;
    std::string raw = input;
    if (raw[0] != '/') {
        char cwd[4096];
        if (::getcwd(cwd, sizeof(cwd)) == nullptr) return false;
        std::string base(cwd);
        if (base.empty() || base.back() != '/') base.push_back('/');
        raw = base + raw;
    }
    std::vector<std::string> parts;
    size_t start = 0;
    while (start <= raw.size()) {
        size_t end = raw.find('/', start);
        if (end == std::string::npos) end = raw.size();
        const std::string segment = raw.substr(start, end - start);
        if (!segment.empty() && segment != ".") {
            if (segment == "..") {
                if (parts.empty()) return false;
                parts.pop_back();
            } else {
                parts.push_back(segment);
            }
        }
        if (end == raw.size()) break;
        start = end + 1;
    }
    out.clear();
    if (parts.empty()) {
        out = "/";
        return true;
    }
    for (const std::string& part : parts) {
        out.push_back('/');
        out += part;
    }
    return true;
}

bool linux_path_has_symlink(const std::string& absolute) {
    if (absolute.empty() || absolute[0] != '/') return false;
    std::string prefix;
    size_t start = 1;
    while (start <= absolute.size()) {
        size_t end = absolute.find('/', start);
        if (end == std::string::npos) end = absolute.size();
        if (end > start) {
            prefix.push_back('/');
            prefix += absolute.substr(start, end - start);
            struct stat info {};
            if (::lstat(prefix.c_str(), &info) == 0) {
                if (S_ISLNK(info.st_mode)) return true;
            } else if (errno == ENOENT || errno == ENOTDIR) {
                return false;
            }
        }
        if (end == absolute.size()) break;
        start = end + 1;
    }
    return false;
}

bool linux_path_matches_root(const std::string& path,
                             const std::string& root) {
    if (root.empty() || path.empty() || path.size() < root.size()) return false;
    if (root == "/") return path[0] == '/';
    if (path.compare(0, root.size(), root) != 0) return false;
    return path.size() == root.size() || path[root.size()] == '/';
}

bool linux_within_roots(const std::string& absolute,
                        const nirq::isolation::Policy& policy,
                        int32_t required_mode) {
    for (const auto& root : policy.roots) {
        if ((root.mode & required_mode) == 0) continue;
        std::string root_abs;
        if (!linux_normalize_absolute(root.path, root_abs)) continue;
        if (linux_path_has_symlink(root_abs)) continue;
        if (linux_path_has_symlink(absolute)) continue;
        if (linux_path_matches_root(absolute, root_abs)) return true;
    }
    return false;
}

bool linux_resolve_program_for_policy(const std::string& program,
                                      const std::vector<std::string>& env_entries,
                                      const std::string& working_dir,
                                      std::string& absolute) {
    if (program.find('/') != std::string::npos) {
        return linux_normalize_absolute(program, absolute);
    }
    const std::string path = environment_path(env_entries);
    size_t start = 0;
    while (start <= path.size()) {
        const size_t end = path.find(':', start);
        const std::string raw_directory =
            end == std::string::npos ? path.substr(start)
                                     : path.substr(start, end - start);
        const std::string directory =
            resolve_path_directory(raw_directory, working_dir);
        const std::string candidate = directory + "/" + program;
        std::string candidate_abs;
        if (linux_normalize_absolute(candidate, candidate_abs)) {
            struct stat info {};
            if (::stat(candidate_abs.c_str(), &info) == 0 &&
                S_ISREG(info.st_mode) &&
                ::access(candidate_abs.c_str(), X_OK) == 0) {
                absolute = candidate_abs;
                return true;
            }
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return false;
}

bool validate_launch_paths_linux(
    const Command& command, const std::vector<std::string>& env_entries,
    const nirq::isolation::Policy& policy, std::string& reason) {
    if (policy.roots.empty()) return true;
    if (linux_has_dotdot(command.program) ||
        (command.has_working_dir && linux_has_dotdot(command.working_dir))) {
        reason = "path_traversal";
        return false;
    }
    for (int stream = 1; stream <= 2; ++stream) {
        if (command.stdio[stream] == 4 &&
            linux_has_dotdot(command.output_file[stream])) {
            reason = "path_traversal";
            return false;
        }
    }
    std::string working_dir;
    if (command.has_working_dir) working_dir = command.working_dir;
    std::string program_abs;
    if (!linux_resolve_program_for_policy(command.program, env_entries,
                                          working_dir, program_abs) ||
        !linux_within_roots(program_abs, policy, NRQ_ISO_FS_READ)) {
        reason = "program_outside_roots";
        return false;
    }
    if (command.has_working_dir) {
        std::string cwd_abs;
        if (!linux_normalize_absolute(command.working_dir, cwd_abs) ||
            !linux_within_roots(cwd_abs, policy, NRQ_ISO_FS_READ)) {
            reason = "working_directory_outside_roots";
            return false;
        }
    }
    for (int stream = 1; stream <= 2; ++stream) {
        if (command.stdio[stream] != 4) continue;
        std::string output_abs;
        if (!linux_normalize_absolute(command.output_file[stream],
                                      output_abs) ||
            !linux_within_roots(output_abs, policy, NRQ_ISO_FS_WRITE)) {
            reason = "output_path_outside_roots";
            return false;
        }
    }
    return true;
}

int apply_linux_isolation(const nirq::isolation::Policy& policy) {
    if (::setsid() < 0) return errno;
    if (::prctl(PR_SET_PDEATHSIG, SIGKILL, 0, 0, 0) != 0) return errno;
    if (::prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) return errno;
    const auto clamp_value = [](uint64_t value) -> rlim_t {
        const rlim_t maximum = static_cast<rlim_t>(~static_cast<rlim_t>(0));
        return value > static_cast<uint64_t>(maximum)
                   ? maximum
                   : static_cast<rlim_t>(value);
    };
    const auto apply = [](int resource, rlim_t value) -> int {
        struct rlimit limit {};
        limit.rlim_cur = value;
        limit.rlim_max = value;
        return ::setrlimit(resource, &limit) == 0 ? 0 : errno;
    };
    if (policy.memory_bytes > 0) {
        const int error = apply(RLIMIT_AS, clamp_value(policy.memory_bytes));
        if (error != 0) return error;
    }
    if (policy.cpu_time_ms > 0) {
        uint64_t seconds = (policy.cpu_time_ms + 999u) / 1000u;
        if (seconds == 0) seconds = 1;
        const int error = apply(RLIMIT_CPU, clamp_value(seconds));
        if (error != 0) return error;
    }
    if (policy.max_output_bytes > 0) {
        const int error =
            apply(RLIMIT_FSIZE, clamp_value(policy.max_output_bytes));
        if (error != 0) return error;
    }
    if (policy.max_processes > 0) {
        const int error =
            apply(RLIMIT_NPROC, clamp_value(policy.max_processes));
        if (error != 0) return error;
    }
    return 0;
}

void linux_watchdog(pid_t root_pid, Process* process, uint64_t timeout_ms) {
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::milliseconds(timeout_ms);
    while (!process->watchdog_stop.load(std::memory_order_acquire)) {
        if (std::chrono::steady_clock::now() >= deadline) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    if (process->watchdog_stop.load(std::memory_order_acquire)) return;
    if (::kill(root_pid, 0) != 0 && errno == ESRCH) return;
    process->wall_timed_out.store(true, std::memory_order_release);
    process->termination_reason.store(NRQ_ISO_REASON_WALL_TIMEOUT,
                                      std::memory_order_release);
    (void)::kill(-root_pid, SIGKILL);
    (void)::kill(root_pid, SIGKILL);
    (void)nirq::isolation::emit_event(
        "runtime.isolation_limit_exceeded", "denied", "wall_timeout",
        "process.isolated", process->audit_resource.c_str(), "isolation", 124);
}

int32_t spawn_command(const Command* input,
                      const nirq::isolation::Policy* policy,
                      void** out_process) {
    if (out_process == nullptr) return ERROR_INVALID_PARAMETER;
    *out_process = nullptr;
    if (input == nullptr) return ERROR_INVALID_PARAMETER;
    const bool isolated = policy != nullptr;
    Command isolated_command;
    const Command* command = input;
    std::string audit_resource;
    try {
        if (isolated) {
            isolated_command = *input;
            isolated_command.inherit_env =
                policy->env_mode == NRQ_ISO_ENV_INHERIT;
            command = &isolated_command;
        }
        audit_resource = command->program;
    } catch (...) {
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
    }

    std::vector<std::string> env_entries;
    std::vector<std::string> argv_storage;
    std::vector<char*> argv;
    std::vector<char*> envp;
    int executable_fd = -1;
    std::string working_dir;

    try {
        if (command->has_working_dir) working_dir = command->working_dir;
        build_environment(*command, env_entries);
        if (isolated) {
            std::string reason;
            if (!validate_launch_paths_linux(*command, env_entries, *policy,
                                             reason)) {
                (void)nirq::isolation::emit_event(
                    "runtime.isolation_policy_denied", "denied",
                    reason.c_str(), "process.isolated",
                    audit_resource.c_str(), "isolation", 0);
                return -NRQ_ISO_ERR_DENIED;
            }
            const int32_t emit_status = nirq::isolation::emit_event(
                "runtime.isolation_launch", "transition", "launching",
                "process.isolated", audit_resource.c_str(), "isolation", 0);
            if (nirq::isolation::audit_blocks(emit_status)) {
                return -NRQ_ISO_ERR_AUDIT;
            }
        }
        const int32_t resolve_status = open_program(
            command->program, env_entries, working_dir, executable_fd);
        if (resolve_status != 0) {
            if (isolated) {
                (void)nirq::isolation::emit_event(
                    "runtime.isolation_launch_failed", "failure",
                    "resolve_failed", "process.isolated",
                    audit_resource.c_str(), "isolation", resolve_status);
            }
            return resolve_status;
        }
        argv_storage.reserve(command->args.size() + 1);
        argv_storage.push_back(command->program);
        for (const std::string& arg : command->args) argv_storage.push_back(arg);
        argv.reserve(argv_storage.size() + 1);
        for (std::string& item : argv_storage) argv.push_back(item.data());
        argv.push_back(nullptr);
        envp.reserve(env_entries.size() + 1);
        for (std::string& item : env_entries) envp.push_back(item.data());
        envp.push_back(nullptr);
    } catch (...) {
        close_fd(executable_fd);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    StreamSetup stdin_setup, stdout_setup, stderr_setup;
    int32_t stream_error =
        setup_stream(command->stdio[0], true, 0, nullptr, stdin_setup);
    if (stream_error == 0) {
        stream_error = setup_stream(command->stdio[1], false, 1,
                                    &command->output_file[1], stdout_setup);
    }
    if (stream_error == 0) {
        stream_error = setup_stream(command->stdio[2], false, 2,
                                    &command->output_file[2], stderr_setup);
    }
    if (stream_error != 0) {
        close_fd(executable_fd);
        cleanup_stream(stdin_setup);
        cleanup_stream(stdout_setup);
        cleanup_stream(stderr_setup);
        if (isolated) {
            (void)nirq::isolation::emit_event(
                "runtime.isolation_launch_failed", "failure", "stdio_setup",
                "process.isolated", audit_resource.c_str(), "isolation",
                stream_error);
        }
        return stream_error;
    }

    for (int which = 0; which < 3; ++which) {
        StreamSetup& setup = which == 0 ? stdin_setup
                                        : (which == 1 ? stdout_setup
                                                      : stderr_setup);
        if (!setup.child_owned) {
            if (::fcntl(setup.child_fd, F_GETFD) == -1) {
                const int replacement = open_dev_null(which == 0);
                if (replacement < 0) {
                    stream_error = nirq::posix::win32_from_last_errno();
                    close_fd(executable_fd);
                    cleanup_stream(stdin_setup);
                    cleanup_stream(stdout_setup);
                    cleanup_stream(stderr_setup);
                    return stream_error;
                }
                setup.child_fd = replacement;
                setup.child_owned = true;
            }
        }
    }

    int error_pipe[2] = {-1, -1};
    if (::pipe2(error_pipe, O_CLOEXEC) != 0) {
        stream_error = nirq::posix::win32_from_last_errno();
        close_fd(executable_fd);
        cleanup_stream(stdin_setup);
        cleanup_stream(stdout_setup);
        cleanup_stream(stderr_setup);
        return stream_error;
    }

    const pid_t pid = ::fork();
    if (pid < 0) {
        stream_error = nirq::posix::win32_from_last_errno();
        ::close(error_pipe[0]);
        ::close(error_pipe[1]);
        close_fd(executable_fd);
        cleanup_stream(stdin_setup);
        cleanup_stream(stdout_setup);
        cleanup_stream(stderr_setup);
        return stream_error;
    }

    if (pid == 0) {
        ::close(error_pipe[0]);
        if (stdin_setup.parent_fd >= 0) ::close(stdin_setup.parent_fd);
        if (stdout_setup.parent_fd >= 0) ::close(stdout_setup.parent_fd);
        if (stderr_setup.parent_fd >= 0) ::close(stderr_setup.parent_fd);
        if (isolated) {
            const int isolation_error = apply_linux_isolation(*policy);
            if (isolation_error != 0) {
                (void)::write(error_pipe[1], &isolation_error,
                              sizeof(isolation_error));
                ::_exit(127);
            }
        }
        if (!working_dir.empty() && ::chdir(working_dir.c_str()) != 0) {
            const int error = errno;
            const int reported =
                (error == ENOENT || error == ENOTDIR)
                    ? -static_cast<int>(ERROR_DIRECTORY)
                    : error;
            (void)::write(error_pipe[1], &reported, sizeof(reported));
            ::_exit(127);
        }
        const int child_fds[3] = {stdin_setup.child_fd, stdout_setup.child_fd,
                                  stderr_setup.child_fd};
        for (int which = 0; which < 3; ++which) {
            if (child_fds[which] != which) {
                if (::dup2(child_fds[which], which) < 0) {
                    const int error = errno;
                    (void)::write(error_pipe[1], &error, sizeof(error));
                    ::_exit(127);
                }
            }
        }
        for (int which = 0; which < 3; ++which) {
            if (child_fds[which] > 2) ::close(child_fds[which]);
        }
        ::execveat(executable_fd, "", argv.data(), envp.data(), AT_EMPTY_PATH);
        int error = errno;
        if (error == ENOENT) {
            (void)::fcntl(executable_fd, F_SETFD, 0);
            ::execveat(executable_fd, "", argv.data(), envp.data(),
                       AT_EMPTY_PATH);
            error = errno;
        }
        (void)::write(error_pipe[1], &error, sizeof(error));
        ::_exit(127);
    }

    close_fd(executable_fd);
    ::close(error_pipe[1]);
    if (stdin_setup.child_owned) close_fd(stdin_setup.child_fd);
    if (stdout_setup.child_owned) close_fd(stdout_setup.child_fd);
    if (stderr_setup.child_owned) close_fd(stderr_setup.child_fd);

    int32_t exec_error = 0;
    int child_errno = 0;
    size_t got = 0;
    while (got < sizeof(child_errno)) {
        const ssize_t n = ::read(error_pipe[0],
                                 reinterpret_cast<char*>(&child_errno) + got,
                                 sizeof(child_errno) - got);
        if (n > 0) {
            got += static_cast<size_t>(n);
            continue;
        }
        if (n < 0 && errno == EINTR) continue;
        break;
    }
    ::close(error_pipe[0]);
    if (got == sizeof(child_errno)) {
        while (::waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
        }
        exec_error = child_errno < 0
                         ? static_cast<int32_t>(-child_errno)
                         : nirq::posix::win32_from_errno(child_errno);
        cleanup_stream(stdin_setup);
        cleanup_stream(stdout_setup);
        cleanup_stream(stderr_setup);
        if (isolated) {
            (void)nirq::isolation::emit_event(
                "runtime.isolation_launch_failed", "failure", "exec_failed",
                "process.isolated", audit_resource.c_str(), "isolation",
                exec_error);
        }
        return status_from(exec_error);
    }
    if (got != 0) {
        while (::waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
        }
        cleanup_stream(stdin_setup);
        cleanup_stream(stdout_setup);
        cleanup_stream(stderr_setup);
        return ERROR_GEN_FAILURE;
    }

    auto* process = new (std::nothrow) Process();
    if (process == nullptr) {
        (void)::kill(-pid, SIGKILL);
        (void)::kill(pid, SIGKILL);
        while (::waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {
        }
        cleanup_stream(stdin_setup);
        cleanup_stream(stdout_setup);
        cleanup_stream(stderr_setup);
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    process->pid = pid;
    process->root_process_id = static_cast<uint64_t>(pid);
    process->stdin_fd = stdin_setup.parent_fd;
    process->stdout_fd = stdout_setup.parent_fd;
    process->stderr_fd = stderr_setup.parent_fd;
    stdin_setup.parent_fd = -1;
    stdout_setup.parent_fd = -1;
    stderr_setup.parent_fd = -1;
    process->stdout_streaming = command->stdio[1] == 3;
    process->stderr_streaming = command->stdio[2] == 3;
    process->stdout_spool.fd = stdout_setup.spool.fd;
    process->stderr_spool.fd = stderr_setup.spool.fd;
    stdout_setup.spool.fd = -1;
    stderr_setup.spool.fd = -1;
    process->isolated = isolated;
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

    try {
        if (process->stdout_fd >= 0) {
            process->stdout_thread = std::thread(
                reader_loop, process->stdout_fd, process, false);
            process->stdout_thread_started = true;
        }
        if (process->stderr_fd >= 0) {
            process->stderr_thread = std::thread(
                reader_loop, process->stderr_fd, process, true);
            process->stderr_thread_started = true;
        }
    } catch (...) {
        (void)::kill(-process->pid, SIGKILL);
        (void)::kill(process->pid, SIGKILL);
        bool running = false;
        update_status_locked(process, true, &running);
        nrq_process_free(process);
        return ERROR_NOT_ENOUGH_MEMORY;
    }

    if (isolated && policy->wall_timeout_ms > 0) {
        try {
            process->watchdog_thread = std::thread(
                linux_watchdog, pid, process, policy->wall_timeout_ms);
            process->watchdog_thread_started = true;
        } catch (...) {
            nrq_process_close(process);
            nrq_process_free(process);
            (void)nirq::isolation::emit_event(
                "runtime.isolation_launch_failed", "failure",
                "watchdog_thread_failed", "process.isolated",
                audit_resource.c_str(), "isolation", ERROR_NOT_ENOUGH_MEMORY);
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
    if (!valid_utf8(program)) return ERROR_INVALID_PARAMETER;
    try {
        auto* command = new Command();
        command->program = program;
        *out_command = command;
    } catch (...) {
        return ERROR_NOT_ENOUGH_MEMORY;
    }
    return 0;
}

int32_t nrq_process_command_add_arg(void* handle, const char* arg) {
    if (handle == nullptr || arg == nullptr) return ERROR_INVALID_PARAMETER;
    if (!valid_utf8(arg)) return ERROR_INVALID_PARAMETER;
    auto* command = static_cast<Command*>(handle);
    try {
        command->args.push_back(arg);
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
    if (!valid_utf8(directory)) return ERROR_INVALID_PARAMETER;
    try {
        command->working_dir = directory;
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
    if (!valid_utf8(name)) return ERROR_INVALID_PARAMETER;
    auto* command = static_cast<Command*>(handle);
    try {
        std::string env_name = name;
        if (!valid_env_name(env_name)) return ERROR_INVALID_PARAMETER;
        EnvOp op;
        op.name = std::move(env_name);
        op.value = valid_utf8(value) ? value : "";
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
    if (!valid_utf8(name)) return ERROR_INVALID_PARAMETER;
    auto* command = static_cast<Command*>(handle);
    try {
        std::string env_name = name;
        if (!valid_env_name(env_name)) return ERROR_INVALID_PARAMETER;
        EnvOp op;
        op.name = std::move(env_name);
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
    if (!valid_utf8(path)) return ERROR_INVALID_PARAMETER;
    auto* command = static_cast<Command*>(handle);
    try {
        command->output_file[stream] = path;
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
    return spawn_command(static_cast<const Command*>(handle), nullptr, out_process);
}

int32_t nrq_process_spawn_isolated(void* handle, void* policy, void** out_process) {
    if (handle == nullptr || policy == nullptr) return -NRQ_ISO_ERR_INVALID;
    return spawn_command(static_cast<const Command*>(handle),
                         static_cast<const nirq::isolation::Policy*>(policy),
                         out_process);
}

int32_t nrq_process_wait(void* handle) {
    if (handle == nullptr) return ERROR_INVALID_PARAMETER;
    auto* process = static_cast<Process*>(handle);
    std::lock_guard<std::mutex> lock(process->state_mutex);
    bool running = false;
    return update_status_locked(process, true, &running);
}

// Linux source mirror for the bounded wait ABI. Not validated on Linux (see
// TODO_FOR_LINUX.md): it polls waitpid(WNOHANG) and sleeps between polls.
int32_t nrq_process_wait_timeout(void* handle, int64_t timeout_ms,
                                 int32_t* out_timed_out) {
    if (out_timed_out != nullptr) *out_timed_out = 0;
    if (handle == nullptr || timeout_ms < -1) return ERROR_INVALID_PARAMETER;
    auto* process = static_cast<Process*>(handle);
    const auto deadline =
        timeout_ms < 0 ? std::chrono::steady_clock::time_point::max()
                       : std::chrono::steady_clock::now() +
                             std::chrono::milliseconds(timeout_ms);
    for (;;) {
        {
            std::lock_guard<std::mutex> lock(process->state_mutex);
            bool running = false;
            const int32_t status =
                update_status_locked(process, false, &running);
            if (status != 0) return status;
            if (!running) {
                return update_status_locked(process, true, &running);
            }
        }
        if (timeout_ms >= 0 &&
            std::chrono::steady_clock::now() >= deadline) {
            if (out_timed_out != nullptr) *out_timed_out = 1;
            return 0;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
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
    if (process->exited || process->pid <= 0) return 0;
    bool running = false;
    const int32_t status = update_status_locked(process, false, &running);
    if (status != 0) return status;
    if (!running) return 0;
    process->terminated = true;
    if (process->isolated &&
        process->termination_reason.load(std::memory_order_acquire) ==
            NRQ_ISO_REASON_NONE) {
        process->termination_reason.store(NRQ_ISO_REASON_TERMINATED,
                                          std::memory_order_release);
    }
    if (::kill(process->pid, SIGKILL) != 0 && errno != ESRCH) {
        return status_from(nirq::posix::win32_from_last_errno());
    }
    if (out_requested != nullptr) *out_requested = 1;
    return 0;
}

// Isolated processes call setsid() before exec, so their PID is also the
// process-group ID. Tree termination signals the whole group; the
// non-isolated path keeps direct-child termination behavior.
int32_t nrq_process_terminate_tree(void* handle, int32_t* out_requested) {
    if (out_requested != nullptr) *out_requested = 0;
    if (handle == nullptr) return ERROR_INVALID_PARAMETER;
    auto* process = static_cast<Process*>(handle);
    std::lock_guard<std::mutex> lock(process->state_mutex);
    if (process->exited || process->pid <= 0) return 0;
    bool running = false;
    const int32_t status = update_status_locked(process, false, &running);
    if (status != 0) return status;
    if (!running) return 0;
    if (!process->isolated) {
        process->terminated = true;
        if (::kill(process->pid, SIGKILL) != 0 && errno != ESRCH) {
            return status_from(nirq::posix::win32_from_last_errno());
        }
        if (out_requested != nullptr) *out_requested = 1;
        return 0;
    }
    process->terminated = true;
    if (process->termination_reason.load(std::memory_order_acquire) ==
        NRQ_ISO_REASON_NONE) {
        process->termination_reason.store(NRQ_ISO_REASON_TERMINATED,
                                          std::memory_order_release);
    }
    if (::kill(-process->pid, SIGKILL) != 0 && errno != ESRCH) {
        return status_from(nirq::posix::win32_from_last_errno());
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
    if (process->stdin_fd < 0) return ERROR_INVALID_HANDLE;
    int32_t error = 0;
    if (!write_all_no_sigpipe(process->stdin_fd, data,
                              static_cast<size_t>(len), error)) {
        return error;
    }
    return 0;
}

// Linux source mirror for the bounded stdin write ABI. Not validated on Linux
// (see TODO_FOR_LINUX.md): uses O_NONBLOCK plus poll() under stdin_mutex and
// restores the flags before returning.
int32_t nrq_process_write_stdin_timeout(void* handle, const void* data,
                                        int64_t len, int64_t timeout_ms,
                                        int64_t* out_written,
                                        int32_t* out_timed_out) {
    if (out_written != nullptr) *out_written = 0;
    if (out_timed_out != nullptr) *out_timed_out = 0;
    if (handle == nullptr || len < 0 || (len > 0 && data == nullptr) ||
        timeout_ms < -1) {
        return ERROR_INVALID_PARAMETER;
    }
    auto* process = static_cast<Process*>(handle);
    std::lock_guard<std::mutex> lock(process->stdin_mutex);
    if (process->stdin_fd < 0) return ERROR_INVALID_HANDLE;
    if (len == 0) return 0;
    if (timeout_ms < 0) {
        int32_t error = 0;
        if (!write_all_no_sigpipe(process->stdin_fd, data,
                                  static_cast<size_t>(len), error)) {
            return error;
        }
        if (out_written != nullptr) *out_written = len;
        return 0;
    }
    const int flags = ::fcntl(process->stdin_fd, F_GETFL);
    if (flags < 0) {
        return status_from(nirq::posix::win32_from_last_errno());
    }
    if (::fcntl(process->stdin_fd, F_SETFL, flags | O_NONBLOCK) < 0) {
        return status_from(nirq::posix::win32_from_last_errno());
    }
    sigset_t blocked;
    sigset_t previous;
    sigemptyset(&blocked);
    sigaddset(&blocked, SIGPIPE);
    const bool masked =
        ::pthread_sigmask(SIG_BLOCK, &blocked, &previous) == 0;
    const auto* bytes = static_cast<const uint8_t*>(data);
    size_t total = 0;
    int32_t result = 0;
    const auto deadline = std::chrono::steady_clock::now() +
                          std::chrono::milliseconds(timeout_ms);
    while (total < static_cast<size_t>(len)) {
        const ssize_t written =
            ::write(process->stdin_fd, bytes + total,
                    static_cast<size_t>(len) - total);
        if (written > 0) {
            total += static_cast<size_t>(written);
            continue;
        }
        if (written < 0 && errno == EINTR) continue;
        if (written < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            const auto now = std::chrono::steady_clock::now();
            if (now >= deadline) {
                if (out_timed_out != nullptr) *out_timed_out = 1;
                break;
            }
            const auto remaining =
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    deadline - now)
                    .count();
            pollfd entry{};
            entry.fd = process->stdin_fd;
            entry.events = POLLOUT;
            const int polled = ::poll(
                &entry, 1, remaining > 0 ? static_cast<int>(remaining) : 0);
            if (polled > 0) continue;
            if (polled == 0) {
                if (out_timed_out != nullptr) *out_timed_out = 1;
                break;
            }
            if (errno == EINTR) continue;
            result = status_from(nirq::posix::win32_from_last_errno());
            break;
        }
        if (written == 0) {
            result = ERROR_WRITE_FAULT;
        } else if (errno == EPIPE) {
            result = ERROR_BROKEN_PIPE;
        } else {
            result = status_from(nirq::posix::win32_from_last_errno());
        }
        break;
    }
    if (masked) ::pthread_sigmask(SIG_SETMASK, &previous, nullptr);
    ::fcntl(process->stdin_fd, F_SETFL, flags);
    if (out_written != nullptr) *out_written = static_cast<int64_t>(total);
    return result;
}

int32_t nrq_process_close_stdin(void* handle) {
    if (handle == nullptr) return ERROR_INVALID_PARAMETER;
    auto* process = static_cast<Process*>(handle);
    std::lock_guard<std::mutex> lock(process->stdin_mutex);
    if (process->stdin_fd < 0) return 0;
    if (::close(process->stdin_fd) != 0) {
        const int32_t error = status_from(nirq::posix::win32_from_last_errno());
        process->stdin_fd = -1;
        return error;
    }
    process->stdin_fd = -1;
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
    if (current_spool.fd < 0) return ERROR_INVALID_HANDLE;
    void* buffer = std::malloc(take);
    if (buffer == nullptr) return ERROR_NOT_ENOUGH_MEMORY;
    size_t got_total = 0;
    while (got_total < take) {
        const uint64_t position = current_consumed + got_total;
        const ssize_t got = ::pread(
            current_spool.fd, static_cast<char*>(buffer) + got_total,
            take - got_total, static_cast<off_t>(position));
        if (got < 0) {
            if (errno == EINTR) continue;
            const int32_t error = nirq::posix::win32_from_last_errno();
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
        bool running = false;
        result = update_status_locked(process, false, &running);
        if (result == 0 && running && process->pid > 0) {
            process->terminated = true;
            if (process->isolated &&
                process->termination_reason.load(std::memory_order_acquire) ==
                    NRQ_ISO_REASON_NONE) {
                process->termination_reason.store(NRQ_ISO_REASON_TERMINATED,
                                                  std::memory_order_release);
            }
            if (process->isolated) {
                (void)::kill(-process->pid, SIGKILL);
            }
            if (::kill(process->pid, SIGKILL) != 0 && errno != ESRCH) {
                result = status_from(nirq::posix::win32_from_last_errno());
            } else {
                result = update_status_locked(process, true, &running);
            }
        }
    }
    return result;
}

void nrq_process_free(void* handle) {
    if (handle == nullptr) return;
    auto* process = static_cast<Process*>(handle);
    nrq_process_close(process);
    if (process->watchdog_thread_started) {
        process->watchdog_stop.store(true, std::memory_order_release);
        process->watchdog_thread.join();
        process->watchdog_thread_started = false;
    }
    close_fd(process->stdout_spool.fd);
    close_fd(process->stderr_spool.fd);
    if (process->isolated) {
        (void)nirq::isolation::emit_event(
            "runtime.isolation_cleanup", "success", "released",
            "process.isolated", process->audit_resource.c_str(), "isolation",
            process->exit_code);
    }
    delete process;
}

int32_t nrq_process_current_executable(void** out_path) {
    if (out_path == nullptr) return ERROR_INVALID_PARAMETER;
    *out_path = nullptr;
    size_t size = 256;
    std::string buffer;
    for (;;) {
        try {
            buffer.resize(size);
        } catch (...) {
            return ERROR_NOT_ENOUGH_MEMORY;
        }
        const ssize_t length =
            ::readlink("/proc/self/exe", buffer.data(), buffer.size());
        if (length < 0) {
            return status_from(nirq::posix::win32_from_last_errno());
        }
        if (static_cast<size_t>(length) < buffer.size()) {
            buffer.resize(static_cast<size_t>(length));
            break;
        }
        if (size >= 1u << 20) return ERROR_INSUFFICIENT_BUFFER;
        size *= 2;
    }
    char* copy = nirq::posix::duplicate_cstr(buffer.data(), buffer.size());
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
    const std::string text = nirq::posix::win32_error_text(code);
    char* copy = nirq::posix::duplicate_cstr(text.data(), text.size());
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
    if (process->exited || process->pid <= 0) return false;
    if (process->termination_reason.load(std::memory_order_acquire) ==
        NRQ_ISO_REASON_NONE) {
        process->termination_reason.store(NRQ_ISO_REASON_CAPABILITY_REVOKED,
                                          std::memory_order_release);
    }
    bool terminated = false;
    if (process->isolated) {
        terminated = ::kill(-process->pid, SIGKILL) == 0 || errno == ESRCH;
    }
    if (::kill(process->pid, SIGKILL) == 0 || errno == ESRCH) {
        terminated = true;
    }
    if (terminated && out_requested != nullptr) *out_requested = 1;
    (void)emit_event("runtime.isolation_capability_revoked", "denied",
                     "revoked", "process.isolated",
                     process->audit_resource.c_str(), "isolation", 125);
    return terminated;
}

}  // namespace nirq::isolation
