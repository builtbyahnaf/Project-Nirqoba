#include "nirqoba/Driver/ProcessRunner.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

#include <thread>
#include <vector>
#include <string>

namespace nirq {
using namespace std;
namespace {

#ifdef _WIN32
// Converts a UTF-8 string to UTF-16 wstring for Win32 API calls.
static wstring to_wstring(const string& str) {
  if (str.empty()) return {};
  int size_needed = MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), nullptr, 0);
  if (size_needed <= 0) return {};
  wstring result(size_needed, 0);
  MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), &result[0], size_needed);
  return result;
}

// Converts a UTF-16 string back to UTF-8.
static string to_string(const wchar_t* wstr, size_t length) {
  if (length == 0 || !wstr) return {};
  int size_needed = WideCharToMultiByte(CP_UTF8, 0, wstr, static_cast<int>(length), nullptr, 0, nullptr, nullptr);
  if (size_needed <= 0) return {};
  string result(size_needed, 0);
  WideCharToMultiByte(CP_UTF8, 0, wstr, static_cast<int>(length), &result[0], size_needed, nullptr, nullptr);
  return result;
}

// Formats a command line argument according to the Microsoft CommandLineToArgvW rules:
// - Arguments with whitespace or quotes must be enclosed in quotes.
// - Backslashes immediately preceding a double quote must be doubled.
// - Trailing backslashes before the closing quote must also be doubled.
static wstring quote_argument(const wstring& arg) {
  if (arg.empty()) {
    return L"\"\"";
  }

  bool needs_quotes = false;
  for (wchar_t c : arg) {
    if (c == L' ' || c == L'\t' || c == L'\n' || c == L'\v' || c == L'\"') {
      needs_quotes = true;
      break;
    }
  }

  if (!needs_quotes) {
    return arg;
  }

  wstring result = L"\"";
  size_t num_backslashes = 0;

  for (wchar_t c : arg) {
    if (c == L'\\') {
      ++num_backslashes;
    } else if (c == L'\"') {
      // 2N + 1 backslashes before quote
      result.append(num_backslashes * 2 + 1, L'\\');
      result.push_back(L'\"');
      num_backslashes = 0;
    } else {
      result.append(num_backslashes, L'\\');
      num_backslashes = 0;
      result.push_back(c);
    }
  }

  // 2N backslashes before closing quote
  result.append(num_backslashes * 2, L'\\');
  result.push_back(L'\"');
  return result;
}
#else
bool set_cloexec(int fd, bool on) {
  const int flags = ::fcntl(fd, F_GETFD);
  if (flags < 0) return false;
  const int updated = on ? (flags | FD_CLOEXEC) : (flags & ~FD_CLOEXEC);
  return ::fcntl(fd, F_SETFD, updated) == 0;
}

bool set_nonblocking(int fd) {
  const int flags = ::fcntl(fd, F_GETFL);
  if (flags < 0) return false;
  return ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

bool make_pipe(int fds[2], bool cloexec_both) {
  int raw[2] = {-1, -1};
#if defined(__linux__)
  if (::pipe2(raw, O_CLOEXEC) != 0) return false;
#else
  if (::pipe(raw) != 0) return false;
  if (!set_cloexec(raw[0], true) || !set_cloexec(raw[1], true)) {
    ::close(raw[0]);
    ::close(raw[1]);
    return false;
  }
#endif
  if (!cloexec_both) {
    // The write end must survive dup2 into the child's stdout/stderr; it is
    // closed explicitly in the child after dup2. Keep read ends close-on-exec.
    if (!set_cloexec(raw[1], false)) {
      ::close(raw[0]);
      ::close(raw[1]);
      return false;
    }
  }
  fds[0] = raw[0];
  fds[1] = raw[1];
  return true;
}

bool executable_file(const string& path) {
  struct stat info {};
  if (::stat(path.c_str(), &info) != 0) return false;
  if (!S_ISREG(info.st_mode)) return false;
  return ::access(path.c_str(), X_OK) == 0;
}

// Resolves the executable before fork: paths with a separator stay as given;
// a name that is an executable sibling in the current directory is run as
// "./name"; otherwise PATH is searched like execvp.
string resolve_executable(const string& executable) {
  if (executable.find('/') != string::npos) return executable;
  if (executable_file(executable)) return "./" + executable;
  const char* path_env = ::getenv("PATH");
  if (path_env == nullptr) return executable;
  string path(path_env);
  size_t start = 0;
  while (true) {
    const size_t colon = path.find(':', start);
    string dir = colon == string::npos ? path.substr(start)
                                       : path.substr(start, colon - start);
    if (dir.empty()) dir = ".";
    string candidate =
        dir.back() == '/' ? dir + executable : dir + "/" + executable;
    if (executable_file(candidate)) return candidate;
    if (colon == string::npos) break;
    start = colon + 1;
  }
  return executable;
}

void write_all_async_safe(int fd, const void* data, size_t size) {
  const char* bytes = static_cast<const char*>(data);
  while (size > 0) {
    const ssize_t written = ::write(fd, bytes, size);
    if (written > 0) {
      bytes += written;
      size -= static_cast<size_t>(written);
    } else if (written < 0 && errno == EINTR) {
      continue;
    } else {
      break;
    }
  }
}

void drain_pipes(int stdout_fd, int stderr_fd, string& out, string& err) {
  int fds[2] = {stdout_fd, stderr_fd};
  string* sinks[2] = {&out, &err};
  bool open[2] = {true, true};
  set_nonblocking(fds[0]);
  set_nonblocking(fds[1]);

  while (open[0] || open[1]) {
    struct pollfd poll_fds[2] = {};
    int indices[2] = {-1, -1};
    nfds_t count = 0;
    for (int i = 0; i < 2; ++i) {
      if (!open[i]) continue;
      poll_fds[count].fd = fds[i];
      poll_fds[count].events = POLLIN;
      indices[count] = i;
      ++count;
    }
    const int ready = ::poll(poll_fds, count, -1);
    if (ready < 0) {
      if (errno == EINTR) continue;
      break;
    }
    for (nfds_t p = 0; p < count; ++p) {
      if (poll_fds[p].revents == 0) continue;
      const int i = indices[p];
      char buffer[8192];
      while (open[i]) {
        const ssize_t n = ::read(fds[i], buffer, sizeof(buffer));
        if (n > 0) {
          sinks[i]->append(buffer, static_cast<size_t>(n));
          continue;
        }
        if (n == 0) {
          open[i] = false;
          ::close(fds[i]);
          break;
        }
        if (errno == EINTR) continue;
        // EAGAIN/EWOULDBLOCK: no more bytes queued; wait for the next poll.
        if (errno == EAGAIN || errno == EWOULDBLOCK) break;
        open[i] = false;
        ::close(fds[i]);
        break;
      }
    }
  }
  for (int i = 0; i < 2; ++i) {
    if (open[i]) ::close(fds[i]);
  }
}
#endif

}  // namespace

ProcessResult run_process(const string& executable,
                          const vector<string>& arguments) {
  ProcessResult result;
#ifdef _WIN32
  // Create pipes for stdout/stderr redirection.
  SECURITY_ATTRIBUTES sa;
  sa.nLength = sizeof(SECURITY_ATTRIBUTES);
  sa.bInheritHandle = TRUE;
  sa.lpSecurityDescriptor = nullptr;

  HANDLE hChildRead = INVALID_HANDLE_VALUE;
  HANDLE hChildWrite = INVALID_HANDLE_VALUE;
  HANDLE hNullInput = INVALID_HANDLE_VALUE;
  HANDLE hInheritedInput = INVALID_HANDLE_VALUE;
  SECURITY_ATTRIBUTES sa_inherit{};
  HANDLE hErrorRead = INVALID_HANDLE_VALUE;
  HANDLE hErrorWrite = INVALID_HANDLE_VALUE;

  if (!CreatePipe(&hChildRead, &hChildWrite, &sa, 0)) {
    result.output = "Failed to create pipe for child process output";
    return result;
  }
  if (!CreatePipe(&hErrorRead, &hErrorWrite, &sa, 0)) {
    CloseHandle(hChildRead);
    CloseHandle(hChildWrite);
    result.output = "Failed to create pipe for child process error output";
    return result;
  }

  // Ensure read handles are not inherited by the child.
  SetHandleInformation(hChildRead, HANDLE_FLAG_INHERIT, 0);
  SetHandleInformation(hErrorRead, HANDLE_FLAG_INHERIT, 0);

  // Build the complete command line string.
  wstring cmdline = quote_argument(to_wstring(executable));
  for (const auto& arg : arguments) {
    cmdline += L" " + quote_argument(to_wstring(arg));
  }

  STARTUPINFOEXW si;
  ZeroMemory(&si, sizeof(si));
  si.StartupInfo.cb = sizeof(si);
  si.StartupInfo.dwFlags |= STARTF_USESTDHANDLES;
  si.StartupInfo.hStdOutput = hChildWrite;
  si.StartupInfo.hStdError = hErrorWrite;
  // The child's standard input is this driver's own, so a program launched by
  // `run` reads the console or pipe the driver was given and `input()` reaches
  // the terminal instead of meeting an invalid handle. A driver with no stdin of
  // its own passes the NUL device, which reads as end of input rather than as a
  // bad-handle failure.
  // STARTF_USESTDHANDLES requires inheritable handles, and the driver's own
  // console stdin is usually not inheritable. Duplicate it as inheritable for
  // the child and close the copy after CreateProcess; fall back to NUL when the
  // driver has no usable stdin.
  sa_inherit = sa;
  HANDLE stdin_source = GetStdHandle(STD_INPUT_HANDLE);
  if (stdin_source != nullptr && stdin_source != INVALID_HANDLE_VALUE &&
      DuplicateHandle(GetCurrentProcess(), stdin_source, GetCurrentProcess(),
                      &hInheritedInput, 0, TRUE, DUPLICATE_SAME_ACCESS)) {
    si.StartupInfo.hStdInput = hInheritedInput;
  } else {
    hNullInput = CreateFileW(L"NUL", GENERIC_READ,
                             FILE_SHARE_READ | FILE_SHARE_WRITE, &sa_inherit,
                             OPEN_EXISTING, 0, nullptr);
    si.StartupInfo.hStdInput = hNullInput;
  }
  if (si.StartupInfo.hStdInput == nullptr ||
      si.StartupInfo.hStdInput == INVALID_HANDLE_VALUE) {
    CloseHandle(hChildRead);
    CloseHandle(hChildWrite);
    CloseHandle(hErrorRead);
    CloseHandle(hErrorWrite);
    result.launched = false;
    result.exit_code = -1;
    result.output = "Failed to prepare child standard input";
    return result;
  }

  // Restrict inheritance to the three child standard handles instead of
  // handing every inheritable handle in the compiler process to the child.
  // If the attribute list cannot be prepared, fail closed rather than falling
  // back to unrestricted inheritance.
  SIZE_T attr_size = 0;
  InitializeProcThreadAttributeList(nullptr, 1, 0, &attr_size);
  vector<BYTE> attr_storage;
  LPPROC_THREAD_ATTRIBUTE_LIST attr_list = nullptr;
  bool attr_ready = false;
  // Must outlive CreateProcessW: the attribute list references this buffer
  // until the list is deleted.
  HANDLE inherited_handles[3] = {si.StartupInfo.hStdInput, hChildWrite,
                                 hErrorWrite};
  if (attr_size > 0) {
    try {
      attr_storage.resize(attr_size);
    } catch (...) {
      attr_storage.clear();
    }
    if (!attr_storage.empty()) {
      attr_list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(
          attr_storage.data());
      if (InitializeProcThreadAttributeList(attr_list, 1, 0, &attr_size)) {
        if (UpdateProcThreadAttribute(
                attr_list, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                inherited_handles, sizeof(inherited_handles), nullptr,
                nullptr)) {
          attr_ready = true;
        } else {
          DeleteProcThreadAttributeList(attr_list);
        }
      }
    }
  }
  if (!attr_ready) {
    CloseHandle(hChildRead);
    CloseHandle(hChildWrite);
    CloseHandle(hErrorRead);
    CloseHandle(hErrorWrite);
    if (hNullInput != INVALID_HANDLE_VALUE) CloseHandle(hNullInput);
    if (hInheritedInput != INVALID_HANDLE_VALUE) CloseHandle(hInheritedInput);
    result.launched = false;
    result.exit_code = -1;
    result.output = "Failed to restrict child handle inheritance";
    return result;
  }
  si.lpAttributeList = attr_list;

  PROCESS_INFORMATION pi;
  ZeroMemory(&pi, sizeof(pi));

  vector<wchar_t> cmdline_buf(cmdline.begin(), cmdline.end());
  cmdline_buf.push_back(L'\0');

  BOOL success = CreateProcessW(
      // A non-null application name disables PATH lookup. The command line's
      // first token is the quoted executable, so leaving this null lets the
      // system resolve commands such as `cl.exe` through PATH.
      nullptr,
      cmdline_buf.data(),
      nullptr,
      nullptr,
      TRUE,  // inherit only the handles named in the attribute list
      EXTENDED_STARTUPINFO_PRESENT,
      nullptr,
      nullptr,
      &si.StartupInfo,
      &pi);
  DeleteProcThreadAttributeList(attr_list);

  // Close the write ends in the parent so EOF can be read from both pipes.
  CloseHandle(hChildWrite);
  CloseHandle(hErrorWrite);
  if (hNullInput != INVALID_HANDLE_VALUE) CloseHandle(hNullInput);
  if (hInheritedInput != INVALID_HANDLE_VALUE) CloseHandle(hInheritedInput);

  if (!success) {
    CloseHandle(hChildRead);
    CloseHandle(hErrorRead);
    result.launched = false;
    result.exit_code = -1;
    DWORD err = GetLastError();
    result.output = "CreateProcessW failed with error " + std::to_string(err);
    return result;
  }

  result.launched = true;

  // Both pipes are drained at the same time. A child that writes more than a
  // pipe buffer of error output while its standard output is being read would
  // otherwise block forever on the full pipe, so the error side is read by its
  // own thread and joined once the output side has reached EOF.
  std::thread error_reader([&]() {
    char error_buffer[4096];
    DWORD error_read = 0;
    while (ReadFile(hErrorRead, error_buffer, sizeof(error_buffer), &error_read,
                    nullptr) &&
           error_read > 0) {
      result.error_output.append(error_buffer, error_read);
    }
  });
  // Destroying a joinable std::thread calls std::terminate. A throwing append
  // must not take the process down with it, so the join is guaranteed on every
  // exit path.
  struct JoinOnExit {
    std::thread& thread;
    ~JoinOnExit() {
      if (thread.joinable()) thread.join();
    }
  } join_on_exit{error_reader};

  char buffer[4096];
  DWORD bytes_read = 0;
  while (ReadFile(hChildRead, buffer, sizeof(buffer), &bytes_read, nullptr) && bytes_read > 0) {
    result.output.append(buffer, bytes_read);
  }
  CloseHandle(hChildRead);
  error_reader.join();
  CloseHandle(hErrorRead);

  // Wait for child process termination.
  WaitForSingleObject(pi.hProcess, INFINITE);

  DWORD exit_code = 0;
  if (GetExitCodeProcess(pi.hProcess, &exit_code)) {
    result.exit_code = static_cast<int>(exit_code);
  } else {
    result.exit_code = -1;
  }

  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
#else
  const string resolved = resolve_executable(executable);

  int stdout_pipe[2] = {-1, -1};
  int stderr_pipe[2] = {-1, -1};
  int error_pipe[2] = {-1, -1};
  if (!make_pipe(stdout_pipe, false)) {
    result.output = "Failed to create pipe for child process output: " +
                    string(strerror(errno));
    return result;
  }
  if (!make_pipe(stderr_pipe, false)) {
    const int saved = errno;
    ::close(stdout_pipe[0]);
    ::close(stdout_pipe[1]);
    result.output = "Failed to create pipe for child process error output: " +
                    string(strerror(saved));
    return result;
  }
  // The error-report pipe keeps FD_CLOEXEC on both ends: a successful execve
  // closes the write end unconditionally, while a failed execve writes errno
  // before _exit.
  if (!make_pipe(error_pipe, true)) {
    const int saved = errno;
    ::close(stdout_pipe[0]);
    ::close(stdout_pipe[1]);
    ::close(stderr_pipe[0]);
    ::close(stderr_pipe[1]);
    result.output = "Failed to create pipe for child process startup: " +
                    string(strerror(saved));
    return result;
  }

  vector<string> argv_storage;
  argv_storage.reserve(arguments.size() + 1);
  argv_storage.push_back(resolved);
  for (const string& arg : arguments) argv_storage.push_back(arg);
  vector<char*> argv;
  argv.reserve(argv_storage.size() + 1);
  for (string& arg : argv_storage) argv.push_back(arg.data());
  argv.push_back(nullptr);

  const pid_t pid = ::fork();
  if (pid < 0) {
    const int saved = errno;
    ::close(stdout_pipe[0]);
    ::close(stdout_pipe[1]);
    ::close(stderr_pipe[0]);
    ::close(stderr_pipe[1]);
    ::close(error_pipe[0]);
    ::close(error_pipe[1]);
    result.output = "Failed to launch '" + executable + "': fork failed: " +
                    string(strerror(saved));
    result.exit_code = -1;
    return result;
  }

  if (pid == 0) {
    // Child: only async-signal-safe calls from here to execve.
    ::close(stdout_pipe[0]);
    ::close(stderr_pipe[0]);
    ::close(error_pipe[0]);

    if (::dup2(stdout_pipe[1], STDOUT_FILENO) < 0 ||
        ::dup2(stderr_pipe[1], STDERR_FILENO) < 0) {
      const int err = errno;
      write_all_async_safe(error_pipe[1], &err, sizeof(err));
      ::_exit(127);
    }
    if (stdout_pipe[1] != STDOUT_FILENO) ::close(stdout_pipe[1]);
    if (stderr_pipe[1] != STDERR_FILENO) ::close(stderr_pipe[1]);

    ::execve(resolved.c_str(), argv.data(), environ);
    const int err = errno;
    write_all_async_safe(error_pipe[1], &err, sizeof(err));
    ::_exit(127);
  }

  // Parent.
  ::close(stdout_pipe[1]);
  ::close(stderr_pipe[1]);
  ::close(error_pipe[1]);

  int child_errno = 0;
  size_t received = 0;
  while (received < sizeof(child_errno)) {
    const ssize_t n =
        ::read(error_pipe[0], reinterpret_cast<char*>(&child_errno) + received,
               sizeof(child_errno) - received);
    if (n > 0) {
      received += static_cast<size_t>(n);
    } else if (n < 0 && errno == EINTR) {
      continue;
    } else {
      break;
    }
  }
  ::close(error_pipe[0]);

  if (received == sizeof(child_errno)) {
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    ::close(stdout_pipe[0]);
    ::close(stderr_pipe[0]);
    result.launched = false;
    result.exit_code = -1;
    result.output = "Failed to launch '" + executable +
                    "': " + string(strerror(child_errno));
    return result;
  }

  result.launched = true;
  drain_pipes(stdout_pipe[0], stderr_pipe[0], result.output,
              result.error_output);

  int status = 0;
  pid_t waited = 0;
  do {
    waited = ::waitpid(pid, &status, 0);
  } while (waited < 0 && errno == EINTR);

  if (waited != pid) {
    result.exit_code = -1;
  } else if (WIFEXITED(status)) {
    result.exit_code = WEXITSTATUS(status);
  } else if (WIFSIGNALED(status)) {
    result.exit_code = 128 + WTERMSIG(status);
  } else {
    result.exit_code = -1;
  }
#endif
  return result;
}

}  // namespace nirq
