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
#include <thread>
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
  // which must not race with immediate child exit even under host load.
  return make_shell_command("ping -n 10 127.0.0.1");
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

TEST(PlatformSecurityTest, ReportsPlatformAndGuarantees) {
#if defined(_WIN32)
  ASSERT_EQ(nrq_platform_security_available(), int32_t{1});
  ASSERT_EQ(nrq_platform_security_platform(), int32_t{NRQ_PLATFORM_WINDOWS});
  const uint32_t guarantees = nrq_platform_security_guarantees();
  ASSERT_NE(guarantees & NRQ_PLATFORM_GUARANTEE_PROCESS_IDENTITY, 0u);
  ASSERT_NE(guarantees & NRQ_PLATFORM_GUARANTEE_RESTRICTED_TOKEN, 0u);
  ASSERT_NE(guarantees & NRQ_PLATFORM_GUARANTEE_LOW_INTEGRITY, 0u);
  ASSERT_NE(guarantees & NRQ_PLATFORM_GUARANTEE_FILE_IDENTITY, 0u);
  ASSERT_NE(guarantees & NRQ_PLATFORM_GUARANTEE_REPARSE_REJECTION, 0u);
  ASSERT_NE(guarantees & NRQ_PLATFORM_GUARANTEE_SECURE_TEMP_FILE, 0u);
  ASSERT_NE(guarantees & NRQ_PLATFORM_GUARANTEE_RESTRICTED_PRIVILEGES, 0u);
  ASSERT_TRUE(std::string(nrq_platform_security_platform_name()) ==
              "windows-x64");
  ASSERT_TRUE(std::string(nrq_platform_error_name(-NRQ_PLATFORM_ERR_STALE)) ==
              "stale");
  ASSERT_TRUE(std::string(nrq_platform_feature_name(
                  NRQ_PLATFORM_FEATURE_LOW_INTEGRITY)) == "low_integrity");
#endif
}

TEST(PlatformSecurityTest, PolicyMasksEffectiveAndValidation) {
#if defined(_WIN32)
  void* policy = nullptr;
  ASSERT_EQ(nrq_platform_policy_create(&policy), int32_t{0});
  ASSERT_NE(policy, nullptr);
  ASSERT_EQ(nrq_platform_policy_validate(policy), int32_t{0});

  uint32_t requested = 1, effective = 1, required = 1;
  ASSERT_EQ(nrq_platform_policy_effective(policy, &requested, &effective,
                                          &required),
            int32_t{0});
  ASSERT_EQ(requested, 0u);
  ASSERT_EQ(effective, 0u);
  ASSERT_EQ(required, 0u);
  ASSERT_TRUE(std::string(nrq_platform_policy_describe(policy)) == "none");

  const uint32_t mask = NRQ_PLATFORM_FEATURE_RESTRICTED_TOKEN |
                        NRQ_PLATFORM_FEATURE_LOW_INTEGRITY |
                        NRQ_PLATFORM_FEATURE_STRIP_SENSITIVE_ENV |
                        NRQ_PLATFORM_FEATURE_CLEAR_ENV |
                        NRQ_PLATFORM_FEATURE_REQUIRE_ABS_IMAGE |
                        NRQ_PLATFORM_FEATURE_STRICT_HANDLE_LIST;
  ASSERT_EQ(nrq_platform_policy_set_feature(
                policy, NRQ_PLATFORM_FEATURE_RESTRICTED_TOKEN, 1),
            int32_t{0});
  ASSERT_EQ(nrq_platform_policy_set_feature(
                policy, NRQ_PLATFORM_FEATURE_LOW_INTEGRITY, 1),
            int32_t{0});
  ASSERT_EQ(nrq_platform_policy_require_feature(
                policy, NRQ_PLATFORM_FEATURE_LOW_INTEGRITY, 1),
            int32_t{0});
  ASSERT_EQ(nrq_platform_policy_validate(policy), int32_t{0});
  ASSERT_EQ(nrq_platform_policy_effective(policy, &requested, &effective,
                                          &required),
            int32_t{0});
  ASSERT_EQ(requested, NRQ_PLATFORM_FEATURE_RESTRICTED_TOKEN |
                           NRQ_PLATFORM_FEATURE_LOW_INTEGRITY);
  ASSERT_EQ(effective,
            NRQ_PLATFORM_FEATURE_RESTRICTED_TOKEN |
                NRQ_PLATFORM_FEATURE_LOW_INTEGRITY);
  ASSERT_EQ(required, NRQ_PLATFORM_FEATURE_LOW_INTEGRITY);
  uint32_t unavailable = 99;
  ASSERT_EQ(nrq_platform_policy_unavailable(policy, &unavailable), int32_t{0});
  ASSERT_EQ(unavailable, 0u);
  ASSERT_TRUE(std::string(nrq_platform_policy_describe(policy)) == "enforced");

  // Clearing an enabled feature also clears its required bit.
  ASSERT_EQ(nrq_platform_policy_set_feature(
                policy, NRQ_PLATFORM_FEATURE_LOW_INTEGRITY, 0),
            int32_t{0});
  ASSERT_EQ(nrq_platform_policy_effective(policy, &requested, &effective,
                                          &required),
            int32_t{0});
  ASSERT_EQ(required, 0u);
  ASSERT_EQ(effective, NRQ_PLATFORM_FEATURE_RESTRICTED_TOKEN);

  // Unknown feature bits fail validation rather than silently ignoring.
  ASSERT_EQ(nrq_platform_policy_set_feature(policy, 1u << 20, 1), int32_t{0});
  ASSERT_EQ(nrq_platform_policy_validate(policy),
            -NRQ_PLATFORM_ERR_POLICY);
  ASSERT_EQ(nrq_platform_policy_set_feature(policy, 0, 1),
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_policy_set_feature(policy,
                                            NRQ_PLATFORM_FEATURE_LOW_INTEGRITY |
                                                NRQ_PLATFORM_FEATURE_CLEAR_ENV,
                                            1),
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_policy_validate(nullptr),
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_policy_free(policy), int32_t{0});
  (void)mask;
#endif
}

TEST(PlatformSecurityTest, IdentityRoundTripAndMutationDetection) {
#if defined(_WIN32)
  NrqPlatformIdentity self{};
  ASSERT_EQ(nrq_platform_identity_self(&self), int32_t{0});
  ASSERT_EQ(self.struct_size, static_cast<uint32_t>(sizeof(self)));
  ASSERT_EQ(self.platform, static_cast<uint32_t>(NRQ_PLATFORM_WINDOWS));
  ASSERT_EQ(self.pid, static_cast<uint64_t>(GetCurrentProcessId()));
  ASSERT_NE(self.process_creation_time, 0ull);
  ASSERT_NE(self.executable_hash[0], '\0');
  ASSERT_NE(self.image_hash[0], '\0');
  ASSERT_NE(self.user_id[0], '\0');

  NrqPlatformIdentity queried{};
  ASSERT_EQ(nrq_platform_identity_query(self.pid, &queried), int32_t{0});
  ASSERT_EQ(nrq_platform_identity_equal(&self, &queried), int32_t{1});
  ASSERT_EQ(nrq_platform_identity_revalidate(&self), int32_t{0});

  NrqPlatformIdentity mutated = self;
  mutated.image_hash[0] =
      mutated.image_hash[0] == 'a' ? 'b' : 'a';
  ASSERT_EQ(nrq_platform_identity_equal(&self, &mutated), int32_t{0});
  ASSERT_EQ(nrq_platform_identity_revalidate(&mutated),
            -NRQ_PLATFORM_ERR_STALE);

  NrqPlatformIdentity wrong_time = self;
  wrong_time.process_creation_time += 1;
  ASSERT_EQ(nrq_platform_identity_revalidate(&wrong_time),
            -NRQ_PLATFORM_ERR_STALE);

  NrqPlatformIdentity mutated_flags = self;
  mutated_flags.flags ^= 1u;
  ASSERT_EQ(nrq_platform_identity_equal(&self, &mutated_flags), int32_t{0});
  ASSERT_EQ(nrq_platform_identity_revalidate(&mutated_flags),
            -NRQ_PLATFORM_ERR_STALE);

  NrqPlatformIdentity mutated_integrity = self;
  mutated_integrity.integrity_level ^= 1u;
  ASSERT_EQ(nrq_platform_identity_equal(&self, &mutated_integrity),
            int32_t{0});
  ASSERT_EQ(nrq_platform_identity_revalidate(&mutated_integrity),
            -NRQ_PLATFORM_ERR_STALE);

  ASSERT_EQ(nrq_platform_identity_query(0, &queried),
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_identity_query(self.pid, nullptr),
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_identity_equal(nullptr, &self),
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_identity_self(nullptr),
            -NRQ_PLATFORM_ERR_INVALID);
#endif
}

TEST(PlatformSecurityTest, IdentityFromProcessRejectsExitedAndStaleHandles) {
#if defined(_WIN32)
  void* command = make_live_shell_command();
  set_captured_stdio(command);
  void* process = nullptr;
  ASSERT_EQ(nrq_process_spawn(command, &process), int32_t{0});
  ASSERT_NE(process, nullptr);

  NrqPlatformIdentity identity{};
  ASSERT_EQ(nrq_platform_identity_from_process(process, &identity),
            int32_t{0});
  ASSERT_EQ(nrq_platform_identity_revalidate(&identity), int32_t{0});
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  // The process instance is gone; revalidation must not accept the PID alone.
  ASSERT_EQ(nrq_platform_identity_revalidate(&identity),
            -NRQ_PLATFORM_ERR_STALE);
  ASSERT_EQ(nrq_platform_identity_from_process(process, &identity),
            -NRQ_PLATFORM_ERR_STALE);

  nrq_process_free(process);
  // Freed process handles are rejected rather than dereferenced.
  NrqPlatformIdentity after{};
  ASSERT_EQ(nrq_platform_identity_from_process(process, &after),
            -NRQ_PLATFORM_ERR_DENIED);
  uint32_t features = 99;
  ASSERT_EQ(nrq_platform_process_applied_features(process, &features),
            -NRQ_PLATFORM_ERR_DENIED);
  ASSERT_EQ(nrq_platform_process_applied_features(nullptr, &features),
            -NRQ_PLATFORM_ERR_DENIED);
  ASSERT_EQ(nrq_platform_process_is_restricted(process),
            -NRQ_PLATFORM_ERR_DENIED);
  nrq_process_command_free(command);
#endif
}

TEST(PlatformSecurityTest, TokenCurrentDuplicateRestrictAndFree) {
#if defined(_WIN32)
  void* current = nullptr;
  ASSERT_EQ(nrq_platform_token_current(&current), int32_t{0});
  ASSERT_NE(current, nullptr);

  uint32_t flags = 0, integrity = 0, privileges = 0, groups = 0;
  ASSERT_EQ(nrq_platform_token_query(current, &flags, &integrity, &privileges,
                                     &groups),
            int32_t{0});
  ASSERT_NE(integrity, static_cast<uint32_t>(NRQ_PLATFORM_INTEGRITY_UNKNOWN));
  ASSERT_TRUE(groups > 0u);

  void* duplicate = nullptr;
  ASSERT_EQ(nrq_platform_token_duplicate(current, 0, &duplicate), int32_t{0});
  ASSERT_NE(duplicate, nullptr);
  ASSERT_NE(duplicate, current);
  uint32_t dup_flags = 0;
  ASSERT_EQ(nrq_platform_token_query(duplicate, &dup_flags, nullptr, nullptr,
                                     nullptr),
            int32_t{0});
  ASSERT_EQ(dup_flags & NRQ_PLATFORM_TOKEN_RESTRICTED, 0u);

  void* restricted = nullptr;
  ASSERT_EQ(nrq_platform_token_restrict(
                current,
                NRQ_PLATFORM_FEATURE_RESTRICTED_TOKEN |
                    NRQ_PLATFORM_FEATURE_LOW_INTEGRITY,
                &restricted),
            int32_t{0});
  ASSERT_NE(restricted, nullptr);
  uint32_t restricted_flags = 0, restricted_integrity = 0;
  ASSERT_EQ(nrq_platform_token_query(restricted, &restricted_flags,
                                     &restricted_integrity, nullptr, nullptr),
            int32_t{0});
  ASSERT_NE(restricted_flags & NRQ_PLATFORM_TOKEN_RESTRICTED, 0u);
  ASSERT_NE(restricted_flags & NRQ_PLATFORM_TOKEN_LOW_INTEGRITY, 0u);
  ASSERT_EQ(restricted_integrity,
            static_cast<uint32_t>(NRQ_PLATFORM_INTEGRITY_LOW));

  // The source token is unchanged.
  uint32_t source_flags = 0;
  ASSERT_EQ(nrq_platform_token_query(current, &source_flags, nullptr, nullptr,
                                     nullptr),
            int32_t{0});
  ASSERT_EQ(source_flags & NRQ_PLATFORM_TOKEN_RESTRICTED, 0u);

  int32_t changed = 99;
  ASSERT_EQ(nrq_platform_token_remove_privilege(current, "SeShutdownPrivilege",
                                                &changed),
            int32_t{0});
  ASSERT_TRUE(changed == 0 || changed == 1);
  ASSERT_EQ(nrq_platform_token_remove_privilege(current, "", &changed),
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_token_remove_privilege(current, "SeNotARealPrivilege",
                                                &changed),
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_token_restrict(current, 1u << 20, &restricted),
            -NRQ_PLATFORM_ERR_INVALID);

  ASSERT_EQ(nrq_platform_token_free(restricted), int32_t{0});
  ASSERT_EQ(nrq_platform_token_free(duplicate), int32_t{0});
  ASSERT_EQ(nrq_platform_token_free(current), int32_t{0});
  // Free is idempotent; other operations reject freed handles.
  ASSERT_EQ(nrq_platform_token_free(current), int32_t{0});
  ASSERT_EQ(nrq_platform_token_query(current, nullptr, nullptr, nullptr,
                                     nullptr),
            -NRQ_PLATFORM_ERR_DENIED);
  void* copy = nullptr;
  ASSERT_EQ(nrq_platform_token_duplicate(current, 0, &copy),
            -NRQ_PLATFORM_ERR_DENIED);
  ASSERT_EQ(copy, static_cast<void*>(nullptr));
#endif
}

TEST(PlatformSecurityTest, ConcurrentTokenOperationsAgainstFreeStaySerialized) {
#if defined(_WIN32)
  for (int round = 0; round < 100; ++round) {
    void* current = nullptr;
    ASSERT_EQ(nrq_platform_token_current(&current), int32_t{0});
    ASSERT_NE(current, nullptr);
    std::atomic<bool> stop{false};
    std::atomic<int> bad{0};
    std::thread worker([&]() {
      while (!stop.load(std::memory_order_relaxed)) {
        uint32_t flags = 0;
        const int32_t qrc = nrq_platform_token_query(
            current, &flags, nullptr, nullptr, nullptr);
        if (qrc != 0 && qrc != -NRQ_PLATFORM_ERR_DENIED) bad.fetch_add(1);
        void* dup = nullptr;
        const int32_t drc = nrq_platform_token_duplicate(current, 0, &dup);
        if (drc == 0) {
          if (nrq_platform_token_free(dup) != 0) bad.fetch_add(1);
        } else if (drc != -NRQ_PLATFORM_ERR_DENIED) {
          bad.fetch_add(1);
        }
      }
    });
    const int32_t free_rc = nrq_platform_token_free(current);
    stop.store(true, std::memory_order_relaxed);
    worker.join();
    ASSERT_EQ(free_rc, int32_t{0});
    ASSERT_EQ(bad.load(), 0);
  }
#endif
}

TEST(PlatformSecurityTest, EnvironmentNameClassification) {
#if defined(_WIN32)
  ASSERT_EQ(nrq_platform_environment_name_is_sensitive("PASSWORD"), int32_t{1});
  ASSERT_EQ(nrq_platform_environment_name_is_sensitive(
                "my_github_TOKEN"),
            int32_t{1});
  ASSERT_EQ(nrq_platform_environment_name_is_sensitive("OPENAI_API_KEY"),
            int32_t{1});
  ASSERT_EQ(nrq_platform_environment_name_is_sensitive("PATH"), int32_t{0});
  ASSERT_EQ(nrq_platform_environment_name_is_sensitive(""), 
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_environment_name_is_sensitive(nullptr),
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_environment_name_is_loader("path"), int32_t{1});
  ASSERT_EQ(nrq_platform_environment_name_is_loader("LD_PRELOAD"), int32_t{1});
  ASSERT_EQ(nrq_platform_environment_name_is_loader("NODE_OPTIONS"), int32_t{1});
  ASSERT_EQ(nrq_platform_environment_name_is_loader("SAFE_VAR"), int32_t{0});
#endif
}

TEST(PlatformSecurityTest, SecureSpawnAppliesPolicyAndRecordsFeatures) {
#if defined(_WIN32)
  void* policy = nullptr;
  ASSERT_EQ(nrq_platform_policy_create(&policy), int32_t{0});
  const uint32_t mask =
      NRQ_PLATFORM_FEATURE_STRIP_SENSITIVE_ENV |
      NRQ_PLATFORM_FEATURE_REQUIRE_ABS_IMAGE |
      NRQ_PLATFORM_FEATURE_STRICT_HANDLE_LIST;
  ASSERT_EQ(nrq_platform_policy_set_feature(
                policy, NRQ_PLATFORM_FEATURE_STRIP_SENSITIVE_ENV, 1),
            int32_t{0});
  ASSERT_EQ(nrq_platform_policy_set_feature(
                policy, NRQ_PLATFORM_FEATURE_REQUIRE_ABS_IMAGE, 1),
            int32_t{0});
  ASSERT_EQ(nrq_platform_policy_set_feature(
                policy, NRQ_PLATFORM_FEATURE_STRICT_HANDLE_LIST, 1),
            int32_t{0});

  void* command = make_shell_command("exit 0");
  set_captured_stdio(command);
  ASSERT_EQ(nrq_process_command_set_env(command, "NRQ_TEST_PASSWORD", "secret"),
            int32_t{0});
  void* process = nullptr;
  ASSERT_EQ(nrq_platform_process_spawn(command, policy, &process), int32_t{0});
  ASSERT_NE(process, nullptr);

  uint32_t applied = 0;
  ASSERT_EQ(nrq_platform_process_applied_features(process, &applied),
            int32_t{0});
  ASSERT_EQ(applied, mask);
  ASSERT_EQ(nrq_platform_process_is_restricted(process), int32_t{0});
  NrqPlatformIdentity identity{};
  ASSERT_EQ(nrq_platform_identity_from_process(process, &identity),
            int32_t{0});
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  nrq_process_free(process);
  nrq_process_command_free(command);

  // Missing image returns a launch failure and leaves no process handle.
  void* missing = nullptr;
  ASSERT_EQ(nrq_process_command_create(
                "C:\\definitely-not-a-nirqoba-image-9f2c.exe", &missing),
            int32_t{0});
  void* no_process = reinterpret_cast<void*>(0x1);
  const int32_t missing_status =
      nrq_platform_process_spawn(missing, policy, &no_process);
  ASSERT_NE(missing_status, int32_t{0});
  ASSERT_EQ(no_process, static_cast<void*>(nullptr));
  nrq_process_command_free(missing);
  nrq_platform_policy_free(policy);
#endif
}

TEST(PlatformSecurityTest, SecureSpawnRestrictedLowIntegrityToken) {
#if defined(_WIN32)
  void* policy = nullptr;
  ASSERT_EQ(nrq_platform_policy_create(&policy), int32_t{0});
  ASSERT_EQ(nrq_platform_policy_require_feature(
                policy, NRQ_PLATFORM_FEATURE_RESTRICTED_TOKEN, 1),
            int32_t{0});
  ASSERT_EQ(nrq_platform_policy_require_feature(
                policy, NRQ_PLATFORM_FEATURE_LOW_INTEGRITY, 1),
            int32_t{0});
  void* command = make_live_shell_command();
  set_captured_stdio(command);
  void* process = nullptr;
  const int32_t status = nrq_platform_process_spawn(command, policy, &process);
  ASSERT_EQ(status, int32_t{0});
  ASSERT_NE(process, nullptr);
  ASSERT_EQ(nrq_platform_process_is_restricted(process), int32_t{1});
  uint32_t applied = 0;
  ASSERT_EQ(nrq_platform_process_applied_features(process, &applied),
            int32_t{0});
  ASSERT_EQ(applied, NRQ_PLATFORM_FEATURE_RESTRICTED_TOKEN |
                         NRQ_PLATFORM_FEATURE_LOW_INTEGRITY);
  NrqPlatformIdentity identity{};
  ASSERT_EQ(nrq_platform_identity_from_process(process, &identity),
            int32_t{0});
  ASSERT_EQ(nrq_platform_identity_revalidate(&identity), int32_t{0});
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  nrq_process_free(process);
  nrq_process_command_free(command);
  nrq_platform_policy_free(policy);
#endif
}

TEST(PlatformSecurityTest, SecureSpawnClearsAndStripsSensitiveEnvironment) {
#if defined(_WIN32)
  const char* marker = "NRQ_PLATFORM_ENV_SECRET_4197";
  ASSERT_EQ(nrq_env_set("NRQ_PARENT_TEST_PASSWORD", marker), int32_t{0});
  void* policy = nullptr;
  ASSERT_EQ(nrq_platform_policy_create(&policy), int32_t{0});
  ASSERT_EQ(nrq_platform_policy_set_feature(
                policy, NRQ_PLATFORM_FEATURE_CLEAR_ENV, 1),
            int32_t{0});
  ASSERT_EQ(nrq_platform_policy_set_feature(
                policy, NRQ_PLATFORM_FEATURE_STRIP_SENSITIVE_ENV, 1),
            int32_t{0});

  void* command = make_shell_command("set");
  set_captured_stdio(command);
  ASSERT_EQ(nrq_process_command_set_env(command, "NRQ_SAFE_VAR", "safe-value"),
            int32_t{0});
  ASSERT_EQ(nrq_process_command_set_env(command, "NRQ_TEST_API_TOKEN", marker),
            int32_t{0});
  void* process = nullptr;
  ASSERT_EQ(nrq_platform_process_spawn(command, policy, &process), int32_t{0});
  ASSERT_NE(process, nullptr);
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  const std::string output = process_text(process);
  ASSERT_TRUE(output.find("NRQ_SAFE_VAR=safe-value") != std::string::npos);
  ASSERT_TRUE(output.find("NRQ_TEST_API_TOKEN") == std::string::npos);
  ASSERT_TRUE(output.find(marker) == std::string::npos);
  ASSERT_TRUE(output.find("NRQ_PARENT_TEST_PASSWORD") == std::string::npos);
  nrq_process_free(process);
  nrq_process_command_free(command);
  nrq_platform_policy_free(policy);
  ASSERT_EQ(nrq_env_remove("NRQ_PARENT_TEST_PASSWORD"), int32_t{0});
#endif
}

TEST(PlatformSecurityTest, CombinedIsolationAndPlatformSpawn) {
#if defined(_WIN32)
  void* platform_policy = nullptr;
  void* isolation_policy = nullptr;
  ASSERT_EQ(nrq_platform_policy_create(&platform_policy), int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_create(&isolation_policy), int32_t{0});
  void* command = make_shell_command("exit 0");
  set_captured_stdio(command);
  void* process = nullptr;
  ASSERT_EQ(nrq_platform_process_spawn_isolated(
                command, platform_policy, isolation_policy, &process),
            int32_t{0});
  ASSERT_NE(process, nullptr);
  NrqIsolationBoundaryInfo info{};
  ASSERT_EQ(nrq_isolation_process_info(process, &info), int32_t{0});
  ASSERT_NE(info.root_process_id, 0u);
  ASSERT_EQ(nrq_platform_process_is_restricted(process), int32_t{0});
  NrqPlatformIdentity identity{};
  ASSERT_EQ(nrq_platform_identity_from_process(process, &identity),
            int32_t{0});
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  nrq_process_free(process);
  nrq_process_command_free(command);

  // Isolation validation failure leaves no child even though the platform
  // policy was accepted.
  ASSERT_EQ(nrq_isolation_policy_set_network(isolation_policy,
                                             NRQ_ISO_NETWORK_DENY),
            int32_t{0});
  command = make_shell_command("exit 0");
  set_captured_stdio(command);
  void* no_process = reinterpret_cast<void*>(0x1);
  ASSERT_EQ(nrq_platform_process_spawn_isolated(
                command, platform_policy, isolation_policy, &no_process),
            -NRQ_ISO_ERR_UNSUPPORTED);
  ASSERT_EQ(no_process, static_cast<void*>(nullptr));
  nrq_process_command_free(command);

  // Platform validation failure leaves no child too.
  ASSERT_EQ(nrq_platform_policy_set_feature(platform_policy, 1u << 20, 1),
            int32_t{0});
  nrq_isolation_policy_free(isolation_policy);
  ASSERT_EQ(nrq_isolation_policy_create(&isolation_policy), int32_t{0});
  command = make_shell_command("exit 0");
  no_process = reinterpret_cast<void*>(0x1);
  ASSERT_EQ(nrq_platform_process_spawn_isolated(
                command, platform_policy, isolation_policy, &no_process),
            -NRQ_PLATFORM_ERR_POLICY);
  ASSERT_EQ(no_process, static_cast<void*>(nullptr));
  nrq_process_command_free(command);
  nrq_isolation_policy_free(isolation_policy);
  nrq_platform_policy_free(platform_policy);
#endif
}

TEST(PlatformSecurityTest, SecureFileIdentityReadWriteAndVerifiedOpen) {
#if defined(_WIN32)
  const auto dir = unique_ps_dir("files");
  const auto path = dir / "payload.txt";
  {
    std::ofstream out(path, std::ios::binary);
    out << "hello-secure-file";
  }
  const std::string path_utf8 = path.string();

  NrqPlatformFileIdentity identity{};
  void* file = nullptr;
  ASSERT_EQ(nrq_platform_file_open_secure(
                path_utf8.c_str(),
                NRQ_PLATFORM_OPEN_REJECT_REPARSE |
                    NRQ_PLATFORM_OPEN_REQUIRE_REGULAR,
                &file, &identity),
            int32_t{0});
  ASSERT_NE(file, nullptr);
  ASSERT_EQ(identity.struct_size,
            static_cast<uint32_t>(sizeof(identity)));
  ASSERT_NE(identity.volume_serial, 0ull);
  ASSERT_NE(identity.file_index, 0ull);
  ASSERT_EQ(identity.size, uint64_t{17});

  NrqPlatformFileIdentity from_handle{};
  ASSERT_EQ(nrq_platform_file_identity(file, &from_handle), int32_t{0});
  ASSERT_EQ(from_handle.file_index, identity.file_index);
  ASSERT_EQ(from_handle.size, identity.size);

  char buffer[64] = {};
  int64_t read_bytes = 0;
  ASSERT_EQ(nrq_platform_file_read(file, buffer, sizeof(buffer), &read_bytes),
            int32_t{0});
  ASSERT_EQ(read_bytes, int64_t{17});
  ASSERT_TRUE(std::string(buffer, static_cast<size_t>(read_bytes)) ==
              "hello-secure-file");
  // A second read at EOF returns zero bytes.
  ASSERT_EQ(nrq_platform_file_read(file, buffer, sizeof(buffer), &read_bytes),
            int32_t{0});
  ASSERT_EQ(read_bytes, int64_t{0});

  void* duplicate = nullptr;
  ASSERT_EQ(nrq_platform_file_duplicate(file, 1, &duplicate), int32_t{0});
  ASSERT_NE(duplicate, nullptr);
  int32_t inheritable = -1;
  ASSERT_EQ(nrq_platform_file_is_inheritable(file, &inheritable), int32_t{0});
  ASSERT_EQ(inheritable, int32_t{0});
  ASSERT_EQ(nrq_platform_file_is_inheritable(duplicate, &inheritable),
            int32_t{0});
  ASSERT_EQ(inheritable, int32_t{1});

  ASSERT_EQ(nrq_platform_file_close(file), int32_t{0});
  // Closed but not freed handles are rejected.
  ASSERT_EQ(nrq_platform_file_identity(file, &from_handle),
            -NRQ_PLATFORM_ERR_STALE);
  ASSERT_EQ(nrq_platform_file_read(file, buffer, sizeof(buffer), &read_bytes),
            -NRQ_PLATFORM_ERR_STALE);
  ASSERT_EQ(nrq_platform_file_free(duplicate), int32_t{0});
  ASSERT_EQ(nrq_platform_file_free(file), int32_t{0});
  ASSERT_EQ(nrq_platform_file_free(file), -NRQ_PLATFORM_ERR_STALE);

  // Verified open succeeds only while identity fields still match.
  void* verified = nullptr;
  ASSERT_EQ(nrq_platform_file_open_verified(path_utf8.c_str(), &identity,
                                            &verified),
            int32_t{0});
  ASSERT_NE(verified, nullptr);
  ASSERT_EQ(nrq_platform_file_free(verified), int32_t{0});

  // An attribute-only change is also a stale identity.
  NrqPlatformFileIdentity attribute_identity{};
  ASSERT_EQ(nrq_platform_file_identity_path(path_utf8.c_str(),
                                            &attribute_identity),
            int32_t{0});
  ASSERT_TRUE(SetFileAttributesW(path.wstring().c_str(),
                                 FILE_ATTRIBUTE_READONLY) != 0);
  void* attribute_stale = nullptr;
  ASSERT_EQ(nrq_platform_file_open_verified(path_utf8.c_str(),
                                            &attribute_identity,
                                            &attribute_stale),
            -NRQ_PLATFORM_ERR_STALE);
  ASSERT_EQ(attribute_stale, static_cast<void*>(nullptr));
  ASSERT_TRUE(SetFileAttributesW(path.wstring().c_str(),
                                 FILE_ATTRIBUTE_NORMAL) != 0);

  {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << "replaced-with-longer-payload";
  }
  void* stale = nullptr;
  ASSERT_EQ(nrq_platform_file_open_verified(path_utf8.c_str(), &identity,
                                            &stale),
            -NRQ_PLATFORM_ERR_STALE);
  ASSERT_EQ(stale, static_cast<void*>(nullptr));
  NrqPlatformFileIdentity changed{};
  ASSERT_EQ(nrq_platform_file_identity_path(path_utf8.c_str(), &changed),
            int32_t{0});
  ASSERT_EQ(changed.file_index, identity.file_index);
  ASSERT_TRUE(changed.size != identity.size);

  // Creating over an existing file fails without truncating it.
  void* existing = nullptr;
  ASSERT_EQ(nrq_platform_file_open_secure(
                path_utf8.c_str(),
                NRQ_PLATFORM_OPEN_REJECT_REPARSE |
                    NRQ_PLATFORM_OPEN_REQUIRE_REGULAR |
                    NRQ_PLATFORM_OPEN_CREATE_NEW | NRQ_PLATFORM_OPEN_WRITE,
                &existing, nullptr),
            -NRQ_PLATFORM_ERR_DENIED);
  ASSERT_EQ(existing, static_cast<void*>(nullptr));
  ASSERT_TRUE(read_text(path) == "replaced-with-longer-payload");

  // Opening a directory through the regular-file path is denied.
  void* directory = nullptr;
  ASSERT_EQ(nrq_platform_file_open_secure(
                dir.string().c_str(), NRQ_PLATFORM_OPEN_REQUIRE_REGULAR,
                &directory, nullptr),
            -NRQ_PLATFORM_ERR_DENIED);

  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
#endif
}

TEST(PlatformSecurityTest, SecureFileCreateNewWriteAndTraversalRejection) {
#if defined(_WIN32)
  const auto dir = unique_ps_dir("create");
  const auto path = dir / "new.txt";
  void* file = nullptr;
  NrqPlatformFileIdentity identity{};
  ASSERT_EQ(nrq_platform_file_open_secure(
                path.string().c_str(),
                NRQ_PLATFORM_OPEN_REJECT_REPARSE |
                    NRQ_PLATFORM_OPEN_CREATE_NEW | NRQ_PLATFORM_OPEN_WRITE,
                &file, &identity),
            int32_t{0});
  ASSERT_NE(file, nullptr);
  const char* payload = "written-data";
  ASSERT_EQ(nrq_platform_file_write(file, payload, 12), int32_t{0});
  ASSERT_EQ(nrq_platform_file_write(file, nullptr, 0), int32_t{0});
  ASSERT_EQ(nrq_platform_file_write(file, nullptr, 1),
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_file_free(file), int32_t{0});
  ASSERT_TRUE(read_text(path) == "written-data");

  // Path validation rejects traversal and device syntax.
  const std::string traversal = dir.string() + "\\..\\escape.txt";
  ASSERT_EQ(nrq_platform_path_validate(traversal.c_str(), 0),
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_path_validate("\\\\.\\pipe\\nope", 0),
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_path_validate("\\\\?\\GLOBALROOT\\Device\\nope", 0),
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_path_validate("\\\\?\\pipe\\nope", 0),
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_path_validate("\\\\?\\UNC\\server\\share\\nope", 0),
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_path_validate("\\\\?\\C:\\temp\\nope", 0),
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_path_validate("", 0), -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_path_validate(path.string().c_str(), 0), int32_t{0});
  ASSERT_EQ(nrq_platform_path_validate(path.string().c_str(), 1u << 20),
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_file_open_secure(
                traversal.c_str(), NRQ_PLATFORM_OPEN_REJECT_REPARSE, &file,
                nullptr),
            -NRQ_PLATFORM_ERR_INVALID);

  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
#endif
}

TEST(PlatformSecurityTest, ReparsePointRejectedForPathsAndOpen) {
#if defined(_WIN32)
  const auto target = unique_ps_dir("reparse_target");
  const auto base = unique_ps_dir("reparse_base");
  const auto target_file = target / "inside.txt";
  {
    std::ofstream out(target_file, std::ios::binary);
    out << "target-data";
  }
  const auto link = base / "linkdir";
  const std::string command = "cmd /d /s /c \"mklink /J \"" + link.string() +
                              "\" \"" + target.string() + "\" >nul 2>&1\"";
  const int rc = std::system(command.c_str());
  if (rc == 0) {
    const std::string linked_file = (link / "inside.txt").string();
    ASSERT_EQ(nrq_platform_path_validate(
                  linked_file.c_str(), NRQ_PLATFORM_OPEN_REJECT_REPARSE),
              -NRQ_PLATFORM_ERR_REPARSE);
    void* file = nullptr;
    ASSERT_EQ(nrq_platform_file_open_secure(
                  linked_file.c_str(), NRQ_PLATFORM_OPEN_REJECT_REPARSE,
                  &file, nullptr),
              -NRQ_PLATFORM_ERR_REPARSE);
    ASSERT_EQ(file, static_cast<void*>(nullptr));
    NrqPlatformFileIdentity identity{};
    ASSERT_EQ(nrq_platform_file_identity_path(linked_file.c_str(), &identity),
              -NRQ_PLATFORM_ERR_REPARSE);
    std::error_code ec;
    std::filesystem::remove(link, ec);
  }
  std::error_code ec;
  std::filesystem::remove_all(base, ec);
  std::filesystem::remove_all(target, ec);
#endif
}

TEST(PlatformSecurityTest, SecureTempFileDeletesOnLastHandleClose) {
#if defined(_WIN32)
  const auto dir = unique_ps_dir("temp");
  void* file = nullptr;
  char path[1024] = {};
  ASSERT_EQ(nrq_platform_temp_file_create(
                dir.string().c_str(),
                NRQ_PLATFORM_OPEN_REJECT_REPARSE |
                    NRQ_PLATFORM_OPEN_REQUIRE_REGULAR,
                &file, path, sizeof(path)),
            int32_t{0});
  ASSERT_NE(file, nullptr);
  const std::filesystem::path temp_path(path);
  ASSERT_TRUE(temp_path.parent_path() == dir);
  ASSERT_TRUE(temp_path.filename().string().rfind("nrq-", 0) == 0u);

  const char* data = "temporary-payload";
  ASSERT_EQ(nrq_platform_file_write(file, data, 17), int32_t{0});
  NrqPlatformFileIdentity identity{};
  ASSERT_EQ(nrq_platform_file_identity(file, &identity), int32_t{0});
  ASSERT_EQ(identity.size, uint64_t{17});

  void* duplicate = nullptr;
  ASSERT_EQ(nrq_platform_file_duplicate(file, 0, &duplicate), int32_t{0});
  ASSERT_NE(duplicate, nullptr);
  ASSERT_EQ(nrq_platform_file_free(file), int32_t{0});
  // The duplicate still owns the temporary file; the pending delete prevents
  // reopening the path by name while a handle remains open.
  const std::wstring temp_wide = temp_path.wstring();
  HANDLE reopened = CreateFileW(temp_wide.c_str(), GENERIC_READ,
                                FILE_SHARE_READ | FILE_SHARE_WRITE |
                                    FILE_SHARE_DELETE,
                                nullptr, OPEN_EXISTING, 0, nullptr);
  ASSERT_TRUE(reopened == INVALID_HANDLE_VALUE);
  if (reopened != INVALID_HANDLE_VALUE) CloseHandle(reopened);
  ASSERT_EQ(nrq_platform_file_free(duplicate), int32_t{0});
  std::error_code exists_ec;
  ASSERT_TRUE(!std::filesystem::exists(temp_path, exists_ec));

  // Caller must provide room for the returned path.
  void* small_file = nullptr;
  char tiny[4] = {};
  ASSERT_EQ(nrq_platform_temp_file_create(
                dir.string().c_str(), NRQ_PLATFORM_OPEN_TEMP, &small_file,
                tiny, sizeof(tiny)),
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(small_file, static_cast<void*>(nullptr));
  ASSERT_EQ(nrq_platform_temp_file_create(
                dir.string().c_str(), NRQ_PLATFORM_OPEN_WRITE, &small_file,
                tiny, sizeof(tiny)),
            -NRQ_PLATFORM_ERR_INVALID);
  // Missing directory fails closed.
  const auto missing = dir / "missing-dir";
  char out_path[1024] = {};
  ASSERT_EQ(nrq_platform_temp_file_create(
                missing.string().c_str(), NRQ_PLATFORM_OPEN_TEMP, &small_file,
                out_path, sizeof(out_path)),
            -NRQ_PLATFORM_ERR_DENIED);

  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
#endif
}

TEST(PlatformSecurityTest, EmitsPlatformAuditEventsWithoutSensitiveValues) {
#if defined(_WIN32)
  PlatformAuditSink sink("events");
  ASSERT_EQ(sink.configure(), NRQ_AUDIT_OK);

  NrqPlatformIdentity self{};
  ASSERT_EQ(nrq_platform_identity_self(&self), int32_t{0});
  void* token = nullptr;
  ASSERT_EQ(nrq_platform_token_current(&token), int32_t{0});
  ASSERT_EQ(nrq_platform_token_free(token), int32_t{0});

  const auto dir = unique_ps_dir("audit_files");
  const auto path = dir / "audit.txt";
  {
    std::ofstream out(path, std::ios::binary);
    out << "audit-file";
  }
  void* file = nullptr;
  NrqPlatformFileIdentity identity{};
  ASSERT_EQ(nrq_platform_file_open_secure(
                path.string().c_str(),
                NRQ_PLATFORM_OPEN_REJECT_REPARSE |
                    NRQ_PLATFORM_OPEN_REQUIRE_REGULAR,
                &file, &identity),
            int32_t{0});
  ASSERT_EQ(nrq_platform_file_free(file), int32_t{0});

  const char* marker = "AUDIT_SECRET_ENV_VALUE_7721";
  ASSERT_EQ(nrq_env_set("NRQ_AUDIT_PASSWORD", marker), int32_t{0});
  void* policy = nullptr;
  ASSERT_EQ(nrq_platform_policy_create(&policy), int32_t{0});
  ASSERT_EQ(nrq_platform_policy_set_feature(
                policy, NRQ_PLATFORM_FEATURE_STRIP_SENSITIVE_ENV, 1),
            int32_t{0});
  void* command = make_shell_command("exit 0");
  set_captured_stdio(command);
  ASSERT_EQ(nrq_process_command_set_env(command, "NRQ_AUDIT_TOKEN", marker),
            int32_t{0});
  void* process = nullptr;
  ASSERT_EQ(nrq_platform_process_spawn(command, policy, &process), int32_t{0});
  ASSERT_NE(process, nullptr);
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  nrq_process_free(process);
  nrq_process_command_free(command);
  nrq_platform_policy_free(policy);
  ASSERT_EQ(nrq_env_remove("NRQ_AUDIT_PASSWORD"), int32_t{0});

  const std::string log = sink.read_log();
  ASSERT_TRUE(log.find("runtime.platform_identity_verified") !=
              std::string::npos);
  ASSERT_TRUE(log.find("runtime.platform_token_created") !=
              std::string::npos);
  ASSERT_TRUE(log.find("runtime.platform_file_opened") != std::string::npos);
  ASSERT_TRUE(log.find("runtime.platform_process_launch") !=
              std::string::npos);
  ASSERT_TRUE(log.find("runtime.platform_environment_filtered") !=
              std::string::npos);
  ASSERT_TRUE(log.find("runtime.platform_environment_denied") !=
              std::string::npos);
  ASSERT_TRUE(log.find("\"operation\":\"process.secure\"") !=
              std::string::npos);
  ASSERT_TRUE(log.find(marker) == std::string::npos);
  // Cleanup and corruption names remain catalog-only reservations.
  ASSERT_TRUE(log.find("runtime.platform_cleanup") == std::string::npos);
  ASSERT_TRUE(log.find("runtime.platform_corruption_detected") ==
              std::string::npos);
  NrqAuditVerification verification{};
  ASSERT_EQ(nrq_audit_verify(&verification), NRQ_AUDIT_OK);

  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
#endif
}

TEST(PlatformSecurityTest, ConcurrentFileOperationsCloseAndFreeStaySerialized) {
#if defined(_WIN32)
  const auto dir = unique_ps_dir("file_race");
  const auto path = dir / "payload.bin";
  {
    std::ofstream out(path, std::ios::binary);
    const std::string chunk(4096, 'x');
    for (int i = 0; i < 64; ++i) out.write(chunk.data(), chunk.size());
  }
  const std::string path_utf8 = path.string();

  for (int round = 0; round < 200; ++round) {
    void* file = nullptr;
    NrqPlatformFileIdentity identity{};
    identity.struct_size = sizeof(identity);
    ASSERT_EQ(nrq_platform_file_open_secure(
                  path_utf8.c_str(),
                  NRQ_PLATFORM_OPEN_REJECT_REPARSE |
                      NRQ_PLATFORM_OPEN_REQUIRE_REGULAR,
                  &file, &identity),
              int32_t{0});
    ASSERT_NE(file, nullptr);
    std::atomic<bool> stop{false};
    std::atomic<int> bad{0};
    std::thread reader([&]() {
      char buffer[8192];
      while (!stop.load(std::memory_order_relaxed)) {
        int64_t got = 0;
        const int32_t rc =
            nrq_platform_file_read(file, buffer, sizeof(buffer), &got);
        if (rc != 0 && rc != -NRQ_PLATFORM_ERR_STALE &&
            rc != -NRQ_PLATFORM_ERR_STATE) {
          bad.fetch_add(1);
        }
        NrqPlatformFileIdentity id{};
        id.struct_size = sizeof(id);
        const int32_t irc = nrq_platform_file_identity(file, &id);
        if (irc != 0 && irc != -NRQ_PLATFORM_ERR_STALE &&
            irc != -NRQ_PLATFORM_ERR_STATE) {
          bad.fetch_add(1);
        }
      }
    });
    void* duplicate = nullptr;
    const int32_t dup_rc = nrq_platform_file_duplicate(file, 0, &duplicate);
    int32_t dup_free_rc = 0;
    if (dup_rc == 0) dup_free_rc = nrq_platform_file_free(duplicate);
    const int32_t close_rc = nrq_platform_file_close(file);
    const int32_t free_rc = nrq_platform_file_free(file);
    stop.store(true, std::memory_order_relaxed);
    reader.join();
    ASSERT_TRUE(dup_rc == 0 || dup_rc == -NRQ_PLATFORM_ERR_STALE ||
                dup_rc == -NRQ_PLATFORM_ERR_DENIED);
    ASSERT_EQ(dup_free_rc, int32_t{0});
    ASSERT_EQ(close_rc, int32_t{0});
    ASSERT_EQ(free_rc, int32_t{0});
    ASSERT_EQ(bad.load(), 0);
  }
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
#endif
}

TEST(PlatformSecurityTest, S13PolicyTokenAndPathInputValidationMatrix) {
#if defined(_WIN32)
  ASSERT_EQ(nrq_platform_policy_create(nullptr), -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_policy_validate(nullptr), -NRQ_PLATFORM_ERR_INVALID);
  void* policy = nullptr;
  ASSERT_EQ(nrq_platform_policy_create(&policy), int32_t{0});
  ASSERT_NE(policy, nullptr);
  ASSERT_EQ(nrq_platform_policy_validate(policy), int32_t{0});
  ASSERT_EQ(nrq_platform_policy_set_feature(policy, 0, 1),
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_policy_set_feature(policy, 3, 1),
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_policy_require_feature(policy, 0, 1),
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_policy_require_feature(policy, 3, 1),
            -NRQ_PLATFORM_ERR_INVALID);
  uint32_t requested = 0, effective = 0, required = 0;
  ASSERT_EQ(nrq_platform_policy_effective(policy, &requested, &effective,
                                         &required),
            int32_t{0});
  ASSERT_EQ(requested, uint32_t{0});
  ASSERT_EQ(nrq_platform_policy_effective(nullptr, &requested, &effective,
                                         &required),
            -NRQ_PLATFORM_ERR_INVALID);
  uint32_t unavailable = 0;
  ASSERT_EQ(nrq_platform_policy_unavailable(policy, nullptr),
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_policy_unavailable(policy, &unavailable), int32_t{0});
  ASSERT_EQ(unavailable, uint32_t{0});
  ASSERT_EQ(nrq_platform_policy_free(policy), int32_t{0});

  uint32_t flags = 0, integrity = 0, privileges = 0, groups = 0;
  ASSERT_EQ(nrq_platform_token_query(nullptr, &flags, &integrity, &privileges,
                                     &groups),
            -NRQ_PLATFORM_ERR_DENIED);
  void* restricted = nullptr;
  ASSERT_EQ(nrq_platform_token_restrict(nullptr,
                                        NRQ_PLATFORM_FEATURE_RESTRICTED_TOKEN,
                                        &restricted),
            -NRQ_PLATFORM_ERR_DENIED);
  ASSERT_TRUE(restricted == nullptr);
  ASSERT_EQ(nrq_platform_token_free(nullptr), int32_t{0});
  void* duplicate = nullptr;
  ASSERT_EQ(nrq_platform_token_duplicate(nullptr, 0, &duplicate),
            -NRQ_PLATFORM_ERR_DENIED);
  ASSERT_TRUE(duplicate == nullptr);

  const auto dir = unique_ps_dir("s13_paths");
  const std::string valid = (dir / "valid.txt").string();
  ASSERT_EQ(nrq_platform_path_validate(valid.c_str(), 0), int32_t{0});
  const std::string traversal = dir.string() + "\\..\\s13-escape.txt";
  ASSERT_EQ(nrq_platform_path_validate(traversal.c_str(), 0),
            -NRQ_PLATFORM_ERR_INVALID);
  const std::string device = "\\\\.\\PhysicalDrive0";
  ASSERT_EQ(nrq_platform_path_validate(device.c_str(), 0),
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(nrq_platform_path_validate(valid.c_str(), 0xffffffffu),
            -NRQ_PLATFORM_ERR_INVALID);
  void* file = nullptr;
  ASSERT_EQ(nrq_platform_file_open_secure(
                device.c_str(), NRQ_PLATFORM_OPEN_REJECT_REPARSE, &file,
                nullptr),
            -NRQ_PLATFORM_ERR_INVALID);
  ASSERT_EQ(file, static_cast<void*>(nullptr));
  const std::string missing_parent =
      (dir / "missing_dir" / "file.txt").string();
  ASSERT_EQ(nrq_platform_file_open_secure(
                missing_parent.c_str(),
                NRQ_PLATFORM_OPEN_REJECT_REPARSE |
                    NRQ_PLATFORM_OPEN_CREATE_NEW | NRQ_PLATFORM_OPEN_WRITE,
                &file, nullptr),
            -NRQ_PLATFORM_ERR_DENIED);
  ASSERT_EQ(file, static_cast<void*>(nullptr));
  void* temp_file = nullptr;
  ASSERT_EQ(nrq_platform_temp_file_create(
                dir.string().c_str(), NRQ_PLATFORM_OPEN_TEMP, &temp_file,
                nullptr, 0),
            int32_t{0});
  ASSERT_NE(temp_file, nullptr);
  ASSERT_EQ(nrq_platform_file_free(temp_file), int32_t{0});
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
#endif
}

TEST(PlatformSecurityTest, RequiredAuditFailureBlocksTokenAndSpawn) {
#if defined(_WIN32)
  PlatformAuditSink sink("required");
  ASSERT_EQ(sink.configure(1), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);

  void* token = reinterpret_cast<void*>(0x1);
  ASSERT_EQ(nrq_platform_token_current(&token), -NRQ_PLATFORM_ERR_AUDIT);
  ASSERT_EQ(token, static_cast<void*>(nullptr));

  void* policy = nullptr;
  ASSERT_EQ(nrq_platform_policy_create(&policy), int32_t{0});
  void* command = make_shell_command("exit 0");
  set_captured_stdio(command);
  void* process = reinterpret_cast<void*>(0x1);
  ASSERT_EQ(nrq_platform_process_spawn(command, policy, &process),
            -NRQ_PLATFORM_ERR_AUDIT);
  ASSERT_EQ(process, static_cast<void*>(nullptr));
  nrq_process_command_free(command);
  nrq_platform_policy_free(policy);

  // Restore the default so later tests do not inherit required mode.
  ASSERT_EQ(sink.configure(0), NRQ_AUDIT_OK);
#endif
}
