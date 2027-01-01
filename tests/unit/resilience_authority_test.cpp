// S9 resilience authority gate tests: capability, crypto key, IPC session,
// audit, secret and isolation domains against real S2/S4/S5/S8 runtime state.
// The deployment capability snapshot is read once on first NVE use, so this
// executable sets its own list in a static initializer before main. It
// deliberately omits process.exec so a denied capability grant can be
// exercised without depending on compiler integration fixtures.
//
// Windows x64 qualified. The runtime capability layer fails closed on Linux.

#include "test_harness.h"

#include <array>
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

#include "nirqoba/runtime/audit.h"
#include "nirqoba/runtime/capability.h"
#include "nirqoba/runtime/crypto.h"
#include "nirqoba/runtime/ipc.h"
#include "nirqoba/runtime/resilience.h"
#include "nirqoba/runtime/scheduler.h"

namespace {

constexpr const char* kAuthorityEvent = "runtime.resilience_authority_rejected";

struct AuthorityTestEnvironment {
  AuthorityTestEnvironment() {
    _putenv_s(
        "NIRQOBA_NVE_CAPABILITIES",
        "fs.read,fs.write,env.read,env.write,ipc.listen,ipc.connect,"
        "audit.admin,audit.read");
  }
};
AuthorityTestEnvironment g_authority_test_environment;

struct AuditScratch {
  std::string dir;
  AuditScratch() {
    static std::atomic<int> counter{0};
    dir =
        (std::filesystem::temp_directory_path() /
         ("nrq_res_authority_" + std::to_string(std::rand()) + "_" +
          std::to_string(std::chrono::steady_clock::now()
                             .time_since_epoch()
                             .count()) +
          "_" + std::to_string(counter.fetch_add(1))))
            .string();
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
  }
  ~AuditScratch() {
    (void)nrq_audit_shutdown();
    (void)nrq_audit_forget_keys();
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
  }
  std::string log() const {
    return (std::filesystem::path(dir) / "audit.log").string();
  }
};

int32_t configure_audit(const AuditScratch& scratch, int32_t required,
                        int64_t max_records = 0, int32_t max_archives = 0,
                        int32_t sync_mode = NRQ_AUDIT_SYNC_DURABLE) {
  std::vector<uint8_t> key(32);
  for (std::size_t i = 0; i < key.size(); ++i) {
    key[i] = static_cast<uint8_t>(0x2b + i * 7);
  }
  return nrq_audit_configure(scratch.log().c_str(), key.data(), key.size(),
                             nullptr, 0, nullptr, max_records, max_archives,
                             sync_mode, required);
}

// Restores a clean, non-required, closed audit state for later tests.
void reset_audit(const AuditScratch& scratch) {
  EXPECT_EQ(configure_audit(scratch, 0), int32_t{0});
  EXPECT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  EXPECT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

std::string read_text(const std::string& path) {
  std::ifstream input(path, std::ios::binary);
  std::ostringstream out;
  out << input.rdbuf();
  return out.str();
}

std::vector<std::string> split_lines(const std::string& text) {
  std::vector<std::string> lines;
  std::size_t start = 0;
  while (start < text.size()) {
    const std::size_t end = text.find('\n', start);
    if (end == std::string::npos) break;
    lines.push_back(text.substr(start, end - start));
    start = end + 1;
  }
  return lines;
}

std::string sha256_hex(const std::string& text) {
  uint8_t digest[32] = {};
  EXPECT_EQ(nrq_crypto_hash_sha256(
                reinterpret_cast<const uint8_t*>(text.data()), text.size(),
                digest),
            NRQ_CRYPTO_OK);
  static const char* digits = "0123456789abcdef";
  std::string out;
  out.reserve(64);
  for (uint8_t byte : digest) {
    out.push_back(digits[(byte >> 4) & 0x0f]);
    out.push_back(digits[byte & 0x0f]);
  }
  return out;
}

std::vector<std::string> event_lines(const AuditScratch& scratch,
                                     const char* event) {
  const std::string needle = std::string("\"event\":\"") + event + "\"";
  std::vector<std::string> matched;
  for (const std::string& line : split_lines(read_text(scratch.log()))) {
    if (line.find(needle) != std::string::npos) matched.push_back(line);
  }
  return matched;
}

void expect_denial_line(const std::string& line, const char* domain,
                        int32_t detail) {
  EXPECT_TRUE(line.find("\"outcome\":\"denied\"") != std::string::npos);
  EXPECT_TRUE(line.find("\"operation\":\"recovery.authority\"") !=
              std::string::npos);
  EXPECT_TRUE(line.find("\"resource\":\"sha256:" + sha256_hex(domain) + "\"") !=
              std::string::npos);
  EXPECT_TRUE(line.find("\"detail\":" + std::to_string(detail)) !=
              std::string::npos);
}

void* make_key(int64_t ttl_ms) {
  void* key = nullptr;
  EXPECT_EQ(nrq_crypto_key_generate(NRQ_CRYPTO_KEY_HMAC_SHA256,
                                    NRQ_CRYPTO_KEY_FLAG_NONE, ttl_ms, &key),
            NRQ_CRYPTO_OK);
  EXPECT_TRUE(key != nullptr);
  return key;
}

std::string unique_endpoint(const char* tag) {
  static std::atomic<int> counter{0};
  return std::string("nirqoba-res-") + tag + "-" +
         std::to_string(std::chrono::steady_clock::now()
                            .time_since_epoch()
                            .count()) +
         "-" + std::to_string(counter.fetch_add(1));
}

struct IpcPair {
  void* server = nullptr;
  void* server_session = nullptr;
  void* client_session = nullptr;
};

const std::array<uint8_t, 32>& channel_key() {
  static const std::array<uint8_t, 32> key = [] {
    std::array<uint8_t, 32> out{};
    for (std::size_t i = 0; i < out.size(); ++i) {
      out[i] = static_cast<uint8_t>(0x31 + i * 11);
    }
    return out;
  }();
  return key;
}

void login_pair(const std::string& endpoint, IpcPair& out,
                uint64_t session_timeout_ms = 60000) {
  void* server_trust = nullptr;
  void* client_trust = nullptr;
  EXPECT_EQ(nrq_ipc_trust_create(channel_key().data(),
                                 NRQ_IPC_TRUST_SAME_USER, 0, nullptr, nullptr,
                                 &server_trust),
            0);
  EXPECT_EQ(nrq_ipc_trust_create(channel_key().data(),
                                 NRQ_IPC_TRUST_SAME_USER, 0, nullptr, nullptr,
                                 &client_trust),
            0);
  EXPECT_EQ(nrq_ipc_server_create(endpoint.c_str(), server_trust, 4,
                                  session_timeout_ms, 1024, &out.server),
            0);
  int32_t client_rc = 999;
  std::thread client_thread([&] {
    client_rc = nrq_ipc_connect(endpoint.c_str(), client_trust, 5000,
                                &out.client_session);
  });
  int32_t accept_rc = 999;
  accept_rc = nrq_ipc_server_accept(out.server, 5000, &out.server_session);
  client_thread.join();
  nrq_ipc_trust_free(server_trust);
  nrq_ipc_trust_free(client_trust);
  EXPECT_EQ(accept_rc, 0);
  EXPECT_EQ(client_rc, 0);
  EXPECT_TRUE(out.server_session != nullptr);
  EXPECT_TRUE(out.client_session != nullptr);
}

void close_pair(IpcPair& pair) {
  if (pair.client_session != nullptr) {
    (void)nrq_ipc_session_close(pair.client_session);
    nrq_ipc_session_free(pair.client_session);
    pair.client_session = nullptr;
  }
  if (pair.server_session != nullptr) {
    (void)nrq_ipc_session_close(pair.server_session);
    nrq_ipc_session_free(pair.server_session);
    pair.server_session = nullptr;
  }
  if (pair.server != nullptr) {
    nrq_ipc_server_free(pair.server);
    pair.server = nullptr;
  }
}

struct SupervisorAuditFrame {
  int64_t error_code;
};

int64_t supervisor_audit_fail_step(void* raw) {
  auto* frame = static_cast<SupervisorAuditFrame*>(raw);
  nrq_task_fail_current(frame->error_code);
  return nrq_task_poll_step_status();
}

std::atomic<int> g_supervisor_factory_calls{0};

void* supervisor_audit_factory(void*) {
  g_supervisor_factory_calls.fetch_add(1, std::memory_order_relaxed);
  return nullptr;
}

}  // namespace

TEST(ResilienceAuthorityTest, ValidatesDomainsAndHandles) {
  AuditScratch scratch;
  reset_audit(scratch);

  ASSERT_EQ(nrq_resilience_authority_check(0, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_resilience_authority_check(7, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_resilience_authority_check(-1, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);

  ASSERT_EQ(nrq_resilience_authority_check(
                NRQ_RESILIENCE_DOMAIN_CAPABILITY, nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_resilience_authority_check(NRQ_RESILIENCE_DOMAIN_CRYPTO_KEY,
                                           nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_EQ(nrq_resilience_authority_check(NRQ_RESILIENCE_DOMAIN_IPC_SESSION,
                                           nullptr),
            -NRQ_RESILIENCE_ERR_INVALID);
}

TEST(ResilienceAuthorityTest, CapabilityAuthorityStatesAndDenialAudit) {
  AuditScratch scratch;
  ASSERT_EQ(configure_audit(scratch, 0), int32_t{0});

  void* active = nullptr;
  ASSERT_EQ(nrq_cap_bind("ipc.listen", "res://listen", -1, &active), 0);
  ASSERT_EQ(nrq_resilience_authority_check(
                NRQ_RESILIENCE_DOMAIN_CAPABILITY, active),
            0);

  void* expired = nullptr;
  ASSERT_EQ(nrq_cap_bind("ipc.listen", "res://expired", 0, &expired), 0);
  ASSERT_EQ(nrq_resilience_authority_check(
                NRQ_RESILIENCE_DOMAIN_CAPABILITY, expired),
            -NRQ_RESILIENCE_ERR_EXPIRED);

  void* revoked = nullptr;
  ASSERT_EQ(nrq_cap_bind("ipc.listen", "res://revoked", -1, &revoked), 0);
  ASSERT_EQ(nrq_cap_revoke(revoked), 0);
  ASSERT_EQ(nrq_resilience_authority_check(
                NRQ_RESILIENCE_DOMAIN_CAPABILITY, revoked),
            -NRQ_RESILIENCE_ERR_REVOKED);

  void* released = nullptr;
  ASSERT_EQ(nrq_cap_bind("ipc.listen", "res://released", -1, &released), 0);
  ASSERT_EQ(nrq_cap_release(released), 0);
  ASSERT_EQ(nrq_resilience_authority_check(
                NRQ_RESILIENCE_DOMAIN_CAPABILITY, released),
            -NRQ_RESILIENCE_ERR_STATE);

  // process.exec is intentionally absent from this executable's deployment
  // capability list, so the grant is denied.
  void* denied = nullptr;
  ASSERT_EQ(nrq_cap_bind("process.run", "res://program", -1, &denied), 0);
  ASSERT_EQ(nrq_resilience_authority_check(
                NRQ_RESILIENCE_DOMAIN_CAPABILITY, denied),
            -NRQ_RESILIENCE_ERR_REVOKED);

  int forged = 0;
  ASSERT_EQ(nrq_resilience_authority_check(
                NRQ_RESILIENCE_DOMAIN_CAPABILITY, &forged),
            -NRQ_RESILIENCE_ERR_STATE);

  std::vector<std::string> lines = event_lines(scratch, kAuthorityEvent);
  ASSERT_EQ(lines.size(), std::size_t{5});
  expect_denial_line(lines[0], "capability", -NRQ_RESILIENCE_ERR_EXPIRED);
  expect_denial_line(lines[1], "capability", -NRQ_RESILIENCE_ERR_REVOKED);
  expect_denial_line(lines[2], "capability", -NRQ_RESILIENCE_ERR_STATE);
  expect_denial_line(lines[3], "capability", -NRQ_RESILIENCE_ERR_REVOKED);
  expect_denial_line(lines[4], "capability", -NRQ_RESILIENCE_ERR_STATE);
  const std::string raw = read_text(scratch.log());
  ASSERT_TRUE(raw.find("\"resource\":\"capability\"") == std::string::npos);
  ASSERT_TRUE(raw.find("\"resource\":\"process.run\"") == std::string::npos);
  NrqAuditVerification verification{};
  ASSERT_EQ(nrq_audit_verify(&verification), NRQ_AUDIT_OK);
  ASSERT_EQ(verification.status, NRQ_AUDIT_OK);
  ASSERT_TRUE(verification.records >= lines.size() + 1u);

  ASSERT_EQ(nrq_cap_release(active), 0);
  ASSERT_EQ(nrq_cap_release(expired), 0);
  ASSERT_EQ(nrq_cap_release(revoked), 0);
  ASSERT_EQ(nrq_cap_release(denied), 0);
  reset_audit(scratch);
}

TEST(ResilienceAuthorityTest, CryptoKeyAuthorityStates) {
  AuditScratch scratch;
  ASSERT_EQ(configure_audit(scratch, 0), int32_t{0});

  void* active = make_key(-1);
  ASSERT_EQ(nrq_resilience_authority_check(NRQ_RESILIENCE_DOMAIN_CRYPTO_KEY,
                                           active),
            0);

  void* expired = make_key(0);
  ASSERT_EQ(nrq_resilience_authority_check(NRQ_RESILIENCE_DOMAIN_CRYPTO_KEY,
                                           expired),
            -NRQ_RESILIENCE_ERR_EXPIRED);

  void* revoked = make_key(-1);
  ASSERT_EQ(nrq_crypto_key_revoke(revoked), NRQ_CRYPTO_OK);
  ASSERT_EQ(nrq_resilience_authority_check(NRQ_RESILIENCE_DOMAIN_CRYPTO_KEY,
                                           revoked),
            -NRQ_RESILIENCE_ERR_REVOKED);

  void* destroyed = make_key(-1);
  ASSERT_EQ(nrq_crypto_key_destroy(destroyed), NRQ_CRYPTO_OK);
  ASSERT_EQ(nrq_resilience_authority_check(NRQ_RESILIENCE_DOMAIN_CRYPTO_KEY,
                                           destroyed),
            -NRQ_RESILIENCE_ERR_STATE);
  destroyed = nullptr;  // record is already destroyed

  int forged = 0;
  ASSERT_EQ(nrq_resilience_authority_check(NRQ_RESILIENCE_DOMAIN_CRYPTO_KEY,
                                           &forged),
            -NRQ_RESILIENCE_ERR_INVALID);

  std::vector<std::string> lines = event_lines(scratch, kAuthorityEvent);
  ASSERT_EQ(lines.size(), std::size_t{4});
  expect_denial_line(lines[0], "crypto_key", -NRQ_RESILIENCE_ERR_EXPIRED);
  expect_denial_line(lines[1], "crypto_key", -NRQ_RESILIENCE_ERR_REVOKED);
  expect_denial_line(lines[2], "crypto_key", -NRQ_RESILIENCE_ERR_STATE);
  expect_denial_line(lines[3], "crypto_key", -NRQ_RESILIENCE_ERR_INVALID);
  ASSERT_TRUE(read_text(scratch.log()).find("\"resource\":\"crypto_key\"") ==
              std::string::npos);

  ASSERT_EQ(nrq_crypto_key_destroy(active), NRQ_CRYPTO_OK);
  ASSERT_EQ(nrq_crypto_key_destroy(expired), NRQ_CRYPTO_OK);
  ASSERT_EQ(nrq_crypto_key_destroy(revoked), NRQ_CRYPTO_OK);
  reset_audit(scratch);
}

TEST(ResilienceAuthorityTest, IpcSessionAuthorityStates) {
  AuditScratch scratch;
  ASSERT_EQ(configure_audit(scratch, 0, 0, 0, NRQ_AUDIT_SYNC_NONE),
            int32_t{0});

  // Established session is active authority.
  {
    IpcPair pair;
    login_pair(unique_endpoint("active"), pair);
    ASSERT_EQ(nrq_resilience_authority_check(
                  NRQ_RESILIENCE_DOMAIN_IPC_SESSION, pair.client_session),
              0);
    ASSERT_EQ(nrq_resilience_authority_check(
                  NRQ_RESILIENCE_DOMAIN_IPC_SESSION, pair.server_session),
              0);
    close_pair(pair);
  }
  // Locally closed session is no longer usable authority.
  {
    IpcPair pair;
    login_pair(unique_endpoint("closed"), pair);
    ASSERT_EQ(nrq_ipc_session_close(pair.client_session), 0);
    ASSERT_EQ(nrq_resilience_authority_check(
                  NRQ_RESILIENCE_DOMAIN_IPC_SESSION, pair.client_session),
              -NRQ_RESILIENCE_ERR_STATE);
    close_pair(pair);
  }
  // Revoked session is reported as revoked, not merely closed.
  {
    IpcPair pair;
    login_pair(unique_endpoint("revoked"), pair);
    ASSERT_EQ(nrq_ipc_session_revoke(pair.client_session), 0);
    ASSERT_EQ(nrq_resilience_authority_check(
                  NRQ_RESILIENCE_DOMAIN_IPC_SESSION, pair.client_session),
              -NRQ_RESILIENCE_ERR_REVOKED);
    close_pair(pair);
  }
  // Peer close is observed and refused.
  {
    IpcPair pair;
    login_pair(unique_endpoint("peer"), pair);
    ASSERT_EQ(nrq_ipc_session_revoke(pair.server_session), 0);
    uint8_t* data = nullptr;
    std::size_t len = 0;
    ASSERT_EQ(nrq_ipc_session_receive(pair.client_session, &data, &len, 2000),
              -NRQ_IPC_ERR_CLOSED);
    nrq_ipc_free(data);
    ASSERT_EQ(nrq_resilience_authority_check(
                  NRQ_RESILIENCE_DOMAIN_IPC_SESSION, pair.client_session),
              -NRQ_RESILIENCE_ERR_STATE);
    close_pair(pair);
  }
  // Expired session is reported independently of generic closure.
  {
    IpcPair pair;
    login_pair(unique_endpoint("expired"), pair, 100);
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
    ASSERT_EQ(nrq_resilience_authority_check(
                  NRQ_RESILIENCE_DOMAIN_IPC_SESSION, pair.client_session),
              -NRQ_RESILIENCE_ERR_EXPIRED);
    close_pair(pair);
  }
  // A failed rekey timeout terminates the session as failed.
  {
    IpcPair pair;
    login_pair(unique_endpoint("failed"), pair);
    ASSERT_NE(nrq_ipc_session_rotate_keys(pair.client_session, 30), 0);
    uint32_t flags = 0;
    ASSERT_EQ(nrq_ipc_session_status(pair.client_session, &flags, nullptr,
                                     nullptr, nullptr, nullptr),
              0);
    ASSERT_NE(flags & NRQ_IPC_STATUS_FAILED, 0u);
    ASSERT_EQ(nrq_resilience_authority_check(
                  NRQ_RESILIENCE_DOMAIN_IPC_SESSION, pair.client_session),
              -NRQ_RESILIENCE_ERR_STATE);
    close_pair(pair);
  }
  // Invalid handle is rejected without dereferencing arbitrary memory.
  {
    alignas(16) unsigned char bogus[512] = {};
    ASSERT_EQ(nrq_resilience_authority_check(
                  NRQ_RESILIENCE_DOMAIN_IPC_SESSION, bogus),
              -NRQ_RESILIENCE_ERR_INVALID);
  }

  std::vector<std::string> lines = event_lines(scratch, kAuthorityEvent);
  ASSERT_EQ(lines.size(), std::size_t{6});
  for (const std::string& line : lines) {
    EXPECT_TRUE(line.find("\"resource\":\"sha256:" +
                          sha256_hex("ipc_session") + "\"") !=
                std::string::npos);
  }
  ASSERT_TRUE(read_text(scratch.log()).find("\"resource\":\"ipc_session\"") ==
              std::string::npos);
  reset_audit(scratch);
}

TEST(ResilienceAuthorityTest, SuccessfulChecksDoNotEmitAuditEvents) {
  AuditScratch scratch;
  ASSERT_EQ(configure_audit(scratch, 0), int32_t{0});

  // Create live authority while the healthy sink is already configured so
  // setup events are recorded normally and do not increment dropped counters.
  void* cap = nullptr;
  ASSERT_EQ(nrq_cap_bind("ipc.listen", "res://quiet", -1, &cap), 0);
  void* key = make_key(-1);
  IpcPair pair;
  login_pair(unique_endpoint("quiet"), pair);

  uint64_t records_before = 0;
  ASSERT_EQ(nrq_audit_status_scalars(nullptr, &records_before, nullptr,
                                     nullptr, nullptr, nullptr, nullptr),
            NRQ_AUDIT_OK);

  ASSERT_EQ(nrq_resilience_authority_check(
                NRQ_RESILIENCE_DOMAIN_CAPABILITY, cap),
            0);
  ASSERT_EQ(nrq_resilience_authority_check(NRQ_RESILIENCE_DOMAIN_CRYPTO_KEY,
                                           key),
            0);
  ASSERT_EQ(nrq_resilience_authority_check(
                NRQ_RESILIENCE_DOMAIN_IPC_SESSION, pair.client_session),
            0);
  ASSERT_EQ(nrq_resilience_authority_check(NRQ_RESILIENCE_DOMAIN_AUDIT,
                                           nullptr),
            0);

  uint64_t records_after = 0;
  ASSERT_EQ(nrq_audit_status_scalars(nullptr, &records_after, nullptr,
                                     nullptr, nullptr, nullptr, nullptr),
            NRQ_AUDIT_OK);
  ASSERT_EQ(records_after, records_before);
  ASSERT_TRUE(event_lines(scratch, kAuthorityEvent).empty());

  close_pair(pair);
  ASSERT_EQ(nrq_crypto_key_destroy(key), NRQ_CRYPTO_OK);
  ASSERT_EQ(nrq_cap_release(cap), 0);
  reset_audit(scratch);
}

TEST(ResilienceAuthorityTest, AuditAuthorityStates) {
  AuditScratch scratch;
  // Healthy configured sinks are active authority in normal and required
  // modes. This must run before any dropped-audit event occurs in-process,
  // because the S5 dropped-mandatory counter is cumulative.
  ASSERT_EQ(configure_audit(scratch, 0), int32_t{0});
  ASSERT_EQ(nrq_resilience_authority_check(NRQ_RESILIENCE_DOMAIN_AUDIT,
                                           nullptr),
            0);
  ASSERT_EQ(configure_audit(scratch, 1), int32_t{0});
  ASSERT_EQ(nrq_resilience_authority_check(NRQ_RESILIENCE_DOMAIN_AUDIT,
                                           nullptr),
            0);
  // Required-mode delivery failure blocks the authority check itself.
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_resilience_authority_check(NRQ_RESILIENCE_DOMAIN_AUDIT,
                                           nullptr),
            -NRQ_RESILIENCE_ERR_AUDIT);

  // Closed/unconfigured non-required audit is unavailable.
  reset_audit(scratch);
  ASSERT_EQ(nrq_resilience_authority_check(NRQ_RESILIENCE_DOMAIN_AUDIT,
                                           nullptr),
            -NRQ_RESILIENCE_ERR_UNAVAILABLE);

  // A configured sink that hits backpressure becomes degraded and cannot
  // vouch for audit authority. Use a fresh log so configure starts from zero
  // active records; max_records=1 with no archives then forces backpressure.
  {
    AuditScratch degraded;
    ASSERT_EQ(configure_audit(degraded, 0, 1, 0), int32_t{0});
    ASSERT_EQ(nrq_resilience_authority_check(NRQ_RESILIENCE_DOMAIN_SECRET,
                                             nullptr),
              -NRQ_RESILIENCE_ERR_UNSUPPORTED);
    ASSERT_EQ(nrq_resilience_authority_check(NRQ_RESILIENCE_DOMAIN_SECRET,
                                             nullptr),
              -NRQ_RESILIENCE_ERR_UNSUPPORTED);
    uint32_t flags = 0;
    uint64_t dropped_mandatory = 0;
    int32_t last_error = 0;
    ASSERT_EQ(nrq_audit_status_scalars(&flags, nullptr, &dropped_mandatory,
                                       nullptr, &last_error, nullptr, nullptr),
              NRQ_AUDIT_OK);
    ASSERT_NE(flags & NRQ_AUDIT_STATUS_DEGRADED, 0u);
    ASSERT_TRUE(dropped_mandatory > 0u);
    ASSERT_NE(last_error, int32_t{NRQ_AUDIT_OK});
    ASSERT_EQ(nrq_resilience_authority_check(NRQ_RESILIENCE_DOMAIN_AUDIT,
                                             nullptr),
              -NRQ_RESILIENCE_ERR_AUDIT);
    reset_audit(degraded);
  }
  reset_audit(scratch);
}

TEST(ResilienceAuthorityTest, SecretAndIsolationDenialsAuditWithoutPayload) {
  AuditScratch scratch;
  ASSERT_EQ(configure_audit(scratch, 0), int32_t{0});

  ASSERT_EQ(nrq_resilience_authority_check(NRQ_RESILIENCE_DOMAIN_SECRET,
                                           nullptr),
            -NRQ_RESILIENCE_ERR_UNSUPPORTED);
  ASSERT_EQ(nrq_resilience_authority_check(NRQ_RESILIENCE_DOMAIN_ISOLATION,
                                           nullptr),
            -NRQ_RESILIENCE_ERR_UNSUPPORTED);

  std::vector<std::string> lines = event_lines(scratch, kAuthorityEvent);
  ASSERT_EQ(lines.size(), std::size_t{2});
  expect_denial_line(lines[0], "secret", -NRQ_RESILIENCE_ERR_UNSUPPORTED);
  expect_denial_line(lines[1], "isolation", -NRQ_RESILIENCE_ERR_UNSUPPORTED);
  const std::string raw = read_text(scratch.log());
  ASSERT_TRUE(raw.find("\"resource\":\"secret\"") == std::string::npos);
  ASSERT_TRUE(raw.find("\"resource\":\"isolation\"") == std::string::npos);
  reset_audit(scratch);
}

TEST(ResilienceAuthorityTest, RequiredAuditFailureBlocksAllDenials) {
  AuditScratch scratch;
  reset_audit(scratch);

  void* expired_cap = nullptr;
  ASSERT_EQ(nrq_cap_bind("ipc.listen", "res://required", 0, &expired_cap), 0);
  void* revoked_key = make_key(-1);
  ASSERT_EQ(nrq_crypto_key_revoke(revoked_key), NRQ_CRYPTO_OK);

  ASSERT_EQ(configure_audit(scratch, 1), int32_t{0});
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);

  ASSERT_EQ(nrq_resilience_authority_check(
                NRQ_RESILIENCE_DOMAIN_CAPABILITY, expired_cap),
            -NRQ_RESILIENCE_ERR_AUDIT);
  ASSERT_EQ(nrq_resilience_authority_check(NRQ_RESILIENCE_DOMAIN_CRYPTO_KEY,
                                           revoked_key),
            -NRQ_RESILIENCE_ERR_AUDIT);
  ASSERT_EQ(nrq_resilience_authority_check(NRQ_RESILIENCE_DOMAIN_SECRET,
                                           nullptr),
            -NRQ_RESILIENCE_ERR_AUDIT);
  ASSERT_EQ(nrq_resilience_authority_check(NRQ_RESILIENCE_DOMAIN_ISOLATION,
                                           nullptr),
            -NRQ_RESILIENCE_ERR_AUDIT);
  ASSERT_EQ(nrq_resilience_authority_check(NRQ_RESILIENCE_DOMAIN_AUDIT,
                                           nullptr),
            -NRQ_RESILIENCE_ERR_AUDIT);

  // Clear required mode before cleanup: release/destroy also fail closed while
  // required delivery is broken.
  reset_audit(scratch);
  ASSERT_EQ(nrq_cap_release(expired_cap), 0);
  ASSERT_EQ(nrq_crypto_key_destroy(revoked_key), NRQ_CRYPTO_OK);
}

TEST(ResilienceAuthorityTest, SupervisorRequiredAuditFailureBlocksRestart) {
  AuditScratch scratch;
  reset_audit(scratch);
  g_supervisor_factory_calls.store(0);
  nrq_scheduler_shutdown();
  nrq_scheduler_configure(1, 0);

  NrqSupervisionPolicy policy{};
  policy.struct_size = sizeof(policy);
  policy.flags = NRQ_RESILIENCE_SUPERVISE_RESTART_ON_FAILURE |
                 NRQ_RESILIENCE_SUPERVISE_RESTART_IDEMPOTENT;
  policy.max_children = 2;
  policy.max_restarts_per_child = 2;
  policy.max_total_restarts = 2;
  void* supervisor = nullptr;
  ASSERT_EQ(nrq_supervisor_create(&policy, supervisor_audit_factory, nullptr,
                                  &supervisor),
            0);
  ASSERT_NE(supervisor, nullptr);

  SupervisorAuditFrame frame{7};
  void* task = nrq_task_spawn(&frame, sizeof(frame),
                              supervisor_audit_fail_step,
                              NRQ_TASK_POOL_CPU);
  ASSERT_NE(task, nullptr);
  ASSERT_EQ(nrq_supervisor_add_task(supervisor, task), 0);

  // Break required audit delivery before the failing child is observed. The
  // restart event cannot be audited, so the factory must not be called.
  ASSERT_EQ(configure_audit(scratch, 1), int32_t{0});
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);

  ASSERT_EQ(nrq_supervisor_wait(supervisor, 2000),
            -NRQ_RESILIENCE_ERR_AUDIT);
  ASSERT_EQ(g_supervisor_factory_calls.load(std::memory_order_relaxed), 0);
  NrqSupervisorStatus status{};
  status.struct_size = sizeof(status);
  ASSERT_EQ(nrq_supervisor_status(supervisor, &status), 0);
  ASSERT_EQ(status.outcome,
            uint32_t{NRQ_RESILIENCE_SUPERVISOR_OUTCOME_GAVE_UP});
  ASSERT_EQ(status.total_restarts, uint32_t{0});
  ASSERT_EQ(status.restarts_refused, uint32_t{1});
  ASSERT_EQ(status.active_children, uint32_t{0});
  ASSERT_EQ(status.last_error, -NRQ_RESILIENCE_ERR_AUDIT);

  // Shutdown cleanup is still allowed while required audit is broken.
  ASSERT_EQ(nrq_supervisor_shutdown(supervisor, 200), 0);
  reset_audit(scratch);
  ASSERT_EQ(nrq_supervisor_destroy(supervisor), 0);
  nrq_task_release(task);
  nrq_scheduler_shutdown();
}
