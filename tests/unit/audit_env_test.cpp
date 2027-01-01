// S5 audit environment auto-configuration tests. Each scenario runs in a fresh
// child process because the runtime intentionally reads NIRQOBA_AUDIT_* once
// per process on first use.
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "nirqoba/runtime/audit.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace {

const char* kOldKeyHex =
    "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff";
const char* kNewKeyHex =
    "102132435465768798a9bacbdcedfe0f102132435465768798a9bacbdcedfe0f";
const char* kAnchorKeyHex =
    "ffeeddccbbaa99887766554433221100ffeeddccbbaa99887766554433221100";

#define REQUIRE(condition) \
  do {                     \
    if (!(condition)) return 2; \
  } while (0)

std::string read_text(const std::string& path) {
  std::ifstream input(path, std::ios::binary);
  std::ostringstream contents;
  contents << input.rdbuf();
  return contents.str();
}

int emit_application() {
  return nrq_audit_emit_application("app.auto", "info", "ok", "app.auto",
                                    "/secret/raw/path", "c1");
}

int scenario_configured() {
  REQUIRE(nrq_audit_available() == 1);
  REQUIRE(emit_application() == NRQ_AUDIT_OK);
  NrqAuditStatus status{};
  REQUIRE(nrq_audit_status(&status) == NRQ_AUDIT_OK);
  REQUIRE((status.flags & NRQ_AUDIT_STATUS_CONFIGURED) != 0);
  REQUIRE((status.flags & NRQ_AUDIT_STATUS_REQUIRED) != 0);
  REQUIRE((status.flags & NRQ_AUDIT_STATUS_ANCHORED) != 0);
  REQUIRE(status.records >= 1u);
  NrqAuditVerification verification{};
  REQUIRE(nrq_audit_verify(&verification) == NRQ_AUDIT_OK);
  REQUIRE(verification.status == NRQ_AUDIT_OK);
  REQUIRE((verification.flags & NRQ_AUDIT_VERIFY_ANCHORED) != 0);
  nrq_audit_shutdown();
  NrqAuditStatus after_shutdown{};
  REQUIRE(nrq_audit_status(&after_shutdown) == NRQ_AUDIT_OK);
  (void)after_shutdown;
  return 0;
}

int scenario_missing_key() {
  REQUIRE(emit_application() == NRQ_AUDIT_ERR_NOT_CONFIGURED);
  NrqAuditStatus status{};
  REQUIRE(nrq_audit_status(&status) == NRQ_AUDIT_OK);
  REQUIRE((status.flags & NRQ_AUDIT_STATUS_CONFIGURED) == 0);
  REQUIRE(status.last_error == NRQ_AUDIT_ERR_CONFIG);
  REQUIRE(status.dropped_optional >= 1u);
  return 0;
}

int scenario_required_missing_sink() {
  REQUIRE(emit_application() == NRQ_AUDIT_ERR_NOT_CONFIGURED);
  NrqAuditStatus status{};
  REQUIRE(nrq_audit_status(&status) == NRQ_AUDIT_OK);
  REQUIRE((status.flags & NRQ_AUDIT_STATUS_CONFIGURED) == 0);
  REQUIRE((status.flags & NRQ_AUDIT_STATUS_REQUIRED) != 0);
  REQUIRE(status.dropped_optional >= 1u);
  return 0;
}

int scenario_required_missing_key() {
  REQUIRE(emit_application() == NRQ_AUDIT_ERR_NOT_CONFIGURED);
  NrqAuditStatus status{};
  REQUIRE(nrq_audit_status(&status) == NRQ_AUDIT_OK);
  REQUIRE((status.flags & NRQ_AUDIT_STATUS_CONFIGURED) == 0);
  REQUIRE((status.flags & NRQ_AUDIT_STATUS_REQUIRED) != 0);
  REQUIRE(status.last_error == NRQ_AUDIT_ERR_CONFIG);
  return 0;
}

int scenario_required_malformed() {
  REQUIRE(emit_application() == NRQ_AUDIT_ERR_NOT_CONFIGURED);
  NrqAuditStatus status{};
  REQUIRE(nrq_audit_status(&status) == NRQ_AUDIT_OK);
  REQUIRE((status.flags & NRQ_AUDIT_STATUS_CONFIGURED) == 0);
  REQUIRE((status.flags & NRQ_AUDIT_STATUS_REQUIRED) != 0);
  REQUIRE(status.last_error == NRQ_AUDIT_ERR_CONFIG);
  return 0;
}

int scenario_invalid_sync() {
  REQUIRE(emit_application() == NRQ_AUDIT_ERR_NOT_CONFIGURED);
  NrqAuditStatus status{};
  REQUIRE(nrq_audit_status(&status) == NRQ_AUDIT_OK);
  REQUIRE(status.last_error == NRQ_AUDIT_ERR_CONFIG);
  return 0;
}

int scenario_invalid_old_key() {
  REQUIRE(emit_application() == NRQ_AUDIT_ERR_NOT_CONFIGURED);
  NrqAuditStatus status{};
  REQUIRE(nrq_audit_status(&status) == NRQ_AUDIT_OK);
  REQUIRE(status.last_error == NRQ_AUDIT_ERR_CONFIG);
  return 0;
}

int scenario_write_old() {
  REQUIRE(nrq_audit_emit_application("app.old", "info", "ok", "app.old", "",
                                     "cold") == NRQ_AUDIT_OK);
  NrqAuditVerification verification{};
  REQUIRE(nrq_audit_verify(&verification) == NRQ_AUDIT_OK);
  REQUIRE(nrq_audit_shutdown() == NRQ_AUDIT_OK);
  return 0;
}

int scenario_read_old() {
  REQUIRE(nrq_audit_emit_application("app.new", "info", "ok", "app.new", "",
                                     "cnew") == NRQ_AUDIT_OK);
  NrqAuditVerification verification{};
  REQUIRE(nrq_audit_verify(&verification) == NRQ_AUDIT_OK);
  REQUIRE(verification.status == NRQ_AUDIT_OK);
  REQUIRE(verification.first_seq == 1u);
  REQUIRE(verification.records >= 5u);
  return 0;
}

int scenario_rotation() {
  REQUIRE(nrq_audit_available() == 1);
  for (int i = 0; i < 6; ++i) {
    const std::string event = "app.rotate." + std::to_string(i);
    REQUIRE(nrq_audit_emit_application(event.c_str(), "info", "ok",
                                       "app.rotate", "", "crot") ==
            NRQ_AUDIT_OK);
  }
  NrqAuditStatus status{};
  REQUIRE(nrq_audit_status(&status) == NRQ_AUDIT_OK);
  REQUIRE((status.flags & NRQ_AUDIT_STATUS_CONFIGURED) != 0);
  REQUIRE((status.flags & NRQ_AUDIT_STATUS_REQUIRED) == 0);
  REQUIRE(status.rotation_count >= 2u);
  NrqAuditVerification verification{};
  REQUIRE(nrq_audit_verify(&verification) == NRQ_AUDIT_OK);
  REQUIRE(verification.status == NRQ_AUDIT_OK);
  REQUIRE(verification.records >= 9u);
  nrq_audit_shutdown();
  return 0;
}

int scenario_invalid_retention() {
  REQUIRE(nrq_audit_emit_application("app.retention", "info", "ok",
                                     "app.retention", "", "c") ==
          NRQ_AUDIT_ERR_NOT_CONFIGURED);
  NrqAuditStatus status{};
  REQUIRE(nrq_audit_status(&status) == NRQ_AUDIT_OK);
  REQUIRE((status.flags & NRQ_AUDIT_STATUS_CONFIGURED) == 0);
  REQUIRE(status.last_error == NRQ_AUDIT_ERR_INVALID);
  return 0;
}

int scenario_invalid_config() {
  REQUIRE(nrq_audit_emit_application("app.invalid_env", "info", "ok",
                                     "app.invalid_env", "", "c") ==
          NRQ_AUDIT_ERR_NOT_CONFIGURED);
  NrqAuditStatus status{};
  REQUIRE(nrq_audit_status(&status) == NRQ_AUDIT_OK);
  REQUIRE((status.flags & NRQ_AUDIT_STATUS_CONFIGURED) == 0);
  REQUIRE(status.last_error == NRQ_AUDIT_ERR_CONFIG);
  return 0;
}

int scenario_compiler_ok() {
  REQUIRE(nrq_audit_emit_compiler_event(
              "compiler.lockfile_verified", "success", "lockfile_match",
              "build", "app.exe", "nirqoba-build", 0) == NRQ_AUDIT_OK);
  NrqAuditStatus status{};
  REQUIRE(nrq_audit_status(&status) == NRQ_AUDIT_OK);
  REQUIRE((status.flags & NRQ_AUDIT_STATUS_CONFIGURED) != 0);
  REQUIRE(nrq_audit_shutdown() == NRQ_AUDIT_OK);
  return 0;
}

int scenario_compiler_bad_sink() {
  // The sink path exists but is a directory, so auto-configuration fails.
  // A compiler event must surface that configured failure rather than
  // reporting the sink as merely unconfigured.
  const int32_t rc = nrq_audit_emit_compiler_event(
      "compiler.lockfile_verified", "success", "lockfile_match", "build",
      "app.exe", "nirqoba-build", 0);
  REQUIRE(rc < 0);
  REQUIRE(rc != NRQ_AUDIT_ERR_NOT_CONFIGURED);
  NrqAuditStatus status{};
  REQUIRE(nrq_audit_status(&status) == NRQ_AUDIT_OK);
  REQUIRE((status.flags & NRQ_AUDIT_STATUS_CONFIGURED) == 0);
  REQUIRE(status.last_error == rc);
  return 0;
}

void set_env(const char* name, const char* value) {
  _putenv_s(name, value == nullptr ? "" : value);
}

void clear_audit_env() {
  set_env("NIRQOBA_AUDIT_PATH", nullptr);
  set_env("NIRQOBA_AUDIT_KEY", nullptr);
  set_env("NIRQOBA_AUDIT_ANCHOR_PATH", nullptr);
  set_env("NIRQOBA_AUDIT_ANCHOR_KEY", nullptr);
  set_env("NIRQOBA_AUDIT_MAX_RECORDS", nullptr);
  set_env("NIRQOBA_AUDIT_MAX_ARCHIVES", nullptr);
  set_env("NIRQOBA_AUDIT_SYNC", nullptr);
  set_env("NIRQOBA_AUDIT_REQUIRED", nullptr);
  set_env("NIRQOBA_AUDIT_OLD_KEYS", nullptr);
  set_env("NIRQOBA_AUDIT_OLD_ANCHOR_KEYS", nullptr);
}

std::string executable_path() {
  char buffer[MAX_PATH + 1];
  const DWORD length = GetModuleFileNameA(nullptr, buffer, MAX_PATH);
  return std::string(buffer, length);
}

int run_child(const std::string& exe, const char* scenario) {
  std::string command =
      "\"" + exe + "\" --scenario \"" + scenario + "\"";
  STARTUPINFOA startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process{};
  if (!CreateProcessA(exe.c_str(), command.data(), nullptr, nullptr, TRUE, 0,
                      nullptr, nullptr, &startup, &process)) {
    return -1;
  }
  WaitForSingleObject(process.hProcess, INFINITE);
  DWORD exit_code = 0;
  GetExitCodeProcess(process.hProcess, &exit_code);
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  return static_cast<int>(exit_code);
}

int run_parent(const std::string& exe) {
  const std::string dir =
      (std::filesystem::temp_directory_path() /
       ("nrq_audit_env_" +
        std::to_string(static_cast<long long>(GetCurrentProcessId()))))
          .string();
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  std::filesystem::create_directories(dir, ec);
  REQUIRE(!ec);

  const auto clean = [&]() {
    clear_audit_env();
    std::error_code remove_ec;
    std::filesystem::remove_all(dir, remove_ec);
  };
  const auto finish = [&](const char* scenario, int rc) {
    if (rc != 0) {
      std::cerr << "audit env scenario failed: " << scenario << " rc=" << rc
                << std::endl;
      clean();
      return 1;
    }
    return 0;
  };

  // 1. Full automatic configuration from environment variables.
  clear_audit_env();
  const std::string configured_log =
      (std::filesystem::path(dir) / "configured.log").string();
  const std::string configured_anchor =
      (std::filesystem::path(dir) / "configured.anchor").string();
  set_env("NIRQOBA_AUDIT_PATH", configured_log.c_str());
  set_env("NIRQOBA_AUDIT_KEY", kOldKeyHex);
  set_env("NIRQOBA_AUDIT_ANCHOR_PATH", configured_anchor.c_str());
  set_env("NIRQOBA_AUDIT_ANCHOR_KEY", kAnchorKeyHex);
  set_env("NIRQOBA_AUDIT_SYNC", "1");
  set_env("NIRQOBA_AUDIT_REQUIRED", "1");
  int rc = run_child(exe, "configured");
  if (rc != 0) return finish("configured", rc);
  std::string log = read_text(configured_log);
  if (log.find("audit.init") == std::string::npos ||
      log.find("\"detail\":1") == std::string::npos ||
      log.find("app.auto") == std::string::npos ||
      log.find("/secret/raw/path") != std::string::npos ||
      log.find(kOldKeyHex) != std::string::npos ||
      log.find(kAnchorKeyHex) != std::string::npos) {
    clean();
    return 1;
  }
  if (!std::filesystem::exists(configured_anchor)) {
    clean();
    return 1;
  }

  // 2. A path without a key fails closed and does not create a log.
  clear_audit_env();
  const std::string missing_log =
      (std::filesystem::path(dir) / "missing.log").string();
  set_env("NIRQOBA_AUDIT_PATH", missing_log.c_str());
  rc = run_child(exe, "missing_key");
  if (rc != 0) return finish("missing_key", rc);
  if (std::filesystem::exists(missing_log)) {
    clean();
    return 1;
  }

  // 2b. An anchor path without an anchor key fails closed before creating the
  //     log or anchor files.
  clear_audit_env();
  const std::string missing_anchor_log =
      (std::filesystem::path(dir) / "missing_anchor_key.log").string();
  const std::string missing_anchor_path =
      (std::filesystem::path(dir) / "missing_anchor_key.anchor").string();
  set_env("NIRQOBA_AUDIT_PATH", missing_anchor_log.c_str());
  set_env("NIRQOBA_AUDIT_KEY", kOldKeyHex);
  set_env("NIRQOBA_AUDIT_ANCHOR_PATH", missing_anchor_path.c_str());
  rc = run_child(exe, "missing_key");
  if (rc != 0) return finish("missing_anchor_key", rc);
  if (std::filesystem::exists(missing_anchor_log) ||
      std::filesystem::exists(missing_anchor_path)) {
    clean();
    return 1;
  }

  // 2c. Required audit remains required even when no sink is configured.
  clear_audit_env();
  set_env("NIRQOBA_AUDIT_REQUIRED", "1");
  rc = run_child(exe, "required_missing_sink");
  if (rc != 0) return finish("required_missing_sink", rc);

  // 2d. Required audit remains required when a sink path lacks its key.
  clear_audit_env();
  const std::string required_missing_log =
      (std::filesystem::path(dir) / "required_missing_key.log").string();
  set_env("NIRQOBA_AUDIT_PATH", required_missing_log.c_str());
  set_env("NIRQOBA_AUDIT_REQUIRED", "1");
  rc = run_child(exe, "required_missing_key");
  if (rc != 0) return finish("required_missing_key", rc);
  if (std::filesystem::exists(required_missing_log)) {
    clean();
    return 1;
  }

  // 2e. A malformed required value fails closed as required.
  clear_audit_env();
  const std::string required_malformed_log =
      (std::filesystem::path(dir) / "required_malformed.log").string();
  set_env("NIRQOBA_AUDIT_PATH", required_malformed_log.c_str());
  set_env("NIRQOBA_AUDIT_KEY", kOldKeyHex);
  set_env("NIRQOBA_AUDIT_REQUIRED", "not-a-number");
  rc = run_child(exe, "required_malformed");
  if (rc != 0) return finish("required_malformed", rc);
  if (std::filesystem::exists(required_malformed_log)) {
    clean();
    return 1;
  }

  // 3. Invalid numeric environment values fail closed.
  clear_audit_env();
  const std::string invalid_sync_log =
      (std::filesystem::path(dir) / "invalid_sync.log").string();
  set_env("NIRQOBA_AUDIT_PATH", invalid_sync_log.c_str());
  set_env("NIRQOBA_AUDIT_KEY", kOldKeyHex);
  set_env("NIRQOBA_AUDIT_SYNC", "9");
  rc = run_child(exe, "invalid_sync");
  if (rc != 0) return finish("invalid_sync", rc);
  if (std::filesystem::exists(invalid_sync_log)) {
    clean();
    return 1;
  }

  // 4. Malformed historical key lists fail closed.
  clear_audit_env();
  const std::string invalid_old_log =
      (std::filesystem::path(dir) / "invalid_old.log").string();
  set_env("NIRQOBA_AUDIT_PATH", invalid_old_log.c_str());
  set_env("NIRQOBA_AUDIT_KEY", kOldKeyHex);
  set_env("NIRQOBA_AUDIT_OLD_KEYS", "not-hex");
  rc = run_child(exe, "invalid_old_key");
  if (rc != 0) return finish("invalid_old_key", rc);
  if (std::filesystem::exists(invalid_old_log)) {
    clean();
    return 1;
  }

  // 5. A restarted process with a rotated active key verifies prior history
  //    using NIRQOBA_AUDIT_OLD_KEYS.
  clear_audit_env();
  const std::string history_log =
      (std::filesystem::path(dir) / "history.log").string();
  set_env("NIRQOBA_AUDIT_PATH", history_log.c_str());
  set_env("NIRQOBA_AUDIT_KEY", kOldKeyHex);
  rc = run_child(exe, "write_old");
  if (rc != 0) return finish("write_old", rc);
  clear_audit_env();
  set_env("NIRQOBA_AUDIT_PATH", history_log.c_str());
  set_env("NIRQOBA_AUDIT_KEY", kNewKeyHex);
  set_env("NIRQOBA_AUDIT_OLD_KEYS", kOldKeyHex);
  rc = run_child(exe, "read_old");
  if (rc != 0) return finish("read_old", rc);
  log = read_text(history_log);
  if (log.find("app.old") == std::string::npos ||
      log.find("app.new") == std::string::npos ||
      log.find(kOldKeyHex) != std::string::npos ||
      log.find(kNewKeyHex) != std::string::npos) {
    clean();
    return 1;
  }

  // 6. Rotation and bounded archive retention from environment settings.
  clear_audit_env();
  const std::string rotated_log =
      (std::filesystem::path(dir) / "rotated.log").string();
  set_env("NIRQOBA_AUDIT_PATH", rotated_log.c_str());
  set_env("NIRQOBA_AUDIT_KEY", kOldKeyHex);
  set_env("NIRQOBA_AUDIT_MAX_RECORDS", "3");
  set_env("NIRQOBA_AUDIT_MAX_ARCHIVES", "2");
  set_env("NIRQOBA_AUDIT_SYNC", "0");
  rc = run_child(exe, "rotation");
  if (rc != 0) return finish("rotation", rc);
  if (!std::filesystem::exists(rotated_log) ||
      !std::filesystem::exists(rotated_log + ".1") ||
      !std::filesystem::exists(rotated_log + ".2") ||
      std::filesystem::exists(rotated_log + ".3")) {
    clean();
    return 1;
  }
  log = read_text(rotated_log);
  const std::string combined = log + read_text(rotated_log + ".1") +
                               read_text(rotated_log + ".2");
  // Retention is bounded by NIRQOBA_AUDIT_MAX_ARCHIVES: rotation on shutdown
  // drops the oldest archive (containing app.rotate.0), while the newer
  // segments remain readable and carry no raw key material.
  if (log.find("audit.rotation") == std::string::npos ||
      combined.find("app.rotate.2") == std::string::npos ||
      combined.find("app.rotate.5") == std::string::npos ||
      combined.find("app.rotate.0") != std::string::npos ||
      combined.find(kOldKeyHex) != std::string::npos) {
    clean();
    return 1;
  }

  // 7. Archive retention without a record limit fails closed.
  clear_audit_env();
  const std::string retention_log =
      (std::filesystem::path(dir) / "invalid_retention.log").string();
  set_env("NIRQOBA_AUDIT_PATH", retention_log.c_str());
  set_env("NIRQOBA_AUDIT_KEY", kOldKeyHex);
  set_env("NIRQOBA_AUDIT_MAX_ARCHIVES", "2");
  rc = run_child(exe, "invalid_retention");
  if (rc != 0) return finish("invalid_retention", rc);
  if (std::filesystem::exists(retention_log)) {
    clean();
    return 1;
  }

  // 8. Malformed optional environment values fail closed without creating a
  //    log or configuring a partial sink.
  const auto expect_invalid_env = [&](const char* name,
                                      const auto& apply_env) -> int {
    clear_audit_env();
    const std::string invalid_log =
        (std::filesystem::path(dir) / (std::string(name) + ".log")).string();
    set_env("NIRQOBA_AUDIT_PATH", invalid_log.c_str());
    set_env("NIRQOBA_AUDIT_KEY", kOldKeyHex);
    apply_env();
    const int child = run_child(exe, "invalid_config");
    if (child != 0) return finish((std::string(name) + "_child").c_str(), child);
    if (std::filesystem::exists(invalid_log)) {
      clean();
      return 1;
    }
    return 0;
  };
  if (expect_invalid_env("invalid_max_records", []() {
        set_env("NIRQOBA_AUDIT_MAX_RECORDS", "not-a-number");
      }) != 0)
    return 1;
  if (expect_invalid_env("invalid_max_archives", []() {
        set_env("NIRQOBA_AUDIT_MAX_ARCHIVES", "-2");
      }) != 0)
    return 1;
  if (expect_invalid_env("invalid_required", []() {
        set_env("NIRQOBA_AUDIT_REQUIRED", "2");
      }) != 0)
    return 1;
  if (expect_invalid_env("invalid_old_anchor_key", []() {
        set_env("NIRQOBA_AUDIT_OLD_ANCHOR_KEYS", "not-hex");
      }) != 0)
    return 1;

  // 9. Compiler-origin events through the environment-configured sink keep
  //    the compiler origin and contain no key material.
  clear_audit_env();
  const std::string compiler_log =
      (std::filesystem::path(dir) / "compiler.log").string();
  set_env("NIRQOBA_AUDIT_PATH", compiler_log.c_str());
  set_env("NIRQOBA_AUDIT_KEY", kOldKeyHex);
  rc = run_child(exe, "compiler_ok");
  if (rc != 0) return finish("compiler_ok", rc);
  log = read_text(compiler_log);
  if (log.find("\"origin\":\"compiler\"") == std::string::npos ||
      log.find("compiler.lockfile_verified") == std::string::npos ||
      log.find(kOldKeyHex) != std::string::npos ||
      log.find("app.exe") != std::string::npos) {
    clean();
    return 1;
  }

  // 10. A requested sink that fails to configure is reported to the compiler
  //     as a configured failure, not as an absent sink.
  clear_audit_env();
  set_env("NIRQOBA_AUDIT_PATH", dir.c_str());
  set_env("NIRQOBA_AUDIT_KEY", kOldKeyHex);
  rc = run_child(exe, "compiler_bad_sink");
  if (rc != 0) return finish("compiler_bad_sink", rc);

  clean();
  return 0;
}

int run_scenario(const std::string& scenario) {
  if (scenario == "configured") return scenario_configured();
  if (scenario == "missing_key") return scenario_missing_key();
  if (scenario == "required_missing_sink")
    return scenario_required_missing_sink();
  if (scenario == "required_missing_key")
    return scenario_required_missing_key();
  if (scenario == "required_malformed")
    return scenario_required_malformed();
  if (scenario == "invalid_sync") return scenario_invalid_sync();
  if (scenario == "invalid_old_key") return scenario_invalid_old_key();
  if (scenario == "write_old") return scenario_write_old();
  if (scenario == "read_old") return scenario_read_old();
  if (scenario == "rotation") return scenario_rotation();
  if (scenario == "invalid_retention") return scenario_invalid_retention();
  if (scenario == "invalid_config") return scenario_invalid_config();
  if (scenario == "compiler_ok") return scenario_compiler_ok();
  if (scenario == "compiler_bad_sink") return scenario_compiler_bad_sink();
  return 3;
}

}  // namespace

int main(int argc, char* argv[]) {
  if (argc >= 3 && std::string(argv[1]) == "--scenario") {
    return run_scenario(argv[2]);
  }
  std::cout << "[==========] Running audit env auto-configuration scenarios.\n";
  const int rc = run_parent(executable_path());
  if (rc == 0) {
    std::cout << "[  PASSED  ] audit env scenarios.\n";
  }
  return rc;
}
