// S8 fail-closed test: a configured required-mode audit sink whose storage path
// is unusable must block IPC endpoint creation. The test binary sets the audit
// environment before any runtime audit use and checks that no server handle is
// returned and no endpoint stays listening.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

#include "nirqoba/runtime/ipc.h"

int main() {
  std::string base;
  try {
    base = std::filesystem::temp_directory_path().string();
  } catch (...) {
    return 10;
  }
  if (base.empty()) return 10;
  if (base.back() != '\\' && base.back() != '/') base.push_back('\\');
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  const std::string missing_dir =
      base + "nrq_ipc_audit_missing_dir_" + std::to_string(stamp);
  const std::string bad_log = missing_dir + "\\audit.jsonl";
  _putenv_s("NIRQOBA_AUDIT_PATH", bad_log.c_str());
  _putenv_s("NIRQOBA_AUDIT_KEY",
            "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff");
  _putenv_s("NIRQOBA_AUDIT_REQUIRED", "1");
  _putenv_s("NIRQOBA_NVE_CAPABILITIES",
            "fs.read,fs.write,ipc.listen,ipc.connect");

  uint8_t key[32];
  for (int i = 0; i < 32; ++i) key[i] = static_cast<uint8_t>(0x60 + i);
  void* trust = nullptr;
  if (nrq_ipc_trust_create(key, NRQ_IPC_TRUST_SAME_USER, 0, nullptr, nullptr,
                           &trust) != 0)
    return 11;
  const std::string endpoint =
      "nirqoba-audit-required-" + std::to_string(stamp % 1000000);
  void* server = nullptr;
  const int32_t rc =
      nrq_ipc_server_create(endpoint.c_str(), trust, 1, 1000, 256, &server);
  nrq_ipc_trust_free(trust);
  if (server != nullptr) {
    nrq_ipc_server_free(server);
    return 12;
  }
  if (rc != -NRQ_IPC_ERR_AUDIT) {
    std::fprintf(stderr, "expected -AUDIT (%d), got %d\n", -NRQ_IPC_ERR_AUDIT,
                 rc);
    return 13;
  }
  // A connect attempt must also fail closed through required audit delivery
  // or report the endpoint does not exist; no session may be returned.
  void* client_trust = nullptr;
  if (nrq_ipc_trust_create(key, NRQ_IPC_TRUST_SAME_USER, 0, nullptr, nullptr,
                           &client_trust) != 0)
    return 14;
  void* session = nullptr;
  const int32_t crc =
      nrq_ipc_connect(endpoint.c_str(), client_trust, 120, &session);
  nrq_ipc_trust_free(client_trust);
  if (session != nullptr) {
    nrq_ipc_session_free(session);
    return 15;
  }
  if (crc >= 0) return 16;
  return 0;
}
