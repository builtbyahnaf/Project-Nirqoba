// S10 platform security tests. These exercise real Windows OS behavior: live
// process identities, token restriction, secure launch, handle-based file
// identity, reparse rejection, temporary-file cleanup and audit integration.
#include "test_harness.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "nirqoba/runtime/audit.h"
#include "nirqoba/runtime/env.h"
#include "nirqoba/runtime/isolation.h"
#include "nirqoba/runtime/platform_security.h"
#include "nirqoba/runtime/process.h"

namespace {

std::atomic<int> g_ps_counter{0};

std::filesystem::path unique_ps_dir(const char* tag) {
  const std::string name = std::string("nrq_ps_") + tag + "_" +
                           std::to_string(g_ps_counter.fetch_add(1)) + "_" +
                           std::to_string(std::rand());
  std::filesystem::path dir = std::filesystem::temp_directory_path() / name;
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  std::filesystem::create_directories(dir, ec);
  return dir;
}

std::string read_text(const std::filesystem::path& path) {
  std::ifstream input(path, std::ios::binary);
  std::ostringstream out;
  out << input.rdbuf();
  return out.str();
}

#if defined(_WIN32)
std::wstring to_wide(const std::string& text) {
  if (text.empty()) return std::wstring();
  const int needed = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                         static_cast<int>(text.size()), nullptr, 0);
  if (needed <= 0) return std::wstring();
  std::wstring out(static_cast<size_t>(needed), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                      out.data(), needed);
  return out;
}

std::string from_wide(const std::wstring& text) {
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
  const DWORD length = GetEnvironmentVariableW(L"ComSpec", buffer, MAX_PATH);
  if (length > 0 && length < MAX_PATH) {
    return from_wide(std::wstring(buffer, length));
  }
  return "C:\\Windows\\System32\\cmd.exe";
}

void* make_shell_command(const std::string& script) {
  void* command = nullptr;
  ASSERT_EQ(nrq_process_command_create(shell_path().c_str(), &command),
            int32_t{0});
  ASSERT_NE(command, nullptr);
  ASSERT_EQ(nrq_process_command_add_arg(command, "/d"), int32_t{0});
  ASSERT_EQ(nrq_process_command_add_arg(command, "/c"), int32_t{0});
  ASSERT_EQ(nrq_process_command_add_arg(command, script.c_str()), int32_t{0});
  return command;
}

void* make_live_shell_command() {
  // ping keeps the shell alive long enough for live-identity revalidation,
  // which must not race with immediate child exit.
  return make_shell_command("ping -n 3 127.0.0.1");
}

void set_captured_stdio(void* command) {
  ASSERT_EQ(nrq_process_command_set_stdio(command, 1, 1), int32_t{0});
  ASSERT_EQ(nrq_process_command_set_stdio(command, 2, 1), int32_t{0});
}

std::string process_text(void* process) {
  void* raw = nullptr;
  ASSERT_EQ(nrq_process_stdout_text(process, &raw), int32_t{0});
  std::string out =
      raw != nullptr ? std::string(static_cast<const char*>(raw)) : "";
  nrq_process_free_bytes(raw);
  return out;
}

class PlatformAuditSink {
 public:
  explicit PlatformAuditSink(const char* tag)
      : dir_(unique_ps_dir(tag)),
        log_((dir_ / "audit.log").string()),
        anchor_((dir_ / "anchor.json").string()) {}
  ~PlatformAuditSink() {
    nrq_audit_shutdown();
    nrq_audit_forget_keys();
    std::error_code ec;
    std::filesystem::remove_all(dir_, ec);
  }
  int32_t configure(int32_t required = 0) {
    std::vector<uint8_t> record_key(32);
    std::vector<uint8_t> anchor_key(32);
    for (size_t i = 0; i < 32; ++i) {
      record_key[i] = static_cast<uint8_t>((3 + i * 17) & 0xff);
      anchor_key[i] = static_cast<uint8_t>((131 + i * 13) & 0xff);
    }
    return nrq_audit_configure(
        log_.c_str(), record_key.data(), record_key.size(), anchor_key.data(),
        anchor_key.size(), anchor_.c_str(), 0, 0, NRQ_AUDIT_SYNC_DURABLE,
        required);
  }
  std::string read_log() const { return read_text(log_); }

 private:
  std::filesystem::path dir_;
  std::string log_;
  std::string anchor_;
};
#endif

}  // namespace

