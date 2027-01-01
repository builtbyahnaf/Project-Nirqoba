// Component-to-audit integration tests (S5): S3 secure memory, S4 crypto key
// lifecycle/verification failures and NVE rejection evidence. Auditing records
// evidence only and must never leak secret material or change component results.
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

#include "nirqoba/runtime/allocator.h"
#include "nirqoba/runtime/audit.h"
#include "nirqoba/runtime/crypto.h"
#include "nirqoba/runtime/env.h"
#include "nirqoba/runtime/isolation.h"
#include "nirqoba/runtime/nve.h"
#include "nirqoba/runtime/process.h"
#include "nirqoba/runtime/resilience.h"
#include "nirqoba/runtime/scheduler.h"

namespace {

std::atomic<int> g_component_audit_counter{0};

std::string unique_component_dir(const char* tag) {
  const std::string name =
      std::string("nrq_audit_component_") + tag + "_" +
      std::to_string(g_component_audit_counter.fetch_add(1)) + "_" +
      std::to_string(std::rand());
  std::filesystem::path dir =
      std::filesystem::temp_directory_path() / name;
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  std::filesystem::create_directories(dir, ec);
  return dir.string();
}

std::vector<uint8_t> component_key_bytes(uint8_t seed) {
  std::vector<uint8_t> key(32);
  for (std::size_t i = 0; i < key.size(); ++i) {
    key[i] = static_cast<uint8_t>((seed + i * 19) & 0xff);
  }
  return key;
}

std::string read_component_text(const std::string& path) {
  std::ifstream input(path, std::ios::binary);
  std::ostringstream contents;
  contents << input.rdbuf();
  return contents.str();
}

class ComponentAuditSink {
 public:
  explicit ComponentAuditSink(const char* tag)
      : dir_(unique_component_dir(tag)),
        log_((std::filesystem::path(dir_) / "audit.log").string()),
        anchor_((std::filesystem::path(dir_) / "anchor.json").string()) {}
  ~ComponentAuditSink() {
    nrq_audit_shutdown();
    nrq_audit_forget_keys();
    std::error_code ec;
    std::filesystem::remove_all(dir_, ec);
  }
  int32_t configure(int32_t required = 0) {
    const auto record_key = component_key_bytes(1);
    const auto anchor_key = component_key_bytes(101);
    return nrq_audit_configure(
        log_.c_str(), record_key.data(), record_key.size(), anchor_key.data(),
        anchor_key.size(), anchor_.c_str(), 0, 0, NRQ_AUDIT_SYNC_DURABLE,
        required);
  }
  std::string read_log() const { return read_component_text(log_); }
  std::string read_anchor() const { return read_component_text(anchor_); }

 private:
  std::string dir_;
  std::string log_;
  std::string anchor_;
};

}  // namespace



TEST(AuditComponentsTest, IsolationFailsClosedWhenRequiredAuditDeliveryFails) {
#if defined(_WIN32)
  ComponentAuditSink sink("isolation_required");
  ASSERT_EQ(sink.configure(1), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);

  void* policy = nullptr;
  ASSERT_EQ(nrq_isolation_policy_create(&policy), int32_t{0});
  void* command = nullptr;
  ASSERT_EQ(nrq_process_command_create("cmd.exe", &command), int32_t{0});
  ASSERT_EQ(nrq_process_command_add_arg(command, "/d"), int32_t{0});
  ASSERT_EQ(nrq_process_command_add_arg(command, "/c"), int32_t{0});
  ASSERT_EQ(nrq_process_command_add_arg(command, "exit 0"), int32_t{0});
  ASSERT_EQ(nrq_process_command_set_stdio(command, 1, 1), int32_t{0});
  void* process = nullptr;
  ASSERT_EQ(nrq_process_spawn_isolated(command, policy, &process),
            -NRQ_ISO_ERR_AUDIT);
  ASSERT_EQ(process, static_cast<void*>(nullptr));
  nrq_process_command_free(command);
  nrq_isolation_policy_free(policy);

  // Reset global required mode so later tests start from the default.
  ASSERT_EQ(sink.configure(0), NRQ_AUDIT_OK);
#endif
}




TEST(AuditComponentsTest, OrdinarySpawnDoesNotEmitIsolationEvents) {
#if defined(_WIN32)
  ComponentAuditSink sink("ordinary_no_isolation");
  ASSERT_EQ(sink.configure(), NRQ_AUDIT_OK);
  void* command = nullptr;
  ASSERT_EQ(nrq_process_command_create("cmd.exe", &command), int32_t{0});
  ASSERT_EQ(nrq_process_command_add_arg(command, "/d"), int32_t{0});
  ASSERT_EQ(nrq_process_command_add_arg(command, "/c"), int32_t{0});
  ASSERT_EQ(nrq_process_command_add_arg(command, "exit 0"), int32_t{0});
  ASSERT_EQ(nrq_process_command_set_stdio(command, 1, 1), int32_t{0});
  ASSERT_EQ(nrq_process_command_set_stdio(command, 2, 1), int32_t{0});
  void* process = nullptr;
  ASSERT_EQ(nrq_process_spawn(command, &process), int32_t{0});
  ASSERT_NE(process, nullptr);
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  nrq_process_free(process);
  nrq_process_command_free(command);

  const std::string log = sink.read_log();
  ASSERT_TRUE(log.find("runtime.isolation_") == std::string::npos);
#endif
}

TEST(AuditComponentsTest, IsolationLaunchFailureEmitsLaunchFailedEvent) {
#if defined(_WIN32)
  ComponentAuditSink sink("isolation_launch_failed");
  ASSERT_EQ(sink.configure(), NRQ_AUDIT_OK);
  const std::string missing =
      unique_component_dir("missing") + "\\does_not_exist.exe";
  void* policy = nullptr;
  ASSERT_EQ(nrq_isolation_policy_create(&policy), int32_t{0});
  void* command = nullptr;
  ASSERT_EQ(nrq_process_command_create(missing.c_str(), &command),
            int32_t{0});
  ASSERT_EQ(nrq_process_command_set_stdio(command, 1, 1), int32_t{0});
  void* process = reinterpret_cast<void*>(1);
  const int32_t status =
      nrq_process_spawn_isolated(command, policy, &process);
  ASSERT_TRUE(status > int32_t{0});
  ASSERT_EQ(process, static_cast<void*>(nullptr));
  nrq_process_command_free(command);
  nrq_isolation_policy_free(policy);

  const std::string log = sink.read_log();
  ASSERT_TRUE(log.find("runtime.isolation_launch_failed") !=
              std::string::npos);
#endif
}

TEST(AuditComponentsTest, IsolationLimitTerminationEmitsLimitAndCleanupEvents) {
#if defined(_WIN32)
  ComponentAuditSink sink("isolation_limit");
  ASSERT_EQ(sink.configure(), NRQ_AUDIT_OK);
  void* policy = nullptr;
  ASSERT_EQ(nrq_isolation_policy_create(&policy), int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_set_limits(policy, 150, 0, 0, 2, 4096),
            int32_t{0});
  void* command = nullptr;
  ASSERT_EQ(nrq_process_command_create("cmd.exe", &command), int32_t{0});
  ASSERT_EQ(nrq_process_command_add_arg(command, "/d"), int32_t{0});
  ASSERT_EQ(nrq_process_command_add_arg(command, "/c"), int32_t{0});
  ASSERT_EQ(nrq_process_command_add_arg(
                command, "for /L %i in (1,0,2) do @rem"),
            int32_t{0});
  ASSERT_EQ(nrq_process_command_set_stdio(command, 1, 1), int32_t{0});
  ASSERT_EQ(nrq_process_command_set_stdio(command, 2, 1), int32_t{0});
  void* process = nullptr;
  ASSERT_EQ(nrq_process_spawn_isolated(command, policy, &process),
            int32_t{0});
  ASSERT_NE(process, nullptr);
  nrq_process_command_free(command);

  int32_t timed_out = 1;
  const auto start = std::chrono::steady_clock::now();
  while (std::chrono::steady_clock::now() - start <
         std::chrono::seconds(5)) {
    ASSERT_EQ(nrq_process_wait_timeout(process, 25, &timed_out),
              int32_t{0});
    if (timed_out == 0) break;
  }
  ASSERT_EQ(timed_out, int32_t{0});
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  nrq_process_free(process);
  nrq_isolation_policy_free(policy);

  const std::string log = sink.read_log();
  ASSERT_TRUE(log.find("runtime.isolation_launch") != std::string::npos);
  ASSERT_TRUE(log.find("runtime.isolation_limit_exceeded") !=
              std::string::npos);
  ASSERT_TRUE(log.find("wall_timeout") != std::string::npos);
  ASSERT_TRUE(log.find("runtime.isolation_cleanup") != std::string::npos);
#endif
}

TEST(AuditComponentsTest, RuntimeIsolationEventsAvoidEnvironmentValues) {
#if defined(_WIN32)
  ComponentAuditSink sink("isolation");
  ASSERT_EQ(sink.configure(), NRQ_AUDIT_OK);
  const char* marker = "ISOLATION_ENV_SECRET_MARKER_9182";
  ASSERT_EQ(nrq_env_set("NRQ_ISO_AUDIT_SECRET", marker), int32_t{0});

  void* policy = nullptr;
  ASSERT_EQ(nrq_isolation_policy_create(&policy), int32_t{0});
  ASSERT_EQ(nrq_isolation_policy_set_network(policy, NRQ_ISO_NETWORK_DENY),
            int32_t{0});
  void* command = nullptr;
  ASSERT_EQ(nrq_process_command_create("cmd.exe", &command), int32_t{0});
  void* process = nullptr;
  ASSERT_EQ(nrq_process_spawn_isolated(command, policy, &process),
            -NRQ_ISO_ERR_UNSUPPORTED);
  ASSERT_EQ(process, static_cast<void*>(nullptr));
  nrq_process_command_free(command);
  ASSERT_EQ(nrq_isolation_policy_set_network(policy, NRQ_ISO_NETWORK_ALLOW),
            int32_t{0});

  command = nullptr;
  ASSERT_EQ(nrq_process_command_create("cmd.exe", &command), int32_t{0});
  ASSERT_EQ(nrq_process_command_add_arg(command, "/d"), int32_t{0});
  ASSERT_EQ(nrq_process_command_add_arg(command, "/c"), int32_t{0});
  ASSERT_EQ(nrq_process_command_add_arg(command, "exit 0"), int32_t{0});
  ASSERT_EQ(nrq_process_command_set_stdio(command, 1, 1), int32_t{0});
  ASSERT_EQ(nrq_process_command_set_stdio(command, 2, 1), int32_t{0});
  ASSERT_EQ(nrq_process_spawn_isolated(command, policy, &process), int32_t{0});
  ASSERT_NE(process, nullptr);
  ASSERT_EQ(nrq_process_wait(process), int32_t{0});
  nrq_process_free(process);
  nrq_process_command_free(command);
  nrq_isolation_policy_free(policy);
  ASSERT_EQ(nrq_env_remove("NRQ_ISO_AUDIT_SECRET"), int32_t{0});

  const std::string log = sink.read_log();
  ASSERT_TRUE(log.find("runtime.isolation_policy_denied") !=
              std::string::npos);
  ASSERT_TRUE(log.find("runtime.isolation_launch") != std::string::npos);
  ASSERT_TRUE(log.find("runtime.isolation_cleanup") != std::string::npos);
  ASSERT_TRUE(log.find("\"operation\":\"process.isolated\"") !=
              std::string::npos);
  ASSERT_TRUE(log.find("\"component\":\"runtime\"") != std::string::npos);
  ASSERT_TRUE(log.find(marker) == std::string::npos);
#endif
}

TEST(AuditComponentsTest, SecretLifecycleEventsAvoidSecretContents) {
  ComponentAuditSink sink("secret");
  ASSERT_EQ(sink.configure(), NRQ_AUDIT_OK);

  auto* secret =
      static_cast<unsigned char*>(nrq_memory_secure_allocate(24, 16));
  ASSERT_TRUE(secret != nullptr);
  const std::string marker = "TOP_SECRET_MEMORY_VALUE";
  ASSERT_TRUE(marker.size() <= 24);
  std::memset(secret, 0, 24);
  std::memcpy(secret, marker.data(), marker.size());
  auto* copy = static_cast<unsigned char*>(
      nrq_memory_secure_duplicate(secret, 16, 16));
  ASSERT_TRUE(copy != nullptr);
  nrq_memory_secure_zero(secret, 24);
  nrq_memory_secure_release(copy);
  nrq_memory_secure_release(secret);

  const std::string log = sink.read_log();
  ASSERT_TRUE(log.find("secret.secure_allocate") != std::string::npos);
  ASSERT_TRUE(log.find("secret.secure_duplicate") != std::string::npos);
  ASSERT_TRUE(log.find("secret.secure_zero") != std::string::npos);
  ASSERT_TRUE(log.find("secret.secure_release") != std::string::npos);
  ASSERT_TRUE(log.find("\"component\":\"secret\"") != std::string::npos);
  ASSERT_TRUE(log.find("\"category\":\"secret\"") != std::string::npos);
  ASSERT_TRUE(log.find(marker) == std::string::npos);
  ASSERT_TRUE(log.find("secret.secure_zero\",\"outcome\":\"success\","
                       "\"reason\":\"cleared\"") != std::string::npos);
  NrqAuditVerification verification{};
  ASSERT_EQ(nrq_audit_verify(&verification), NRQ_AUDIT_OK);
  ASSERT_EQ(verification.status, NRQ_AUDIT_OK);
}

TEST(AuditComponentsTest, CryptoLifecycleAndFailuresAvoidKeyMaterial) {
  ComponentAuditSink sink("crypto");
  ASSERT_EQ(sink.configure(), NRQ_AUDIT_OK);

  const std::string marker = "DO_NOT_LEAK_KEY_MATERIAL_1234567";
  ASSERT_EQ(marker.size(), std::size_t{32});
  const auto* marker_bytes =
      reinterpret_cast<const uint8_t*>(marker.data());
  void* non_exportable = nullptr;
  ASSERT_EQ(nrq_crypto_key_import(NRQ_CRYPTO_KEY_AES256_GCM,
                                  NRQ_CRYPTO_KEY_FLAG_NONE, -1, marker_bytes,
                                  32, &non_exportable),
            int32_t{NRQ_CRYPTO_OK});
  uint8_t exported[32] = {};
  size_t exported_len = 0;
  ASSERT_EQ(nrq_crypto_key_export(non_exportable, exported, sizeof(exported),
                                  &exported_len),
            int32_t{NRQ_CRYPTO_ERR_NOT_EXPORTABLE});
  ASSERT_EQ(exported_len, size_t{0});
  void* rotated = nullptr;
  ASSERT_EQ(nrq_crypto_key_rotate(non_exportable,
                                  NRQ_CRYPTO_KEY_FLAG_EXPORTABLE, -1, &rotated),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_TRUE(rotated != nullptr);
  ASSERT_EQ(nrq_crypto_key_revoke(rotated), int32_t{NRQ_CRYPTO_OK});

  const uint8_t nonce[12] = {};
  const uint8_t plain[4] = {1, 2, 3, 4};
  uint8_t cipher[4] = {};
  uint8_t tag[16] = {};
  ASSERT_EQ(nrq_crypto_key_aead_seal(rotated, nonce, nullptr, 0, plain,
                                     sizeof(plain), cipher, sizeof(cipher),
                                     tag),
            int32_t{NRQ_CRYPTO_ERR_KEY_REVOKED});
  void* fresh = nullptr;
  ASSERT_EQ(nrq_crypto_key_generate(NRQ_CRYPTO_KEY_AES256_GCM,
                                    NRQ_CRYPTO_KEY_FLAG_NONE, -1, &fresh),
            int32_t{NRQ_CRYPTO_OK});
  ASSERT_TRUE(fresh != nullptr);
  ASSERT_EQ(nrq_crypto_key_aead_seal(fresh, nonce, nullptr, 0, plain,
                                     sizeof(plain), cipher, sizeof(cipher),
                                     tag),
            int32_t{NRQ_CRYPTO_OK});
  uint8_t opened[4] = {};
  size_t opened_len = 0;
  tag[0] ^= 0x80;
  ASSERT_EQ(nrq_crypto_key_aead_open(fresh, nonce, nullptr, 0, cipher,
                                     sizeof(cipher), tag, opened,
                                     sizeof(opened), &opened_len),
            int32_t{NRQ_CRYPTO_ERR_AUTH});
  ASSERT_EQ(nrq_crypto_key_destroy(fresh), int32_t{NRQ_CRYPTO_OK});
  ASSERT_EQ(nrq_crypto_key_destroy(non_exportable), int32_t{NRQ_CRYPTO_OK});

  const uint8_t message[] = {1, 2, 3};
  const uint8_t bad_signature[] = {4, 5, 6};
  ASSERT_EQ(nrq_crypto_verify_rsa_pss_sha256(
                reinterpret_cast<const uint8_t*>(marker_bytes), 32, message,
                sizeof(message), bad_signature, sizeof(bad_signature)),
            int32_t{NRQ_CRYPTO_ERR_INVALID});
  const char invalid_cert[] = "not-a-certificate";
  ASSERT_TRUE(nrq_crypto_verify_certificate(invalid_cert,
                                            sizeof(invalid_cert) - 1,
                                            invalid_cert,
                                            sizeof(invalid_cert) - 1,
                                            "example.com") !=
              NRQ_CRYPTO_OK);

  const std::string log = sink.read_log();
  ASSERT_TRUE(log.find("crypto.key_import") != std::string::npos);
  ASSERT_TRUE(log.find("crypto.key_export_denied") != std::string::npos);
  ASSERT_TRUE(log.find("crypto.key_rotate") != std::string::npos);
  ASSERT_TRUE(log.find("crypto.key_revoke") != std::string::npos);
  ASSERT_TRUE(log.find("crypto.key_generate") != std::string::npos);
  ASSERT_TRUE(log.find("crypto.aead_auth_failure") != std::string::npos);
  ASSERT_TRUE(log.find("crypto.key_destroy") != std::string::npos);
  ASSERT_TRUE(log.find("crypto.signature_verify_failure") !=
              std::string::npos);
  ASSERT_TRUE(log.find("crypto.certificate_verify_failure") !=
              std::string::npos);
  ASSERT_TRUE(log.find("\"component\":\"crypto\"") != std::string::npos);
  ASSERT_TRUE(log.find(marker) == std::string::npos);
  ASSERT_TRUE(log.find("444f5f4e4f54") == std::string::npos);
  NrqAuditVerification verification{};
  ASSERT_EQ(nrq_audit_verify(&verification), NRQ_AUDIT_OK);
  ASSERT_EQ(verification.status, NRQ_AUDIT_OK);
}

TEST(AuditComponentsTest, NveRejectGuardRecordsEvidenceAndPreservesResult) {
  ComponentAuditSink sink("nve");
  ASSERT_EQ(sink.configure(), NRQ_AUDIT_OK);

  ASSERT_EQ(nrq_nve_reject_guard(1), int32_t{1});
  const std::string before = sink.read_log();
  ASSERT_TRUE(before.find("runtime.nve_rejection") == std::string::npos);
  ASSERT_EQ(nrq_nve_reject_guard(0), int32_t{0});
  const std::string after = sink.read_log();
  ASSERT_TRUE(after.find("runtime.nve_rejection") != std::string::npos);
  ASSERT_TRUE(after.find("\"reason\":\"reject_guard\"") != std::string::npos);
  ASSERT_TRUE(after.find("\"operation\":\"nve.reject_guard\"") !=
              std::string::npos);
  ASSERT_TRUE(after.find("\"component\":\"runtime\"") != std::string::npos);
  ASSERT_EQ(after.compare(0, before.size(), before), 0);
  NrqAuditVerification verification{};
  ASSERT_EQ(nrq_audit_verify(&verification), NRQ_AUDIT_OK);
  ASSERT_EQ(verification.status, NRQ_AUDIT_OK);
}

TEST(AuditComponentsTest, ResilienceTaskLifecycleEmitsNarrowedDeadlineAndCancel) {
  ComponentAuditSink sink("resilience_task");
  ASSERT_EQ(sink.configure(), NRQ_AUDIT_OK);
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);
  void* task = nrq_task_pending();
  ASSERT_NE(task, nullptr);
  ASSERT_EQ(nrq_resilience_task_narrow_deadline_ms(task, 1000), int32_t{1});
  ASSERT_EQ(nrq_resilience_task_cancel(task, NRQ_CANCEL_REASON_EXPLICIT),
            int32_t{1});

  const std::string log = sink.read_log();
  ASSERT_TRUE(log.find("runtime.resilience_deadline_set") !=
              std::string::npos);
  ASSERT_TRUE(log.find("runtime.resilience_task_cancelled") !=
              std::string::npos);
  ASSERT_TRUE(log.find("\"operation\":\"task.deadline\"") !=
              std::string::npos);
  ASSERT_TRUE(log.find("\"reason\":\"deadline_narrowed\"") !=
              std::string::npos);
  ASSERT_TRUE(log.find("\"operation\":\"task.cancel\"") !=
              std::string::npos);
  ASSERT_TRUE(log.find("\"reason\":\"explicit\"") != std::string::npos);
  ASSERT_TRUE(log.find("\"component\":\"runtime\"") !=
              std::string::npos);
  ASSERT_TRUE(log.find("task-") == std::string::npos);
  NrqAuditVerification verification{};
  ASSERT_EQ(nrq_audit_verify(&verification), NRQ_AUDIT_OK);
  ASSERT_EQ(verification.status, NRQ_AUDIT_OK);

  nrq_task_resolve_cancelled(task);
  nrq_task_release(task);
  nrq_scheduler_shutdown();
}

TEST(AuditComponentsTest, ResilienceAdmissionEmitsStateAndRejectionEvents) {
  ComponentAuditSink sink("resilience_admission");
  ASSERT_EQ(sink.configure(), NRQ_AUDIT_OK);
  void* admission = nullptr;
  ASSERT_EQ(nrq_admission_create(1, 0, &admission), int32_t{0});
  ASSERT_EQ(nrq_admission_acquire(admission, 0, nullptr), int32_t{0});
  // A granted acquire is a normal path and must not emit audit evidence.
  ASSERT_TRUE(sink.read_log().find("runtime.resilience_") ==
              std::string::npos);
  ASSERT_EQ(nrq_admission_acquire(admission, 0, nullptr),
            -NRQ_RESILIENCE_ERR_EXHAUSTED);
  ASSERT_EQ(nrq_admission_set_state(admission,
                                   NRQ_RESILIENCE_ADMISSION_DEGRADED),
            int32_t{0});
  ASSERT_EQ(nrq_admission_acquire(admission, 0, nullptr),
            -NRQ_RESILIENCE_ERR_DEGRADED);
  ASSERT_EQ(nrq_admission_set_state(admission,
                                   NRQ_RESILIENCE_ADMISSION_RECOVERING),
            int32_t{0});
  ASSERT_EQ(nrq_admission_set_state(admission,
                                   NRQ_RESILIENCE_ADMISSION_NORMAL),
            int32_t{0});

  const std::string log = sink.read_log();
  ASSERT_TRUE(log.find("runtime.resilience_admission_rejected") !=
              std::string::npos);
  ASSERT_TRUE(log.find("runtime.resilience_degraded") !=
              std::string::npos);
  ASSERT_TRUE(log.find("runtime.resilience_recovering") !=
              std::string::npos);
  ASSERT_TRUE(log.find("runtime.resilience_recovered") !=
              std::string::npos);
  ASSERT_TRUE(log.find("\"reason\":\"exhausted\"") != std::string::npos);
  ASSERT_TRUE(log.find("\"reason\":\"degraded\"") != std::string::npos);
  ASSERT_TRUE(log.find("\"reason\":\"explicit_degradation\"") !=
              std::string::npos);
  ASSERT_TRUE(log.find("\"reason\":\"recovery_started\"") !=
              std::string::npos);
  ASSERT_TRUE(log.find("\"reason\":\"recovery_confirmed\"") !=
              std::string::npos);
  ASSERT_TRUE(log.find("\"operation\":\"admission.acquire\"") !=
              std::string::npos);
  ASSERT_TRUE(log.find("\"operation\":\"admission.state\"") !=
              std::string::npos);
  ASSERT_TRUE(log.find("\"component\":\"runtime\"") !=
              std::string::npos);
  ASSERT_TRUE(log.find("\"resource\":\"sha256:") != std::string::npos);
  NrqAuditVerification verification{};
  ASSERT_EQ(nrq_audit_verify(&verification), NRQ_AUDIT_OK);
  ASSERT_EQ(verification.status, NRQ_AUDIT_OK);

  ASSERT_EQ(nrq_admission_release(admission), int32_t{0});
  ASSERT_EQ(nrq_admission_destroy(admission), int32_t{0});
}

TEST(AuditComponentsTest, ResilienceQueueBackpressureEmitsRejectionWithoutItems) {
  ComponentAuditSink sink("resilience_queue");
  ASSERT_EQ(sink.configure(), NRQ_AUDIT_OK);
  void* queue = nullptr;
  ASSERT_EQ(nrq_resilience_queue_create(1, &queue), int32_t{0});
  constexpr uint64_t kOpaqueItem = 9007199254740993ull;
  ASSERT_EQ(nrq_resilience_queue_push(queue, kOpaqueItem, 0, nullptr),
            int32_t{0});
  ASSERT_TRUE(sink.read_log().find("runtime.resilience_") ==
              std::string::npos);
  ASSERT_EQ(nrq_resilience_queue_push(queue, 7, 25, nullptr),
            -NRQ_RESILIENCE_ERR_DEADLINE);

  const std::string log = sink.read_log();
  ASSERT_TRUE(log.find("runtime.resilience_queue_rejected") !=
              std::string::npos);
  ASSERT_TRUE(log.find("\"reason\":\"backpressure\"") !=
              std::string::npos);
  ASSERT_TRUE(log.find("\"operation\":\"queue.push\"") !=
              std::string::npos);
  ASSERT_TRUE(log.find("\"component\":\"runtime\"") !=
              std::string::npos);
  ASSERT_TRUE(log.find("\"resource\":\"sha256:") != std::string::npos);
  ASSERT_TRUE(log.find("9007199254740993") == std::string::npos);
  NrqAuditVerification verification{};
  ASSERT_EQ(nrq_audit_verify(&verification), NRQ_AUDIT_OK);
  ASSERT_EQ(verification.status, NRQ_AUDIT_OK);

  uint64_t item = 0;
  ASSERT_EQ(nrq_resilience_queue_pop(queue, &item, 0, nullptr), int32_t{0});
  ASSERT_EQ(item, kOpaqueItem);
  ASSERT_EQ(nrq_resilience_queue_destroy(queue), int32_t{0});
}
