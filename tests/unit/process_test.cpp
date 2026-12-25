#include "test_harness.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include "win32_errors_linux.h"
#include <csignal>
#include <unistd.h>
#if defined(__linux__)
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#endif
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "nirqoba/runtime/env.h"
#include "nirqoba/runtime/process.h"

using namespace std;

#if defined(_WIN32) && defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
extern "C" void nrq_debug_process_set_fail_spool(int32_t mode);
#endif

namespace {

long current_process_id() {
#if defined(_WIN32)
  return static_cast<long>(GetCurrentProcessId());
#else
  return static_cast<long>(::getpid());
#endif
}

const char* shell_program() {
#if defined(_WIN32)
  return "cmd.exe";
#else
  return "/bin/sh";
#endif
}

string path_to_utf8(const std::filesystem::path& path) {
#if defined(_WIN32)
  const wstring& text = path.wstring();
  if (text.empty()) return string();
  const int needed = WideCharToMultiByte(CP_UTF8, 0, text.data(),
                                         static_cast<int>(text.size()), nullptr,
                                         0, nullptr, nullptr);
  if (needed <= 0) return string();
  string out(static_cast<size_t>(needed), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                      out.data(), needed, nullptr, nullptr);
  return out;
#else
  return path.string();
#endif
}

#if defined(_WIN32)
wstring utf8_to_wide(const string& text) {
  if (text.empty()) return wstring();
  const int needed = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                         static_cast<int>(text.size()), nullptr,
                                         0);
  if (needed <= 0) return wstring();
  wstring out(static_cast<size_t>(needed), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                      out.data(), needed);
  return out;
}
#endif

string trim_crlf(string text) {
  while (!text.empty() &&
         (text.back() == '\r' || text.back() == '\n' || text.back() == ' ')) {
    text.pop_back();
  }
  return text;
}

string read_process_text(void* process, bool stderr_stream) {
  void* raw = nullptr;
  const int32_t status =
      stderr_stream ? nrq_process_stderr_text(process, &raw)
                    : nrq_process_stdout_text(process, &raw);
  if (status != 0) return string();
  string out = raw != nullptr ? string(static_cast<const char*>(raw)) : "";
  nrq_process_free_bytes(raw);
  return out;
}

void* create_command(const string& program) {
  void* command = nullptr;
  const int32_t status = nrq_process_command_create(program.c_str(), &command);
  ASSERT_EQ(status, int32_t{0});
  ASSERT_NE(command, nullptr);
  return command;
}

void* create_shell_command() { return create_command(shell_program()); }

void add_arg(void* command, const string& arg) {
  ASSERT_EQ(nrq_process_command_add_arg(command, arg.c_str()), int32_t{0});
}

void add_shell_script(void* command, const string& script) {
#if defined(_WIN32)
  add_arg(command, "/d");
  add_arg(command, "/c");
  add_arg(command, script);
#else
  add_arg(command, "-c");
  add_arg(command, script);
#endif
}

void set_stdio(void* command, int32_t stream, int32_t mode) {
  ASSERT_EQ(nrq_process_command_set_stdio(command, stream, mode), int32_t{0});
}

void* spawn_or_fail(void* command) {
  void* process = nullptr;
  const int32_t status = nrq_process_spawn(command, &process);
  ASSERT_EQ(status, int32_t{0});
  ASSERT_NE(process, nullptr);
  return process;
}

struct ProcessStatus {
  int32_t running = 0;
  int64_t code = 0;
  int32_t abnormal = 0;
};

ProcessStatus query_status(void* process) {
  ProcessStatus status;
  ASSERT_EQ(nrq_process_status(process, &status.running, &status.code,
                               &status.abnormal),
            int32_t{0});
  return status;
}

int32_t read_chunk(void* process, int32_t stream, int64_t max_bytes,
                   int32_t nonblocking, string* out, bool* eof) {
  void* raw = nullptr;
  int64_t len = 0;
  int32_t eof_flag = 0;
  const int32_t status = nrq_process_read_stream(
      process, stream, max_bytes, nonblocking, &raw, &len, &eof_flag);
  if (status != 0) return status;
  if (len > 0 && raw != nullptr) {
    out->append(static_cast<const char*>(raw), static_cast<size_t>(len));
  }
  if (eof != nullptr) *eof = eof_flag != 0;
  nrq_process_free_bytes(raw);
  return 0;
}

string read_file_text(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return string();
  return string((std::istreambuf_iterator<char>(in)),
                std::istreambuf_iterator<char>());
}

struct ScopedCwd {
  std::filesystem::path previous = std::filesystem::current_path();
  ~ScopedCwd() {
    std::error_code ec;
    std::filesystem::current_path(previous, ec);
  }
};

#if defined(__linux__)
struct TempDir {
  std::filesystem::path path;
  explicit TempDir(const string& label) {
    static atomic<unsigned> counter{0};
    path = std::filesystem::temp_directory_path() /
           ("nirqoba-process-test-" + label + "-" +
            std::to_string(current_process_id()) + "-" +
            std::to_string(++counter));
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
    std::filesystem::create_directories(path, ec);
  }
  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
  }
};

void write_executable_script(const std::filesystem::path& path,
                             const string& body) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out << body;
  out.close();
  ASSERT_EQ(::chmod(path.c_str(), 0700), 0);
}

// Reads /proc/<tid>/syscall and reports whether the thread is parked in the
// openat(O_WRONLY|O_CREAT|O_TRUNC|O_CLOEXEC) that setup_stream issues for an
// output-file redirect. Using that open as the blocking point parks spawn
// deterministically after executable lookup and before fork/exec, with no
// sleeps or timing assumptions.
bool thread_blocked_opening_output_fifo(long tid) {
  std::ifstream in("/proc/self/task/" + std::to_string(tid) + "/syscall");
  string line;
  if (!std::getline(in, line)) return false;
  vector<string> tokens;
  size_t pos = 0;
  while (tokens.size() < 4 && pos < line.size()) {
    const size_t next = line.find(' ', pos);
    const size_t end = next == string::npos ? line.size() : next;
    tokens.push_back(line.substr(pos, end - pos));
    pos = end + 1;
  }
  if (tokens.size() < 4) return false;
  if (tokens[0] != std::to_string(SYS_openat)) return false;
  char* parsed_end = nullptr;
  const unsigned long flags =
      std::strtoul(tokens[3].c_str(), &parsed_end, 16);
  if (parsed_end == tokens[3].c_str()) return false;
  return (flags & O_ACCMODE) == O_WRONLY && (flags & O_CREAT) != 0 &&
         (flags & O_TRUNC) != 0 && (flags & O_CLOEXEC) != 0 &&
         (flags & O_PATH) == 0;
}

struct BlockedSpawnResult {
  bool blocked = false;
  int32_t status = -1;
  void* process = nullptr;
  int fifo_reader = -1;
};

BlockedSpawnResult spawn_blocked_on_output_fifo(
    void* command, const string& fifo_path,
    const std::function<void()>& while_blocked) {
  BlockedSpawnResult result;
  std::atomic<long> tid{0};
  std::thread worker([&]() {
    tid.store(::syscall(SYS_gettid));
    result.status = nrq_process_spawn(command, &result.process);
  });
  for (int attempt = 0; attempt < 5000; ++attempt) {
    const long thread_id = tid.load();
    if (thread_id != 0 && thread_blocked_opening_output_fifo(thread_id)) {
      result.blocked = true;
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  if (result.blocked) while_blocked();
  // Opening the read end releases a writer blocked in open() (or succeeds
  // immediately when spawn failed before reaching the redirect).
  result.fifo_reader = ::open(fifo_path.c_str(), O_RDONLY | O_NONBLOCK);
  worker.join();
  return result;
}
#endif

#if defined(_WIN32)
struct WinTempDir {
  std::filesystem::path path;
  explicit WinTempDir(const string& label) {
    static atomic<unsigned> counter{0};
    path = std::filesystem::temp_directory_path() /
           ("nirqoba-process-test-" + label + "-" +
            std::to_string(current_process_id()) + "-" +
            std::to_string(++counter));
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
    std::filesystem::create_directories(path, ec);
  }
  ~WinTempDir() {
    std::error_code ec;
    std::filesystem::remove_all(path, ec);
  }
};

bool wait_for_nonempty_file(const std::filesystem::path& path, string* out,
                            int timeout_ms) {
  const auto deadline = std::chrono::steady_clock::now() +
                        std::chrono::milliseconds(timeout_ms);
  while (std::chrono::steady_clock::now() < deadline) {
    if (std::filesystem::exists(path)) {
      string text = read_file_text(path);
      while (!text.empty() &&
             (text.back() == '\n' || text.back() == '\r' ||
              text.back() == ' ' || text.back() == '\t')) {
        text.pop_back();
      }
      if (!text.empty()) {
        *out = text;
        return true;
      }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  return false;
}

bool windows_process_alive(DWORD pid) {
  HANDLE handle = OpenProcess(SYNCHRONIZE, FALSE, pid);
  if (handle == nullptr) return false;
  const DWORD wait_result = WaitForSingleObject(handle, 0);
  CloseHandle(handle);
  return wait_result == WAIT_TIMEOUT;
}

bool wait_for_process_gone(DWORD pid, int timeout_ms) {
  const auto deadline = std::chrono::steady_clock::now() +
                        std::chrono::milliseconds(timeout_ms);
  for (;;) {
    if (!windows_process_alive(pid)) return true;
    if (std::chrono::steady_clock::now() >= deadline) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
}

string write_batch_script(const std::filesystem::path& dir,
                          const string& name, const string& body) {
  const std::filesystem::path path = dir / name;
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out << body;
  out.close();
  return path_to_utf8(path);
}

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
struct SpoolFailGuard {
  explicit SpoolFailGuard(int32_t mode) {
    nrq_debug_process_set_fail_spool(mode);
  }
  ~SpoolFailGuard() { nrq_debug_process_set_fail_spool(0); }
};
#endif
#endif

}  // namespace

TEST(ProcessRuntimeTest, CommandValidationAndCreationFailures) {
  void* command = nullptr;
  ASSERT_EQ(nrq_process_command_create(nullptr, &command),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_command_create("", &command),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_command_create("cmd.exe", nullptr),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_command_add_arg(nullptr, "x"),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_command_set_env(nullptr, "A", "B"),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_command_set_stdio(nullptr, 0, 0),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_spawn(nullptr, &command),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_wait(nullptr),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_close_stdin(nullptr),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));

  command = create_shell_command();
  ASSERT_EQ(nrq_process_command_add_arg(command, nullptr),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_command_set_env(command, "BAD=NAME", "v"),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_command_set_env(command, "", "v"),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_command_set_env(command, "GOOD", nullptr),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_command_remove_env(command, "BAD=NAME"),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_command_set_stdio(command, 3, 0),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_command_set_stdio(command, 0, 3),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_command_set_stdio(command, 1, 4),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_command_set_stdio(command, 1, 3), int32_t{0});
  ASSERT_EQ(nrq_process_command_set_output_file(nullptr, 1, "out.txt"),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_command_set_output_file(command, 0, "out.txt"),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_command_set_output_file(command, 1, nullptr),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_command_set_output_file(command, 1, ""),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_command_set_output_file(command, 2, "err.txt"),
            int32_t{0});
  nrq_process_command_free(command);
  nrq_process_command_free(nullptr);

  void* missing_cmd = create_command("nrq_definitely_missing_program_12345");
  void* process = reinterpret_cast<void*>(static_cast<uintptr_t>(1));
  const int32_t missing_status = nrq_process_spawn(missing_cmd, &process);
  ASSERT_TRUE(missing_status != 0);
  ASSERT_EQ(process, nullptr);
  nrq_process_command_free(missing_cmd);

  namespace fs = std::filesystem;
  const fs::path probe_dir =
      fs::current_path() /
      ("nrq_process_missing_cwd_" + std::to_string(current_process_id()));
  std::error_code ec;
  fs::remove_all(probe_dir, ec);
  void* cwd_cmd = create_shell_command();
  const string bad_dir = path_to_utf8(probe_dir);
  ASSERT_EQ(nrq_process_command_set_working_directory(cwd_cmd, bad_dir.c_str()),
            int32_t{0});
  process = nullptr;
  const int32_t cwd_status = nrq_process_spawn(cwd_cmd, &process);
  ASSERT_TRUE(cwd_status != 0);
  ASSERT_EQ(process, nullptr);
  nrq_process_command_free(cwd_cmd);
}

TEST(ProcessRuntimeTest, RunsExecutableCapturesOutputAndWorkingDirectory) {
  void* command = create_shell_command();
  add_shell_script(command, "echo hello world");
  set_stdio(command, 0, 2);
  set_stdio(command, 1, 1);
  set_stdio(command, 2, 1);
  void* process = spawn_or_fail(command);
  nrq_process_command_free(command);

  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  const ProcessStatus status = query_status(process);
  ASSERT_EQ(status.running, int32_t{0});
  ASSERT_EQ(status.code, int64_t{0});
  ASSERT_EQ(status.abnormal, int32_t{0});
  const string out = read_process_text(process, false);
  ASSERT_TRUE(out.find("hello world") != string::npos);
  ASSERT_TRUE(read_process_text(process, true).empty());
  void* bytes = nullptr;
  int64_t byte_count = 0;
  ASSERT_EQ(nrq_process_stdout_bytes(process, &bytes, &byte_count), int32_t{0});
  ASSERT_EQ(byte_count, static_cast<int64_t>(out.size()));
  if (byte_count > 0) {
    ASSERT_EQ(nrq_process_byte_at(bytes, 0),
              static_cast<uint8_t>(out[0]));
    ASSERT_EQ(nrq_process_byte_at(bytes, byte_count - 1),
              static_cast<uint8_t>(out[out.size() - 1]));
  }
  ASSERT_EQ(nrq_process_byte_at(bytes, -1), uint8_t{0});
  nrq_process_free_bytes(bytes);
  nrq_process_free_bytes(nullptr);

  namespace fs = std::filesystem;
  const fs::path cwd_dir =
      fs::current_path() /
      ("nrq_process cwd spaces " + std::to_string(current_process_id()));
#if defined(_WIN32)
  const fs::path unicode_dir = cwd_dir / L"\x6D4B\x8BD5";
#else
  const fs::path unicode_dir = cwd_dir / "\xE6\xB5\x8B\xE8\xAF\x95";
#endif
  std::error_code ec;
  fs::remove_all(cwd_dir, ec);
  ASSERT_TRUE(fs::create_directories(unicode_dir, ec));
  const string cwd_utf8 = path_to_utf8(cwd_dir);

  void* cwd_cmd = create_shell_command();
#if defined(_WIN32)
  add_shell_script(cwd_cmd, "cd");
#else
  add_shell_script(cwd_cmd, "pwd");
#endif
  ASSERT_EQ(nrq_process_command_set_working_directory(cwd_cmd, cwd_utf8.c_str()),
            int32_t{0});
  set_stdio(cwd_cmd, 0, 2);
  set_stdio(cwd_cmd, 1, 1);
  set_stdio(cwd_cmd, 2, 1);
  void* cwd_process = spawn_or_fail(cwd_cmd);
  nrq_process_command_free(cwd_cmd);
  ASSERT_EQ(nrq_process_wait(cwd_process), int32_t{0});
  const string printed = trim_crlf(read_process_text(cwd_process, false));
#if defined(_WIN32)
  const wstring printed_wide = utf8_to_wide(printed);
  ASSERT_TRUE(CompareStringOrdinal(printed_wide.c_str(), -1,
                                   cwd_dir.c_str(), -1, TRUE) ==
              CSTR_EQUAL);
#else
  ASSERT_EQ(printed, cwd_dir.string());
#endif
  nrq_process_free(cwd_process);

  const string unicode_utf8 = path_to_utf8(unicode_dir);
  void* unicode_cmd = create_shell_command();
  add_shell_script(unicode_cmd, "exit 0");
  ASSERT_EQ(nrq_process_command_set_working_directory(unicode_cmd,
                                                      unicode_utf8.c_str()),
            int32_t{0});
  set_stdio(unicode_cmd, 0, 2);
  set_stdio(unicode_cmd, 1, 2);
  set_stdio(unicode_cmd, 2, 2);
  void* unicode_process = spawn_or_fail(unicode_cmd);
  nrq_process_command_free(unicode_cmd);
  ASSERT_EQ(nrq_process_wait(unicode_process), int32_t{0});
  ASSERT_EQ(query_status(unicode_process).code, int64_t{0});
  nrq_process_free(unicode_process);
  fs::remove_all(cwd_dir, ec);

  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  nrq_process_free(process);
}

TEST(ProcessRuntimeTest, SeparatesStreamsAndHandlesLargePipedIo) {
  void* err_cmd = create_shell_command();
  add_shell_script(err_cmd, "echo err-marker 1>&2");
  set_stdio(err_cmd, 0, 2);
  set_stdio(err_cmd, 1, 1);
  set_stdio(err_cmd, 2, 1);
  void* err_process = spawn_or_fail(err_cmd);
  nrq_process_command_free(err_cmd);
  ASSERT_EQ(nrq_process_wait(err_process), int32_t{0});
  ASSERT_TRUE(read_process_text(err_process, false).empty());
  const string err_text = read_process_text(err_process, true);
  ASSERT_TRUE(err_text.find("err-marker") != string::npos);
  nrq_process_free(err_process);

  const int input_lines = 400;
  const string payload(300, 'x');
  string input;
  input.reserve(static_cast<size_t>(input_lines) *
                (payload.size() + 1));
  for (int i = 0; i < input_lines; ++i) {
    input += payload;
    input.push_back('\n');
  }

#if defined(_WIN32)
  void* echo_cmd = create_command("findstr.exe");
  add_arg(echo_cmd, "/n");
  add_arg(echo_cmd, ".*");
#else
  void* echo_cmd = create_command("cat");
#endif
  set_stdio(echo_cmd, 0, 1);
  set_stdio(echo_cmd, 1, 1);
  set_stdio(echo_cmd, 2, 1);
  void* echo_process = spawn_or_fail(echo_cmd);
  nrq_process_command_free(echo_cmd);
  ASSERT_EQ(nrq_process_write_stdin(echo_process, input.data(),
                                    static_cast<int64_t>(input.size())),
            int32_t{0});
  ASSERT_EQ(nrq_process_close_stdin(echo_process), int32_t{0});
  ASSERT_EQ(nrq_process_close_stdin(echo_process), int32_t{0});
  ASSERT_EQ(nrq_process_wait(echo_process), int32_t{0});
  const ProcessStatus echo_status = query_status(echo_process);
  ASSERT_EQ(echo_status.code, int64_t{0});
  const string echoed = read_process_text(echo_process, false);
#if defined(_WIN32)
  ASSERT_TRUE(echoed.size() > input.size());
#else
  ASSERT_EQ(echoed.size(), input.size());
#endif
  size_t line_count = 0;
  for (char ch : echoed) {
    if (ch == '\n') ++line_count;
  }
  ASSERT_TRUE(line_count >= static_cast<size_t>(input_lines));
  nrq_process_free(echo_process);

  void* null_cmd = create_shell_command();
  add_shell_script(null_cmd, "exit 0");
  set_stdio(null_cmd, 0, 2);
  set_stdio(null_cmd, 1, 2);
  set_stdio(null_cmd, 2, 2);
  void* null_process = spawn_or_fail(null_cmd);
  nrq_process_command_free(null_cmd);
  ASSERT_EQ(nrq_process_write_stdin(null_process, "x", int64_t{1}),
            static_cast<int32_t>(ERROR_INVALID_HANDLE));
  ASSERT_EQ(nrq_process_close_stdin(null_process), int32_t{0});
  ASSERT_EQ(nrq_process_wait(null_process), int32_t{0});
  ASSERT_TRUE(read_process_text(null_process, false).empty());
  ASSERT_TRUE(read_process_text(null_process, true).empty());
  nrq_process_free(null_process);
}

TEST(ProcessRuntimeTest, AppliesEnvironmentInheritanceOverridesAndReplacement) {
  const string base = string("NRQ_PROC_ENV_") +
                      std::to_string(current_process_id());
  const string var_a = base + "_A";
  const string var_b = base + "_B";
  ASSERT_EQ(nrq_env_set(var_a.c_str(), "parent-a"), int32_t{0});
  ASSERT_EQ(nrq_env_set(var_b.c_str(), "parent-b"), int32_t{0});

  auto run_echo = [&](void* command) {
#if defined(_WIN32)
    add_shell_script(command, "echo %" + base + "_A%_%" + base + "_B%");
#else
    add_shell_script(command, "printf '%s_%s' \"$" + var_a + "\" \"$" +
                                  var_b + "\"");
#endif
    set_stdio(command, 0, 2);
    set_stdio(command, 1, 1);
    set_stdio(command, 2, 1);
    void* process = spawn_or_fail(command);
    nrq_process_command_free(command);
    ASSERT_EQ(nrq_process_wait(process), int32_t{0});
    return process;
  };

  void* inherited_cmd = create_shell_command();
  void* inherited_process = run_echo(inherited_cmd);
  const string inherited_out = read_process_text(inherited_process, false);
  ASSERT_TRUE(inherited_out.find("parent-a_parent-b") != string::npos);
  nrq_process_free(inherited_process);

  void* override_cmd = create_shell_command();
  ASSERT_EQ(nrq_process_command_set_env(override_cmd, var_a.c_str(), "child-a"),
            int32_t{0});
  ASSERT_EQ(nrq_process_command_remove_env(override_cmd, var_b.c_str()),
            int32_t{0});
  void* override_process = run_echo(override_cmd);
  const string override_out = read_process_text(override_process, false);
#if defined(_WIN32)
  ASSERT_TRUE(override_out.find("child-a_%" + base + "_B%") != string::npos);
#else
  ASSERT_EQ(override_out, string("child-a_"));
#endif
  ASSERT_TRUE(override_out.find("parent-b") == string::npos);
  nrq_process_free(override_process);

  void* replaced_cmd = create_shell_command();
  nrq_process_command_set_inherit_environment(replaced_cmd, 0);
  ASSERT_EQ(nrq_process_command_set_env(replaced_cmd, var_a.c_str(),
                                        "solo-child"),
            int32_t{0});
#if defined(_WIN32)
  add_shell_script(replaced_cmd, "set");
#else
  add_shell_script(replaced_cmd, "env");
#endif
  set_stdio(replaced_cmd, 0, 2);
  set_stdio(replaced_cmd, 1, 1);
  set_stdio(replaced_cmd, 2, 1);
  void* replaced_process = spawn_or_fail(replaced_cmd);
  nrq_process_command_free(replaced_cmd);
  ASSERT_EQ(nrq_process_wait(replaced_process), int32_t{0});
  const string replaced_out = read_process_text(replaced_process, false);
  ASSERT_TRUE(replaced_out.find("solo-child") != string::npos);
  ASSERT_TRUE(replaced_out.find("parent-b") == string::npos);
  nrq_process_free(replaced_process);

  ASSERT_EQ(nrq_env_remove(var_a.c_str()), int32_t{0});
  ASSERT_EQ(nrq_env_remove(var_b.c_str()), int32_t{0});
}

TEST(ProcessRuntimeTest, ReportsExitCodesAbnormalExitAndTermination) {
  void* exit_cmd = create_shell_command();
  add_shell_script(exit_cmd, "exit 7");
  set_stdio(exit_cmd, 0, 2);
  set_stdio(exit_cmd, 1, 2);
  set_stdio(exit_cmd, 2, 2);
  void* exit_process = spawn_or_fail(exit_cmd);
  nrq_process_command_free(exit_cmd);
  ASSERT_EQ(nrq_process_wait(exit_process), int32_t{0});
  ProcessStatus status = query_status(exit_process);
  ASSERT_EQ(status.code, int64_t{7});
  ASSERT_EQ(status.abnormal, int32_t{0});
  ASSERT_EQ(nrq_process_wait(exit_process), int32_t{0});
  status = query_status(exit_process);
  ASSERT_EQ(status.code, int64_t{7});
  nrq_process_free(exit_process);

  void* crash_cmd = create_shell_command();
#if defined(_WIN32)
  add_shell_script(crash_cmd, "exit 3221225477");
#else
  add_shell_script(crash_cmd, "kill -SEGV $$");
#endif
  set_stdio(crash_cmd, 0, 2);
  set_stdio(crash_cmd, 1, 2);
  set_stdio(crash_cmd, 2, 2);
  void* crash_process = spawn_or_fail(crash_cmd);
  nrq_process_command_free(crash_cmd);
  ASSERT_EQ(nrq_process_wait(crash_process), int32_t{0});
  status = query_status(crash_process);
#if defined(_WIN32)
  ASSERT_EQ(status.code, int64_t{0xC0000005});
#else
  ASSERT_EQ(status.code, int64_t{128 + 11});
#endif
  ASSERT_EQ(status.abnormal, int32_t{1});
  nrq_process_free(crash_process);

#if defined(_WIN32)
  void* long_cmd = create_command("ping.exe");
  add_arg(long_cmd, "-n");
  add_arg(long_cmd, "20");
  add_arg(long_cmd, "127.0.0.1");
#else
  void* long_cmd = create_command("sleep");
  add_arg(long_cmd, "20");
#endif
  set_stdio(long_cmd, 0, 2);
  set_stdio(long_cmd, 1, 1);
  set_stdio(long_cmd, 2, 1);
  void* long_process = spawn_or_fail(long_cmd);
  nrq_process_command_free(long_cmd);

  ASSERT_EQ(nrq_process_is_running(long_process), int32_t{1});
  status = query_status(long_process);
  ASSERT_EQ(status.running, int32_t{1});
  ASSERT_EQ(status.code, int64_t{0});
  ASSERT_EQ(status.abnormal, int32_t{0});

  int32_t requested = 0;
  ASSERT_EQ(nrq_process_terminate(long_process, &requested), int32_t{0});
  ASSERT_EQ(requested, int32_t{1});
  ASSERT_EQ(nrq_process_wait(long_process), int32_t{0});
  status = query_status(long_process);
  ASSERT_EQ(status.running, int32_t{0});
  ASSERT_EQ(status.code, int64_t{1});
  ASSERT_EQ(status.abnormal, int32_t{0});
  requested = 1;
  ASSERT_EQ(nrq_process_terminate(long_process, &requested), int32_t{0});
  ASSERT_EQ(requested, int32_t{0});
  ASSERT_EQ(nrq_process_is_running(long_process), int32_t{0});
  ASSERT_EQ(nrq_process_wait(long_process), int32_t{0});
  status = query_status(long_process);
  ASSERT_EQ(status.code, int64_t{1});

  int32_t running = 0;
  void* closed = nullptr;
  ASSERT_EQ(nrq_process_close(long_process), int32_t{0});
  ASSERT_EQ(nrq_process_close(long_process), int32_t{0});
  ASSERT_EQ(nrq_process_status(long_process, &running, nullptr, nullptr),
            int32_t{0});
  ASSERT_EQ(running, int32_t{0});
  nrq_process_free(long_process);

#if defined(_WIN32)
  void* drop_cmd = create_command("ping.exe");
  add_arg(drop_cmd, "-n");
  add_arg(drop_cmd, "20");
  add_arg(drop_cmd, "127.0.0.1");
#else
  void* drop_cmd = create_command("sleep");
  add_arg(drop_cmd, "20");
#endif
  set_stdio(drop_cmd, 0, 2);
  set_stdio(drop_cmd, 1, 1);
  set_stdio(drop_cmd, 2, 1);
  closed = spawn_or_fail(drop_cmd);
  nrq_process_command_free(drop_cmd);
  ASSERT_EQ(nrq_process_is_running(closed), int32_t{1});
  ASSERT_EQ(nrq_process_close(closed), int32_t{0});
  ASSERT_EQ(nrq_process_is_running(closed), int32_t{0});
  status = query_status(closed);
  ASSERT_EQ(status.code, int64_t{1});
  nrq_process_free(closed);
}

TEST(ProcessRuntimeTest, StreamsDualLargeOutputIncrementally) {
  const int lines = 30;
  const size_t line_chars = 3000;
  const string out_line(line_chars, 'O');
  const string err_line(line_chars, 'E');
  string script;
#if defined(_WIN32)
  script = "for /L %i in (1,1," + std::to_string(lines) +
           ") do @echo " + out_line +
           " & for /L %i in (1,1," + std::to_string(lines) +
           ") do @echo " + err_line + " 1>&2";
#else
  script = "i=0; while [ $i -lt " + std::to_string(lines) +
           " ]; do echo '" + out_line +
           "'; i=$((i+1)); done; i=0; while [ $i -lt " +
           std::to_string(lines) + " ]; do echo '" + err_line +
           "' 1>&2; i=$((i+1)); done";
#endif
  void* command = create_shell_command();
  add_shell_script(command, script);
  set_stdio(command, 0, 2);
  set_stdio(command, 1, 3);
  set_stdio(command, 2, 3);
  void* process = spawn_or_fail(command);
  nrq_process_command_free(command);

  string out_all;
  string err_all;
  bool out_done = false;
  bool err_done = false;
  int guard = 0;
  while ((!out_done || !err_done) && guard < 100000) {
    ++guard;
    if (!out_done) {
      ASSERT_EQ(read_chunk(process, 1, 4096, 0, &out_all, &out_done),
                int32_t{0});
    }
    if (!err_done) {
      ASSERT_EQ(read_chunk(process, 2, 4096, 0, &err_all, &err_done),
                int32_t{0});
    }
  }
  ASSERT_TRUE(out_done);
  ASSERT_TRUE(err_done);

  // EOF stays observable and subsequent reads return empty chunks.
  string empty_chunk;
  bool extra_eof = false;
  ASSERT_EQ(read_chunk(process, 1, 4096, 1, &empty_chunk, &extra_eof),
            int32_t{0});
  ASSERT_TRUE(empty_chunk.empty());
  ASSERT_TRUE(extra_eof);
  extra_eof = false;
  ASSERT_EQ(read_chunk(process, 2, 4096, 0, &empty_chunk, &extra_eof),
            int32_t{0});
  ASSERT_TRUE(empty_chunk.empty());
  ASSERT_TRUE(extra_eof);

  const size_t minimum_bytes =
      static_cast<size_t>(lines) * line_chars;
  ASSERT_TRUE(out_all.size() > 65536);
  ASSERT_TRUE(err_all.size() > 65536);
  ASSERT_TRUE(out_all.size() >= minimum_bytes);
  ASSERT_TRUE(err_all.size() >= minimum_bytes);
  ASSERT_TRUE(static_cast<size_t>(std::count(out_all.begin(), out_all.end(),
                                            'O')) >= minimum_bytes);
  ASSERT_TRUE(static_cast<size_t>(std::count(err_all.begin(), err_all.end(),
                                            'E')) >= minimum_bytes);
  ASSERT_TRUE(out_all.find('E') == string::npos);
  ASSERT_TRUE(err_all.find('O') == string::npos);

  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  ASSERT_EQ(query_status(process).code, int64_t{0});
  nrq_process_free(process);
}

TEST(ProcessRuntimeTest, ReadStreamValidatesArgumentsAndStreamMode) {
  void* command = create_shell_command();
  add_shell_script(command, "exit 0");
  set_stdio(command, 0, 2);
  set_stdio(command, 1, 1);
  set_stdio(command, 2, 2);
  void* process = spawn_or_fail(command);
  nrq_process_command_free(command);

  void* raw = nullptr;
  int64_t len = 0;
  int32_t eof = 0;
  ASSERT_EQ(nrq_process_read_stream(nullptr, 1, 16, 0, &raw, &len, &eof),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_read_stream(process, 0, 16, 0, &raw, &len, &eof),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_read_stream(process, 1, 0, 0, &raw, &len, &eof),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_read_stream(process, 1, -4, 0, &raw, &len, &eof),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(
      nrq_process_read_stream(process, 1, 16, 0, nullptr, &len, &eof),
      static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_read_stream(process, 1, 16, 0, &raw, nullptr, &eof),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_read_stream(process, 1, 16, 0, &raw, &len, nullptr),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(nrq_process_read_stream(process, 1, 16, 0, &raw, &len, &eof),
            static_cast<int32_t>(ERROR_INVALID_HANDLE));
  ASSERT_EQ(nrq_process_read_stream(process, 2, 16, 0, &raw, &len, &eof),
            static_cast<int32_t>(ERROR_INVALID_HANDLE));

  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  nrq_process_free(process);
}

TEST(ProcessRuntimeTest, RedirectsOutputFilesAndClearsRedirectOnSetStdio) {
  namespace fs = std::filesystem;
  const fs::path root =
      fs::current_path() /
      ("nrq_process_redirect_" + std::to_string(current_process_id()));
  const fs::path child_dir = root / "child";
  std::error_code ec;
  fs::remove_all(root, ec);
  ASSERT_TRUE(fs::create_directories(child_dir, ec));

  const fs::path out_path = root / "out.txt";
  const fs::path err_path = root / "err.txt";
  const string out_utf8 = path_to_utf8(out_path);
  const string err_utf8 = path_to_utf8(err_path);

#if defined(_WIN32)
  const string redirect_script =
      "echo out-file & echo err-file 1>&2 & exit 7";
#else
  const string redirect_script =
      "echo out-file; echo err-file 1>&2; exit 7";
#endif
  void* command = create_shell_command();
  add_shell_script(command, redirect_script);
  set_stdio(command, 0, 2);
  ASSERT_EQ(nrq_process_command_set_output_file(command, 1, out_utf8.c_str()),
            int32_t{0});
  ASSERT_EQ(nrq_process_command_set_output_file(command, 2, err_utf8.c_str()),
            int32_t{0});
  void* process = spawn_or_fail(command);
  nrq_process_command_free(command);
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  ASSERT_EQ(query_status(process).code, int64_t{7});
  const string out_text = read_file_text(out_path);
  const string err_text = read_file_text(err_path);
  ASSERT_TRUE(out_text.find("out-file") != string::npos);
  ASSERT_TRUE(err_text.find("err-file") != string::npos);
  ASSERT_TRUE(out_text.find("err-file") == string::npos);
  ASSERT_TRUE(err_text.find("out-file") == string::npos);
  ASSERT_TRUE(read_process_text(process, false).empty());
  ASSERT_TRUE(read_process_text(process, true).empty());
  nrq_process_free(process);

  // Setting stdio after an output-file redirect clears the file redirect.
  const fs::path cleared_path = root / "cleared.txt";
  const string cleared_utf8 = path_to_utf8(cleared_path);
  void* clear_cmd = create_shell_command();
  add_shell_script(clear_cmd, "echo pipe-only");
  set_stdio(clear_cmd, 0, 2);
  ASSERT_EQ(
      nrq_process_command_set_output_file(clear_cmd, 1, cleared_utf8.c_str()),
      int32_t{0});
  set_stdio(clear_cmd, 1, 1);
  set_stdio(clear_cmd, 2, 2);
  void* clear_process = spawn_or_fail(clear_cmd);
  nrq_process_command_free(clear_cmd);
  ASSERT_EQ(nrq_process_wait(clear_process), int32_t{0});
  ASSERT_TRUE(read_process_text(clear_process, false).find("pipe-only") !=
              string::npos);
  ASSERT_TRUE(!fs::exists(cleared_path));
  nrq_process_free(clear_process);

  // Switching both output streams back to pipes clears both redirects.
  const fs::path run_path = root / "run.txt";
  const fs::path run_err_path = root / "run-err.txt";
  const string run_utf8 = path_to_utf8(run_path);
  const string run_err_utf8 = path_to_utf8(run_err_path);
  void* run_cmd = create_shell_command();
  add_shell_script(run_cmd, "echo run-only");
  ASSERT_EQ(nrq_process_command_set_output_file(run_cmd, 1, run_utf8.c_str()),
            int32_t{0});
  ASSERT_EQ(
      nrq_process_command_set_output_file(run_cmd, 2, run_err_utf8.c_str()),
      int32_t{0});
  set_stdio(run_cmd, 0, 2);
  set_stdio(run_cmd, 1, 1);
  set_stdio(run_cmd, 2, 1);
  void* run_process = spawn_or_fail(run_cmd);
  nrq_process_command_free(run_cmd);
  ASSERT_EQ(nrq_process_wait(run_process), int32_t{0});
  ASSERT_TRUE(read_process_text(run_process, false).find("run-only") !=
              string::npos);
  ASSERT_TRUE(!fs::exists(run_path));
  ASSERT_TRUE(!fs::exists(run_err_path));
  nrq_process_free(run_process);

  // A relative output path resolves against the parent's current directory,
  // not the configured child working directory.
  {
    ScopedCwd cwd_guard;
    std::error_code chdir_ec;
    fs::current_path(root, chdir_ec);
    ASSERT_TRUE(!chdir_ec);
    const fs::path relative_path = root / "relative-out.txt";
    const fs::path child_relative = child_dir / "relative-out.txt";
    const string child_utf8 = path_to_utf8(child_dir);
    void* rel_cmd = create_shell_command();
    add_shell_script(rel_cmd, "echo relative-marker");
    ASSERT_EQ(
        nrq_process_command_set_working_directory(rel_cmd, child_utf8.c_str()),
        int32_t{0});
    ASSERT_EQ(nrq_process_command_set_output_file(rel_cmd, 1,
                                                  "relative-out.txt"),
              int32_t{0});
    set_stdio(rel_cmd, 0, 2);
    void* rel_process = spawn_or_fail(rel_cmd);
    nrq_process_command_free(rel_cmd);
    ASSERT_EQ(nrq_process_wait(rel_process), int32_t{0});
    nrq_process_free(rel_process);
    ASSERT_TRUE(read_file_text(relative_path).find("relative-marker") !=
                string::npos);
    ASSERT_TRUE(!fs::exists(child_relative));
  }

  // An output file that cannot be created fails spawn and returns no process.
  const fs::path missing_path = root / "missing-dir" / "out.txt";
  const string missing_utf8 = path_to_utf8(missing_path);
  void* bad_cmd = create_shell_command();
  add_shell_script(bad_cmd, "echo nope");
  ASSERT_EQ(
      nrq_process_command_set_output_file(bad_cmd, 1, missing_utf8.c_str()),
      int32_t{0});
  void* bad_process = reinterpret_cast<void*>(static_cast<uintptr_t>(1));
  const int32_t bad_status = nrq_process_spawn(bad_cmd, &bad_process);
  ASSERT_TRUE(bad_status != 0);
  ASSERT_EQ(bad_process, nullptr);
  nrq_process_command_free(bad_cmd);

  fs::remove_all(root, ec);
}

TEST(ProcessRuntimeTest, NormalizesBrokenPipeOnClosedChildStdin) {
#if defined(_WIN32)
  void* command = create_command("powershell.exe");
  add_arg(command, "-NoProfile");
  add_arg(command, "-Command");
  add_arg(command,
          "[Console]::In.Close(); Start-Sleep -Milliseconds 1500");
#else
  void* command = create_command("sh");
  add_arg(command, "-c");
  add_arg(command, "exec 0<&-; sleep 1.5");
#endif
  set_stdio(command, 0, 1);
  set_stdio(command, 1, 2);
  set_stdio(command, 2, 2);
  void* process = spawn_or_fail(command);
  nrq_process_command_free(command);

  bool saw_broken_pipe = false;
  for (int attempt = 0; attempt < 160 && !saw_broken_pipe; ++attempt) {
    const int32_t status = nrq_process_write_stdin(process, "x", int64_t{1});
    if (status == static_cast<int32_t>(ERROR_BROKEN_PIPE)) {
      saw_broken_pipe = true;
    } else {
      ASSERT_EQ(status, int32_t{0});
      std::this_thread::sleep_for(std::chrono::milliseconds(25));
    }
  }
  ASSERT_TRUE(saw_broken_pipe);
  ASSERT_EQ(nrq_process_close(process), int32_t{0});
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  ASSERT_EQ(nrq_process_write_stdin(process, "x", int64_t{1}),
            static_cast<int32_t>(ERROR_INVALID_HANDLE));
  nrq_process_free(process);
}

TEST(ProcessRuntimeTest, TerminatesChildWithBlockedStdinWriter) {
#if defined(_WIN32)
  void* command = create_command("ping.exe");
  add_arg(command, "-n");
  add_arg(command, "20");
  add_arg(command, "127.0.0.1");
#else
  void* command = create_command("sleep");
  add_arg(command, "20");
#endif
  set_stdio(command, 0, 1);
  set_stdio(command, 2, 2);
  void* process = spawn_or_fail(command);
  nrq_process_command_free(command);

  const int32_t sentinel = -777777;
  std::atomic<int32_t> writer_status{sentinel};
  const string payload(4 * 1024 * 1024, 'x');
  std::thread writer([&]() {
    writer_status.store(nrq_process_write_stdin(
        process, payload.data(), static_cast<int64_t>(payload.size())));
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  ASSERT_EQ(writer_status.load(), sentinel);

  int32_t requested = 0;
  ASSERT_EQ(nrq_process_terminate(process, &requested), int32_t{0});
  ASSERT_EQ(requested, int32_t{1});
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  writer.join();
  ASSERT_EQ(writer_status.load(),
            static_cast<int32_t>(ERROR_BROKEN_PIPE));
  ASSERT_EQ(query_status(process).code, int64_t{1});
  nrq_process_free(process);
}

#if defined(_WIN32)
TEST(ProcessRuntimeTest, WaitTimeoutReportsRunningWithoutBlockingStatusOrTerminate) {
  void* command = create_command("ping.exe");
  add_arg(command, "-n");
  add_arg(command, "20");
  add_arg(command, "127.0.0.1");
  set_stdio(command, 0, 2);
  set_stdio(command, 1, 2);
  set_stdio(command, 2, 2);
  void* process = spawn_or_fail(command);
  nrq_process_command_free(command);

  int32_t timed_out = -1;
  ASSERT_EQ(nrq_process_wait_timeout(nullptr, 10, &timed_out),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(timed_out, int32_t{0});
  ASSERT_EQ(nrq_process_wait_timeout(process, -2, &timed_out),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  timed_out = -1;
  ASSERT_EQ(nrq_process_wait_timeout(process, 0, &timed_out), int32_t{0});
  ASSERT_EQ(timed_out, int32_t{1});

  const auto start = std::chrono::steady_clock::now();
  timed_out = 0;
  ASSERT_EQ(nrq_process_wait_timeout(process, 120, &timed_out), int32_t{0});
  const int64_t elapsed =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - start)
          .count();
  ASSERT_EQ(timed_out, int32_t{1});
  ASSERT_TRUE(elapsed >= 100);
  ASSERT_TRUE(elapsed < 3000);
  ASSERT_EQ(nrq_process_is_running(process), int32_t{1});

  // A blocked wait must not hold the internal state lock: status and
  // terminate from this thread must complete while the waiter is parked.
  std::atomic<bool> wait_done{false};
  std::atomic<int32_t> wait_status{-1};
  std::thread waiter([&]() {
    wait_status.store(nrq_process_wait(process));
    wait_done.store(true);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(80));
  ASSERT_TRUE(!wait_done.load());

  const auto status_start = std::chrono::steady_clock::now();
  const ProcessStatus while_waiting = query_status(process);
  ASSERT_EQ(while_waiting.running, int32_t{1});
  ASSERT_TRUE(std::chrono::steady_clock::now() - status_start <
              std::chrono::milliseconds(800));

  int32_t requested = 0;
  ASSERT_EQ(nrq_process_terminate(process, &requested), int32_t{0});
  ASSERT_EQ(requested, int32_t{1});
  waiter.join();
  ASSERT_TRUE(wait_done.load());
  ASSERT_EQ(wait_status.load(), int32_t{0});
  ASSERT_EQ(query_status(process).code, int64_t{1});
  nrq_process_free(process);
}

TEST(ProcessRuntimeTest, TerminateTreeKillsGrandchildBeforeReap) {
  WinTempDir dir("tree");
  const std::filesystem::path pid_file = dir.path / "grandchild.pid";
  const string script =
      "@echo off\r\n"
      "powershell.exe -NoProfile -Command \"$PID | Set-Content -Path '" +
      path_to_utf8(pid_file) +
      "'; Start-Sleep -Seconds 30\"\r\n";
  const string batch = write_batch_script(dir.path, "tree.cmd", script);

  void* command = create_shell_command();
  add_shell_script(command, batch);
  set_stdio(command, 0, 2);
  set_stdio(command, 1, 1);
  set_stdio(command, 2, 1);
  void* process = spawn_or_fail(command);
  nrq_process_command_free(command);

  string pid_text;
  ASSERT_TRUE(wait_for_nonempty_file(pid_file, &pid_text, 15000));
  const DWORD grandchild_pid =
      static_cast<DWORD>(std::strtoul(pid_text.c_str(), nullptr, 10));
  ASSERT_TRUE(grandchild_pid != 0);
  ASSERT_TRUE(grandchild_pid != static_cast<DWORD>(current_process_id()));
  ASSERT_TRUE(windows_process_alive(grandchild_pid));
  ASSERT_EQ(nrq_process_is_running(process), int32_t{1});

  int32_t requested = 0;
  ASSERT_EQ(nrq_process_terminate_tree(process, &requested), int32_t{0});
  ASSERT_EQ(requested, int32_t{1});
  // Job termination kills the grandchild immediately, not only after reap.
  ASSERT_TRUE(wait_for_process_gone(grandchild_pid, 5000));
  ASSERT_EQ(nrq_process_wait_timeout(process, 5000, nullptr), int32_t{0});
  ASSERT_EQ(query_status(process).code, int64_t{1});
  requested = 1;
  ASSERT_EQ(nrq_process_terminate_tree(process, &requested), int32_t{0});
  ASSERT_EQ(requested, int32_t{0});
  nrq_process_free(process);
}

TEST(ProcessRuntimeTest, ReapHealsCapturePipeHeldByDetachedGrandchild) {
  WinTempDir dir("detached");
  const std::filesystem::path pid_file = dir.path / "detached.pid";
  const string pid_path = path_to_utf8(pid_file);
  const string script =
      "@echo off\r\n"
      "start \"\" /b powershell.exe -NoProfile -Command \"$PID | Set-Content "
      "-Path '" +
      pid_path +
      "'; Start-Sleep -Seconds 30\"\r\n"
      ":wait\r\n"
      "if exist \"" +
      pid_path +
      "\" goto done\r\n"
      "ping -n 1 -w 25 127.0.0.1 >nul\r\n"
      "goto wait\r\n"
      ":done\r\n"
      "exit /b 0\r\n";
  const string batch = write_batch_script(dir.path, "detached.cmd", script);

  void* command = create_shell_command();
  add_shell_script(command, batch);
  set_stdio(command, 0, 2);
  set_stdio(command, 1, 1);
  set_stdio(command, 2, 1);
  void* process = spawn_or_fail(command);
  nrq_process_command_free(command);

  string pid_text;
  ASSERT_TRUE(wait_for_nonempty_file(pid_file, &pid_text, 15000));
  const DWORD grandchild_pid =
      static_cast<DWORD>(std::strtoul(pid_text.c_str(), nullptr, 10));
  ASSERT_TRUE(grandchild_pid != 0);
  ASSERT_TRUE(grandchild_pid != static_cast<DWORD>(current_process_id()));

  // The direct cmd.exe exits on its own while the detached grandchild still
  // holds the inherited capture pipe for 30 seconds. Reaping must terminate
  // the remaining descendant and join the reader well before that.
  const auto start = std::chrono::steady_clock::now();
  int32_t timed_out = -1;
  ASSERT_EQ(nrq_process_wait_timeout(process, 8000, &timed_out), int32_t{0});
  const int64_t elapsed =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - start)
          .count();
  ASSERT_EQ(timed_out, int32_t{0});
  ASSERT_TRUE(elapsed < 8000);
  ASSERT_EQ(query_status(process).code, int64_t{0});
  ASSERT_TRUE(wait_for_process_gone(grandchild_pid, 3000));
  nrq_process_free(process);
}

TEST(ProcessRuntimeTest, TimedStdinWriteAndCloseStdinUnblockWriter) {
  void* command = create_command("ping.exe");
  add_arg(command, "-n");
  add_arg(command, "20");
  add_arg(command, "127.0.0.1");
  set_stdio(command, 0, 1);
  set_stdio(command, 1, 2);
  set_stdio(command, 2, 2);
  void* process = spawn_or_fail(command);
  nrq_process_command_free(command);

  const string payload(4 * 1024 * 1024, 'x');
  const int64_t length = static_cast<int64_t>(payload.size());
  int64_t written = -1;
  int32_t timed_out = -1;

  ASSERT_EQ(nrq_process_write_stdin_timeout(process, nullptr, 1, 100, &written,
                                            &timed_out),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  ASSERT_EQ(written, int64_t{0});
  ASSERT_EQ(timed_out, int32_t{0});
  ASSERT_EQ(nrq_process_write_stdin_timeout(process, payload.data(), 4, -2,
                                            &written, &timed_out),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  written = -1;
  timed_out = -1;
  ASSERT_EQ(nrq_process_write_stdin_timeout(process, payload.data(), 0, 0,
                                            &written, &timed_out),
            int32_t{0});
  ASSERT_EQ(written, int64_t{0});
  ASSERT_EQ(timed_out, int32_t{0});

  // Nobody reads this child's stdin, so a multi-megabyte write fills the pipe
  // and times out with a bounded, honest completion count.
  const auto timeout_start = std::chrono::steady_clock::now();
  written = -1;
  timed_out = 0;
  ASSERT_EQ(nrq_process_write_stdin_timeout(process, payload.data(), length,
                                            120, &written, &timed_out),
            int32_t{0});
  const int64_t timeout_elapsed =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - timeout_start)
          .count();
  ASSERT_EQ(timed_out, int32_t{1});
  ASSERT_TRUE(written >= 0);
  ASSERT_TRUE(written < length);
  ASSERT_TRUE(timeout_elapsed >= 100);
  ASSERT_TRUE(timeout_elapsed < 3000);

  // An unbounded writer blocked on the full pipe is released by close_stdin
  // without terminating the child or deadlocking on the stdin lock.
  const int32_t sentinel = -777777;
  std::atomic<int32_t> writer_status{sentinel};
  std::thread writer([&]() {
    writer_status.store(nrq_process_write_stdin(process, payload.data(), length));
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(150));
  ASSERT_EQ(writer_status.load(), sentinel);

  const auto close_start = std::chrono::steady_clock::now();
  ASSERT_EQ(nrq_process_close_stdin(process), int32_t{0});
  const int64_t close_elapsed =
      std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::steady_clock::now() - close_start)
          .count();
  writer.join();
  ASSERT_TRUE(close_elapsed < 3000);
  ASSERT_EQ(writer_status.load(), static_cast<int32_t>(ERROR_BROKEN_PIPE));
  ASSERT_EQ(nrq_process_is_running(process), int32_t{1});
  ASSERT_EQ(nrq_process_write_stdin(process, payload.data(), length),
            static_cast<int32_t>(ERROR_INVALID_HANDLE));
  ASSERT_EQ(nrq_process_close_stdin(process), int32_t{0});

  int32_t requested = 0;
  ASSERT_EQ(nrq_process_terminate(process, &requested), int32_t{0});
  ASSERT_EQ(requested, int32_t{1});
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  nrq_process_free(process);
}

TEST(ProcessRuntimeTest, CapturedOutputTruncationIsReported) {
  constexpr int64_t kLimit = 16 * 1024 * 1024;
  void* command = create_command("powershell.exe");
  add_arg(command, "-NoProfile");
  add_arg(command, "-Command");
  add_arg(command, "[Console]::Out.Write('x' * 17825792)");
  set_stdio(command, 0, 2);
  set_stdio(command, 1, 1);
  set_stdio(command, 2, 1);
  void* process = spawn_or_fail(command);
  nrq_process_command_free(command);
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});

  void* bytes = nullptr;
  int64_t len = 0;
  ASSERT_EQ(nrq_process_stdout_bytes(process, &bytes, &len), int32_t{0});
  ASSERT_EQ(len, kLimit);
  if (bytes != nullptr) {
    ASSERT_EQ(nrq_process_byte_at(bytes, 0), static_cast<uint8_t>('x'));
    ASSERT_EQ(nrq_process_byte_at(bytes, kLimit - 1), static_cast<uint8_t>('x'));
  }
  nrq_process_free_bytes(bytes);
  int32_t truncated = -1;
  ASSERT_EQ(nrq_process_stream_truncated(process, 1, &truncated), int32_t{0});
  ASSERT_EQ(truncated, int32_t{1});
  truncated = -1;
  ASSERT_EQ(nrq_process_stream_truncated(process, 2, &truncated), int32_t{0});
  ASSERT_EQ(truncated, int32_t{0});
  nrq_process_free(process);

  void* brief = create_shell_command();
  add_shell_script(brief, "echo brief");
  set_stdio(brief, 0, 2);
  set_stdio(brief, 1, 1);
  set_stdio(brief, 2, 1);
  void* brief_process = spawn_or_fail(brief);
  nrq_process_command_free(brief);
  ASSERT_EQ(nrq_process_wait(brief_process), int32_t{0});
  truncated = -1;
  ASSERT_EQ(nrq_process_stream_truncated(brief_process, 1, &truncated),
            int32_t{0});
  ASSERT_EQ(truncated, int32_t{0});
  nrq_process_free(brief_process);
}

#if defined(NRQ_RUNTIME_DEBUG_ENABLED) && NRQ_RUNTIME_DEBUG_ENABLED
TEST(ProcessRuntimeTest, SpoolFailuresAreReportedExplicitly) {
  {
    SpoolFailGuard guard(1);
    void* command = create_shell_command();
    add_shell_script(command, "echo spool-create");
    set_stdio(command, 0, 2);
    set_stdio(command, 1, 3);
    void* process = reinterpret_cast<void*>(static_cast<intptr_t>(1));
    const int32_t status = nrq_process_spawn(command, &process);
    ASSERT_EQ(status, static_cast<int32_t>(ERROR_DISK_FULL));
    ASSERT_EQ(process, nullptr);
    nrq_process_command_free(command);
  }

  {
    // A spool write failure on the reader thread must surface as an error from
    // read_stream, never as a silent empty stream or fake EOF.
    SpoolFailGuard guard(2);
    void* command = create_shell_command();
    add_shell_script(command, "echo spool-write");
    set_stdio(command, 0, 2);
    set_stdio(command, 1, 3);
    set_stdio(command, 2, 3);
    void* process = spawn_or_fail(command);
    nrq_process_command_free(command);
    ASSERT_EQ(nrq_process_wait(process), int32_t{0});

    void* raw = reinterpret_cast<void*>(static_cast<intptr_t>(1));
    int64_t len = -1;
    int32_t eof = -1;
    const int32_t read_status = nrq_process_read_stream(
        process, 1, 1024, 0, &raw, &len, &eof);
    ASSERT_EQ(read_status, static_cast<int32_t>(ERROR_DISK_FULL));
    ASSERT_EQ(raw, nullptr);
    ASSERT_EQ(len, int64_t{0});
    ASSERT_EQ(eof, int32_t{0});
    nrq_process_free(process);
  }

  {
    // Mode-1 capture does not use the spool and is unaffected by spool faults.
    SpoolFailGuard guard(2);
    void* command = create_shell_command();
    add_shell_script(command, "echo pipe-ok");
    set_stdio(command, 0, 2);
    set_stdio(command, 1, 1);
    void* process = spawn_or_fail(command);
    nrq_process_command_free(command);
    ASSERT_EQ(nrq_process_wait(process), int32_t{0});
    ASSERT_TRUE(read_process_text(process, false).find("pipe-ok") !=
                string::npos);
    nrq_process_free(process);
  }

  {
    // After the fault is cleared, fresh mode-3 streams work normally.
    void* command = create_shell_command();
    add_shell_script(command, "echo spool-ok");
    set_stdio(command, 0, 2);
    set_stdio(command, 1, 3);
    void* process = spawn_or_fail(command);
    nrq_process_command_free(command);
    string collected;
    bool eof = false;
    int guard_count = 0;
    while (!eof && guard_count < 100) {
      ++guard_count;
      ASSERT_EQ(read_chunk(process, 1, 1024, 0, &collected, &eof), int32_t{0});
    }
    ASSERT_TRUE(eof);
    ASSERT_TRUE(collected.find("spool-ok") != string::npos);
    nrq_process_free(process);
  }
}
#endif
#endif

TEST(ProcessRuntimeTest, ReleasesResourcesAndQueriesHostHelpers) {
  void* warmup_cmd = create_shell_command();
  add_shell_script(warmup_cmd, "exit 0");
  set_stdio(warmup_cmd, 0, 2);
  set_stdio(warmup_cmd, 1, 2);
  set_stdio(warmup_cmd, 2, 2);
  void* warmup = spawn_or_fail(warmup_cmd);
  nrq_process_command_free(warmup_cmd);
  ASSERT_EQ(nrq_process_wait(warmup), int32_t{0});
  nrq_process_free(warmup);

#if defined(_WIN32)
  DWORD handle_count_before = 0;
  ASSERT_TRUE(GetProcessHandleCount(GetCurrentProcess(), &handle_count_before));
#endif

  for (int i = 0; i < 15; ++i) {
    void* command = create_shell_command();
    add_shell_script(command, "exit 3");
    set_stdio(command, 0, 2);
    set_stdio(command, 1, 1);
    set_stdio(command, 2, 1);
    void* process = spawn_or_fail(command);
    nrq_process_command_free(command);
    ASSERT_EQ(nrq_process_wait(process), int32_t{0});
    const ProcessStatus status = query_status(process);
    ASSERT_EQ(status.code, int64_t{3});
    nrq_process_free(process);
  }

  for (int i = 0; i < 10; ++i) {
    void* command = create_shell_command();
    add_shell_script(command, "echo stream-handle");
    set_stdio(command, 0, 2);
    set_stdio(command, 1, 3);
    set_stdio(command, 2, 3);
    void* process = spawn_or_fail(command);
    nrq_process_command_free(command);
    string collected;
    bool out_done = false;
    bool err_done = false;
    while (!out_done || !err_done) {
      if (!out_done) {
        ASSERT_EQ(read_chunk(process, 1, 1024, 0, &collected, &out_done),
                  int32_t{0});
      }
      if (!err_done) {
        ASSERT_EQ(read_chunk(process, 2, 1024, 0, &collected, &err_done),
                  int32_t{0});
      }
    }
    ASSERT_TRUE(collected.find("stream-handle") != string::npos);
    ASSERT_EQ(nrq_process_wait(process), int32_t{0});
    nrq_process_free(process);
  }

#if defined(_WIN32)
  DWORD handle_count_after = 0;
  ASSERT_TRUE(GetProcessHandleCount(GetCurrentProcess(), &handle_count_after));
  ASSERT_TRUE(handle_count_after <= handle_count_before + 2);
#endif

  void* executable = nullptr;
  ASSERT_EQ(nrq_process_current_executable(&executable), int32_t{0});
  ASSERT_NE(executable, nullptr);
  const string exe_path(nrq_process_cstr_view(executable));
  ASSERT_TRUE(exe_path.size() > 4);
#if defined(_WIN32)
  const wstring exe_wide = utf8_to_wide(exe_path);
  ASSERT_TRUE(GetFileAttributesW(exe_wide.c_str()) != INVALID_FILE_ATTRIBUTES);
#else
  ASSERT_TRUE(std::filesystem::exists(exe_path));
#endif
  ASSERT_EQ(nrq_process_current_executable(nullptr),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
  nrq_process_free_bytes(executable);

  void* message = nullptr;
  ASSERT_EQ(nrq_process_error_message(2, &message), int32_t{0});
  ASSERT_NE(message, nullptr);
  ASSERT_TRUE(string(nrq_process_cstr_view(message)).size() > 0);
  nrq_process_free_bytes(message);
  ASSERT_EQ(nrq_process_error_message(2, nullptr),
            static_cast<int32_t>(ERROR_INVALID_PARAMETER));
}

#if defined(__linux__)
TEST(ProcessRuntimeTest, LinuxExecutableReplacementDuringLookupRunsValidatedImage) {
  namespace fs = std::filesystem;
  TempDir root("replace");
  const fs::path bin_dir = root.path / "bin";
  ASSERT_TRUE(fs::create_directories(bin_dir));
  const fs::path candidate = bin_dir / "nrq_race_program";
  const fs::path replacement = bin_dir / "nrq_race_program.new";
  write_executable_script(candidate, "#!/bin/sh\nexit 7\n");
  write_executable_script(replacement, "#!/bin/sh\nexit 9\n");

  const fs::path fifo = root.path / "spawn-block.fifo";
  ASSERT_EQ(::mkfifo(fifo.c_str(), 0600), 0);

  void* command = create_command("nrq_race_program");
  const string bin_utf8 = path_to_utf8(bin_dir);
  ASSERT_EQ(nrq_process_command_set_env(command, "PATH", bin_utf8.c_str()),
            int32_t{0});
  set_stdio(command, 0, 2);
  set_stdio(command, 2, 2);
  const string fifo_utf8 = path_to_utf8(fifo);
  ASSERT_EQ(nrq_process_command_set_output_file(command, 1, fifo_utf8.c_str()),
            int32_t{0});

  bool replaced = false;
  BlockedSpawnResult spawned = spawn_blocked_on_output_fifo(
      command, fifo_utf8, [&]() {
        std::error_code ec;
        fs::rename(replacement, candidate, ec);
        replaced = !ec;
      });
  nrq_process_command_free(command);
  if (spawned.fifo_reader >= 0) ::close(spawned.fifo_reader);

  ASSERT_TRUE(spawned.blocked);
  ASSERT_TRUE(replaced);
  ASSERT_EQ(spawned.status, int32_t{0});
  ASSERT_NE(spawned.process, nullptr);
  ASSERT_EQ(nrq_process_wait(spawned.process), int32_t{0});
  // The validated inode (exit 7) must launch, not the replacement (exit 9).
  ASSERT_EQ(query_status(spawned.process).code, int64_t{7});
  nrq_process_free(spawned.process);
}

TEST(ProcessRuntimeTest, LinuxPermissionChangeDuringLookupIsRejected) {
  namespace fs = std::filesystem;
  TempDir root("chmod");
  const fs::path candidate = root.path / "nrq_perm_program";
  write_executable_script(candidate, "#!/bin/sh\nexit 0\n");

  const fs::path fifo = root.path / "spawn-block.fifo";
  ASSERT_EQ(::mkfifo(fifo.c_str(), 0600), 0);

  const string candidate_utf8 = path_to_utf8(candidate);
  void* command = create_command(candidate_utf8);
  set_stdio(command, 0, 2);
  set_stdio(command, 2, 2);
  const string fifo_utf8 = path_to_utf8(fifo);
  ASSERT_EQ(nrq_process_command_set_output_file(command, 1, fifo_utf8.c_str()),
            int32_t{0});

  bool changed = false;
  BlockedSpawnResult spawned = spawn_blocked_on_output_fifo(
      command, fifo_utf8, [&]() {
        changed = (::chmod(candidate.c_str(), 0644) == 0);
      });
  nrq_process_command_free(command);
  if (spawned.fifo_reader >= 0) ::close(spawned.fifo_reader);

  ASSERT_TRUE(spawned.blocked);
  ASSERT_TRUE(changed);
  // Removing every execute bit after validation must make exec fail with
  // access denied rather than launching the now non-executable inode.
  ASSERT_EQ(spawned.status, static_cast<int32_t>(ERROR_ACCESS_DENIED));
  ASSERT_EQ(spawned.process, nullptr);
}

TEST(ProcessRuntimeTest, LinuxPathLookupHandlesSpacesUnusualArgsAndShadows) {
  namespace fs = std::filesystem;
  TempDir root("lookup");
  const fs::path spaced_bin = root.path / "bin dir (odd);chars";
  ASSERT_TRUE(fs::create_directories(spaced_bin));
  const fs::path tool = spaced_bin / "nrq tool (x)";
  write_executable_script(tool,
                          "#!/bin/sh\n"
                          "for a in \"$@\"; do\n"
                          "  printf '[%s]\\n' \"$a\"\n"
                          "done\n");

  // An earlier PATH directory holds a non-executable file with the same name;
  // lookup must skip it and find the executable in the later directory.
  const fs::path shadow_bin = root.path / "shadow bin";
  ASSERT_TRUE(fs::create_directories(shadow_bin));
  const fs::path shadow = shadow_bin / "nrq tool (x)";
  write_executable_script(shadow, "#!/bin/sh\nexit 42\n");
  ASSERT_EQ(::chmod(shadow.c_str(), 0644), 0);

  void* command = create_command("nrq tool (x)");
  const string path_env = path_to_utf8(shadow_bin) + ":" + path_to_utf8(spaced_bin);
  ASSERT_EQ(nrq_process_command_set_env(command, "PATH", path_env.c_str()),
            int32_t{0});
  add_arg(command, "plain");
  add_arg(command, "with space");
  add_arg(command, "quote'\"");
  add_arg(command, "semi;colon&amp|pipe>redir");
  add_arg(command, "");
  add_arg(command, "trailing ");
  set_stdio(command, 0, 2);
  set_stdio(command, 1, 1);
  set_stdio(command, 2, 1);
  void* process = spawn_or_fail(command);
  nrq_process_command_free(command);

  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  ASSERT_EQ(query_status(process).code, int64_t{0});
  const string output = read_process_text(process, false);
  nrq_process_free(process);
  const string expected =
      "[plain]\n"
      "[with space]\n"
      "[quote'\"]\n"
      "[semi;colon&amp|pipe>redir]\n"
      "[]\n"
      "[trailing ]\n";
  ASSERT_EQ(output, expected);
}

TEST(ProcessRuntimeTest, LinuxExplicitPathsReportAccurateErrors) {
  namespace fs = std::filesystem;
  TempDir root("explicit");
  const fs::path spaced = root.path / "dir with space;and&odd";
  ASSERT_TRUE(fs::create_directories(spaced));
  const fs::path tool = spaced / "run me (1)";
  write_executable_script(tool, "#!/bin/sh\nexit 0\n");

  // Explicit paths with spaces and shell metacharacters run verbatim.
  void* command = create_command(path_to_utf8(tool));
  set_stdio(command, 0, 2);
  set_stdio(command, 1, 1);
  set_stdio(command, 2, 1);
  void* process = spawn_or_fail(command);
  nrq_process_command_free(command);
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  ASSERT_EQ(query_status(process).code, int64_t{0});
  ASSERT_TRUE(read_process_text(process, false).empty());
  nrq_process_free(process);

  auto spawn_status = [](void* cmd, void** out_process) {
    void* proc = reinterpret_cast<void*>(static_cast<uintptr_t>(1));
    const int32_t status = nrq_process_spawn(cmd, &proc);
    if (out_process != nullptr) *out_process = proc;
    return status;
  };

  const fs::path missing = root.path / "no such program";
  void* missing_cmd = create_command(path_to_utf8(missing));
  void* missing_process = nullptr;
  ASSERT_EQ(spawn_status(missing_cmd, &missing_process),
            static_cast<int32_t>(ERROR_FILE_NOT_FOUND));
  ASSERT_EQ(missing_process, nullptr);
  nrq_process_command_free(missing_cmd);

  const fs::path plain_dir = root.path / "plain dir";
  ASSERT_TRUE(fs::create_directories(plain_dir));
  void* dir_cmd = create_command(path_to_utf8(plain_dir));
  void* dir_process = nullptr;
  ASSERT_EQ(spawn_status(dir_cmd, &dir_process),
            static_cast<int32_t>(ERROR_ACCESS_DENIED));
  ASSERT_EQ(dir_process, nullptr);
  nrq_process_command_free(dir_cmd);

  const fs::path non_exec = spaced / "not executable";
  write_executable_script(non_exec, "#!/bin/sh\nexit 0\n");
  ASSERT_EQ(::chmod(non_exec.c_str(), 0644), 0);
  void* non_exec_cmd = create_command(path_to_utf8(non_exec));
  void* non_exec_process = nullptr;
  ASSERT_EQ(spawn_status(non_exec_cmd, &non_exec_process),
            static_cast<int32_t>(ERROR_ACCESS_DENIED));
  ASSERT_EQ(non_exec_process, nullptr);
  nrq_process_command_free(non_exec_cmd);

  // A non-executable file found through PATH is remembered as the fallback
  // error when no later directory has an executable match.
  TempDir bare_root("bare-noexec");
  const fs::path bare_bin = bare_root.path / "bin";
  ASSERT_TRUE(fs::create_directories(bare_bin));
  const fs::path bare_tool = bare_bin / "nrq_noexec_only";
  write_executable_script(bare_tool, "#!/bin/sh\nexit 0\n");
  ASSERT_EQ(::chmod(bare_tool.c_str(), 0644), 0);
  void* bare_cmd = create_command("nrq_noexec_only");
  ASSERT_EQ(nrq_process_command_set_env(bare_cmd, "PATH",
                                        path_to_utf8(bare_bin).c_str()),
            int32_t{0});
  void* bare_process = nullptr;
  ASSERT_EQ(spawn_status(bare_cmd, &bare_process),
            static_cast<int32_t>(ERROR_ACCESS_DENIED));
  ASSERT_EQ(bare_process, nullptr);
  nrq_process_command_free(bare_cmd);

  // An unreadable/unsearchable parent directory is inaccessible unless the
  // process can bypass permission bits (for example by running as root).
  if (::geteuid() != 0) {
    const fs::path locked = root.path / "locked";
    ASSERT_TRUE(fs::create_directories(locked));
    const fs::path hidden_tool = locked / "hidden tool";
    write_executable_script(hidden_tool, "#!/bin/sh\nexit 0\n");
    ASSERT_EQ(::chmod(locked.c_str(), 0), 0);
    void* locked_cmd = create_command(path_to_utf8(hidden_tool));
    void* locked_process = nullptr;
    const int32_t locked_status = spawn_status(locked_cmd, &locked_process);
    nrq_process_command_free(locked_cmd);
    ASSERT_EQ(::chmod(locked.c_str(), 0700), 0);
    ASSERT_EQ(locked_status, static_cast<int32_t>(ERROR_ACCESS_DENIED));
    ASSERT_EQ(locked_process, nullptr);

    const fs::path unreadable = spaced / "mode zero";
    write_executable_script(unreadable, "#!/bin/sh\nexit 0\n");
    ASSERT_EQ(::chmod(unreadable.c_str(), 0), 0);
    void* zero_cmd = create_command(path_to_utf8(unreadable));
    void* zero_process = nullptr;
    const int32_t zero_status = spawn_status(zero_cmd, &zero_process);
    nrq_process_command_free(zero_cmd);
    ASSERT_EQ(zero_status, static_cast<int32_t>(ERROR_ACCESS_DENIED));
    ASSERT_EQ(zero_process, nullptr);
  }
}

TEST(ProcessRuntimeTest, LinuxBareNameDoesNotSearchParentCwdImplicitly) {
  namespace fs = std::filesystem;
  TempDir root("cwd-not-searched");
  const fs::path work = root.path / "work dir";
  const fs::path bin = root.path / "path bin";
  ASSERT_TRUE(fs::create_directories(work));
  ASSERT_TRUE(fs::create_directories(bin));
  const fs::path planted = work / "nrq_path_only_tool";
  const fs::path intended = bin / "nrq_path_only_tool";
  write_executable_script(planted, "#!/bin/sh\nexit 11\n");
  write_executable_script(intended, "#!/bin/sh\nexit 22\n");

  ScopedCwd cwd;
  std::error_code ec;
  fs::current_path(work, ec);
  ASSERT_FALSE(ec);
  void* command = create_command("nrq_path_only_tool");
  ASSERT_EQ(nrq_process_command_set_env(command, "PATH",
                                        path_to_utf8(bin).c_str()),
            int32_t{0});
  set_stdio(command, 0, 2);
  set_stdio(command, 1, 2);
  set_stdio(command, 2, 2);
  void* process = spawn_or_fail(command);
  nrq_process_command_free(command);
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  // Only PATH entries are searched; a file in the parent CWD is ignored.
  ASSERT_EQ(query_status(process).code, int64_t{22});
  nrq_process_free(process);
}

TEST(ProcessRuntimeTest, LinuxChildEnvironmentIsolationDoesNotLeakParentPath) {
  namespace fs = std::filesystem;
  TempDir root("env-isolation");
  const fs::path hostile = root.path / "parent-only";
  ASSERT_TRUE(fs::create_directories(hostile));
  const fs::path tool = hostile / "nrq_parent_only_tool";
  write_executable_script(tool, "#!/bin/sh\nexit 0\n");

  const char* prior = ::getenv("PATH");
  const string saved = prior != nullptr ? prior : "";
  const bool had_path = prior != nullptr;
  ASSERT_EQ(::setenv("PATH", path_to_utf8(hostile).c_str(), 1), 0);

  void* command = create_command("nrq_parent_only_tool");
  nrq_process_command_set_inherit_environment(command, 0);
  set_stdio(command, 0, 2);
  set_stdio(command, 1, 2);
  set_stdio(command, 2, 2);
  void* process = nullptr;
  const int32_t status = nrq_process_spawn(command, &process);
  nrq_process_command_free(command);

  if (had_path) {
    ASSERT_EQ(::setenv("PATH", saved.c_str(), 1), 0);
  } else {
    ASSERT_EQ(::unsetenv("PATH"), 0);
  }

  // With inheritance disabled and no child PATH, lookup uses the default
  // search path and must not consult the parent's PATH.
  ASSERT_EQ(status, static_cast<int32_t>(ERROR_FILE_NOT_FOUND));
  ASSERT_EQ(process, nullptr);
}

TEST(ProcessRuntimeTest, LinuxRelativePathEntriesUseChildWorkingDirectory) {
  namespace fs = std::filesystem;
  TempDir root("relative-path");
  const fs::path work = root.path / "work dir";
  const fs::path work_bin = work / "bin";
  const fs::path parent_bin = root.path / "bin";
  ASSERT_TRUE(fs::create_directories(work_bin));
  ASSERT_TRUE(fs::create_directories(parent_bin));
  const fs::path work_root_tool = work / "nrq_rel_root_tool";
  const fs::path parent_root_tool = root.path / "nrq_rel_root_tool";
  const fs::path work_tool = work_bin / "nrq_rel_tool";
  const fs::path parent_tool = parent_bin / "nrq_rel_tool";
  write_executable_script(work_root_tool, "#!/bin/sh\nexit 31\n");
  write_executable_script(parent_root_tool, "#!/bin/sh\nexit 32\n");
  write_executable_script(work_tool, "#!/bin/sh\nexit 33\n");
  write_executable_script(parent_tool, "#!/bin/sh\nexit 44\n");

  ScopedCwd cwd;
  std::error_code ec;
  fs::current_path(root.path, ec);
  ASSERT_FALSE(ec);

  auto run_expecting = [&](const char* program, const char* path_value,
                           const fs::path& child_dir, int64_t expected) {
    void* command = create_command(program);
    ASSERT_EQ(nrq_process_command_set_working_directory(
                  command, path_to_utf8(child_dir).c_str()),
              int32_t{0});
    ASSERT_EQ(nrq_process_command_set_env(command, "PATH", path_value),
              int32_t{0});
    set_stdio(command, 0, 2);
    set_stdio(command, 1, 2);
    set_stdio(command, 2, 2);
    void* process = spawn_or_fail(command);
    nrq_process_command_free(command);
    ASSERT_EQ(nrq_process_wait(process), int32_t{0});
    ASSERT_EQ(query_status(process).code, expected);
    nrq_process_free(process);
  };

  // Relative PATH entry "bin" resolves under the child's working directory,
  // not the parent's identical "bin" directory.
  run_expecting("nrq_rel_tool", "bin", work, 33);
  // "." and an empty PATH entry also resolve against the child working dir.
  run_expecting("nrq_rel_root_tool", ".", work, 31);
  run_expecting("nrq_rel_root_tool", ":", work, 31);

  // Explicit relative program paths keep their existing parent-CWD meaning
  // and execute the same opened object after the child chdir.
  void* explicit_cmd = create_command("./nrq_rel_root_tool");
  ASSERT_EQ(nrq_process_command_set_working_directory(
                explicit_cmd, path_to_utf8(work).c_str()),
            int32_t{0});
  set_stdio(explicit_cmd, 0, 2);
  set_stdio(explicit_cmd, 1, 2);
  set_stdio(explicit_cmd, 2, 2);
  void* explicit_process = spawn_or_fail(explicit_cmd);
  nrq_process_command_free(explicit_cmd);
  ASSERT_EQ(nrq_process_wait(explicit_process), int32_t{0});
  ASSERT_EQ(query_status(explicit_process).code, int64_t{32});
  nrq_process_free(explicit_process);
}

TEST(ProcessRuntimeTest, LinuxWriteStdinPreservesAlreadyPendingSigpipe) {
  void* command = create_shell_command();
  // Close the child's stdin, announce readiness on stderr, then stay alive so
  // the parent can deterministically write to the now-broken pipe.
  add_shell_script(command, "exec 0<&-; printf ready >&2; sleep 5");
  set_stdio(command, 0, 1);
  set_stdio(command, 1, 2);
  set_stdio(command, 2, 1);
  void* process = spawn_or_fail(command);
  nrq_process_command_free(command);

  string announced;
  for (int attempt = 0; attempt < 5000; ++attempt) {
    announced = read_process_text(process, true);
    if (announced.find("ready") != string::npos) break;
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  ASSERT_TRUE(announced.find("ready") != string::npos);

  sigset_t blocked;
  sigset_t previous;
  sigset_t pending;
  sigemptyset(&blocked);
  sigaddset(&blocked, SIGPIPE);
  ASSERT_EQ(::pthread_sigmask(SIG_BLOCK, &blocked, &previous), 0);
  ASSERT_EQ(::raise(SIGPIPE), 0);
  sigemptyset(&pending);
  ASSERT_EQ(::sigpending(&pending), 0);
  ASSERT_EQ(sigismember(&pending, SIGPIPE), 1);

  // The failed pipe write must consume only the SIGPIPE it raises itself, not
  // the signal that was already pending before the call.
  ASSERT_EQ(nrq_process_write_stdin(process, "x", 1),
            static_cast<int32_t>(ERROR_BROKEN_PIPE));
  sigemptyset(&pending);
  ASSERT_EQ(::sigpending(&pending), 0);
  ASSERT_EQ(sigismember(&pending, SIGPIPE), 1);

  struct timespec zero = {0, 0};
  ASSERT_EQ(::sigtimedwait(&blocked, nullptr, &zero), SIGPIPE);
  ASSERT_EQ(::pthread_sigmask(SIG_SETMASK, &previous, nullptr), 0);
  nrq_process_free(process);
}

TEST(ProcessRuntimeTest, LinuxCapturedAndSpooledOutputAreBoundedAndReported) {
  constexpr int64_t kLimit = 16 * 1024 * 1024;
  constexpr int64_t kProduced = kLimit + 1024 * 1024;

  // Mode 1: keep draining the child pipe but capture at most 16 MiB.
  {
    void* command = create_shell_command();
    add_shell_script(command, "head -c " + std::to_string(kProduced) +
                                  " /dev/zero");
    set_stdio(command, 0, 2);
    set_stdio(command, 1, 1);
    set_stdio(command, 2, 1);
    void* process = spawn_or_fail(command);
    nrq_process_command_free(command);
    ASSERT_EQ(nrq_process_wait(process), int32_t{0});

    void* bytes = nullptr;
    int64_t byte_count = 0;
    ASSERT_EQ(nrq_process_stdout_bytes(process, &bytes, &byte_count),
              int32_t{0});
    ASSERT_EQ(byte_count, kLimit);
    nrq_process_free_bytes(bytes);

    int32_t truncated = -1;
    ASSERT_EQ(nrq_process_stream_truncated(process, 1, &truncated), int32_t{0});
    ASSERT_EQ(truncated, 1);
    truncated = -1;
    ASSERT_EQ(nrq_process_stream_truncated(process, 2, &truncated), int32_t{0});
    ASSERT_EQ(truncated, 0);
    nrq_process_free(process);
  }

  // Mode 3: unread spool backlog is capped at 16 MiB; waiting forces the
  // reader to discard the excess while keeping EOF condition intact.
  {
    void* command = create_shell_command();
    add_shell_script(command, "head -c " + std::to_string(kProduced) +
                                  " /dev/zero");
    set_stdio(command, 0, 2);
    set_stdio(command, 1, 3);
    set_stdio(command, 2, 3);
    void* process = spawn_or_fail(command);
    nrq_process_command_free(command);
    ASSERT_EQ(nrq_process_wait(process), int32_t{0});

    int64_t total = 0;
    bool eof = false;
    int guard = 0;
    while (!eof && guard < 1000) {
      ++guard;
      void* raw = nullptr;
      int64_t len = 0;
      int32_t eof_flag = 0;
      const int32_t status = nrq_process_read_stream(
          process, 1, 1024 * 1024, 0, &raw, &len, &eof_flag);
      ASSERT_EQ(status, int32_t{0});
      total += len;
      eof = eof_flag != 0;
      nrq_process_free_bytes(raw);
    }
    ASSERT_TRUE(eof);
    ASSERT_EQ(total, kLimit);

    int32_t truncated = -1;
    ASSERT_EQ(nrq_process_stream_truncated(process, 1, &truncated), int32_t{0});
    ASSERT_EQ(truncated, 1);
    truncated = -1;
    ASSERT_EQ(nrq_process_stream_truncated(process, 2, &truncated), int32_t{0});
    ASSERT_EQ(truncated, 0);
    nrq_process_free(process);
  }

  // Small output is not reported as truncated, and invalid queries fail.
  {
    void* command = create_shell_command();
    add_shell_script(command, "printf small");
    set_stdio(command, 0, 2);
    set_stdio(command, 1, 1);
    set_stdio(command, 2, 1);
    void* process = spawn_or_fail(command);
    nrq_process_command_free(command);
    ASSERT_EQ(nrq_process_wait(process), int32_t{0});
    int32_t truncated = -1;
    ASSERT_EQ(nrq_process_stream_truncated(process, 1, &truncated), int32_t{0});
    ASSERT_EQ(truncated, 0);
    ASSERT_EQ(nrq_process_stream_truncated(nullptr, 1, &truncated),
              static_cast<int32_t>(ERROR_INVALID_PARAMETER));
    ASSERT_EQ(nrq_process_stream_truncated(process, 0, &truncated),
              static_cast<int32_t>(ERROR_INVALID_PARAMETER));
    ASSERT_EQ(nrq_process_stream_truncated(process, 3, &truncated),
              static_cast<int32_t>(ERROR_INVALID_PARAMETER));
    ASSERT_EQ(nrq_process_stream_truncated(process, 1, nullptr),
              static_cast<int32_t>(ERROR_INVALID_PARAMETER));
    nrq_process_free(process);
  }
}
#endif
