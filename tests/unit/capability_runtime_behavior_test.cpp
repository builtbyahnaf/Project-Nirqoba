// Explicit runtime capability enforcement behavior tests (S2, 1.234-beta).
//
// These tests exercise the runtime authority registry directly: opaque handle
// validation, operation/resource binding, leases and expiry, attenuation,
// revocation linearization, release tombstones, filesystem identity checks,
// environment/network/process mediation and concurrency. The process policy
// snapshot is read once on first NVE use, so this executable sets the
// deployment capability list in a static initializer before main.

#include "test_harness.h"

#include <windows.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <thread>
#include <vector>

#include "nirqoba/runtime/audit.h"
#include "nirqoba/runtime/capability.h"
#include "nirqoba/runtime/env.h"
#include "nirqoba/runtime/fs_ops.h"
#include "nirqoba/runtime/isolation.h"
#include "nirqoba/runtime/net.h"
#include "nirqoba/runtime/process.h"
#include "nirqoba/runtime/platform_security.h"

using namespace std;

namespace {

// Enables every runtime capability in the catalog. Denied-capability behavior
// is covered by the compiler integration fixtures, which set a narrower
// deployment list for their own process.
struct CapabilityEnvironmentSetup {
  CapabilityEnvironmentSetup() {
    _putenv_s("NIRQOBA_NVE_CAPABILITIES",
              "fs.read,fs.write,env.read,env.write,net.connect,process.exec,"
              "audit.admin,audit.read");
  }
};

CapabilityEnvironmentSetup g_capability_environment_setup;

std::wstring utf8_to_wide(const std::string& text) {
  if (text.empty()) return std::wstring();
  const int length = MultiByteToWideChar(CP_UTF8, 0, text.c_str(),
                                         static_cast<int>(text.size()),
                                         nullptr, 0);
  std::wstring wide(static_cast<size_t>(length), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                      wide.data(), length);
  return wide;
}

std::string unique_suffix(const char* tag) {
  static std::atomic<int> counter{0};
  return std::string(tag) + "_" + std::to_string(GetCurrentProcessId()) + "_" +
         std::to_string(counter.fetch_add(1));
}

class TempDir {
 public:
  TempDir() {
    wchar_t base[MAX_PATH + 1];
    const DWORD length = GetTempPathW(MAX_PATH, base);
    base_wide_.assign(base, length);
    dir_wide_ = base_wide_ + L"nrq_cap_test_" +
                std::to_wstring(GetCurrentProcessId()) + L"_" +
                std::to_wstring(unique_counter());
    CreateDirectoryW(dir_wide_.c_str(), nullptr);
  }

  ~TempDir() {
    for (const std::wstring& file : files_) DeleteFileW(file.c_str());
    RemoveDirectoryW(dir_wide_.c_str());
  }

  // Returns a UTF-8 path inside this temporary directory.
  std::string file(const wchar_t* name) {
    const std::wstring wide = dir_wide_ + L"\\" + name;
    files_.push_back(wide);
    const int length = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(),
                                           static_cast<int>(wide.size()),
                                           nullptr, 0, nullptr, nullptr);
    std::string utf8(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()),
                        utf8.data(), length, nullptr, nullptr);
    return utf8;
  }

 private:
  static int unique_counter() {
    static std::atomic<int> counter{0};
    return counter.fetch_add(1);
  }

  std::wstring base_wide_;
  std::wstring dir_wide_;
  std::vector<std::wstring> files_;
};

void write_external_file(const std::string& path, const std::string& text) {
  const std::wstring wide = utf8_to_wide(path);
  HANDLE file = CreateFileW(wide.c_str(), GENERIC_WRITE, 0, nullptr,
                            CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  ASSERT_TRUE(file != INVALID_HANDLE_VALUE);
  DWORD written = 0;
  if (!text.empty()) {
    ASSERT_TRUE(WriteFile(file, text.data(),
                          static_cast<DWORD>(text.size()), &written,
                          nullptr) != 0);
  }
  CloseHandle(file);
}

void remove_external_file(const std::string& path) {
  DeleteFileW(utf8_to_wide(path).c_str());
}

std::string read_external_file(const std::string& path) {
  void* raw = nullptr;
  ASSERT_EQ(nrq_fs_read_text_copy(path.c_str(), &raw), int32_t{0});
  ASSERT_TRUE(raw != nullptr);
  std::string text(static_cast<const char*>(raw));
  nrq_fs_free_bytes(raw);
  return text;
}

std::string read_mediated_text(void* handle, const std::string& path) {
  void* raw = nullptr;
  ASSERT_EQ(nrq_cap_fs_read_text(handle, path.c_str(), &raw), int32_t{0});
  ASSERT_TRUE(raw != nullptr);
  std::string text(static_cast<const char*>(raw));
  nrq_fs_free_bytes(raw);
  return text;
}

void release_if_handle(void*& handle) {
  if (handle != nullptr) {
    nrq_cap_release(handle);
    handle = nullptr;
  }
}

// Absolute path to the blocking helper built next to this test executable.
std::string sleeper_program() {
  wchar_t module[MAX_PATH + 1];
  const DWORD length = GetModuleFileNameW(nullptr, module, MAX_PATH);
  std::wstring dir(module, length);
  const size_t slash = dir.find_last_of(L"\\/");
  if (slash == std::wstring::npos) return std::string();
  dir = dir.substr(0, slash + 1) + L"nirqoba_isolation_sleeper.exe";
  const int needed = WideCharToMultiByte(CP_UTF8, 0, dir.c_str(),
                                         static_cast<int>(dir.size()), nullptr,
                                         0, nullptr, nullptr);
  std::string out(static_cast<size_t>(needed), '\0');
  WideCharToMultiByte(CP_UTF8, 0, dir.c_str(), static_cast<int>(dir.size()),
                      out.data(), needed, nullptr, nullptr);
  return out;
}

void* create_default_isolation_policy() {
  void* policy = nullptr;
  ASSERT_EQ(nrq_isolation_policy_create(&policy), int32_t{0});
  ASSERT_NE(policy, static_cast<void*>(nullptr));
  return policy;
}

}  // namespace

TEST(CapabilityRuntimeTest, RuntimeIsSupportedOnWindows) {
  ASSERT_EQ(nrq_cap_runtime_supported(), int32_t{1});
}

TEST(CapabilityRuntimeTest, ForgedAndNullHandlesAreRejected) {
  ASSERT_EQ(nrq_cap_status(nullptr), -NRQ_CAP_ERR_INVALID);
  ASSERT_EQ(nrq_cap_revoke(nullptr), -NRQ_CAP_ERR_INVALID);
  ASSERT_EQ(nrq_cap_release(nullptr), -NRQ_CAP_ERR_INVALID);

  int stack_object = 0;
  void* forged = &stack_object;
  void* guessed = reinterpret_cast<void*>(static_cast<uintptr_t>(0x1234));
  ASSERT_EQ(nrq_cap_status(forged), -NRQ_CAP_ERR_INVALID);
  ASSERT_EQ(nrq_cap_status(guessed), -NRQ_CAP_ERR_INVALID);

  void* out = nullptr;
  ASSERT_EQ(nrq_cap_attenuate(forged, "env.var", "NAME", -1, &out),
            -NRQ_CAP_ERR_INVALID);
  ASSERT_EQ(out, nullptr);

  ASSERT_EQ(nrq_cap_fs_read_text(forged, "C:\\missing", &out),
            -NRQ_CAP_ERR_INVALID);
  ASSERT_EQ(out, nullptr);
  ASSERT_EQ(nrq_cap_env_read(forged, "PATH", &out), -NRQ_CAP_ERR_INVALID);
  ASSERT_EQ(nrq_cap_env_exists(forged, "PATH"), -NRQ_CAP_ERR_INVALID);
  ASSERT_EQ(nrq_cap_env_set(forged, "PATH", "x"), -NRQ_CAP_ERR_INVALID);
  ASSERT_EQ(nrq_cap_env_remove(forged, "PATH"), -NRQ_CAP_ERR_INVALID);
}

TEST(CapabilityRuntimeTest, InvalidBindInputsFailClosed) {
  void* handle = nullptr;
  ASSERT_EQ(nrq_cap_bind(nullptr, "res", -1, &handle), int32_t{0});
  ASSERT_TRUE(handle != nullptr);
  ASSERT_EQ(nrq_cap_status(handle), -NRQ_CAP_ERR_INVALID);
  release_if_handle(handle);

  ASSERT_EQ(nrq_cap_bind("fs.read_text", nullptr, -1, &handle), int32_t{0});
  ASSERT_EQ(nrq_cap_status(handle), -NRQ_CAP_ERR_INVALID);
  release_if_handle(handle);

  ASSERT_EQ(nrq_cap_bind("fs.read_text", "", -1, &handle), int32_t{0});
  ASSERT_EQ(nrq_cap_status(handle), -NRQ_CAP_ERR_INVALID);
  release_if_handle(handle);

  ASSERT_EQ(nrq_cap_bind("unknown.operation", "res", -1, &handle),
            int32_t{0});
  ASSERT_EQ(nrq_cap_status(handle), -NRQ_CAP_ERR_INVALID);
  release_if_handle(handle);

  ASSERT_EQ(nrq_cap_bind("env.var", "PATH", -1, nullptr),
            -NRQ_CAP_ERR_INVALID);

  // A lease that cannot be represented on the monotonic clock fails closed
  // instead of overflowing into an already-expired deadline.
  ASSERT_EQ(nrq_cap_bind("env.var", "PATH",
                         std::numeric_limits<int64_t>::max(), &handle),
            int32_t{0});
  ASSERT_TRUE(handle != nullptr);
  ASSERT_EQ(nrq_cap_status(handle), -NRQ_CAP_ERR_INVALID);
  release_if_handle(handle);
}

TEST(CapabilityRuntimeTest, FilesystemMediationRoundTripAndScope) {
  TempDir dir;
  const std::string first = dir.file(L"first.txt");
  const std::string second = dir.file(L"second.txt");

  // Bind write authority on an absent target, then create and read it back.
  void* write_handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("fs.write_text", first.c_str(), -1, &write_handle),
            int32_t{0});
  ASSERT_EQ(nrq_cap_status(write_handle), int32_t{0});
  ASSERT_EQ(nrq_cap_fs_write_text(write_handle, first.c_str(),
                                  "runtime-text"),
            int32_t{0});
  ASSERT_EQ(read_external_file(first), std::string("runtime-text"));
  release_if_handle(write_handle);

  void* read_handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("fs.read_text", first.c_str(), -1, &read_handle),
            int32_t{0});
  ASSERT_EQ(nrq_cap_status(read_handle), int32_t{0});
  ASSERT_EQ(read_mediated_text(read_handle, first),
            std::string("runtime-text"));

  // Wrong operation and wrong resource are rejected without touching the OS.
  void* out = nullptr;
  ASSERT_EQ(nrq_cap_fs_write_text(read_handle, first.c_str(), "nope"),
            -NRQ_CAP_ERR_WRONG_OPERATION);
  ASSERT_EQ(read_external_file(first), std::string("runtime-text"));
  ASSERT_EQ(nrq_cap_fs_read_text(read_handle, second.c_str(), &out),
            -NRQ_CAP_ERR_WRONG_RESOURCE);
  ASSERT_EQ(out, nullptr);
  ASSERT_EQ(nrq_cap_fs_read_text(read_handle, first.c_str(), nullptr),
            -NRQ_CAP_ERR_INVALID);
  release_if_handle(read_handle);

  // Read authority on a missing file fails closed at bind time.
  const std::string missing = dir.file(L"missing.txt");
  void* missing_handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("fs.read_text", missing.c_str(), -1, &missing_handle),
            int32_t{0});
  ASSERT_EQ(nrq_cap_status(missing_handle), -NRQ_CAP_ERR_INVALID);
  ASSERT_EQ(nrq_cap_fs_read_text(missing_handle, missing.c_str(), &out),
            -NRQ_CAP_ERR_INVALID);
  ASSERT_EQ(out, nullptr);
  release_if_handle(missing_handle);

  // Existing-file write authority overwrites the captured file identity.
  write_external_file(second, "before");
  void* overwrite = nullptr;
  ASSERT_EQ(nrq_cap_bind("fs.write_text", second.c_str(), -1, &overwrite),
            int32_t{0});
  ASSERT_EQ(nrq_cap_status(overwrite), int32_t{0});
  ASSERT_EQ(nrq_cap_fs_write_text(overwrite, second.c_str(), "after"),
            int32_t{0});
  ASSERT_EQ(read_external_file(second), std::string("after"));
  release_if_handle(overwrite);
}

TEST(CapabilityRuntimeTest, FilesystemTextReadRejectsEmbeddedNul) {
  TempDir dir;
  const std::string target = dir.file(L"embedded_nul.bin");
  std::string payload("before");
  payload.push_back('\0');
  payload += "after";
  write_external_file(target, payload);

  void* read_handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("fs.read_text", target.c_str(), -1, &read_handle),
            int32_t{0});
  ASSERT_EQ(nrq_cap_status(read_handle), int32_t{0});
  void* out = reinterpret_cast<void*>(static_cast<uintptr_t>(1));
  ASSERT_EQ(nrq_cap_fs_read_text(read_handle, target.c_str(), &out),
            int32_t{ERROR_INVALID_DATA});
  ASSERT_TRUE(out == nullptr);
  // The denied read does not revoke the still-valid grant.
  ASSERT_EQ(nrq_cap_status(read_handle), int32_t{0});
  ASSERT_EQ(nrq_cap_fs_read_text(read_handle, target.c_str(), &out),
            int32_t{ERROR_INVALID_DATA});
  release_if_handle(read_handle);

  // Ordinary text and empty files remain readable through the same operation.
  const std::string text = dir.file(L"plain.txt");
  write_external_file(text, "plain-text");
  void* plain_handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("fs.read_text", text.c_str(), -1, &plain_handle),
            int32_t{0});
  ASSERT_EQ(read_mediated_text(plain_handle, text), std::string("plain-text"));
  release_if_handle(plain_handle);
}

TEST(CapabilityRuntimeTest, FilesystemReplacementIsDetectedAtUseTime) {
  TempDir dir;
  const std::string target = dir.file(L"replace.txt");
  write_external_file(target, "original");

  // Read authority captured on the original file. Replacing that file with a
  // new one at the same path must be detected as a changed resource.
  void* read_handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("fs.read_text", target.c_str(), -1, &read_handle),
            int32_t{0});
  ASSERT_EQ(nrq_cap_status(read_handle), int32_t{0});
  remove_external_file(target);
  write_external_file(target, "replacement");

  void* out = nullptr;
  ASSERT_EQ(nrq_cap_fs_read_text(read_handle, target.c_str(), &out),
            -NRQ_CAP_ERR_RESOURCE_CHANGED);
  ASSERT_EQ(out, nullptr);
  release_if_handle(read_handle);

  // Write authority on an absent path must not create over a file that
  // appeared after bind time.
  const std::string appeared = dir.file(L"appeared.txt");
  void* write_handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("fs.write_text", appeared.c_str(), -1, &write_handle),
            int32_t{0});
  ASSERT_EQ(nrq_cap_status(write_handle), int32_t{0});
  write_external_file(appeared, "outside");
  ASSERT_EQ(nrq_cap_fs_write_text(write_handle, appeared.c_str(), "clobber"),
            -NRQ_CAP_ERR_RESOURCE_CHANGED);
  ASSERT_EQ(read_external_file(appeared), std::string("outside"));
  release_if_handle(write_handle);
}

TEST(CapabilityRuntimeTest, EnvironmentMediationAndScope) {
  const std::string name = unique_suffix("NRQ_CAP_ENV");
  const std::string value = "cap-value";
  ASSERT_EQ(nrq_env_set(name.c_str(), "initial"), int32_t{0});

  void* read_handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.var", name.c_str(), -1, &read_handle),
            int32_t{0});
  ASSERT_EQ(nrq_cap_status(read_handle), int32_t{0});

  void* raw = nullptr;
  ASSERT_EQ(nrq_cap_env_read(read_handle, name.c_str(), &raw), int32_t{0});
  ASSERT_TRUE(raw != nullptr);
  ASSERT_EQ(std::string(static_cast<const char*>(raw)), std::string("initial"));
  nrq_env_free(raw);

  // Wrong operation and wrong resource.
  ASSERT_EQ(nrq_cap_env_set(read_handle, name.c_str(), "nope"),
            -NRQ_CAP_ERR_WRONG_OPERATION);
  void* other_out = nullptr;
  ASSERT_EQ(nrq_cap_env_read(read_handle, "OTHER_NAME", &other_out),
            -NRQ_CAP_ERR_WRONG_RESOURCE);
  ASSERT_EQ(other_out, nullptr);
  ASSERT_EQ(nrq_cap_env_read(read_handle, name.c_str(), nullptr),
            -NRQ_CAP_ERR_INVALID);
  release_if_handle(read_handle);

  void* exists_handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.exists", name.c_str(), -1, &exists_handle),
            int32_t{0});
  ASSERT_EQ(nrq_cap_env_exists(exists_handle, name.c_str()), int32_t{1});
  release_if_handle(exists_handle);

  void* write_handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.set", name.c_str(), -1, &write_handle),
            int32_t{0});
  ASSERT_EQ(nrq_cap_env_set(write_handle, name.c_str(), value.c_str()),
            int32_t{0});
  ASSERT_EQ(nrq_cap_env_read(write_handle, name.c_str(), &raw),
            -NRQ_CAP_ERR_WRONG_OPERATION);
  release_if_handle(write_handle);

  void* verify = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.var", name.c_str(), -1, &verify), int32_t{0});
  ASSERT_EQ(nrq_cap_env_read(verify, name.c_str(), &raw), int32_t{0});
  ASSERT_EQ(std::string(static_cast<const char*>(raw)), value);
  nrq_env_free(raw);
  release_if_handle(verify);

  void* remove_handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.remove", name.c_str(), -1, &remove_handle),
            int32_t{0});
  ASSERT_EQ(nrq_cap_env_remove(remove_handle, name.c_str()), int32_t{0});
  ASSERT_EQ(nrq_env_has(name.c_str()), int32_t{0});
  release_if_handle(remove_handle);
  nrq_env_remove(name.c_str());
}

TEST(CapabilityRuntimeTest, NetworkMediationConnectsOnlyBoundDestination) {
  void* listener = nullptr;
  uint16_t port = 0;
  int32_t detail = 0;
  ASSERT_EQ(nrq_net_tcp_listen("127.0.0.1", 0, 8, &listener, &port, &detail),
            int32_t{0});
  ASSERT_TRUE(listener != nullptr);
  ASSERT_TRUE(port != 0);

  // Authority is scoped to the exact host:port string bound at acquisition.
  const std::string resource =
      std::string("127.0.0.1:") + std::to_string(port);
  void* handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("net.tcp_connect", resource.c_str(), -1, &handle),
            int32_t{0});
  ASSERT_EQ(nrq_cap_status(handle), int32_t{0});

  void* client = nullptr;
  ASSERT_EQ(nrq_cap_net_tcp_connect(handle, "127.0.0.1", port, 2000, &client,
                                    &detail),
            int32_t{0});
  ASSERT_TRUE(client != nullptr);
  ASSERT_EQ(nrq_net_tcp_close(client), int32_t{0});

  // A different port on the same host is outside the bound resource.
  void* wrong = nullptr;
  const uint16_t other_port = static_cast<uint16_t>(port == 65535 ? 1 : port + 1);
  ASSERT_EQ(nrq_cap_net_tcp_connect(handle, "127.0.0.1", other_port, 100, &wrong,
                                    &detail),
            -NRQ_CAP_ERR_WRONG_RESOURCE);
  ASSERT_EQ(wrong, nullptr);

  // A different host spelling is also a distinct resource.
  ASSERT_EQ(nrq_cap_net_tcp_connect(handle, "localhost", port, 100, &wrong,
                                    &detail),
            -NRQ_CAP_ERR_WRONG_RESOURCE);
  ASSERT_EQ(wrong, nullptr);
  release_if_handle(handle);

  ASSERT_EQ(nrq_net_tcp_listener_close(listener), int32_t{0});
}

TEST(CapabilityRuntimeTest, ProcessMediationCapturesBoundProgram) {
  const std::string program = "C:\\Windows\\System32\\whoami.exe";
  void* handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("process.run", program.c_str(), -1, &handle),
            int32_t{0});
  ASSERT_EQ(nrq_cap_status(handle), int32_t{0});

  int32_t exit_code = -1;
  void* stdout_buffer = nullptr;
  void* stderr_buffer = nullptr;
  ASSERT_EQ(nrq_cap_process_run(handle, program.c_str(), &exit_code,
                                &stdout_buffer, &stderr_buffer),
            int32_t{0});
  ASSERT_TRUE(stdout_buffer != nullptr);
  ASSERT_TRUE(stderr_buffer != nullptr);
  std::string captured(static_cast<const char*>(stdout_buffer));
  ASSERT_FALSE(captured.empty());
  ASSERT_EQ(exit_code, int32_t{0});
  nrq_process_free_bytes(stdout_buffer);
  nrq_process_free_bytes(stderr_buffer);

  // Executing any other program under the same handle is rejected.
  int32_t wrong_code = 0;
  void* wrong_out = nullptr;
  void* wrong_err = nullptr;
  ASSERT_EQ(nrq_cap_process_run(handle, "C:\\Windows\\System32\\hostname.exe",
                                &wrong_code, &wrong_out, &wrong_err),
            -NRQ_CAP_ERR_WRONG_RESOURCE);
  ASSERT_EQ(wrong_out, nullptr);
  ASSERT_EQ(wrong_err, nullptr);

  // A handle for another operation namespace cannot be used for process run.
  void* env_handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.var", "PATH", -1, &env_handle), int32_t{0});
  ASSERT_EQ(nrq_cap_process_run(env_handle, program.c_str(), &wrong_code,
                                &wrong_out, &wrong_err),
            -NRQ_CAP_ERR_WRONG_OPERATION);
  ASSERT_EQ(wrong_out, nullptr);
  release_if_handle(env_handle);
  release_if_handle(handle);
}


TEST(CapabilityRuntimeTest, ProcessRunIsolatedCapturesOutputAndEnforcesBinding) {
  const std::string program = "C:\\Windows\\System32\\whoami.exe";
  void* policy = create_default_isolation_policy();
  void* handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("process.run.isolated", program.c_str(), -1, &handle),
            int32_t{0});
  ASSERT_EQ(nrq_cap_status(handle), int32_t{0});

  int32_t exit_code = -1;
  void* stdout_buffer = nullptr;
  void* stderr_buffer = nullptr;
  ASSERT_EQ(nrq_cap_process_run_isolated(handle, program.c_str(), policy,
                                         &exit_code, &stdout_buffer,
                                         &stderr_buffer),
            int32_t{0});
  ASSERT_TRUE(stdout_buffer != nullptr);
  ASSERT_TRUE(stderr_buffer != nullptr);
  std::string captured(static_cast<const char*>(stdout_buffer));
  ASSERT_FALSE(captured.empty());
  ASSERT_EQ(exit_code, int32_t{0});
  nrq_process_free_bytes(stdout_buffer);
  nrq_process_free_bytes(stderr_buffer);

  // A different program cannot run under this binding.
  int32_t wrong_code = 0;
  void* wrong_out = nullptr;
  void* wrong_err = nullptr;
  ASSERT_EQ(nrq_cap_process_run_isolated(
                handle, "C:\\Windows\\System32\\hostname.exe", policy,
                &wrong_code, &wrong_out, &wrong_err),
            -NRQ_CAP_ERR_WRONG_RESOURCE);
  ASSERT_EQ(wrong_out, nullptr);
  ASSERT_EQ(wrong_err, nullptr);

  // Another operation namespace and the non-isolated process operation are
  // distinct authorities.
  void* env_handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.var", "PATH", -1, &env_handle), int32_t{0});
  ASSERT_EQ(nrq_cap_process_run_isolated(env_handle, program.c_str(), policy,
                                         &wrong_code, &wrong_out, &wrong_err),
            -NRQ_CAP_ERR_WRONG_OPERATION);
  void* legacy = nullptr;
  ASSERT_EQ(nrq_cap_bind("process.run", program.c_str(), -1, &legacy),
            int32_t{0});
  ASSERT_EQ(nrq_cap_process_run_isolated(legacy, program.c_str(), policy,
                                         &wrong_code, &wrong_out, &wrong_err),
            -NRQ_CAP_ERR_WRONG_OPERATION);
  release_if_handle(legacy);
  release_if_handle(env_handle);
  release_if_handle(handle);
  nrq_isolation_policy_free(policy);
}

TEST(CapabilityRuntimeTest,
     ProcessRunIsolatedFailsClosedOnUnsupportedPolicyAndInvalidInput) {
  const std::string program = "C:\\Windows\\System32\\whoami.exe";
  void* deny = create_default_isolation_policy();
  ASSERT_EQ(nrq_isolation_policy_set_network(deny, NRQ_ISO_NETWORK_DENY),
            int32_t{0});
  void* handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("process.run.isolated", program.c_str(), -1, &handle),
            int32_t{0});
  int32_t exit_code = 7;
  void* out = reinterpret_cast<void*>(1);
  void* err = reinterpret_cast<void*>(1);
  // Network deny has no qualified OS primitive and must fail closed without
  // launching anything.
  ASSERT_EQ(nrq_cap_process_run_isolated(handle, program.c_str(), deny,
                                         &exit_code, &out, &err),
            -NRQ_ISO_ERR_UNSUPPORTED);
  ASSERT_EQ(exit_code, int32_t{0});
  ASSERT_EQ(out, nullptr);
  ASSERT_EQ(err, nullptr);
  // Null policy/program are rejected before authority use.
  ASSERT_EQ(nrq_cap_process_run_isolated(handle, program.c_str(), nullptr,
                                         &exit_code, &out, &err),
            -NRQ_CAP_ERR_INVALID);
  ASSERT_EQ(nrq_cap_process_run_isolated(handle, nullptr, deny, &exit_code,
                                         &out, &err),
            -NRQ_CAP_ERR_INVALID);
  // A revoked authority cannot launch.
  ASSERT_EQ(nrq_cap_revoke(handle), int32_t{0});
  ASSERT_EQ(nrq_cap_process_run_isolated(handle, program.c_str(), deny,
                                         &exit_code, &out, &err),
            -NRQ_CAP_ERR_REVOKED);
  release_if_handle(handle);
  nrq_isolation_policy_free(deny);
}


TEST(CapabilityRuntimeTest, ProcessRunSecureMediatesBindingAndPolicies) {
  const std::string program = "C:\\Windows\\System32\\whoami.exe";
  void* platform_policy = nullptr;
  ASSERT_EQ(nrq_platform_policy_create(&platform_policy), int32_t{0});
  ASSERT_EQ(nrq_platform_policy_set_feature(
                platform_policy, NRQ_PLATFORM_FEATURE_STRIP_SENSITIVE_ENV, 1),
            int32_t{0});
  void* isolation_policy = create_default_isolation_policy();
  void* handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("process.run.secure", program.c_str(), -1, &handle),
            int32_t{0});
  ASSERT_EQ(nrq_cap_status(handle), int32_t{0});

  int32_t exit_code = -1;
  void* stdout_buffer = nullptr;
  void* stderr_buffer = nullptr;
  ASSERT_EQ(nrq_cap_process_run_secure(handle, program.c_str(), platform_policy,
                                       isolation_policy, &exit_code,
                                       &stdout_buffer, &stderr_buffer),
            int32_t{0});
  ASSERT_TRUE(stdout_buffer != nullptr);
  ASSERT_TRUE(stderr_buffer != nullptr);
  ASSERT_FALSE(std::string(static_cast<const char*>(stdout_buffer)).empty());
  ASSERT_EQ(exit_code, int32_t{0});
  nrq_process_free_bytes(stdout_buffer);
  nrq_process_free_bytes(stderr_buffer);

  // The isolation policy is optional, but a wrong resource is always rejected.
  int32_t wrong_code = 0;
  void* wrong_out = nullptr;
  void* wrong_err = nullptr;
  ASSERT_EQ(nrq_cap_process_run_secure(
                handle, "C:\\Windows\\System32\\hostname.exe",
                platform_policy, isolation_policy, &wrong_code, &wrong_out,
                &wrong_err),
            -NRQ_CAP_ERR_WRONG_RESOURCE);
  ASSERT_EQ(wrong_out, nullptr);
  ASSERT_EQ(wrong_err, nullptr);

  // Legacy and isolation-only authorities are distinct from process.run.secure.
  void* legacy = nullptr;
  ASSERT_EQ(nrq_cap_bind("process.run", program.c_str(), -1, &legacy),
            int32_t{0});
  ASSERT_EQ(nrq_cap_process_run_secure(legacy, program.c_str(),
                                       platform_policy, isolation_policy,
                                       &wrong_code, &wrong_out, &wrong_err),
            -NRQ_CAP_ERR_WRONG_OPERATION);
  void* isolated = nullptr;
  ASSERT_EQ(nrq_cap_bind("process.run.isolated", program.c_str(), -1,
                         &isolated),
            int32_t{0});
  ASSERT_EQ(nrq_cap_process_run_secure(isolated, program.c_str(),
                                       platform_policy, isolation_policy,
                                       &wrong_code, &wrong_out, &wrong_err),
            -NRQ_CAP_ERR_WRONG_OPERATION);
  release_if_handle(isolated);
  release_if_handle(legacy);
  release_if_handle(handle);
  nrq_isolation_policy_free(isolation_policy);
  nrq_platform_policy_free(platform_policy);
}

TEST(CapabilityRuntimeTest,
     ProcessRunSecureFailsClosedOnInvalidPolicyAndNullInputs) {
  const std::string program = "C:\\Windows\\System32\\whoami.exe";
  void* valid_platform = nullptr;
  ASSERT_EQ(nrq_platform_policy_create(&valid_platform), int32_t{0});
  void* invalid_platform = nullptr;
  ASSERT_EQ(nrq_platform_policy_create(&invalid_platform), int32_t{0});
  ASSERT_EQ(nrq_platform_policy_set_feature(invalid_platform, 1u << 20, 1),
            int32_t{0});
  void* deny_isolation = create_default_isolation_policy();
  ASSERT_EQ(nrq_isolation_policy_set_network(deny_isolation,
                                             NRQ_ISO_NETWORK_DENY),
            int32_t{0});
  void* handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("process.run.secure", program.c_str(), -1, &handle),
            int32_t{0});

  int32_t exit_code = 7;
  void* out = reinterpret_cast<void*>(1);
  void* err = reinterpret_cast<void*>(1);
  ASSERT_EQ(nrq_cap_process_run_secure(handle, program.c_str(),
                                       invalid_platform, nullptr, &exit_code,
                                       &out, &err),
            -NRQ_PLATFORM_ERR_POLICY);
  ASSERT_EQ(exit_code, int32_t{0});
  ASSERT_EQ(out, nullptr);
  ASSERT_EQ(err, nullptr);

  exit_code = 7;
  out = reinterpret_cast<void*>(1);
  err = reinterpret_cast<void*>(1);
  ASSERT_EQ(nrq_cap_process_run_secure(handle, program.c_str(),
                                       valid_platform, deny_isolation,
                                       &exit_code, &out, &err),
            -NRQ_ISO_ERR_UNSUPPORTED);
  ASSERT_EQ(exit_code, int32_t{0});
  ASSERT_EQ(out, nullptr);
  ASSERT_EQ(err, nullptr);

  ASSERT_EQ(nrq_cap_process_run_secure(handle, program.c_str(), nullptr,
                                       nullptr, &exit_code, &out, &err),
            -NRQ_CAP_ERR_INVALID);
  ASSERT_EQ(nrq_cap_process_run_secure(handle, nullptr, valid_platform,
                                       nullptr, &exit_code, &out, &err),
            -NRQ_CAP_ERR_INVALID);
  release_if_handle(handle);

  void* expired = nullptr;
  ASSERT_EQ(nrq_cap_bind("process.run.secure", program.c_str(), 0, &expired),
            int32_t{0});
  exit_code = 7;
  out = reinterpret_cast<void*>(1);
  err = reinterpret_cast<void*>(1);
  ASSERT_EQ(nrq_cap_process_run_secure(expired, program.c_str(),
                                       valid_platform, nullptr, &exit_code,
                                       &out, &err),
            -NRQ_CAP_ERR_EXPIRED);
  ASSERT_EQ(exit_code, int32_t{0});
  ASSERT_EQ(out, nullptr);
  ASSERT_EQ(err, nullptr);
  release_if_handle(expired);
  nrq_isolation_policy_free(deny_isolation);
  nrq_platform_policy_free(invalid_platform);
  nrq_platform_policy_free(valid_platform);
}

TEST(CapabilityRuntimeTest,
     ProcessRunIsolatedExpiredLeaseFailsBeforeLaunch) {
  const std::string program = "C:\\Windows\\System32\\whoami.exe";
  void* policy = create_default_isolation_policy();
  void* handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("process.run.isolated", program.c_str(), 0, &handle),
            int32_t{0});
  int32_t exit_code = 7;
  void* out = reinterpret_cast<void*>(1);
  void* err = reinterpret_cast<void*>(1);
  ASSERT_EQ(nrq_cap_process_run_isolated(handle, program.c_str(), policy,
                                         &exit_code, &out, &err),
            -NRQ_CAP_ERR_EXPIRED);
  ASSERT_EQ(exit_code, int32_t{0});
  ASSERT_EQ(out, nullptr);
  ASSERT_EQ(err, nullptr);
  release_if_handle(handle);
  nrq_isolation_policy_free(policy);
}


TEST(CapabilityRuntimeTest,
     ProcessRunIsolatedWrongResourceFailsBeforeLaunch) {
  const std::string bound = "C:\\Windows\\System32\\whoami.exe";
  const std::string requested = "C:\\Windows\\System32\\cmd.exe";
  void* policy = create_default_isolation_policy();
  void* handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("process.run.isolated", bound.c_str(), -1, &handle),
            int32_t{0});
  int32_t exit_code = 7;
  void* out = reinterpret_cast<void*>(1);
  void* err = reinterpret_cast<void*>(1);
  ASSERT_EQ(nrq_cap_process_run_isolated(handle, requested.c_str(), policy,
                                         &exit_code, &out, &err),
            -NRQ_CAP_ERR_WRONG_RESOURCE);
  ASSERT_EQ(exit_code, int32_t{0});
  ASSERT_EQ(out, nullptr);
  ASSERT_EQ(err, nullptr);
  release_if_handle(handle);
  nrq_isolation_policy_free(policy);
}

TEST(CapabilityRuntimeTest,
     ProcessRunIsolatedRevocationTerminatesRunningChild) {
  const std::string program = sleeper_program();
  ASSERT_FALSE(program.empty());
  ASSERT_TRUE(GetFileAttributesW(utf8_to_wide(program).c_str()) !=
              INVALID_FILE_ATTRIBUTES);
  void* policy = create_default_isolation_policy();
  void* handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("process.run.isolated", program.c_str(), -1, &handle),
            int32_t{0});
  int32_t exit_code = 0;
  void* out = nullptr;
  void* err = nullptr;
  int32_t result = 0;
  const auto start = std::chrono::steady_clock::now();
  std::thread runner([&] {
    result = nrq_cap_process_run_isolated(handle, program.c_str(), policy,
                                          &exit_code, &out, &err);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  ASSERT_EQ(nrq_cap_revoke(handle), int32_t{0});
  runner.join();
  const auto elapsed = std::chrono::steady_clock::now() - start;
  ASSERT_EQ(result, -NRQ_CAP_ERR_REVOKED);
  ASSERT_TRUE(elapsed < std::chrono::seconds(8));
  ASSERT_EQ(out, nullptr);
  ASSERT_EQ(err, nullptr);
  release_if_handle(handle);
  nrq_isolation_policy_free(policy);
}


TEST(CapabilityRuntimeTest,
     ProcessRunIsolatedRevocationEmitsIsolationAuditEvent) {
  TempDir tmp;
  const std::string log = tmp.file(L"isolation-revoke.log");
  const std::string key =
      "0123456789abcdeffedcba98765432100123456789abcdeffedcba9876543210";
  void* configure = nullptr;
  ASSERT_EQ(nrq_cap_bind("audit.configure", log.c_str(), -1, &configure),
            int32_t{0});
  ASSERT_EQ(nrq_cap_audit_configure(configure, log.c_str(), key.c_str(), nullptr,
                                    nullptr, 0, 0, NRQ_AUDIT_SYNC_DURABLE, 0),
            int32_t{0});

  const std::string program = sleeper_program();
  ASSERT_FALSE(program.empty());
  void* policy = create_default_isolation_policy();
  void* handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("process.run.isolated", program.c_str(), -1, &handle),
            int32_t{0});
  int32_t exit_code = 0;
  void* out = nullptr;
  void* err = nullptr;
  int32_t result = 0;
  std::thread runner([&] {
    result = nrq_cap_process_run_isolated(handle, program.c_str(), policy,
                                          &exit_code, &out, &err);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  ASSERT_EQ(nrq_cap_revoke(handle), int32_t{0});
  runner.join();
  ASSERT_EQ(result, -NRQ_CAP_ERR_REVOKED);
  ASSERT_EQ(out, nullptr);
  ASSERT_EQ(err, nullptr);
  release_if_handle(handle);

  void* reader = nullptr;
  ASSERT_EQ(nrq_cap_bind("audit.read", log.c_str(), -1, &reader), int32_t{0});
  void* raw = nullptr;
  size_t length = 0;
  ASSERT_EQ(nrq_cap_audit_read(reader, log.c_str(), &raw, &length), int32_t{0});
  ASSERT_TRUE(raw != nullptr);
  const std::string contents(static_cast<const char*>(raw), length);
  nrq_fs_free_bytes(raw);
  ASSERT_TRUE(contents.find("runtime.isolation_launch") != std::string::npos);
  ASSERT_TRUE(contents.find("runtime.isolation_capability_revoked") !=
              std::string::npos);
  release_if_handle(reader);
  release_if_handle(configure);
  nrq_isolation_policy_free(policy);
  nrq_audit_shutdown();
  nrq_audit_forget_keys();
}

TEST(CapabilityRuntimeTest, ProcessRunIsolatedExpiryTerminatesRunningChild) {
  const std::string program = sleeper_program();
  ASSERT_FALSE(program.empty());
  void* policy = create_default_isolation_policy();
  void* handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("process.run.isolated", program.c_str(), 350,
                         &handle),
            int32_t{0});
  int32_t exit_code = 0;
  void* out = nullptr;
  void* err = nullptr;
  int32_t result = 0;
  const auto start = std::chrono::steady_clock::now();
  std::thread runner([&] {
    result = nrq_cap_process_run_isolated(handle, program.c_str(), policy,
                                          &exit_code, &out, &err);
  });
  runner.join();
  const auto elapsed = std::chrono::steady_clock::now() - start;
  ASSERT_EQ(result, -NRQ_CAP_ERR_EXPIRED);
  ASSERT_TRUE(elapsed >= std::chrono::milliseconds(300));
  ASSERT_TRUE(elapsed < std::chrono::seconds(8));
  ASSERT_EQ(out, nullptr);
  ASSERT_EQ(err, nullptr);
  release_if_handle(handle);
  nrq_isolation_policy_free(policy);
}


TEST(CapabilityRuntimeTest, ProcessRunIsolatedReleaseTerminatesRunningChild) {
  const std::string program = sleeper_program();
  ASSERT_FALSE(program.empty());
  void* policy = create_default_isolation_policy();
  void* handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("process.run.isolated", program.c_str(), -1, &handle),
            int32_t{0});
  int32_t exit_code = 0;
  void* out = nullptr;
  void* err = nullptr;
  int32_t result = 0;
  const auto start = std::chrono::steady_clock::now();
  std::thread runner([&] {
    result = nrq_cap_process_run_isolated(handle, program.c_str(), policy,
                                          &exit_code, &out, &err);
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  ASSERT_EQ(nrq_cap_release(handle), int32_t{0});
  runner.join();
  const auto elapsed = std::chrono::steady_clock::now() - start;
  ASSERT_EQ(result, -NRQ_CAP_ERR_RELEASED);
  ASSERT_TRUE(elapsed < std::chrono::seconds(8));
  ASSERT_EQ(out, nullptr);
  ASSERT_EQ(err, nullptr);
  handle = nullptr;
  nrq_isolation_policy_free(policy);
}

TEST(CapabilityRuntimeTest, RepositoryLeaseExpiryIsEnforced) {
  const std::string name = unique_suffix("NRQ_CAP_TTL");
  nrq_env_set(name.c_str(), "value");

  // ttl_ms == 0 expires immediately.
  void* zero_ttl = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.var", name.c_str(), 0, &zero_ttl), int32_t{0});
  ASSERT_EQ(nrq_cap_status(zero_ttl), -NRQ_CAP_ERR_EXPIRED);
  void* raw = nullptr;
  ASSERT_EQ(nrq_cap_env_read(zero_ttl, name.c_str(), &raw),
            -NRQ_CAP_ERR_EXPIRED);
  ASSERT_EQ(raw, nullptr);
  release_if_handle(zero_ttl);

  // Positive lease expires after its deadline.
  void* short_ttl = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.var", name.c_str(), 40, &short_ttl),
            int32_t{0});
  ASSERT_EQ(nrq_cap_status(short_ttl), int32_t{0});
  std::this_thread::sleep_for(std::chrono::milliseconds(120));
  ASSERT_EQ(nrq_cap_status(short_ttl), -NRQ_CAP_ERR_EXPIRED);
  ASSERT_EQ(nrq_cap_env_read(short_ttl, name.c_str(), &raw),
            -NRQ_CAP_ERR_EXPIRED);
  release_if_handle(short_ttl);

  // Negative TTL means no expiry.
  void* no_ttl = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.var", name.c_str(), -1, &no_ttl), int32_t{0});
  std::this_thread::sleep_for(std::chrono::milliseconds(60));
  ASSERT_EQ(nrq_cap_status(no_ttl), int32_t{0});
  ASSERT_EQ(nrq_cap_env_read(no_ttl, name.c_str(), &raw), int32_t{0});
  ASSERT_TRUE(raw != nullptr);
  nrq_env_free(raw);
  release_if_handle(no_ttl);

  nrq_env_remove(name.c_str());
}

TEST(CapabilityRuntimeTest, AttenuationNarrowsButNeverEscalates) {
  const std::string name = unique_suffix("NRQ_CAP_ATT");
  nrq_env_set(name.c_str(), "value");

  void* parent = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.var", name.c_str(), 150, &parent), int32_t{0});
  ASSERT_EQ(nrq_cap_status(parent), int32_t{0});

  // Narrower expiry is accepted.
  void* child = nullptr;
  ASSERT_EQ(nrq_cap_attenuate(parent, "env.var", name.c_str(), 50, &child),
            int32_t{0});
  ASSERT_TRUE(child != nullptr);
  ASSERT_EQ(nrq_cap_status(child), int32_t{0});

  // Matching operation/resource with inherited expiry is accepted.
  void* inherited = nullptr;
  ASSERT_EQ(nrq_cap_attenuate(parent, "env.var", name.c_str(), -1, &inherited),
            int32_t{0});
  ASSERT_TRUE(inherited != nullptr);

  // Extending the parent's lease is rejected and produces no child.
  void* extended = nullptr;
  ASSERT_EQ(nrq_cap_attenuate(parent, "env.var", name.c_str(), 5000, &extended),
            -NRQ_CAP_ERR_INVALID);
  ASSERT_EQ(extended, nullptr);

  // An unrepresentable child lease is rejected rather than wrapped.
  void* overflow = nullptr;
  ASSERT_EQ(nrq_cap_attenuate(parent, "env.var", name.c_str(),
                              std::numeric_limits<int64_t>::max(), &overflow),
            -NRQ_CAP_ERR_INVALID);
  ASSERT_EQ(overflow, nullptr);

  // Different operation or resource cannot be derived from this authority.
  void* wrong = nullptr;
  ASSERT_EQ(nrq_cap_attenuate(parent, "env.set", name.c_str(), 50, &wrong),
            -NRQ_CAP_ERR_WRONG_OPERATION);
  ASSERT_EQ(wrong, nullptr);
  ASSERT_EQ(nrq_cap_attenuate(parent, "env.var", "OTHER", 40, &wrong),
            -NRQ_CAP_ERR_WRONG_RESOURCE);
  ASSERT_EQ(wrong, nullptr);

  // Revoking the root revokes every attenuated descendant atomically.
  ASSERT_EQ(nrq_cap_revoke(parent), int32_t{0});
  ASSERT_EQ(nrq_cap_status(parent), -NRQ_CAP_ERR_REVOKED);
  ASSERT_EQ(nrq_cap_status(child), -NRQ_CAP_ERR_REVOKED);
  ASSERT_EQ(nrq_cap_status(inherited), -NRQ_CAP_ERR_REVOKED);
  void* raw = nullptr;
  ASSERT_EQ(nrq_cap_env_read(child, name.c_str(), &raw),
            -NRQ_CAP_ERR_REVOKED);
  ASSERT_EQ(raw, nullptr);
  ASSERT_EQ(nrq_cap_attenuate(child, "env.var", name.c_str(), 10, &wrong),
            -NRQ_CAP_ERR_REVOKED);
  ASSERT_EQ(wrong, nullptr);

  release_if_handle(child);
  release_if_handle(inherited);
  release_if_handle(parent);

  // Releasing a parent only drops that handle; released authority cannot be
  // attenuated or used.
  void* root = nullptr;
  void* leaf = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.var", name.c_str(), -1, &root), int32_t{0});
  ASSERT_EQ(nrq_cap_attenuate(root, "env.var", name.c_str(), -1, &leaf),
            int32_t{0});
  ASSERT_EQ(nrq_cap_release(root), int32_t{0});
  ASSERT_EQ(nrq_cap_status(root), -NRQ_CAP_ERR_RELEASED);
  ASSERT_EQ(nrq_cap_attenuate(root, "env.var", name.c_str(), -1, &wrong),
            -NRQ_CAP_ERR_RELEASED);
  ASSERT_EQ(wrong, nullptr);
  ASSERT_EQ(nrq_cap_status(leaf), int32_t{0});
  release_if_handle(leaf);
  release_if_handle(root);

  nrq_env_remove(name.c_str());
}

TEST(CapabilityRuntimeTest, ChildExpiryInheritsParentDeadline) {
  const std::string name = unique_suffix("NRQ_CAP_INHERIT");
  nrq_env_set(name.c_str(), "value");

  void* parent = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.var", name.c_str(), 80, &parent), int32_t{0});
  void* child = nullptr;
  ASSERT_EQ(nrq_cap_attenuate(parent, "env.var", name.c_str(), -1, &child),
            int32_t{0});
  std::this_thread::sleep_for(std::chrono::milliseconds(150));
  ASSERT_EQ(nrq_cap_status(parent), -NRQ_CAP_ERR_EXPIRED);
  ASSERT_EQ(nrq_cap_status(child), -NRQ_CAP_ERR_EXPIRED);

  release_if_handle(child);
  release_if_handle(parent);
  nrq_env_remove(name.c_str());
}

TEST(CapabilityRuntimeTest, ReleaseLeavesNonReusableTombstone) {
  const std::string name = unique_suffix("NRQ_CAP_TOMB");
  nrq_env_set(name.c_str(), "value");

  void* first = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.var", name.c_str(), -1, &first), int32_t{0});
  ASSERT_EQ(nrq_cap_release(first), int32_t{0});
  ASSERT_EQ(nrq_cap_release(first), int32_t{0});  // idempotent
  ASSERT_EQ(nrq_cap_status(first), -NRQ_CAP_ERR_RELEASED);

  void* raw = nullptr;
  ASSERT_EQ(nrq_cap_env_read(first, name.c_str(), &raw),
            -NRQ_CAP_ERR_RELEASED);
  ASSERT_EQ(raw, nullptr);
  // Revoking a released tombstone fails closed and leaves it released.
  ASSERT_EQ(nrq_cap_revoke(first), -NRQ_CAP_ERR_RELEASED);
  ASSERT_EQ(nrq_cap_status(first), -NRQ_CAP_ERR_RELEASED);

  // A fresh grant must not reuse the released handle value.
  void* second = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.var", name.c_str(), -1, &second), int32_t{0});
  ASSERT_TRUE(second != first);
  ASSERT_EQ(nrq_cap_status(second), int32_t{0});
  release_if_handle(second);
  nrq_env_remove(name.c_str());
}

TEST(CapabilityRuntimeTest, TokenRoundTripPreservesGrantAndRejectsForgery) {
  const std::string name = unique_suffix("NRQ_CAP_TOKEN");
  ASSERT_EQ(nrq_env_set(name.c_str(), "token-value"), int32_t{0});

  void* handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.var", name.c_str(), -1, &handle), int32_t{0});
  ASSERT_EQ(nrq_cap_status(handle), int32_t{0});

  const int64_t token = nrq_cap_handle_to_token(handle);
  ASSERT_TRUE(token != 0);
  void* decoded = nrq_cap_handle_from_token(token);
  ASSERT_EQ(decoded, handle);
  ASSERT_EQ(nrq_cap_status(decoded), int32_t{0});

  void* raw = nullptr;
  ASSERT_EQ(nrq_cap_env_read(decoded, name.c_str(), &raw), int32_t{0});
  ASSERT_TRUE(raw != nullptr);
  ASSERT_EQ(std::string(static_cast<const char*>(raw)), std::string("token-value"));
  nrq_env_free(raw);

  // A token is not authority: arbitrary or null tokens decode to handles the
  // registry rejects exactly like any other forged handle.
  void* forged = nrq_cap_handle_from_token(0x1234);
  ASSERT_EQ(nrq_cap_status(forged), -NRQ_CAP_ERR_INVALID);
  void* forged_out = nullptr;
  ASSERT_EQ(nrq_cap_env_read(forged, name.c_str(), &forged_out),
            -NRQ_CAP_ERR_INVALID);
  ASSERT_EQ(forged_out, nullptr);
  ASSERT_EQ(nrq_cap_handle_from_token(0), nullptr);
  ASSERT_EQ(nrq_cap_status(nullptr), -NRQ_CAP_ERR_INVALID);

  // Recovery aliases the same grant: revoke through the original is visible
  // through the recovered handle, and release through either is one tombstone.
  ASSERT_EQ(nrq_cap_revoke(handle), int32_t{0});
  ASSERT_EQ(nrq_cap_status(decoded), -NRQ_CAP_ERR_REVOKED);
  ASSERT_EQ(nrq_cap_env_read(decoded, name.c_str(), &forged_out),
            -NRQ_CAP_ERR_REVOKED);
  ASSERT_EQ(nrq_cap_release(decoded), int32_t{0});
  ASSERT_EQ(nrq_cap_status(handle), -NRQ_CAP_ERR_RELEASED);
  ASSERT_EQ(nrq_cap_handle_from_token(token), handle);
  nrq_env_remove(name.c_str());
}

TEST(CapabilityRuntimeTest, ConcurrentUseVersusRevokeIsDeterministic) {
  const std::string name = unique_suffix("NRQ_CAP_CONC");
  nrq_env_set(name.c_str(), "value");

  void* handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.exists", name.c_str(), -1, &handle), int32_t{0});
  ASSERT_EQ(nrq_cap_env_exists(handle, name.c_str()), int32_t{1});

  std::atomic<bool> stop{false};
  std::atomic<int> unexpected{0};
  std::atomic<int> active{0};
  std::atomic<int> revoked{0};

  auto worker = [&]() {
    for (;;) {
      const int32_t result = nrq_cap_env_exists(handle, name.c_str());
      if (result == 1 || result == 0) {
        active.fetch_add(1);
      } else if (result == -NRQ_CAP_ERR_REVOKED) {
        revoked.fetch_add(1);
      } else {
        unexpected.fetch_add(1);
      }
      if (stop.load(std::memory_order_relaxed)) break;
    }
  };

  std::thread first(worker);
  std::thread second(worker);
  std::this_thread::sleep_for(std::chrono::milliseconds(30));
  ASSERT_EQ(nrq_cap_revoke(handle), int32_t{0});
  std::this_thread::sleep_for(std::chrono::milliseconds(30));
  stop.store(true, std::memory_order_relaxed);
  first.join();
  second.join();

  ASSERT_EQ(unexpected.load(), 0);
  ASSERT_TRUE(active.load() > 0);
  ASSERT_TRUE(revoked.load() > 0);

  // Once revoke has returned, an operation can never observe active again.
  for (int i = 0; i < 100; ++i) {
    ASSERT_EQ(nrq_cap_env_exists(handle, name.c_str()),
              -NRQ_CAP_ERR_REVOKED);
  }
  release_if_handle(handle);
  nrq_env_remove(name.c_str());
}

TEST(CapabilityRuntimeTest, ConcurrentRevokePropagatesToAttenuatedChildren) {
  const std::string name = unique_suffix("NRQ_CAP_CONC_CHILD");
  nrq_env_set(name.c_str(), "value");

  void* parent = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.var", name.c_str(), -1, &parent), int32_t{0});
  void* children[3] = {nullptr, nullptr, nullptr};
  for (void*& child : children) {
    ASSERT_EQ(nrq_cap_attenuate(parent, "env.var", name.c_str(), -1, &child),
              int32_t{0});
    ASSERT_TRUE(child != nullptr);
  }

  std::atomic<bool> stop{false};
  std::atomic<int> unexpected{0};
  std::vector<std::thread> workers;
  for (void* child : children) {
    workers.emplace_back([&, child]() {
      for (;;) {
        const int32_t status = nrq_cap_status(child);
        if (status != 0 && status != -NRQ_CAP_ERR_REVOKED) {
          unexpected.fetch_add(1);
        }
        if (stop.load(std::memory_order_relaxed)) break;
      }
    });
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(30));
  ASSERT_EQ(nrq_cap_revoke(parent), int32_t{0});
  std::this_thread::sleep_for(std::chrono::milliseconds(20));
  stop.store(true, std::memory_order_relaxed);
  for (std::thread& worker : workers) worker.join();

  ASSERT_EQ(unexpected.load(), 0);
  for (void* child : children) {
    ASSERT_EQ(nrq_cap_status(child), -NRQ_CAP_ERR_REVOKED);
  }
  release_if_handle(children[0]);
  release_if_handle(children[1]);
  release_if_handle(children[2]);
  release_if_handle(parent);
  nrq_env_remove(name.c_str());
}

TEST(CapabilityRuntimeTest, AuditMediationEmitsAndReadsThroughAuthority) {
  TempDir tmp;
  const std::string log = tmp.file(L"audit.log");
  const std::string anchor = tmp.file(L"anchor.json");
  const std::string key =
      "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff";
  const std::string anchor_key =
      "ffeeddccbbaa99887766554433221100ffeeddccbbaa99887766554433221100";

  void* configure = nullptr;
  ASSERT_EQ(nrq_cap_bind("audit.configure", log.c_str(), -1, &configure),
            int32_t{0});
  ASSERT_TRUE(configure != nullptr);
  ASSERT_EQ(nrq_cap_audit_configure(
                configure, log.c_str(), key.c_str(), anchor.c_str(),
                anchor_key.c_str(), 0, 0, NRQ_AUDIT_SYNC_DURABLE, 0),
            int32_t{0});

  const std::string name = unique_suffix("NRQ_CAP_AUDIT_ENV");
  nrq_env_set(name.c_str(), "value");
  void* env_handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.var", name.c_str(), -1, &env_handle),
            int32_t{0});
  void* value = nullptr;
  ASSERT_EQ(nrq_cap_env_read(env_handle, name.c_str(), &value), int32_t{0});
  if (value != nullptr) nrq_fs_free_bytes(value);
  // Wrong operation on the same handle records an authorization denial.
  ASSERT_EQ(nrq_cap_env_exists(env_handle, name.c_str()),
            -NRQ_CAP_ERR_WRONG_OPERATION);

  void* reader = nullptr;
  ASSERT_EQ(nrq_cap_bind("audit.read", log.c_str(), -1, &reader), int32_t{0});
  void* raw = nullptr;
  size_t length = 0;
  ASSERT_EQ(nrq_cap_audit_read(reader, log.c_str(), &raw, &length),
            int32_t{0});
  ASSERT_TRUE(raw != nullptr);
  const std::string contents(static_cast<const char*>(raw), length);
  nrq_fs_free_bytes(raw);
  ASSERT_TRUE(contents.find("audit.init") != std::string::npos);
  ASSERT_TRUE(contents.find("capability.bind") != std::string::npos);
  ASSERT_TRUE(contents.find("capability.authorization") != std::string::npos);
  ASSERT_TRUE(contents.find("capability_denied") != std::string::npos ||
              contents.find("wrong_operation") != std::string::npos);
  ASSERT_TRUE(contents.find("-NRQ") == std::string::npos);

  void* status_handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("audit.status", "status", -1, &status_handle),
            int32_t{0});
  uint32_t flags = 0;
  uint64_t records = 0;
  uint64_t dropped_mandatory = 0;
  uint64_t dropped_optional = 0;
  int32_t last_error = 0;
  uint64_t anchor_seq = 0;
  uint32_t rotation_count = 0;
  ASSERT_EQ(nrq_cap_audit_status(status_handle, &flags, &records,
                                 &dropped_mandatory, &dropped_optional,
                                 &last_error, &anchor_seq, &rotation_count),
            int32_t{0});
  ASSERT_TRUE((flags & NRQ_AUDIT_STATUS_CONFIGURED) != 0);
  ASSERT_TRUE(records >= 4u);

  // Another path is outside the grant's exact resource binding.
  void* wrong_reader = nullptr;
  ASSERT_EQ(nrq_cap_bind("audit.read", anchor.c_str(), -1, &wrong_reader),
            int32_t{0});
  raw = nullptr;
  ASSERT_EQ(nrq_cap_audit_read(wrong_reader, log.c_str(), &raw, &length),
            -NRQ_CAP_ERR_WRONG_RESOURCE);

  release_if_handle(wrong_reader);
  release_if_handle(status_handle);
  release_if_handle(reader);
  release_if_handle(env_handle);
  release_if_handle(configure);
  nrq_env_remove(name.c_str());
  nrq_audit_shutdown();
  nrq_audit_forget_keys();
}

TEST(CapabilityRuntimeTest, AuditConfigureRejectsInvalidKeysAndRecordsFailure) {
  TempDir tmp;
  const std::string log = tmp.file(L"invalid-key.log");
  const std::string anchor = tmp.file(L"invalid-key-anchor.json");
  void* configure = nullptr;
  ASSERT_EQ(nrq_cap_bind("audit.configure", log.c_str(), -1, &configure),
            int32_t{0});
  ASSERT_TRUE(configure != nullptr);

  const std::string valid_key =
      "305f12a4987b6c5d4e3f2a1b0c9d8e7f305f12a4987b6c5d4e3f2a1b0c9d8e7f";
  const std::string valid_anchor_key =
      "a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5a5";
  ASSERT_EQ(nrq_cap_audit_configure(configure, log.c_str(), valid_key.c_str(),
                                    anchor.c_str(), valid_anchor_key.c_str(),
                                    0, 0, NRQ_AUDIT_SYNC_DURABLE, 0),
            int32_t{0});

  const char* malformed = "not-a-hex-key";
  ASSERT_EQ(nrq_cap_audit_configure(configure, log.c_str(), malformed, nullptr,
                                    nullptr, 0, 0, NRQ_AUDIT_SYNC_DURABLE, 0),
            int32_t{NRQ_AUDIT_ERR_INVALID});
  const char* short_key = "00112233";
  ASSERT_EQ(nrq_cap_audit_configure(configure, log.c_str(), short_key, nullptr,
                                    nullptr, 0, 0, NRQ_AUDIT_SYNC_DURABLE, 0),
            int32_t{NRQ_AUDIT_ERR_INVALID});
  const std::string oversized_key(130, 'a');
  ASSERT_EQ(nrq_cap_audit_configure(configure, log.c_str(),
                                    oversized_key.c_str(), nullptr, nullptr, 0,
                                    0, NRQ_AUDIT_SYNC_DURABLE, 0),
            int32_t{NRQ_AUDIT_ERR_INVALID});
  ASSERT_EQ(nrq_cap_audit_configure(configure, log.c_str(), valid_key.c_str(),
                                    anchor.c_str(), "bogus-anchor", 0, 0,
                                    NRQ_AUDIT_SYNC_DURABLE, 0),
            int32_t{NRQ_AUDIT_ERR_INVALID});
  // Rejected reconfiguration leaves the previously verified sink active.
  ASSERT_EQ(nrq_audit_emit_application("app.after_failed_configure", "info",
                                      "ok", "app.emit", "", "c"),
            NRQ_AUDIT_OK);
  NrqAuditVerification verification{};
  ASSERT_EQ(nrq_audit_verify(&verification), NRQ_AUDIT_OK);
  ASSERT_EQ(verification.status, NRQ_AUDIT_OK);

  void* reader = nullptr;
  ASSERT_EQ(nrq_cap_bind("audit.read", log.c_str(), -1, &reader), int32_t{0});
  void* raw = nullptr;
  size_t length = 0;
  ASSERT_EQ(nrq_cap_audit_read(reader, log.c_str(), &raw, &length), int32_t{0});
  ASSERT_TRUE(raw != nullptr);
  const std::string contents(static_cast<const char*>(raw), length);
  nrq_fs_free_bytes(raw);
  ASSERT_TRUE(contents.find("capability.operation_failed") != std::string::npos);
  ASSERT_TRUE(contents.find("app.after_failed_configure") != std::string::npos);
  ASSERT_TRUE(contents.find("audit_key_invalid") != std::string::npos);
  ASSERT_TRUE(contents.find("audit_anchor_key_invalid") != std::string::npos);
  ASSERT_TRUE(contents.find(malformed) == std::string::npos);
  ASSERT_TRUE(contents.find(short_key) == std::string::npos);
  ASSERT_TRUE(contents.find(oversized_key) == std::string::npos);
  ASSERT_TRUE(contents.find("bogus-anchor") == std::string::npos);
  ASSERT_TRUE(contents.find(valid_key) == std::string::npos);
  ASSERT_TRUE(contents.find(valid_anchor_key) == std::string::npos);
  release_if_handle(reader);
  release_if_handle(configure);
  nrq_audit_shutdown();
  nrq_audit_forget_keys();
}

TEST(CapabilityRuntimeTest, AuditCoversAttenuateDenyRevokeAndRelease) {
  TempDir tmp;
  const std::string log = tmp.file(L"lifecycle.log");
  const std::string key =
      "0123456789abcdeffedcba98765432100123456789abcdeffedcba9876543210";
  void* configure = nullptr;
  ASSERT_EQ(nrq_cap_bind("audit.configure", log.c_str(), -1, &configure),
            int32_t{0});
  ASSERT_EQ(nrq_cap_audit_configure(configure, log.c_str(), key.c_str(), nullptr,
                                    nullptr, 0, 0, NRQ_AUDIT_SYNC_DURABLE, 0),
            int32_t{0});

  const std::string name = unique_suffix("NRQ_CAP_AUDIT_LIFECYCLE");
  nrq_env_set(name.c_str(), "lifecycle-secret-value");
  void* parent = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.var", name.c_str(), -1, &parent), int32_t{0});
  void* child = nullptr;
  ASSERT_EQ(nrq_cap_attenuate(parent, "env.var", name.c_str(), -1, &child),
            int32_t{0});
  ASSERT_EQ(nrq_cap_attenuate(parent, "env.set", name.c_str(), -1, &child),
            -NRQ_CAP_ERR_WRONG_OPERATION);
  ASSERT_EQ(nrq_cap_revoke(parent), int32_t{0});
  ASSERT_EQ(nrq_cap_release(parent), int32_t{0});
  release_if_handle(parent);

  void* reader = nullptr;
  ASSERT_EQ(nrq_cap_bind("audit.read", log.c_str(), -1, &reader), int32_t{0});
  void* raw = nullptr;
  size_t length = 0;
  ASSERT_EQ(nrq_cap_audit_read(reader, log.c_str(), &raw, &length), int32_t{0});
  ASSERT_TRUE(raw != nullptr);
  const std::string contents(static_cast<const char*>(raw), length);
  nrq_fs_free_bytes(raw);
  ASSERT_TRUE(contents.find("capability.bind") != std::string::npos);
  ASSERT_TRUE(contents.find("capability.attenuate") != std::string::npos);
  ASSERT_TRUE(contents.find("capability.revoke") != std::string::npos);
  ASSERT_TRUE(contents.find("capability.release") != std::string::npos);
  ASSERT_TRUE(contents.find("wrong_operation") != std::string::npos ||
              contents.find("capability_denied") != std::string::npos);
  ASSERT_TRUE(contents.find(name) == std::string::npos);
  ASSERT_TRUE(contents.find("lifecycle-secret-value") == std::string::npos);
  ASSERT_TRUE(contents.find(key) == std::string::npos);
  release_if_handle(reader);
  release_if_handle(configure);
  nrq_env_remove(name.c_str());
  nrq_audit_shutdown();
  nrq_audit_forget_keys();
}

TEST(CapabilityRuntimeTest, AuditDenialsAndReadFailuresAreAudited) {
  TempDir tmp;
  const std::string log = tmp.file(L"audit-denial.log");
  const std::string anchor = tmp.file(L"audit-denial-anchor.json");
  const std::string missing = tmp.file(L"missing-audit.log");
  const std::string key =
      "11223344556677889900aabbccddeeff11223344556677889900aabbccddeeff";
  void* configure = nullptr;
  ASSERT_EQ(nrq_cap_bind("audit.configure", log.c_str(), -1, &configure),
            int32_t{0});
  ASSERT_EQ(nrq_cap_audit_configure(configure, log.c_str(), key.c_str(), nullptr,
                                    nullptr, 0, 0, NRQ_AUDIT_SYNC_DURABLE, 0),
            int32_t{0});

  void* reader = nullptr;
  ASSERT_EQ(nrq_cap_bind("audit.read", log.c_str(), -1, &reader), int32_t{0});
  void* wrong_reader = nullptr;
  ASSERT_EQ(nrq_cap_bind("audit.read", anchor.c_str(), -1, &wrong_reader),
            int32_t{0});
  void* missing_reader = nullptr;
  ASSERT_EQ(nrq_cap_bind("audit.read", missing.c_str(), -1, &missing_reader),
            int32_t{0});
  void* status_handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("audit.status", "status", -1, &status_handle),
            int32_t{0});
  void* released = nullptr;
  ASSERT_EQ(nrq_cap_bind("audit.read", log.c_str(), -1, &released), int32_t{0});
  ASSERT_EQ(nrq_cap_release(released), int32_t{0});
  void* revoked = nullptr;
  ASSERT_EQ(nrq_cap_bind("audit.read", log.c_str(), -1, &revoked), int32_t{0});
  ASSERT_EQ(nrq_cap_revoke(revoked), int32_t{0});

  void* raw = nullptr;
  size_t length = 0;
  // Missing log read records an explicit operation failure.
  ASSERT_EQ(nrq_cap_audit_read(missing_reader, missing.c_str(), &raw, &length),
            int32_t{NRQ_AUDIT_ERR_STORAGE});
  ASSERT_TRUE(raw == nullptr);
  ASSERT_EQ(length, size_t{0});
  // Wrong operation, wrong resource, released and revoked authorities deny.
  ASSERT_EQ(nrq_cap_audit_read(configure, log.c_str(), &raw, &length),
            -NRQ_CAP_ERR_WRONG_OPERATION);
  ASSERT_EQ(nrq_cap_audit_read(wrong_reader, log.c_str(), &raw, &length),
            -NRQ_CAP_ERR_WRONG_RESOURCE);
  ASSERT_EQ(nrq_cap_audit_read(released, log.c_str(), &raw, &length),
            -NRQ_CAP_ERR_RELEASED);
  ASSERT_EQ(nrq_cap_audit_read(revoked, log.c_str(), &raw, &length),
            -NRQ_CAP_ERR_REVOKED);
  ASSERT_EQ(nrq_cap_audit_status(reader, nullptr, nullptr, nullptr, nullptr,
                                 nullptr, nullptr, nullptr),
            -NRQ_CAP_ERR_WRONG_OPERATION);
  ASSERT_EQ(nrq_cap_audit_read(reader, log.c_str(), nullptr, &length),
            -NRQ_CAP_ERR_INVALID);
  ASSERT_EQ(nrq_cap_audit_read(reader, log.c_str(), &raw, nullptr),
            -NRQ_CAP_ERR_INVALID);

  ASSERT_EQ(nrq_cap_audit_read(reader, log.c_str(), &raw, &length), int32_t{0});
  ASSERT_TRUE(raw != nullptr);
  const std::string contents(static_cast<const char*>(raw), length);
  nrq_fs_free_bytes(raw);
  ASSERT_TRUE(contents.find("capability.operation_failed") != std::string::npos);
  ASSERT_TRUE(contents.find("audit_read_failed") != std::string::npos);
  ASSERT_TRUE(contents.find("wrong_operation") != std::string::npos);
  ASSERT_TRUE(contents.find("wrong_resource") != std::string::npos);
  ASSERT_TRUE(contents.find("released") != std::string::npos);
  ASSERT_TRUE(contents.find("revoked") != std::string::npos);
  ASSERT_TRUE(contents.find(missing) == std::string::npos);
  ASSERT_TRUE(contents.find(anchor) == std::string::npos);
  ASSERT_TRUE(contents.find(log) == std::string::npos);
  ASSERT_TRUE(contents.find(key) == std::string::npos);

  release_if_handle(released);
  release_if_handle(revoked);
  release_if_handle(status_handle);
  release_if_handle(missing_reader);
  release_if_handle(wrong_reader);
  release_if_handle(reader);
  release_if_handle(configure);
  nrq_audit_shutdown();
  nrq_audit_forget_keys();
}

TEST(CapabilityRuntimeTest, AuditOperationFailuresAndArgumentValidation) {
  TempDir tmp;
  const std::string log = tmp.file(L"audit-validation.log");
  const std::string anchor = tmp.file(L"audit-validation-anchor.json");
  const std::string key =
      "22334455667788990011aabbccddeeff22334455667788990011aabbccddeeff";
  void* configure = nullptr;
  ASSERT_EQ(nrq_cap_bind("audit.configure", log.c_str(), -1, &configure),
            int32_t{0});
  ASSERT_EQ(nrq_cap_audit_configure(configure, log.c_str(), key.c_str(), nullptr,
                                    nullptr, 0, 0, NRQ_AUDIT_SYNC_DURABLE, 0),
            int32_t{0});

  // Invalid configure arguments fail explicitly and leave the active sink
  // usable; the failure itself is recorded with a reason code only.
  ASSERT_EQ(nrq_cap_audit_configure(configure, log.c_str(), key.c_str(),
                                    anchor.c_str(), nullptr, 0, 0,
                                    NRQ_AUDIT_SYNC_DURABLE, 0),
            int32_t{NRQ_AUDIT_ERR_INVALID});
  ASSERT_EQ(nrq_cap_audit_configure(configure, log.c_str(), key.c_str(), nullptr,
                                    nullptr, -1, 0, NRQ_AUDIT_SYNC_DURABLE, 0),
            int32_t{NRQ_AUDIT_ERR_INVALID});
  ASSERT_EQ(nrq_cap_audit_configure(configure, log.c_str(), key.c_str(), nullptr,
                                    nullptr, 0, 0, 9, 0),
            int32_t{NRQ_AUDIT_ERR_INVALID});
  ASSERT_EQ(nrq_cap_audit_configure(configure, nullptr, key.c_str(), nullptr,
                                    nullptr, 0, 0, NRQ_AUDIT_SYNC_DURABLE, 0),
            -NRQ_CAP_ERR_INVALID);
  ASSERT_EQ(nrq_cap_audit_configure(nullptr, log.c_str(), key.c_str(), nullptr,
                                    nullptr, 0, 0, NRQ_AUDIT_SYNC_DURABLE, 0),
            -NRQ_CAP_ERR_INVALID);
  ASSERT_EQ(nrq_audit_emit_application("app.after_invalid_config", "info", "ok",
                                       "app.emit", "/private/path", "c"),
            NRQ_AUDIT_OK);

  void* reader = nullptr;
  ASSERT_EQ(nrq_cap_bind("audit.read", log.c_str(), -1, &reader), int32_t{0});
  void* raw = nullptr;
  size_t length = 0;
  ASSERT_EQ(nrq_cap_audit_read(reader, log.c_str(), &raw, &length), int32_t{0});
  ASSERT_TRUE(raw != nullptr);
  const std::string contents(static_cast<const char*>(raw), length);
  nrq_fs_free_bytes(raw);
  ASSERT_TRUE(contents.find("operation_failed") != std::string::npos);
  ASSERT_TRUE(contents.find("audit_configure_failed") != std::string::npos);
  ASSERT_TRUE(contents.find("app.after_invalid_config") != std::string::npos);
  ASSERT_TRUE(contents.find("/private/path") == std::string::npos);
  ASSERT_TRUE(contents.find(key) == std::string::npos);
  NrqAuditVerification verification{};
  ASSERT_EQ(nrq_audit_verify(&verification), NRQ_AUDIT_OK);
  ASSERT_EQ(verification.status, NRQ_AUDIT_OK);
  release_if_handle(reader);
  release_if_handle(configure);
  nrq_audit_shutdown();
  nrq_audit_forget_keys();
}

TEST(CapabilityRuntimeTest, S13ForgedTokensAndAttenuationOverflowFailClosed) {
  const int64_t tokens[] = {0, 1, -1, 42, 0x7fffffffLL,
                            std::numeric_limits<int64_t>::max(),
                            std::numeric_limits<int64_t>::min(), -424242};
  for (int64_t tok : tokens) {
    void* handle = nrq_cap_handle_from_token(tok);
    if (handle == nullptr) continue;
    ASSERT_TRUE(nrq_cap_status(handle) < 0);
    ASSERT_TRUE(nrq_cap_release(handle) != 0);
    void* raw = nullptr;
    ASSERT_TRUE(nrq_cap_env_read(handle, "PATH", &raw) < 0);
    ASSERT_TRUE(raw == nullptr);
  }
  for (int i = 1; i <= 64; ++i) {
    const int64_t tok = (static_cast<int64_t>(i) * 0x0101010101010101LL) ^
                        (static_cast<int64_t>(1) << (i % 62));
    void* handle = nrq_cap_handle_from_token(tok);
    if (handle == nullptr) continue;
    ASSERT_TRUE(nrq_cap_status(handle) < 0);
    ASSERT_TRUE(nrq_cap_release(handle) != 0);
  }

  const std::string name = unique_suffix("NRQ_CAP_S13");
  nrq_env_set(name.c_str(), "value");
  void* parent = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.var", name.c_str(), 5000, &parent), 0);
  void* child = nullptr;
  ASSERT_EQ(nrq_cap_attenuate(parent, "env.var", name.c_str(),
                              std::numeric_limits<int64_t>::max(), &child),
            -NRQ_CAP_ERR_INVALID);
  ASSERT_TRUE(child == nullptr);
  ASSERT_EQ(nrq_cap_attenuate(parent, "env.exists", name.c_str(), -1, &child),
            -NRQ_CAP_ERR_WRONG_OPERATION);
  ASSERT_TRUE(child == nullptr);
  ASSERT_EQ(nrq_cap_attenuate(parent, "env.var", "wrong", -1, &child),
            -NRQ_CAP_ERR_WRONG_RESOURCE);
  ASSERT_TRUE(child == nullptr);
  ASSERT_EQ(nrq_cap_status(parent), 0);
  ASSERT_EQ(nrq_cap_attenuate(parent, "env.var", name.c_str(), -1, &child), 0);
  ASSERT_TRUE(child != nullptr);
  ASSERT_EQ(nrq_cap_revoke(parent), 0);
  void* grandchild = nullptr;
  ASSERT_EQ(nrq_cap_attenuate(child, "env.var", name.c_str(), -1, &grandchild),
            -NRQ_CAP_ERR_REVOKED);
  ASSERT_TRUE(grandchild == nullptr);
  ASSERT_EQ(nrq_cap_status(child), -NRQ_CAP_ERR_REVOKED);
  ASSERT_EQ(nrq_cap_release(child), 0);
  ASSERT_EQ(nrq_cap_release(parent), 0);
  ASSERT_EQ(nrq_cap_status(child), -NRQ_CAP_ERR_RELEASED);
  nrq_env_remove(name.c_str());
}

TEST(CapabilityRuntimeTest, S13CrossOperationHandlesAndWriteIdentityMatrix) {
  TempDir dir;
  const std::string target = dir.file(L"s13_write.txt");
  write_external_file(target, "original-data");
  const std::string name = unique_suffix("NRQ_CAP_S13_X");
  nrq_env_set(name.c_str(), "env-value");

  void* env_handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.var", name.c_str(), -1, &env_handle), 0);
  void* out = nullptr;
  ASSERT_EQ(nrq_cap_fs_read_text(env_handle, target.c_str(), &out),
            -NRQ_CAP_ERR_WRONG_OPERATION);
  ASSERT_TRUE(out == nullptr);
  ASSERT_EQ(nrq_cap_fs_write_text(env_handle, target.c_str(), "nope"),
            -NRQ_CAP_ERR_WRONG_OPERATION);
  release_if_handle(env_handle);

  void* write_handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("fs.write_text", target.c_str(), -1, &write_handle),
            0);
  void* raw = nullptr;
  ASSERT_EQ(nrq_cap_env_read(write_handle, name.c_str(), &raw),
            -NRQ_CAP_ERR_WRONG_OPERATION);
  ASSERT_TRUE(raw == nullptr);
  ASSERT_EQ(nrq_cap_fs_read_text(write_handle, target.c_str(), &out),
            -NRQ_CAP_ERR_WRONG_OPERATION);
  ASSERT_TRUE(out == nullptr);

  // Replacing the bound file out-of-band with a new file at the same path
  // invalidates write authority; the new external content is untouched.
  remove_external_file(target);
  write_external_file(target, "replacement-with-new-size");
  ASSERT_EQ(nrq_cap_fs_write_text(write_handle, target.c_str(), "clobber"),
            -NRQ_CAP_ERR_RESOURCE_CHANGED);
  ASSERT_EQ(read_external_file(target),
            std::string("replacement-with-new-size"));
  release_if_handle(write_handle);

  // A zero-lease handle is expired on first use and cannot be attenuated.
  void* expired = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.var", name.c_str(), 0, &expired), 0);
  ASSERT_EQ(nrq_cap_env_read(expired, name.c_str(), &raw),
            -NRQ_CAP_ERR_EXPIRED);
  ASSERT_TRUE(raw == nullptr);
  void* child = nullptr;
  ASSERT_EQ(nrq_cap_attenuate(expired, "env.var", name.c_str(), -1, &child),
            -NRQ_CAP_ERR_EXPIRED);
  ASSERT_TRUE(child == nullptr);
  release_if_handle(expired);
  nrq_env_remove(name.c_str());
}

TEST(CapabilityRuntimeTest, RequiredAuditFailureBlocksProtectedOperations) {
  TempDir tmp;
  const std::string log = tmp.file(L"required.log");
  const std::string key =
      "102132435465768798a9bacbdcedfe0f102132435465768798a9bacbdcedfe0f";
  void* configure = nullptr;
  ASSERT_EQ(nrq_cap_bind("audit.configure", log.c_str(), -1, &configure),
            int32_t{0});
  ASSERT_EQ(nrq_cap_audit_configure(configure, log.c_str(), key.c_str(),
                                    nullptr, nullptr, 0, 0,
                                    NRQ_AUDIT_SYNC_DURABLE, 1),
            int32_t{0});
  const std::string name = unique_suffix("NRQ_CAP_AUDIT_REQ");
  nrq_env_set(name.c_str(), "value");
  void* env_handle = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.exists", name.c_str(), -1, &env_handle),
            int32_t{0});
  ASSERT_EQ(nrq_cap_env_exists(env_handle, name.c_str()), int32_t{1});

  // Closing the sink in required mode makes subsequent mandatory delivery fail
  // explicitly; protected operations must not silently proceed.
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_cap_env_exists(env_handle, name.c_str()),
            -NRQ_CAP_ERR_AUDIT);
  void* denied = nullptr;
  ASSERT_EQ(nrq_cap_bind("env.exists", name.c_str(), -1, &denied),
            -NRQ_CAP_ERR_AUDIT);
  ASSERT_TRUE(denied == nullptr);

  // Restore a non-required sink directly so later tests in this process see
  // clean global audit state; normal language code cannot do this directly.
  const uint8_t key_bytes[32] = {
      0x10, 0x21, 0x32, 0x43, 0x54, 0x65, 0x76, 0x87,
      0x98, 0xa9, 0xba, 0xcb, 0xdc, 0xed, 0xfe, 0x0f,
      0x10, 0x21, 0x32, 0x43, 0x54, 0x65, 0x76, 0x87,
      0x98, 0xa9, 0xba, 0xcb, 0xdc, 0xed, 0xfe, 0x0f};
  ASSERT_EQ(nrq_audit_configure(log.c_str(), key_bytes, sizeof(key_bytes),
                                nullptr, 0, nullptr, 0, 0,
                                NRQ_AUDIT_SYNC_DURABLE, 0),
            NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_cap_env_exists(env_handle, name.c_str()), int32_t{1});
  release_if_handle(env_handle);
  release_if_handle(configure);
  nrq_env_remove(name.c_str());
  nrq_audit_shutdown();
  nrq_audit_forget_keys();
}
