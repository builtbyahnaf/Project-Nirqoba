#include "test_harness.h"

#if defined(_WIN32)
#include <windows.h>
#else
#include "win32_errors_linux.h"
#include <unistd.h>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include "nirqoba/runtime/env.h"
#include "nirqoba/runtime/process.h"

using namespace std;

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
