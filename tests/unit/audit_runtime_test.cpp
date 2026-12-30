#include "test_harness.h"

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "nirqoba/runtime/audit.h"

namespace {

std::atomic<int> g_audit_counter{0};

std::string unique_dir(const char* tag) {
  const auto base = std::filesystem::temp_directory_path();
  const std::string name = std::string("nrq_audit_") + tag + "_" +
                           std::to_string(static_cast<long long>(
                               std::hash<std::string>{}(
                                   std::to_string(g_audit_counter.fetch_add(1))))) +
                           "_" + std::to_string(std::rand());
  std::filesystem::path dir = base / name;
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);
  std::filesystem::create_directories(dir, ec);
  return dir.string();
}

class AuditDir {
 public:
  explicit AuditDir(const char* tag) : dir_(unique_dir(tag)) {}
  ~AuditDir() {
    nrq_audit_shutdown();
    std::error_code ec;
    std::filesystem::remove_all(dir_, ec);
  }
  std::string path(const std::string& name) const {
    return (std::filesystem::path(dir_) / name).string();
  }
  std::string log() const { return path("audit.log"); }
  std::string anchor() const { return path("anchor.json"); }

 private:
  std::string dir_;
};

std::vector<uint8_t> key_bytes(uint8_t seed) {
  std::vector<uint8_t> key(32);
  for (std::size_t i = 0; i < key.size(); ++i) {
    key[i] = static_cast<uint8_t>((seed + i * 17) & 0xff);
  }
  return key;
}

std::string read_text(const std::string& path) {
  std::ifstream input(path, std::ios::binary);
  std::ostringstream out;
  out << input.rdbuf();
  return out.str();
}

void write_text(const std::string& path, const std::string& text) {
  std::ofstream output(path, std::ios::binary | std::ios::trunc);
  output << text;
}

void append_text(const std::string& path, const std::string& text) {
  std::ofstream output(path, std::ios::binary | std::ios::app);
  output << text;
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

int32_t configure(const AuditDir& dir, uint8_t record_seed = 1,
                  uint8_t anchor_seed = 101, int64_t max_records = 0,
                  int32_t max_archives = 0, bool with_anchor = true,
                  int32_t required = 0) {
  const auto record_key = key_bytes(record_seed);
  const auto anchor_key = key_bytes(anchor_seed);
  return nrq_audit_configure(
      dir.log().c_str(), record_key.data(), record_key.size(),
      with_anchor ? anchor_key.data() : nullptr,
      with_anchor ? anchor_key.size() : 0,
      with_anchor ? dir.anchor().c_str() : nullptr, max_records, max_archives,
      NRQ_AUDIT_SYNC_DURABLE, required);
}

int32_t emit(const char* event, const char* resource = "") {
  return nrq_audit_emit_application(event, "info", "app.test", "app.op",
                                    resource, "corr1");
}

NrqAuditStatus status() {
  NrqAuditStatus out{};
  nrq_audit_status(&out);
  return out;
}

NrqAuditVerification verify() {
  NrqAuditVerification out{};
  nrq_audit_verify(&out);
  return out;
}

}  // namespace

TEST(AuditRuntimeTest, ConfigureEmitVerifyAndRedactResource) {
  AuditDir dir("basic");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.alpha", "/secret/path/private.txt"), NRQ_AUDIT_OK);
  const NrqAuditStatus st = status();
  ASSERT_EQ(st.records, 2u);
  ASSERT_TRUE((st.flags & NRQ_AUDIT_STATUS_CONFIGURED) != 0);
  ASSERT_TRUE((st.flags & NRQ_AUDIT_STATUS_ANCHORED) != 0);
  const std::string raw = read_text(dir.log());
  ASSERT_TRUE(raw.find("app.alpha") != std::string::npos);
  ASSERT_TRUE(raw.find("/secret/path/private.txt") == std::string::npos);
  ASSERT_TRUE(raw.find("\"resource\":\"sha256:") != std::string::npos);
  const NrqAuditVerification v = verify();
  ASSERT_EQ(v.status, NRQ_AUDIT_OK);
  ASSERT_EQ(v.records, 2u);
  ASSERT_EQ(v.first_seq, 1u);
  ASSERT_EQ(v.last_seq, 2u);
  ASSERT_TRUE((v.flags & NRQ_AUDIT_VERIFY_ANCHORED) != 0);
}

TEST(AuditRuntimeTest, ApplicationCannotForgeRuntimeEvents) {
  AuditDir dir("forge");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("audit.init"), NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(emit("capability.bind"), NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(emit("app.BadUpper"), NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(emit("app.good"), NRQ_AUDIT_OK);
  ASSERT_EQ(verify().status, NRQ_AUDIT_OK);
  const std::string raw = read_text(dir.log());
  ASSERT_TRUE(raw.find("\"origin\":\"application\"") != std::string::npos);
  ASSERT_TRUE(raw.find("\"component\":\"capability\"") == std::string::npos);
}

TEST(AuditRuntimeTest, ModificationDetected) {
  AuditDir dir("modify");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.one"), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.two"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  auto lines = split_lines(read_text(dir.log()));
  ASSERT_TRUE(lines.size() >= 3u);
  ASSERT_TRUE(lines[2].find("app.two") != std::string::npos);
  lines[2].replace(lines[2].find("app.two"), 7, "app.zzz");
  std::string tampered;
  for (const auto& line : lines) tampered += line + "\n";
  write_text(dir.log(), tampered);
  const NrqAuditVerification v = verify();
  ASSERT_EQ(v.status, NRQ_AUDIT_ERR_INTEGRITY);
  ASSERT_EQ(v.failure_seq, 3u);
  ASSERT_EQ(std::string(v.failure_reason), "tamper");
}

TEST(AuditRuntimeTest, DeletionAndReorderingDetected) {
  AuditDir dir("chain");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.first"), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.second"), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.third"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  const auto lines = split_lines(read_text(dir.log()));
  ASSERT_TRUE(lines.size() >= 4u);
  std::string deleted;
  for (std::size_t i = 0; i < lines.size(); ++i) {
    if (i == 2) continue;
    deleted += lines[i] + "\n";
  }
  write_text(dir.log(), deleted);
  const NrqAuditVerification v = verify();
  ASSERT_EQ(v.status, NRQ_AUDIT_ERR_INTEGRITY);
  ASSERT_EQ(std::string(v.failure_reason), "chain");

  std::string reordered;
  for (std::size_t i = 0; i < lines.size(); ++i) {
    std::size_t index = i;
    if (i == 2) index = 3;
    if (i == 3) index = 2;
    reordered += lines[index] + "\n";
  }
  write_text(dir.log(), reordered);
  ASSERT_EQ(verify().status, NRQ_AUDIT_ERR_INTEGRITY);
}

TEST(AuditRuntimeTest, KeyRotationKeepsHistoryVerifiable) {
  AuditDir dir("rotate_key");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.before"), NRQ_AUDIT_OK);
  const auto second = key_bytes(2);
  ASSERT_EQ(nrq_audit_rotate_key(second.data(), second.size()), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.after"), NRQ_AUDIT_OK);
  const NrqAuditVerification v = verify();
  ASSERT_EQ(v.status, NRQ_AUDIT_OK);
  ASSERT_EQ(v.records, 3u);
  const std::string raw = read_text(dir.log());
  ASSERT_TRUE(raw.find("\"key_id\":\"rk-") != std::string::npos);
  ASSERT_TRUE(raw.find("\"scheme\":\"hmac-sha256-v1\"") != std::string::npos);
}

TEST(AuditRuntimeTest, CheckpointRollbackAndReplacementDetected) {
  AuditDir dir("rollback");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.one"), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.two"), NRQ_AUDIT_OK);
  const std::string old_bytes = read_text(dir.log());
  ASSERT_EQ(emit("app.three"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_checkpoint(), NRQ_AUDIT_OK);
  ASSERT_EQ(verify().status, NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  write_text(dir.log(), old_bytes);
  const NrqAuditVerification rolled = verify();
  ASSERT_EQ(rolled.status, NRQ_AUDIT_ERR_ROLLBACK);
  ASSERT_EQ(std::string(rolled.failure_reason), "rollback");
  ASSERT_TRUE(configure(dir) != NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, TornTailRecoveredAndChainContinues) {
  AuditDir dir("recovery");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.one"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  append_text(dir.log(), "{\"body\":{\"v\":1,\"id\":\"partial");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  const NrqAuditStatus st = status();
  ASSERT_TRUE((st.flags & NRQ_AUDIT_STATUS_RECOVERED_TAIL) != 0);
  ASSERT_EQ(verify().status, NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.two"), NRQ_AUDIT_OK);
  ASSERT_EQ(verify().status, NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, RotationPreservesVerification) {
  AuditDir dir("rotation");
  ASSERT_EQ(configure(dir, 1, 101, 3, 64), NRQ_AUDIT_OK);
  for (int i = 0; i < 6; ++i) {
    ASSERT_EQ(emit("app.rotate"), NRQ_AUDIT_OK);
  }
  ASSERT_TRUE(std::filesystem::exists(dir.log() + ".1"));
  const NrqAuditVerification v = verify();
  ASSERT_EQ(v.status, NRQ_AUDIT_OK);
  ASSERT_TRUE((v.flags & NRQ_AUDIT_VERIFY_ANCHORED) != 0);
}

TEST(AuditRuntimeTest, RetentionDeletionIsDetectableGap) {
  AuditDir dir("retention");
  ASSERT_EQ(configure(dir, 1, 101, 2, 1), NRQ_AUDIT_OK);
  for (int i = 0; i < 8; ++i) {
    ASSERT_EQ(emit("app.retain"), NRQ_AUDIT_OK);
  }
  ASSERT_TRUE(std::filesystem::exists(dir.log() + ".1"));
  ASSERT_FALSE(std::filesystem::exists(dir.log() + ".2"));
  const NrqAuditVerification v = verify();
  ASSERT_EQ(v.status, NRQ_AUDIT_ERR_TRUNCATED);
}

TEST(AuditRuntimeTest, BackpressureIsExplicit) {
  AuditDir dir("backpressure");
  ASSERT_EQ(configure(dir, 1, 101, 2, 0), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.one"), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.two"), NRQ_AUDIT_ERR_BACKPRESSURE);
  const NrqAuditStatus st = status();
  ASSERT_TRUE((st.flags & NRQ_AUDIT_STATUS_DEGRADED) != 0);
  ASSERT_TRUE(st.dropped_optional >= 1u);
  ASSERT_EQ(st.last_error, NRQ_AUDIT_ERR_BACKPRESSURE);
  ASSERT_EQ(verify().status, NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, UnsupportedVersionRejected) {
  AuditDir dir("version");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  const std::string raw = read_text(dir.log());
  std::string future = raw;
  const std::size_t pos = future.find("\"v\":1");
  ASSERT_TRUE(pos != std::string::npos);
  future.replace(pos, 5, "\"v\":2");
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  write_text(dir.log(), future);
  ASSERT_EQ(configure(dir), NRQ_AUDIT_ERR_VERSION);
}

TEST(AuditRuntimeTest, ShutdownClosesSink) {
  AuditDir dir("shutdown");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.after"), NRQ_AUDIT_ERR_CLOSED);
  ASSERT_EQ(verify().status, NRQ_AUDIT_OK);
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.reopened"), NRQ_AUDIT_OK);
  ASSERT_EQ(verify().status, NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, ExportAndStandaloneCheckpointVerify) {
  AuditDir dir("checkpoint");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.one"), NRQ_AUDIT_OK);
  const std::string exported = dir.path("export.json");
  ASSERT_EQ(nrq_audit_export_checkpoint(exported.c_str()), NRQ_AUDIT_OK);
  const auto anchor_key = key_bytes(101);
  NrqAuditCheckpointInfo info{};
  ASSERT_EQ(nrq_audit_verify_checkpoint(exported.c_str(), anchor_key.data(),
                                        anchor_key.size(), &info),
            NRQ_AUDIT_OK);
  ASSERT_EQ(info.status, NRQ_AUDIT_OK);
  ASSERT_EQ(info.seq, 2u);
  std::string tampered = read_text(exported);
  const auto pos = tampered.find("\"seq\":2");
  ASSERT_TRUE(pos != std::string::npos);
  tampered.replace(pos, 7, "\"seq\":3");
  write_text(exported, tampered);
  ASSERT_EQ(nrq_audit_verify_checkpoint(exported.c_str(), anchor_key.data(),
                                        anchor_key.size(), &info),
            NRQ_AUDIT_ERR_INTEGRITY);
}
