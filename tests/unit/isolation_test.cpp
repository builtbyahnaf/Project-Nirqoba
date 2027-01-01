#include "test_harness.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "nirqoba/runtime/env.h"
#include "nirqoba/runtime/isolation.h"
#include "nirqoba/runtime/process.h"

namespace {

std::filesystem::path unique_temp_dir(const char* tag) {
  static int counter = 0;
  const std::string name =
      std::string("nrq_iso_") + tag + "_" + std::to_string(++counter) + "_" +
      std::to_string(std::rand());
  std::filesystem::path dir =
      std::filesystem::temp_directory_path() / name;
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  std::filesystem::create_directories(dir, ec);
  return dir;
}

int32_t create_policy(void** out_policy) {
  return nrq_isolation_policy_create(out_policy);
}

int32_t create_command(const char* program, void** out_command) {
  return nrq_process_command_create(program, out_command);
}

void add_arg(void* command, const std::string& arg) {
  ASSERT_EQ(nrq_process_command_add_arg(command, arg.c_str()), int32_t{0});
}

#if defined(_WIN32)
std::wstring utf8_to_wide(const std::string& text) {
  if (text.empty()) return std::wstring();
  const int needed = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                         static_cast<int>(text.size()), nullptr,
                                         0);
  if (needed <= 0) return std::wstring();
  std::wstring out(static_cast<size_t>(needed), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                      out.data(), needed);
  return out;
}

std::string wide_to_utf8(const std::wstring& text) {
  if (text.empty()) return std::string();
  const int needed = WideCharToMultiByte(CP_UTF8, 0, text.data(),
                                         static_cast<int>(text.size()), nullptr,
                                         0, nullptr, nullptr);
  if (needed <= 0) return std::string();
  std::string out(static_cast<size_t>(needed), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                      out.data(), needed, nullptr, nullptr);
  return out;
}

std::string shell_path() {
  wchar_t buffer[MAX_PATH];
  const DWORD length =
      GetEnvironmentVariableW(L"ComSpec", buffer, MAX_PATH);
  if (length > 0 && length < MAX_PATH) {
    return wide_to_utf8(std::wstring(buffer, length));
  }
  return "C:\\Windows\\System32\\cmd.exe";
}

void* create_shell(const std::string& script) {
  void* command = nullptr;
  ASSERT_EQ(create_command(shell_path().c_str(), &command), int32_t{0});
  ASSERT_NE(command, nullptr);
  add_arg(command, "/d");
  add_arg(command, "/c");
  add_arg(command, script);
  return command;
}
#endif

void set_captured_stdio(void* command) {
  ASSERT_EQ(nrq_process_command_set_stdio(command, 1, 1), int32_t{0});
  ASSERT_EQ(nrq_process_command_set_stdio(command, 2, 1), int32_t{0});
}

void* spawn_isolated_or_fail(void* command, void* policy) {
  void* process = nullptr;
  const int32_t status = nrq_process_spawn_isolated(command, policy, &process);
  ASSERT_EQ(status, int32_t{0});
  ASSERT_NE(process, nullptr);
  return process;
}

std::string read_process_text(void* process, bool stderr_stream) {
  void* raw = nullptr;
  const int32_t status =
      stderr_stream ? nrq_process_stderr_text(process, &raw)
                    : nrq_process_stdout_text(process, &raw);
  ASSERT_EQ(status, int32_t{0});
  std::string out =
      raw != nullptr ? std::string(static_cast<const char*>(raw)) : "";
  nrq_process_free_bytes(raw);
  return out;
}

NrqIsolationBoundaryInfo query_info(void* process) {
  NrqIsolationBoundaryInfo info{};
  ASSERT_EQ(nrq_isolation_process_info(process, &info), int32_t{0});
  ASSERT_EQ(info.struct_size,
            static_cast<uint32_t>(sizeof(NrqIsolationBoundaryInfo)));
  return info;
}

}  // namespace

TEST(IsolationTest, PolicyDefaultsAndValidationRejectUnsafeShapes) {
  ASSERT_EQ(nrq_isolation_available(), int32_t{1});
#if defined(_WIN32)
  const uint32_t guarantees = nrq_isolation_guarantees();
  ASSERT_NE(guarantees & NRQ_ISO_GUARANTEE_JOB_OBJECT, 0u);
  ASSERT_NE(guarantees & NRQ_ISO_GUARANTEE_HANDLE_INHERITANCE, 0u);
  ASSERT_NE(guarantees & NRQ_ISO_GUARANTEE_MEMORY_LIMIT, 0u);
  ASSERT_NE(guarantees & NRQ_ISO_GUARANTEE_CPU_LIMIT, 0u);
  ASSERT_NE(guarantees & NRQ_ISO_GUARANTEE_PROCESS_LIMIT, 0u);
  ASSERT_NE(guarantees & NRQ_ISO_GUARANTEE_WALL_TIMEOUT, 0u);
  ASSERT_NE(guarantees & NRQ_ISO_GUARANTEE_OUTPUT_LIMIT, 0u);
  ASSERT_NE(guarantees & NRQ_ISO_GUARANTEE_ENVIRONMENT_CONTROL, 0u);
  ASSERT_NE(guarantees & NRQ_ISO_GUARANTEE_FS_LAUNCH_ROOTS, 0u);
  // Network deny has no qualified Windows enforcement primitive yet.
  ASSERT_EQ(guarantees & NRQ_ISO_GUARANTEE_NETWORK_DENY, 0u);
#endif

  void* policy = nullptr;
  ASSERT_EQ(create_policy(&policy), int32_t{0});
  ASSERT_NE(policy, nullptr);
  ASSERT_EQ(nrq_isolation_policy_validate(policy), int32_t{0});

  ASSERT_EQ(nrq_isolation_policy_set_limits(
                policy, 0, 0, 0, 0, 16ull * 1024ull * 1024ull),
            -NRQ_ISO_ERR_POLICY);
  ASSERT_EQ(nrq_isolation_policy_set_limits(policy, 0, 0, 0, 1, 0),
            -NRQ_ISO_ERR_POLICY);
  ASSERT_EQ(nrq_isolation_policy_set_limits(
                policy, 0, 0, 0, 1, (1024ull * 1024ull * 1024ull) + 1),
            -NRQ_ISO_ERR_POLICY);
  ASSERT_EQ(nrq_isolation_policy_set_environment(policy, 7),
            -NRQ_ISO_ERR_INVALID);
  ASSERT_EQ(nrq_isolation_policy_set_network(policy, 7),
            -NRQ_ISO_ERR_INVALID);
  ASSERT_EQ(nrq_isolation_policy_set_network(policy, NRQ_ISO_NETWORK_DENY),
            int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_validate(policy),
            -NRQ_ISO_ERR_UNSUPPORTED);
  ASSERT_EQ(nrq_isolation_policy_set_network(policy, NRQ_ISO_NETWORK_ALLOW),
            int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_validate(policy), int32_t{0});

  ASSERT_EQ(nrq_isolation_policy_add_fs_root(policy, "", NRQ_ISO_FS_READ),
            -NRQ_ISO_ERR_POLICY);
  ASSERT_EQ(nrq_isolation_policy_add_fs_root(policy, "C:/tmp/../escape",
                                             NRQ_ISO_FS_READ),
            -NRQ_ISO_ERR_POLICY);
  // Device namespaces, UNC roots, drive-relative and relative paths are not
  // acceptable filesystem roots.
  ASSERT_EQ(nrq_isolation_policy_add_fs_root(
                policy, "\\\\.\\pipe\\nrqba", NRQ_ISO_FS_READ),
            -NRQ_ISO_ERR_POLICY);
  ASSERT_EQ(nrq_isolation_policy_add_fs_root(
                policy, "\\\\?\\C:\\tmp", NRQ_ISO_FS_READ),
            -NRQ_ISO_ERR_POLICY);
  ASSERT_EQ(nrq_isolation_policy_add_fs_root(
                policy, "//?/C:/tmp", NRQ_ISO_FS_READ),
            -NRQ_ISO_ERR_POLICY);
  ASSERT_EQ(nrq_isolation_policy_add_fs_root(
                policy, "\\\\server\\share", NRQ_ISO_FS_READ),
            -NRQ_ISO_ERR_POLICY);
  ASSERT_EQ(nrq_isolation_policy_add_fs_root(
                policy, "relative/path", NRQ_ISO_FS_READ),
            -NRQ_ISO_ERR_POLICY);
  ASSERT_EQ(nrq_isolation_policy_add_fs_root(
                policy, "C:relative", NRQ_ISO_FS_READ),
            -NRQ_ISO_ERR_POLICY);
  ASSERT_EQ(nrq_isolation_policy_add_fs_root(policy, "C:/tmp", 0),
            -NRQ_ISO_ERR_INVALID);
  ASSERT_EQ(nrq_isolation_policy_add_fs_root(policy, "C:/tmp", 8),
            -NRQ_ISO_ERR_INVALID);
  ASSERT_EQ(nrq_isolation_policy_add_fs_root(policy, "C:/tmp",
                                             NRQ_ISO_FS_READ),
            int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_validate(policy), int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_clear_fs_roots(policy), int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_validate(policy), int32_t{0});

  ASSERT_EQ(nrq_isolation_policy_validate(nullptr), -NRQ_ISO_ERR_INVALID);
  ASSERT_EQ(nrq_isolation_policy_set_limits(nullptr, 0, 0, 0, 1, 1024),
            -NRQ_ISO_ERR_INVALID);
  ASSERT_EQ(nrq_isolation_policy_set_environment(nullptr, 0),
            -NRQ_ISO_ERR_INVALID);
  ASSERT_EQ(nrq_isolation_policy_set_network(nullptr, 0),
            -NRQ_ISO_ERR_INVALID);
  ASSERT_EQ(nrq_isolation_policy_clear_fs_roots(nullptr),
            -NRQ_ISO_ERR_INVALID);
  ASSERT_EQ(nrq_isolation_policy_create(nullptr), -NRQ_ISO_ERR_INVALID);
  nrq_isolation_policy_free(policy);
  nrq_isolation_policy_free(nullptr);
}


TEST(IsolationTest, PolicyFsRootListIsBounded) {
  void* policy = nullptr;
  ASSERT_EQ(create_policy(&policy), int32_t{0});
  for (int i = 0; i < 256; ++i) {
    const std::string root = "C:/nrq_iso_roots/" + std::to_string(i);
    ASSERT_EQ(nrq_isolation_policy_add_fs_root(policy, root.c_str(),
                                               NRQ_ISO_FS_READ),
              int32_t{0});
  }
  ASSERT_EQ(nrq_isolation_policy_validate(policy), int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_add_fs_root(
                policy, "C:/nrq_iso_roots/overflow", NRQ_ISO_FS_READ),
            -NRQ_ISO_ERR_POLICY);
  ASSERT_EQ(nrq_isolation_policy_validate(policy), int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_clear_fs_roots(policy), int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_add_fs_root(
                policy, "C:/nrq_iso_roots/reused", NRQ_ISO_FS_READ),
            int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_validate(policy), int32_t{0});
  nrq_isolation_policy_free(policy);
}

TEST(IsolationTest, EnvironmentClearsByDefaultAndInheritsWhenRequested) {
#if defined(_WIN32)
  const char* name = "NRQ_ISO_ISOLATION_MARKER";
  const char* value = "marker_value_8472";
  ASSERT_EQ(nrq_env_set(name, value), int32_t{0});

  void* clear_policy = nullptr;
  ASSERT_EQ(create_policy(&clear_policy), int32_t{0});
  void* command = create_shell(std::string("set ") + name);
  set_captured_stdio(command);
  void* process = spawn_isolated_or_fail(command, clear_policy);
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  const std::string cleared_output = read_process_text(process, false);
  ASSERT_TRUE(cleared_output.find(value) == std::string::npos);
  const NrqIsolationBoundaryInfo cleared_info = query_info(process);
  ASSERT_NE(cleared_info.flags & NRQ_ISO_INFO_ISOLATED, 0u);
  ASSERT_NE(cleared_info.flags & NRQ_ISO_INFO_ENV_CLEARED, 0u);
  ASSERT_EQ(cleared_info.termination_reason, NRQ_ISO_REASON_EXITED);
  ASSERT_EQ(cleared_info.running, int32_t{0});
  nrq_process_free(process);
  nrq_process_command_free(command);
  nrq_isolation_policy_free(clear_policy);

  void* inherit_policy = nullptr;
  ASSERT_EQ(create_policy(&inherit_policy), int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_set_environment(inherit_policy,
                                                 NRQ_ISO_ENV_INHERIT),
            int32_t{0});
  command = create_shell(std::string("set ") + name);
  set_captured_stdio(command);
  process = spawn_isolated_or_fail(command, inherit_policy);
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  const std::string inherited_output = read_process_text(process, false);
  ASSERT_TRUE(inherited_output.find(value) != std::string::npos);
  const NrqIsolationBoundaryInfo inherited_info = query_info(process);
  ASSERT_EQ(inherited_info.flags & NRQ_ISO_INFO_ENV_CLEARED, 0u);
  nrq_process_free(process);
  nrq_process_command_free(command);
  nrq_isolation_policy_free(inherit_policy);
  ASSERT_EQ(nrq_env_remove(name), int32_t{0});
#endif
}



TEST(IsolationTest, EnvironmentClearKeepsExplicitCommandOverrides) {
#if defined(_WIN32)
  const char* name = "NRQ_ISO_OVERRIDE_MARKER";
  const char* parent_value = "PARENT_SECRET_12345";
  const char* child_value = "CHILD_OVERRIDE_67890";
  ASSERT_EQ(nrq_env_set(name, parent_value), int32_t{0});
  void* policy = nullptr;
  ASSERT_EQ(create_policy(&policy), int32_t{0});
  void* command = create_shell(std::string("echo %") + name + "%");
  ASSERT_EQ(nrq_process_command_set_env(command, name, child_value),
            int32_t{0});
  set_captured_stdio(command);
  void* process = spawn_isolated_or_fail(command, policy);
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  const std::string output = read_process_text(process, false);
  ASSERT_TRUE(output.find(child_value) != std::string::npos);
  ASSERT_TRUE(output.find(parent_value) == std::string::npos);
  const NrqIsolationBoundaryInfo info = query_info(process);
  ASSERT_NE(info.flags & NRQ_ISO_INFO_ENV_CLEARED, 0u);
  nrq_process_free(process);
  nrq_process_command_free(command);
  nrq_isolation_policy_free(policy);
  ASSERT_EQ(nrq_env_remove(name), int32_t{0});
#endif
}

TEST(IsolationTest, OutputCapBoundsCaptureAndReportsTruncation) {
#if defined(_WIN32)
  void* policy = nullptr;
  ASSERT_EQ(create_policy(&policy), int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_set_limits(policy, 0, 0, 0, 1, 128),
            int32_t{0});
  void* command = create_shell(
      "for /L %i in (1,1,100) do @echo ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789");
  set_captured_stdio(command);
  void* process = spawn_isolated_or_fail(command, policy);
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  const std::string captured = read_process_text(process, false);
  ASSERT_TRUE(!captured.empty());
  ASSERT_TRUE(captured.size() <= 128);
  int32_t truncated = 0;
  ASSERT_EQ(nrq_process_stream_truncated(process, 1, &truncated), int32_t{0});
  ASSERT_EQ(truncated, int32_t{1});
  const NrqIsolationBoundaryInfo info = query_info(process);
  ASSERT_NE(info.flags & NRQ_ISO_INFO_OUTPUT_TRUNCATED, 0u);
  ASSERT_EQ(info.output_truncated, static_cast<uint32_t>(1));
  ASSERT_EQ(info.max_output_bytes, static_cast<uint64_t>(128));
  ASSERT_EQ(info.termination_reason, NRQ_ISO_REASON_OUTPUT_TRUNCATED);
  nrq_process_free(process);
  nrq_process_command_free(command);
  nrq_isolation_policy_free(policy);
#endif
}


TEST(IsolationTest, WallTimeoutTerminatesIsolatedTree) {
#if defined(_WIN32)
  void* policy = nullptr;
  ASSERT_EQ(create_policy(&policy), int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_set_limits(policy, 250, 0, 0, 2, 4096),
            int32_t{0});
  void* command = create_shell("for /L %i in (1,0,2) do @rem");
  set_captured_stdio(command);
  void* process = spawn_isolated_or_fail(command, policy);
  const auto start = std::chrono::steady_clock::now();
  int32_t timed_out = 1;
  while (std::chrono::steady_clock::now() - start <
         std::chrono::seconds(5)) {
    ASSERT_EQ(nrq_process_wait_timeout(process, 25, &timed_out),
              int32_t{0});
    if (timed_out == 0) break;
  }
  const auto elapsed = std::chrono::steady_clock::now() - start;
  ASSERT_EQ(timed_out, int32_t{0});
  ASSERT_TRUE(elapsed < std::chrono::seconds(4));
  ASSERT_TRUE(elapsed >= std::chrono::milliseconds(150));
  const NrqIsolationBoundaryInfo info = query_info(process);
  ASSERT_EQ(info.running, int32_t{0});
  ASSERT_EQ(info.termination_reason, NRQ_ISO_REASON_WALL_TIMEOUT);
  ASSERT_NE(info.flags & NRQ_ISO_INFO_WALL_TIMED_OUT, 0u);
  ASSERT_EQ(info.wall_timeout_ms, static_cast<uint64_t>(250));
  nrq_process_free(process);
  nrq_process_command_free(command);
  nrq_isolation_policy_free(policy);
#endif
}


TEST(IsolationTest, ProcessLimitPreventsChildSpawn) {
#if defined(_WIN32)
  const char* script =
      "cmd /d /c exit 0 && echo CHILD_OK || echo CHILD_FAIL";

  void* limited = nullptr;
  ASSERT_EQ(create_policy(&limited), int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_set_limits(limited, 0, 0, 0, 1, 4096),
            int32_t{0});
  void* command = create_shell(script);
  set_captured_stdio(command);
  void* process = spawn_isolated_or_fail(command, limited);
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  const std::string limited_out = read_process_text(process, false);
  ASSERT_TRUE(limited_out.find("CHILD_FAIL") != std::string::npos);
  ASSERT_TRUE(limited_out.find("CHILD_OK") == std::string::npos);
  const NrqIsolationBoundaryInfo limited_info = query_info(process);
  ASSERT_EQ(limited_info.max_processes, static_cast<uint32_t>(1));
  nrq_process_free(process);
  nrq_process_command_free(command);
  nrq_isolation_policy_free(limited);

  void* allowed = nullptr;
  ASSERT_EQ(create_policy(&allowed), int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_set_limits(allowed, 0, 0, 0, 3, 4096),
            int32_t{0});
  command = create_shell(script);
  set_captured_stdio(command);
  process = spawn_isolated_or_fail(command, allowed);
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  const std::string allowed_out = read_process_text(process, false);
  ASSERT_TRUE(allowed_out.find("CHILD_OK") != std::string::npos);
  nrq_process_free(process);
  nrq_process_command_free(command);
  nrq_isolation_policy_free(allowed);
#endif
}


TEST(IsolationTest, CpuTimeLimitTerminatesBusyChild) {
#if defined(_WIN32)
  void* policy = nullptr;
  ASSERT_EQ(create_policy(&policy), int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_set_limits(policy, 0, 0, 200, 1, 4096),
            int32_t{0});
  void* command = create_shell("for /L %i in (1,0,2) do @rem");
  set_captured_stdio(command);
  void* process = spawn_isolated_or_fail(command, policy);
  const auto start = std::chrono::steady_clock::now();
  int32_t timed_out = 1;
  while (std::chrono::steady_clock::now() - start <
         std::chrono::seconds(15)) {
    ASSERT_EQ(nrq_process_wait_timeout(process, 25, &timed_out),
              int32_t{0});
    if (timed_out == 0) break;
  }
  if (timed_out != 0) {
    int32_t requested = 0;
    nrq_process_terminate_tree(process, &requested);
    nrq_process_wait(process);
  }
  ASSERT_EQ(timed_out, int32_t{0});
  const NrqIsolationBoundaryInfo info = query_info(process);
  ASSERT_EQ(info.running, int32_t{0});
  ASSERT_EQ(info.termination_reason, NRQ_ISO_REASON_CPU_LIMIT);
  ASSERT_EQ(info.max_cpu_time_ms, static_cast<uint64_t>(200));
  ASSERT_NE(static_cast<uint32_t>(info.exit_code), 0u);
  nrq_process_free(process);
  nrq_process_command_free(command);
  nrq_isolation_policy_free(policy);
#endif
}


TEST(IsolationTest, MemoryLimitAppliesToChildJob) {
#if defined(_WIN32)
  void* policy = nullptr;
  ASSERT_EQ(create_policy(&policy), int32_t{0});
  const uint64_t limit = 1024ull * 1024ull;
  ASSERT_EQ(nrq_isolation_policy_set_limits(policy, 0, limit, 0, 1, 4096),
            int32_t{0});
  void* command = create_shell("exit 0");
  set_captured_stdio(command);
  void* process = nullptr;
  const int32_t spawn_status =
      nrq_process_spawn_isolated(command, policy, &process);
  if (spawn_status == 0) {
    ASSERT_NE(process, nullptr);
    int32_t timed_out = 1;
    const auto start = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() - start <
           std::chrono::seconds(4)) {
      ASSERT_EQ(nrq_process_wait_timeout(process, 25, &timed_out),
                int32_t{0});
      if (timed_out == 0) break;
    }
    if (timed_out != 0) {
      int32_t requested = 0;
      nrq_process_terminate_tree(process, &requested);
      nrq_process_wait(process);
    }
    ASSERT_EQ(timed_out, int32_t{0});
    int32_t running = 1;
    int64_t exit_code = 0;
    int32_t abnormal = 0;
    ASSERT_EQ(nrq_process_status(process, &running, &exit_code, &abnormal),
              int32_t{0});
    ASSERT_EQ(running, int32_t{0});
    ASSERT_NE(exit_code, int64_t{0});
    const NrqIsolationBoundaryInfo info = query_info(process);
    ASSERT_EQ(info.max_memory_bytes, limit);
    nrq_process_free(process);
  } else {
    ASSERT_EQ(process, static_cast<void*>(nullptr));
  }
  nrq_process_command_free(command);
  nrq_isolation_policy_free(policy);
#endif
}


TEST(IsolationTest, LaunchRootsConstrainProgramWorkingDirectoryAndOutput) {
#if defined(_WIN32)
  const std::filesystem::path root = unique_temp_dir("roots");
  const std::filesystem::path output_dir = root / "outputs";
  std::error_code ec;
  std::filesystem::create_directories(output_dir, ec);
  const std::filesystem::path shell = shell_path();
  const std::filesystem::path shell_dir = shell.parent_path();

  void* policy = nullptr;
  ASSERT_EQ(create_policy(&policy), int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_add_fs_root(
                policy, root.string().c_str(), NRQ_ISO_FS_READ),
            int32_t{0});
  void* command = create_shell("exit 0");
  set_captured_stdio(command);
  void* process = nullptr;
  ASSERT_EQ(nrq_process_spawn_isolated(command, policy, &process),
            -NRQ_ISO_ERR_DENIED);
  ASSERT_EQ(process, static_cast<void*>(nullptr));
  nrq_process_command_free(command);
  ASSERT_EQ(nrq_isolation_policy_clear_fs_roots(policy), int32_t{0});

  ASSERT_EQ(nrq_isolation_policy_add_fs_root(
                policy, shell_dir.string().c_str(), NRQ_ISO_FS_READ),
            int32_t{0});
  command = create_shell("exit 0");
  set_captured_stdio(command);
  ASSERT_EQ(nrq_process_command_set_working_directory(
                command, root.string().c_str()),
            int32_t{0});
  ASSERT_EQ(nrq_process_spawn_isolated(command, policy, &process),
            -NRQ_ISO_ERR_DENIED);
  ASSERT_EQ(process, static_cast<void*>(nullptr));
  nrq_process_command_free(command);
  ASSERT_EQ(nrq_isolation_policy_clear_fs_roots(policy), int32_t{0});

  ASSERT_EQ(nrq_isolation_policy_add_fs_root(
                policy, shell_dir.string().c_str(), NRQ_ISO_FS_READ),
            int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_add_fs_root(
                policy, output_dir.string().c_str(), NRQ_ISO_FS_WRITE),
            int32_t{0});
  const std::filesystem::path outside = root / "outside.txt";
  command = create_shell("echo RAN");
  ASSERT_EQ(nrq_process_command_set_output_file(
                command, 1, outside.string().c_str()),
            int32_t{0});
  ASSERT_EQ(nrq_process_spawn_isolated(command, policy, &process),
            -NRQ_ISO_ERR_DENIED);
  ASSERT_EQ(process, static_cast<void*>(nullptr));
  ASSERT_FALSE(std::filesystem::exists(outside));
  nrq_process_command_free(command);

  const std::filesystem::path inside = output_dir / "inside.txt";
  command = create_shell("echo RAN");
  ASSERT_EQ(nrq_process_command_set_output_file(
                command, 1, inside.string().c_str()),
            int32_t{0});
  process = spawn_isolated_or_fail(command, policy);
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  const NrqIsolationBoundaryInfo info = query_info(process);
  ASSERT_NE(info.flags & NRQ_ISO_INFO_FS_ROOTS, 0u);
  std::ifstream in(inside, std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(in)),
                   std::istreambuf_iterator<char>());
  ASSERT_TRUE(text.find("RAN") != std::string::npos);
  nrq_process_free(process);
  nrq_process_command_free(command);
  nrq_isolation_policy_free(policy);
  std::filesystem::remove_all(root, ec);
#endif
}



TEST(IsolationTest, LaunchRootsRequireWriteBitForOutputRedirection) {
#if defined(_WIN32)
  const std::filesystem::path root = unique_temp_dir("rootwrite");
  const std::filesystem::path shell = shell_path();
  const std::filesystem::path shell_dir = shell.parent_path();
  const std::filesystem::path output = root / "redirected.txt";
  void* policy = nullptr;
  ASSERT_EQ(create_policy(&policy), int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_add_fs_root(
                policy, shell_dir.string().c_str(), NRQ_ISO_FS_READ),
            int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_add_fs_root(
                policy, root.string().c_str(), NRQ_ISO_FS_READ),
            int32_t{0});
  void* command = create_shell("echo DENIED");
  ASSERT_EQ(nrq_process_command_set_output_file(
                command, 1, output.string().c_str()),
            int32_t{0});
  void* process = nullptr;
  ASSERT_EQ(nrq_process_spawn_isolated(command, policy, &process),
            -NRQ_ISO_ERR_DENIED);
  ASSERT_EQ(process, static_cast<void*>(nullptr));
  ASSERT_FALSE(std::filesystem::exists(output));
  nrq_process_command_free(command);

  ASSERT_EQ(nrq_isolation_policy_clear_fs_roots(policy), int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_add_fs_root(
                policy, shell_dir.string().c_str(), NRQ_ISO_FS_READ),
            int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_add_fs_root(
                policy, root.string().c_str(),
                NRQ_ISO_FS_READ | NRQ_ISO_FS_WRITE),
            int32_t{0});
  command = create_shell("echo ALLOWED");
  ASSERT_EQ(nrq_process_command_set_output_file(
                command, 1, output.string().c_str()),
            int32_t{0});
  process = spawn_isolated_or_fail(command, policy);
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  std::ifstream in(output, std::ios::binary);
  std::string text((std::istreambuf_iterator<char>(in)),
                   std::istreambuf_iterator<char>());
  ASSERT_TRUE(text.find("ALLOWED") != std::string::npos);
  const NrqIsolationBoundaryInfo info = query_info(process);
  ASSERT_NE(info.flags & NRQ_ISO_INFO_FS_ROOTS, 0u);
  nrq_process_free(process);
  nrq_process_command_free(command);
  nrq_isolation_policy_free(policy);
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
#endif
}

TEST(IsolationTest, LaunchRootsRejectReparsePointComponents) {
#if defined(_WIN32)
  const std::filesystem::path root = unique_temp_dir("reparse");
  const std::filesystem::path real_dir = root / "real";
  const std::filesystem::path link_dir = root / "link";
  std::error_code ec;
  std::filesystem::create_directories(real_dir, ec);
  ASSERT_FALSE(static_cast<bool>(ec));
  const std::filesystem::path child = real_dir / "child.exe";
  std::filesystem::copy_file(std::filesystem::path(utf8_to_wide(shell_path())),
                             child,
                             std::filesystem::copy_options::overwrite_existing,
                             ec);
  ASSERT_FALSE(static_cast<bool>(ec));
  const std::string junction_cmd =
      "cmd /d /c mklink /J \"" + link_dir.string() + "\" \"" +
      real_dir.string() + "\" >nul";
  ASSERT_EQ(std::system(junction_cmd.c_str()), 0);

  void* policy = nullptr;
  ASSERT_EQ(create_policy(&policy), int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_add_fs_root(
                policy, link_dir.string().c_str(), NRQ_ISO_FS_READ),
            int32_t{0});
  void* command = nullptr;
  ASSERT_EQ(create_command((link_dir / "child.exe").string().c_str(), &command),
            int32_t{0});
  add_arg(command, "/d");
  add_arg(command, "/c");
  add_arg(command, "exit 0");
  set_captured_stdio(command);
  void* process = nullptr;
  ASSERT_EQ(nrq_process_spawn_isolated(command, policy, &process),
            -NRQ_ISO_ERR_DENIED);
  ASSERT_EQ(process, static_cast<void*>(nullptr));
  nrq_process_command_free(command);

  ASSERT_EQ(nrq_isolation_policy_clear_fs_roots(policy), int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_add_fs_root(
                policy, real_dir.string().c_str(), NRQ_ISO_FS_READ),
            int32_t{0});
  command = nullptr;
  ASSERT_EQ(create_command(child.string().c_str(), &command), int32_t{0});
  add_arg(command, "/d");
  add_arg(command, "/c");
  add_arg(command, "exit 0");
  set_captured_stdio(command);
  process = spawn_isolated_or_fail(command, policy);
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  nrq_process_free(process);
  nrq_process_command_free(command);
  nrq_isolation_policy_free(policy);
  std::filesystem::remove_all(root, ec);
#endif
}


TEST(IsolationTest, BoundaryInfoRejectsOrdinaryProcesses) {
#if defined(_WIN32)
  void* command = create_shell("exit 0");
  set_captured_stdio(command);
  void* process = nullptr;
  ASSERT_EQ(nrq_process_spawn(command, &process), int32_t{0});
  ASSERT_NE(process, nullptr);
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  NrqIsolationBoundaryInfo info{};
  ASSERT_EQ(nrq_isolation_process_info(process, &info),
            -NRQ_ISO_ERR_INVALID);
  ASSERT_EQ(nrq_isolation_process_info(process, nullptr),
            -NRQ_ISO_ERR_INVALID);
  ASSERT_EQ(nrq_isolation_process_info(nullptr, &info),
            -NRQ_ISO_ERR_INVALID);
  nrq_process_free(process);
  nrq_process_command_free(command);
#endif
}

TEST(IsolationTest, PolicyIsCopiedAtSpawnAndTreeTerminationIsReported) {
#if defined(_WIN32)
  void* policy = nullptr;
  ASSERT_EQ(create_policy(&policy), int32_t{0});
  void* command = create_shell("for /L %i in (1,0,2) do @rem");
  set_captured_stdio(command);
  void* process = spawn_isolated_or_fail(command, policy);
  // Mutate and release the caller policy after launch. The running boundary
  // must keep the copy taken at spawn time.
  ASSERT_EQ(nrq_isolation_policy_set_limits(policy, 50, 0, 0, 1, 1024),
            int32_t{0});
  nrq_isolation_policy_free(policy);
  int32_t timed_out = 0;
  ASSERT_EQ(nrq_process_wait_timeout(process, 250, &timed_out),
            int32_t{0});
  ASSERT_EQ(timed_out, int32_t{1});
  int32_t requested = 0;
  ASSERT_EQ(nrq_process_terminate_tree(process, &requested), int32_t{0});
  ASSERT_EQ(requested, int32_t{1});
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  const NrqIsolationBoundaryInfo info = query_info(process);
  ASSERT_EQ(info.running, int32_t{0});
  ASSERT_EQ(info.termination_reason, NRQ_ISO_REASON_TERMINATED);
  ASSERT_EQ(info.wall_timeout_ms, static_cast<uint64_t>(0));
  ASSERT_EQ(info.max_output_bytes,
            static_cast<uint64_t>(16ull * 1024ull * 1024ull));
  nrq_process_free(process);
  nrq_process_command_free(command);
#endif
}


TEST(IsolationTest, IsolatedChildDoesNotInheritUnrelatedParentHandles) {
#if defined(_WIN32)
  const std::filesystem::path root = unique_temp_dir("handles");
  const std::filesystem::path secret = root / "parent_handle.txt";
  SECURITY_ATTRIBUTES sa{};
  sa.nLength = sizeof(SECURITY_ATTRIBUTES);
  sa.bInheritHandle = TRUE;
  HANDLE file = CreateFileW(
      secret.wstring().c_str(), GENERIC_READ | GENERIC_WRITE, 0, &sa,
      CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  ASSERT_NE(file, INVALID_HANDLE_VALUE);

  void* policy = nullptr;
  ASSERT_EQ(create_policy(&policy), int32_t{0});
  void* command = create_shell("for /L %i in (1,0,2) do @rem");
  set_captured_stdio(command);
  void* process = spawn_isolated_or_fail(command, policy);
  ASSERT_EQ(CloseHandle(file), TRUE);

  int32_t running = 0;
  int64_t exit_code = 0;
  int32_t abnormal = 0;
  ASSERT_EQ(nrq_process_status(process, &running, &exit_code, &abnormal),
            int32_t{0});
  ASSERT_EQ(running, int32_t{1});

  // The parent handle was explicitly inheritable and opened without sharing.
  // If the isolated child inherited it, deletion would fail with a sharing
  // violation while the child is still alive.
  ASSERT_EQ(DeleteFileW(secret.wstring().c_str()), TRUE);

  int32_t requested = 0;
  ASSERT_EQ(nrq_process_terminate_tree(process, &requested), int32_t{0});
  ASSERT_EQ(requested, int32_t{1});
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  nrq_process_free(process);
  nrq_process_command_free(command);
  nrq_isolation_policy_free(policy);
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
#endif
}


TEST(IsolationTest, OutputCapAppliesIndependentlyPerStream) {
#if defined(_WIN32)
  void* policy = nullptr;
  ASSERT_EQ(create_policy(&policy), int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_set_limits(policy, 0, 0, 0, 1, 128),
            int32_t{0});
  void* command = create_shell(
      "for /L %i in (1,1,100) do @echo ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 1>&2");
  set_captured_stdio(command);
  void* process = spawn_isolated_or_fail(command, policy);
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});

  const std::string stdout_text = read_process_text(process, false);
  const std::string stderr_text = read_process_text(process, true);
  ASSERT_TRUE(stdout_text.empty());
  ASSERT_TRUE(!stderr_text.empty());
  ASSERT_TRUE(stderr_text.size() <= 128);
  int32_t stdout_truncated = 1;
  int32_t stderr_truncated = 0;
  ASSERT_EQ(nrq_process_stream_truncated(process, 1, &stdout_truncated),
            int32_t{0});
  ASSERT_EQ(nrq_process_stream_truncated(process, 2, &stderr_truncated),
            int32_t{0});
  ASSERT_EQ(stdout_truncated, int32_t{0});
  ASSERT_EQ(stderr_truncated, int32_t{1});

  const NrqIsolationBoundaryInfo info = query_info(process);
  ASSERT_NE(info.flags & NRQ_ISO_INFO_OUTPUT_TRUNCATED, 0u);
  ASSERT_EQ(info.output_truncated, static_cast<uint32_t>(1));
  ASSERT_EQ(info.termination_reason, NRQ_ISO_REASON_OUTPUT_TRUNCATED);
  nrq_process_free(process);
  nrq_process_command_free(command);
  nrq_isolation_policy_free(policy);
#endif
}


TEST(IsolationTest, FailedIsolatedLaunchLeavesNoChildAndPreservesPolicy) {
#if defined(_WIN32)
  const std::filesystem::path root = unique_temp_dir("failed");
  const std::filesystem::path missing = root / "does_not_exist.exe";
  void* policy = nullptr;
  ASSERT_EQ(create_policy(&policy), int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_set_limits(policy, 1000, 0, 0, 1, 1024),
            int32_t{0});
  void* command = nullptr;
  ASSERT_EQ(create_command(missing.string().c_str(), &command), int32_t{0});
  set_captured_stdio(command);
  void* process = reinterpret_cast<void*>(1);
  const int32_t status =
      nrq_process_spawn_isolated(command, policy, &process);
  ASSERT_TRUE(status > int32_t{0});
  ASSERT_EQ(process, static_cast<void*>(nullptr));
  ASSERT_EQ(nrq_isolation_policy_validate(policy), int32_t{0});
  nrq_process_command_free(command);

  // The same policy still launches valid commands with the same limits.
  command = create_shell("exit 0");
  set_captured_stdio(command);
  process = spawn_isolated_or_fail(command, policy);
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  const NrqIsolationBoundaryInfo info = query_info(process);
  ASSERT_EQ(info.wall_timeout_ms, static_cast<uint64_t>(1000));
  ASSERT_EQ(info.max_output_bytes, static_cast<uint64_t>(1024));
  ASSERT_EQ(info.termination_reason, NRQ_ISO_REASON_EXITED);
  nrq_process_free(process);
  nrq_process_command_free(command);

  // A failed isolated spawn does not disturb ordinary process launch.
  command = create_shell("echo ORDINARY");
  set_captured_stdio(command);
  process = nullptr;
  ASSERT_EQ(nrq_process_spawn(command, &process), int32_t{0});
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  ASSERT_TRUE(read_process_text(process, false).find("ORDINARY") !=
              std::string::npos);
  NrqIsolationBoundaryInfo ordinary{};
  ASSERT_EQ(nrq_isolation_process_info(process, &ordinary),
            -NRQ_ISO_ERR_INVALID);
  nrq_process_free(process);
  nrq_process_command_free(command);
  nrq_isolation_policy_free(policy);
  std::error_code ec;
  std::filesystem::remove_all(root, ec);
#endif
}

TEST(IsolationTest, NetworkDenyFailsClosedBeforeLaunch) {
#if defined(_WIN32)
  void* policy = nullptr;
  ASSERT_EQ(create_policy(&policy), int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_set_network(policy, NRQ_ISO_NETWORK_DENY),
            int32_t{0});
  void* command = create_shell("exit 0");
  nrq_process_command_set_stdio(command, 1, 1);
  nrq_process_command_set_stdio(command, 2, 1);
  void* process = nullptr;
  ASSERT_EQ(nrq_process_spawn_isolated(command, policy, &process),
            -NRQ_ISO_ERR_UNSUPPORTED);
  ASSERT_EQ(process, static_cast<void*>(nullptr));
  nrq_process_command_free(command);
  nrq_isolation_policy_free(policy);
#endif
}
