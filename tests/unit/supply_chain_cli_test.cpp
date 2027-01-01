// End-to-end supply-chain CLI scenarios against the real nirqoba.exe compiler
// (S6, 1.262-beta, Windows x64). Each scenario runs in a scratch project under
// the system temporary directory, offline, and checks exit codes, diagnostic
// codes, published or absent output files, and the compiler audit log.
#if !defined(_WIN32)
#include <iostream>
int main() {
  std::cout << "supply-chain CLI scenarios require Windows\n";
  return 0;
}
#else

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "nirqoba/SupplyChain/Attestation.h"
#include "nirqoba/Version.h"
#include "nirqoba/SupplyChain/BuildProvenance.h"
#include "nirqoba/SupplyChain/EvidenceIO.h"
#include "nirqoba/SupplyChain/Lockfile.h"
#include "nirqoba/SupplyChain/Policy.h"
#include "nirqoba/SupplyChain/RollbackState.h"
#include "nirqoba/SupplyChain/Signature.h"

namespace {

namespace fs = std::filesystem;
using nirq::supplychain::BuildProvenance;
using nirq::supplychain::kHmacSha256V1;
using nirq::supplychain::RollbackState;
using nirq::supplychain::SupplyChainPolicy;
using nirq::supplychain::TrustKey;
using nirq::supplychain::TrustStore;

#define REQUIRE_TRUE(condition)                                            \
  do {                                                                     \
    if (!(condition)) {                                                    \
      std::cerr << "check failed at line " << __LINE__ << ": " #condition  \
                << std::endl;                                              \
      return 1;                                                            \
    }                                                                      \
  } while (0)

#define CHECK_RESULT(result, expected_exit, expected_code, label)          \
  do {                                                                     \
    const char* expected_code_ptr = (expected_code);                       \
    if ((result).exit_code != (expected_exit) ||                           \
        (expected_code_ptr != nullptr &&                                   \
         !(result).contains(expected_code_ptr))) {                         \
      std::cerr << "scenario '" << (label) << "' failed: exit="            \
                << (result).exit_code << " expected=" << (expected_exit)   \
                << " code=" << (expected_code_ptr ? expected_code_ptr : "-") \
                << "\n--- stdout ---\n" << (result).out                  \
                << "\n--- stderr ---\n" << (result).err << std::endl;    \
      return 1;                                                            \
    }                                                                      \
  } while (0)

const char* kAuditEnvNames[] = {
    "NIRQOBA_AUDIT_PATH",       "NIRQOBA_AUDIT_KEY",
    "NIRQOBA_AUDIT_ANCHOR_PATH", "NIRQOBA_AUDIT_ANCHOR_KEY",
    "NIRQOBA_AUDIT_MAX_RECORDS", "NIRQOBA_AUDIT_MAX_ARCHIVES",
    "NIRQOBA_AUDIT_SYNC",       "NIRQOBA_AUDIT_REQUIRED",
    "NIRQOBA_AUDIT_OLD_KEYS",   "NIRQOBA_AUDIT_OLD_ANCHOR_KEYS"};

void set_env(const char* name, const char* value) {
  ::_putenv_s(name, value == nullptr ? "" : value);
}

void clear_audit_env() {
  for (const char* name : kAuditEnvNames) set_env(name, nullptr);
}

// Restores every audit environment variable this test touches.
struct EnvGuard {
  struct Entry {
    std::string name;
    bool had_value = false;
    std::string value;
  };
  std::vector<Entry> entries;

  EnvGuard() {
    for (const char* name : kAuditEnvNames) {
      Entry entry;
      entry.name = name;
      const char* value = std::getenv(name);
      if (value != nullptr) {
        entry.had_value = true;
        entry.value = value;
      }
      entries.push_back(entry);
    }
  }
  ~EnvGuard() {
    for (const Entry& entry : entries) {
      set_env(entry.name.c_str(),
              entry.had_value ? entry.value.c_str() : nullptr);
    }
  }
};

std::string read_text(const fs::path& path) {
  std::ifstream input(path, std::ios::binary);
  std::ostringstream contents;
  contents << input.rdbuf();
  return contents.str();
}

bool write_file(const fs::path& path, const std::string& text) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out) return false;
  out.write(text.data(), static_cast<std::streamsize>(text.size()));
  out.flush();
  return static_cast<bool>(out);
}

std::string executable_path() {
  char buffer[MAX_PATH + 1];
  const DWORD length = GetModuleFileNameA(nullptr, buffer, MAX_PATH);
  return std::string(buffer, length);
}

// Windows command-line quoting for one argument (backslash and quote aware).
std::string quote_arg(const std::string& arg) {
  std::string out = "\"";
  std::size_t backslashes = 0;
  for (const char ch : arg) {
    if (ch == '\\') {
      ++backslashes;
    } else if (ch == '"') {
      out.append(backslashes * 2 + 1, '\\');
      out.push_back('"');
      backslashes = 0;
    } else {
      out.append(backslashes, '\\');
      backslashes = 0;
      out.push_back(ch);
    }
  }
  out.append(backslashes * 2, '\\');
  out.push_back('"');
  return out;
}

struct CommandResult {
  int exit_code = -1;
  std::string out;
  std::string err;

  bool contains(const std::string& text) const {
    return out.find(text) != std::string::npos ||
           err.find(text) != std::string::npos;
  }
};

CommandResult run_compiler(const fs::path& compiler, const fs::path& cwd,
                           const fs::path& scratch,
                           const std::vector<std::string>& args,
                           const std::string& tag) {
  static int counter = 0;
  CommandResult result;
  const std::string base =
      tag + "_" + std::to_string(counter++);
  const fs::path out_path = scratch / ("out_" + base + ".txt");
  const fs::path err_path = scratch / ("err_" + base + ".txt");

  SECURITY_ATTRIBUTES sa{};
  sa.nLength = sizeof(sa);
  sa.bInheritHandle = TRUE;
  HANDLE out_handle = CreateFileA(
      out_path.string().c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa,
      CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  HANDLE err_handle = CreateFileA(
      err_path.string().c_str(), GENERIC_WRITE, FILE_SHARE_READ, &sa,
      CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  HANDLE in_handle = CreateFileA("NUL", GENERIC_READ, FILE_SHARE_READ, &sa,
                                 OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (out_handle == INVALID_HANDLE_VALUE ||
      err_handle == INVALID_HANDLE_VALUE ||
      in_handle == INVALID_HANDLE_VALUE) {
    if (out_handle != INVALID_HANDLE_VALUE) CloseHandle(out_handle);
    if (err_handle != INVALID_HANDLE_VALUE) CloseHandle(err_handle);
    if (in_handle != INVALID_HANDLE_VALUE) CloseHandle(in_handle);
    result.exit_code = -3;
    result.err = "cannot create child stdio handles";
    return result;
  }

  STARTUPINFOA startup{};
  startup.cb = sizeof(startup);
  startup.dwFlags = STARTF_USESTDHANDLES;
  startup.hStdInput = in_handle;
  startup.hStdOutput = out_handle;
  startup.hStdError = err_handle;

  std::string command = quote_arg(compiler.string());
  for (const std::string& arg : args) {
    command.push_back(' ');
    command += quote_arg(arg);
  }

  PROCESS_INFORMATION process{};
  const std::string cwd_text = cwd.string();
  const BOOL created = CreateProcessA(
      compiler.string().c_str(), command.data(), nullptr, nullptr, TRUE,
      CREATE_NO_WINDOW, nullptr, cwd_text.c_str(), &startup, &process);
  CloseHandle(in_handle);
  CloseHandle(out_handle);
  CloseHandle(err_handle);
  if (!created) {
    result.exit_code = -3;
    result.err = "CreateProcessA failed: " +
                 std::to_string(static_cast<unsigned long>(GetLastError()));
    return result;
  }

  const DWORD wait = WaitForSingleObject(process.hProcess, 120000);
  if (wait == WAIT_TIMEOUT) {
    TerminateProcess(process.hProcess, 99);
    WaitForSingleObject(process.hProcess, 5000);
    result.exit_code = -2;
    result.err = "timed out after 120 seconds";
  } else {
    DWORD code = 0;
    GetExitCodeProcess(process.hProcess, &code);
    result.exit_code = static_cast<int>(code);
  }
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  result.out = read_text(out_path);
  result.err += read_text(err_path);
  return result;
}

struct Cleanup {
  fs::path path;
  ~Cleanup() {
    std::error_code ec;
    fs::remove_all(path, ec);
  }
};

int run_parent(const fs::path& compiler) {
  EnvGuard env_guard;
  clear_audit_env();

  const fs::path root =
      fs::temp_directory_path() /
      ("nrq_s6_cli_" +
       std::to_string(static_cast<long long>(GetCurrentProcessId())));
  std::error_code ec;
  fs::remove_all(root, ec);
  fs::create_directories(root / "proj" / "src", ec);
  REQUIRE_TRUE(!ec);
  fs::create_directories(root / "proj2" / "src", ec);
  REQUIRE_TRUE(!ec);
  fs::create_directories(root / "scratch", ec);
  REQUIRE_TRUE(!ec);
  Cleanup cleanup{root};

  const fs::path proj = root / "proj";
  const fs::path proj2 = root / "proj2";
  const fs::path scratch = root / "scratch";

  const std::string source = "int function main() { return 0; }\n";
  const std::string project_toml =
      "[package]\n"
      "name = \"cli_proj\"\n"
      "version = \"1.0.0\"\n"
      "authors = [\"Test\"]\n"
      "\n"
      "[bin]\n"
      "name = \"cli_proj\"\n"
      "path = \"src/main.nrqba\"\n";
  const std::string project2_toml =
      "[package]\n"
      "name = \"cli_proj2\"\n"
      "version = \"1.0.0\"\n"
      "authors = [\"Test\"]\n"
      "\n"
      "[bin]\n"
      "name = \"cli_proj2\"\n"
      "path = \"src/main.nrqba\"\n";
  REQUIRE_TRUE(write_file(proj / "Nirqoba.toml", project_toml));
  REQUIRE_TRUE(write_file(proj / "src" / "main.nrqba", source));
  REQUIRE_TRUE(write_file(proj2 / "Nirqoba.toml", project2_toml));
  REQUIRE_TRUE(write_file(proj2 / "src" / "main.nrqba",
                          "int function main() { return 7; }\n"));

  // Raw HMAC key (32 bytes) and an invalid short key.
  const std::string key = "0123456789abcdef0123456789abcdef";
  REQUIRE_TRUE(key.size() == 32u);
  REQUIRE_TRUE(write_file(proj / "key.bin", key));
  REQUIRE_TRUE(write_file(proj / "short.key", "Zq9"));
  const std::vector<std::uint8_t> key_bytes(key.begin(), key.end());

  // Trust store, policy and audit-requiring policy are produced through the
  // same canonical serializers the compiler uses.
  std::string error;
  TrustStore trust;
  TrustKey trust_key;
  trust_key.key_id = nirq::supplychain::hmac_key_id(key_bytes);
  trust_key.algorithm = std::string(kHmacSha256V1);
  trust_key.state = "active";
  trust.keys.push_back(trust_key);
  std::string trust_text;
  REQUIRE_TRUE(trust.to_text(trust_text, error));
  REQUIRE_TRUE(write_file(proj / "trust.txt", trust_text));

  SupplyChainPolicy policy;
  policy.require_provenance = true;
  policy.require_attestation = true;
  policy.require_signature = true;
  policy.require_lockfile = true;
  policy.require_audit = false;
  policy.rollback_mode = "enforce";
  policy.allowed_algorithms = {std::string(kHmacSha256V1)};
  std::string policy_text;
  REQUIRE_TRUE(policy.to_text(policy_text, error));
  REQUIRE_TRUE(write_file(proj / "policy.txt", policy_text));

  SupplyChainPolicy policy_audit = policy;
  policy_audit.require_audit = true;
  std::string policy_audit_text;
  REQUIRE_TRUE(policy_audit.to_text(policy_audit_text, error));
  REQUIRE_TRUE(write_file(proj / "policy_audit.txt", policy_audit_text));

  // 1. `lock` writes a deterministic lockfile for the project tree.
  std::string lock_text;
  {
    auto r = run_compiler(compiler, proj, scratch, {"lock"}, "lock_first");
    CHECK_RESULT(r, 0, nullptr, "lock initial");
    const fs::path lock_path = proj / "Nirqoba.lock";
    REQUIRE_TRUE(fs::exists(lock_path));
    lock_text = read_text(lock_path);
    REQUIRE_TRUE(lock_text.find("NIRQOBA-LOCK-V1") == 0);
    REQUIRE_TRUE(lock_text.find("root_name=cli_proj") != std::string::npos);
    r = run_compiler(compiler, proj, scratch, {"lock"}, "lock_repeat");
    CHECK_RESULT(r, 0, nullptr, "lock repeat");
    REQUIRE_TRUE(read_text(lock_path) == lock_text);
  }

  // 2. A build with full evidence writes artifact, provenance, attestation,
  //    signature, rollback state and object as one published set.
  const std::vector<std::string> full_build_args = {
      "build",          "-o",          "app.exe",
      "--policy",       "policy.txt",  "--provenance",
      "app.prov",       "--attestation", "app.att",
      "--signature",    "app.sig",     "--key-file",
      "key.bin",        "--rollback-state", "app.rollback"};
  {
    auto r = run_compiler(compiler, proj, scratch, full_build_args,
                          "build_full");
    CHECK_RESULT(r, 0, nullptr, "build app with full evidence");
    for (const char* name : {"app.exe", "cli_proj.obj", "app.prov",
                             "app.att", "app.sig", "app.rollback"}) {
      REQUIRE_TRUE(fs::exists(proj / name));
    }
    RollbackState state;
    REQUIRE_TRUE(load_rollback_document(proj / "app.rollback", state, error));
    REQUIRE_TRUE(
        nirq::supplychain::verify_rollback_state(key_bytes, state, error));
    REQUIRE_TRUE(state.product == "nirqoba");
    REQUIRE_TRUE(state.version == NIRQOBA_VERSION_LABEL);
    REQUIRE_TRUE(state.epoch == 1u);
    const std::string prov_text = read_text(proj / "app.prov");
    const std::string expected_compiler =
        std::string("compiler_version=") + NIRQOBA_VERSION_LABEL;
    REQUIRE_TRUE(prov_text.find(expected_compiler) != std::string::npos);
    REQUIRE_TRUE(prov_text.find("reproducibility=not-verified") !=
                 std::string::npos);
    REQUIRE_TRUE(prov_text.find("source_worktree_state=not-checked") !=
                 std::string::npos);
    // The build output never contains raw key material.
    REQUIRE_TRUE(!r.contains(key));
  }

  // 3. The full evidence set verifies against the trust store and policy.
  const std::vector<std::string> full_verify_args = {
      "verify",     "app.exe",       "--provenance",  "app.prov",
      "--attestation", "app.att",    "--signature",   "app.sig",
      "--trust-store", "trust.txt",  "--key-file",    "key.bin",
      "--policy",   "policy.txt",    "--rollback-state", "app.rollback"};
  {
    auto r = run_compiler(compiler, proj, scratch, full_verify_args,
                          "verify_full");
    CHECK_RESULT(r, 0, nullptr, "verify app with full evidence");
  }

  // 4. Verify rejects a candidate version below the recorded rollback state.
  {
    auto args = full_verify_args;
    args.push_back("--version");
    args.push_back("1.100-beta");
    auto r = run_compiler(compiler, proj, scratch, args,
                          "verify_downgrade");
    CHECK_RESULT(r, 1, "NRQ5020", "verify downgrade");
    REQUIRE_TRUE(r.contains("lower than the recorded version"));
  }

  // 5. A policy that requires a signature rejects verification without one.
  {
    auto r = run_compiler(
        compiler, proj, scratch,
        {"verify", "app.exe", "--provenance", "app.prov", "--attestation",
         "app.att", "--key-file", "key.bin", "--policy", "policy.txt",
         "--rollback-state", "app.rollback"},
        "verify_missing_signature");
    CHECK_RESULT(r, 1, "NRQ5017", "verify policy requires signature");
    REQUIRE_TRUE(r.contains("policy requires signature evidence"));
  }

  // 6. Tampering: artifact byte, raw provenance byte, and resealed provenance
  //    against the original attestation and signature.
  {
    std::string artifact = read_text(proj / "app.exe");
    REQUIRE_TRUE(artifact.size() > 64u);
    artifact[artifact.size() / 2] =
        static_cast<char>(artifact[artifact.size() / 2] ^ 0x01);
    REQUIRE_TRUE(write_file(proj / "tampered.exe", artifact));
    auto r = run_compiler(compiler, proj, scratch,
                          {"verify", "tampered.exe", "--provenance",
                           "app.prov"},
                          "verify_artifact_tamper");
    CHECK_RESULT(r, 1, "NRQ5018", "tampered artifact");
    REQUIRE_TRUE(r.contains("does not match the provenance digest binding"));

    std::string provenance = read_text(proj / "app.prov");
    const std::size_t target_pos = provenance.find("build_target=");
    REQUIRE_TRUE(target_pos != std::string::npos);
    const std::size_t value_pos =
        target_pos + std::string("build_target=").size();
    REQUIRE_TRUE(value_pos < provenance.size());
    provenance[value_pos] = provenance[value_pos] == 'q' ? 'r' : 'q';
    REQUIRE_TRUE(write_file(proj / "raw_tampered.prov", provenance));
    r = run_compiler(compiler, proj, scratch,
                     {"verify", "app.exe", "--provenance",
                      "raw_tampered.prov"},
                     "verify_provenance_tamper");
    CHECK_RESULT(r, 1, "NRQ5018", "tampered provenance");
    REQUIRE_TRUE(r.contains("invalid provenance"));

    BuildProvenance parsed;
    REQUIRE_TRUE(BuildProvenance::parse(read_text(proj / "app.prov"), parsed,
                                        error));
    parsed.build_target = "tampered-target";
    std::string resealed;
    REQUIRE_TRUE(parsed.to_text(resealed, error));
    REQUIRE_TRUE(write_file(proj / "resealed.prov", resealed));
    r = run_compiler(compiler, proj, scratch,
                     {"verify", "app.exe", "--provenance", "resealed.prov",
                      "--attestation", "app.att"},
                     "verify_resealed_attestation");
    CHECK_RESULT(r, 1, "NRQ5018", "resealed provenance vs attestation");
    REQUIRE_TRUE(r.contains("attestation verification failed"));
    r = run_compiler(compiler, proj, scratch,
                     {"verify", "app.exe", "--provenance", "resealed.prov",
                      "--signature", "app.sig", "--trust-store", "trust.txt",
                      "--key-file", "key.bin"},
                     "verify_resealed_signature");
    CHECK_RESULT(r, 1, "NRQ5018", "resealed provenance vs signature");
    REQUIRE_TRUE(r.contains("signature verification failed"));
  }

  // 7. An artifact from another project with the same version cannot replace
  //    the recorded artifact digest.
  {
    auto r = run_compiler(compiler, proj2, scratch,
                          {"build", "-o", "other.exe", "--provenance",
                           "other.prov"},
                          "build_other");
    CHECK_RESULT(r, 0, nullptr, "build other project");
    REQUIRE_TRUE(fs::exists(proj2 / "other.exe"));
    REQUIRE_TRUE(fs::exists(proj2 / "other.prov"));
    r = run_compiler(compiler, proj2, scratch,
                     {"verify", "other.exe", "--provenance", "other.prov",
                      "--rollback-state", (proj / "app.rollback").string(),
                      "--key-file", (proj / "key.bin").string()},
                     "verify_other_replacement");
    CHECK_RESULT(r, 1, "NRQ5020", "replacement across projects");
    REQUIRE_TRUE(r.contains(
        "candidate artifact digest differs from the recorded artifact"));
  }

  // 8. A build that would downgrade the rollback state fails closed before
  //    publishing any output.
  {
    const std::string object_before = read_text(proj / "cli_proj.obj");
    auto r = run_compiler(compiler, proj, scratch,
                          {"build", "-o", "down.exe", "--version",
                           "1.100-beta", "--rollback-state", "app.rollback",
                           "--key-file", "key.bin"},
                          "build_downgrade");
    CHECK_RESULT(r, 1, "NRQ5020", "build downgrade");
    REQUIRE_TRUE(r.contains("lower than the recorded version"));
    REQUIRE_TRUE(!fs::exists(proj / "down.exe"));
    REQUIRE_TRUE(read_text(proj / "cli_proj.obj") == object_before);
  }

  // 9. Lockfile enforcement: a source edit invalidates the lock for plain
  //    builds, --require-lockfile fails without a lock, and a plain build
  //    without any lock still succeeds.
  {
    REQUIRE_TRUE(write_file(proj / "src" / "main.nrqba",
                            "int function main() { return 1; }\n"));
    auto r = run_compiler(compiler, proj, scratch,
                          {"build", "-o", "lm.exe"},
                          "build_lock_mismatch");
    CHECK_RESULT(r, 1, "NRQ5019", "plain build with stale lock");
    REQUIRE_TRUE(r.contains("lockfile mismatch"));
    REQUIRE_TRUE(!fs::exists(proj / "lm.exe"));

    REQUIRE_TRUE(write_file(proj / "src" / "main.nrqba", source));
    fs::remove(proj / "Nirqoba.lock", ec);
    REQUIRE_TRUE(!ec);
    r = run_compiler(compiler, proj, scratch,
                     {"build", "-o", "req.exe", "--require-lockfile"},
                     "build_require_lockfile");
    CHECK_RESULT(r, 1, "NRQ5019", "include --require-lockfile without lock");
    REQUIRE_TRUE(r.contains(
        "'--require-lockfile' was set, but no lockfile was found"));
    REQUIRE_TRUE(!fs::exists(proj / "req.exe"));

    r = run_compiler(compiler, proj, scratch, {"build", "-o", "plain.exe"},
                     "build_plain_no_lock");
    CHECK_RESULT(r, 0, nullptr, "plain build without lock");
    REQUIRE_TRUE(fs::exists(proj / "plain.exe"));

    r = run_compiler(compiler, proj, scratch, {"lock"}, "relock");
    CHECK_RESULT(r, 0, nullptr, "relock");
    REQUIRE_TRUE(read_text(proj / "Nirqoba.lock") == lock_text);
  }

  // 10. Audit integration: a require_audit policy fails closed when the sink
  //     is unconfigured or cannot be configured, and publishes nothing; a
  //     configured sink records compiler-origin events without key material.
  {
    clear_audit_env();
    const std::string object_before_af = read_text(proj / "cli_proj.obj");
    auto r = run_compiler(
        compiler, proj, scratch,
        {"build", "-o", "af.exe", "--policy", "policy_audit.txt",
         "--provenance", "af.prov", "--attestation", "af.att",
         "--signature", "af.sig", "--key-file", "key.bin", "--rollback-state",
         "af.rollback"},
        "audit_unconfigured");
    CHECK_RESULT(r, 1, "NRQ5022", "require_audit without sink");
    REQUIRE_TRUE(r.contains("requires audit delivery"));
    for (const char* name : {"af.exe", "af.prov", "af.att", "af.sig",
                             "af.rollback"}) {
      REQUIRE_TRUE(!fs::exists(proj / name));
    }
    REQUIRE_TRUE(read_text(proj / "cli_proj.obj") == object_before_af);

    const std::string audit_key =
        "abababababababababababababababababababababababababababababababab";
    REQUIRE_TRUE(audit_key.size() == 64u);
    const fs::path audit_log = root / "audit.jsonl";
    set_env("NIRQOBA_AUDIT_PATH", audit_log.string().c_str());
    set_env("NIRQOBA_AUDIT_KEY", audit_key.c_str());
    r = run_compiler(
        compiler, proj, scratch,
        {"build", "-o", "ok.exe", "--policy", "policy_audit.txt",
         "--provenance", "ok.prov", "--attestation", "ok.att", "--signature",
         "ok.sig", "--key-file", "key.bin", "--rollback-state", "ok.rollback"},
        "audit_configured_build");
    CHECK_RESULT(r, 0, nullptr, "audited build");
    for (const char* name : {"ok.exe", "cli_proj.obj", "ok.prov", "ok.att",
                             "ok.sig", "ok.rollback"}) {
      REQUIRE_TRUE(fs::exists(proj / name));
    }
    const std::string log = read_text(audit_log);
    REQUIRE_TRUE(log.find("\"origin\":\"compiler\"") !=
                 std::string::npos);
    for (const char* event :
         {"compiler.lockfile_verified", "compiler.provenance_recorded",
          "compiler.attestation_verified", "compiler.signature_verified",
          "compiler.artifact_verified"}) {
      REQUIRE_TRUE(log.find(event) != std::string::npos);
    }
    REQUIRE_TRUE(log.find(audit_key) == std::string::npos);
    REQUIRE_TRUE(log.find(key) == std::string::npos);

    r = run_compiler(
        compiler, proj, scratch,
        {"verify", "ok.exe", "--provenance", "ok.prov", "--attestation",
         "ok.att", "--signature", "ok.sig", "--trust-store", "trust.txt",
         "--key-file", "key.bin", "--policy", "policy_audit.txt",
         "--rollback-state", "ok.rollback"},
        "audit_configured_verify");
    CHECK_RESULT(r, 0, nullptr, "audited verify");
    const std::string log_after = read_text(audit_log);
    REQUIRE_TRUE(log_after.find("\"operation\":\"verify\"") !=
                 std::string::npos);
    REQUIRE_TRUE(log_after.find("compiler.artifact_verified") !=
                 std::string::npos);
    REQUIRE_TRUE(log_after.find(audit_key) == std::string::npos);

    // A requested sink that cannot be configured fails closed and publishes
    // nothing.
    const std::string object_before_bad = read_text(proj / "cli_proj.obj");
    set_env("NIRQOBA_AUDIT_PATH", root.string().c_str());
    r = run_compiler(
        compiler, proj, scratch,
        {"build", "-o", "bad.exe", "--policy", "policy_audit.txt",
         "--provenance", "bad.prov", "--attestation", "bad.att",
         "--signature", "bad.sig", "--key-file", "key.bin",
         "--rollback-state", "bad.rollback"},
        "audit_bad_sink");
    CHECK_RESULT(r, 1, "NRQ5022", "audit sink is a directory");
    for (const char* name : {"bad.exe", "bad.prov", "bad.att", "bad.sig",
                             "bad.rollback"}) {
      REQUIRE_TRUE(!fs::exists(proj / name));
    }
    REQUIRE_TRUE(read_text(proj / "cli_proj.obj") == object_before_bad);
    REQUIRE_TRUE(!r.contains(audit_key));
    clear_audit_env();
  }

  // 11. `sign` reproduces the build-produced signature byte for byte and
  //     rejects an invalid key without echoing it or writing an envelope.
  {
    auto r = run_compiler(compiler, proj, scratch,
                          {"sign", "app.prov", "-o", "app_cli.sig",
                           "--key-file", "key.bin"},
                          "sign_app");
    CHECK_RESULT(r, 0, nullptr, "sign provenance");
    REQUIRE_TRUE(fs::exists(proj / "app_cli.sig"));
    const std::string build_sig = read_text(proj / "app.sig");
    const std::string cli_sig = read_text(proj / "app_cli.sig");
    REQUIRE_TRUE(!build_sig.empty());
    REQUIRE_TRUE(cli_sig == build_sig);

    r = run_compiler(compiler, proj, scratch,
                     {"sign", "app.prov", "-o", "short.sig", "--key-file",
                      "short.key"},
                     "sign_short_key");
    CHECK_RESULT(r, 1, "NRQ5018", "sign with short key");
    REQUIRE_TRUE(r.contains("16..64 bytes"));
    REQUIRE_TRUE(!r.contains("Zq9"));
    REQUIRE_TRUE(!fs::exists(proj / "short.sig"));
  }

  // 12. Invalid evidence option combinations fail as usage errors (exit 2)
  //     before any build or evidence check runs.
  {
    auto r = run_compiler(compiler, proj, scratch,
                          {"build", "--attestation", "app.att"},
                          "cli_bad_attestation");
    CHECK_RESULT(r, 2, "NRQ5002", "build attestation without provenance");
    REQUIRE_TRUE(r.contains("'--attestation' requires '--provenance'"));

    r = run_compiler(compiler, proj, scratch,
                     {"verify", "app.exe", "--provenance", "app.prov",
                      "--signature", "app.sig"},
                     "cli_missing_trust_store");
    CHECK_RESULT(r, 2, "NRQ5002", "verify signature without trust store");
    REQUIRE_TRUE(r.contains(
        "'--signature' verification requires '--trust-store'"));
  }

  return 0;
}

}  // namespace

int main() {
  std::cout << "[==========] Running supply-chain CLI scenarios.\n";
  const fs::path compiler = fs::path(executable_path()).parent_path() / ".." /
                            "bin" / "nirqoba.exe";
  std::error_code ec;
  if (!fs::exists(compiler, ec)) {
    std::cerr << "compiler not found: " << compiler.string() << std::endl;
    return 1;
  }
  const fs::path resolved = fs::weakly_canonical(compiler, ec);
  const int rc = run_parent(ec ? compiler : resolved);
  if (rc == 0) {
    std::cout << "[  PASSED  ] supply-chain CLI scenarios.\n";
  }
  return rc;
}

#endif
