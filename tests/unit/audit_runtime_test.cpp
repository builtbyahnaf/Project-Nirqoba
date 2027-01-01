#include "test_harness.h"

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "audit_internal.h"
#include "audit_schema.h"
#include "audit_storage.h"
#include "nirqoba/runtime/audit.h"

#ifdef _WIN32
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <windows.h>
#endif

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

#ifdef _WIN32
bool set_readonly_attribute(const std::string& path, bool readonly) {
  const int length = MultiByteToWideChar(
      CP_UTF8, 0, path.c_str(), static_cast<int>(path.size()), nullptr, 0);
  if (length <= 0) return false;
  std::wstring wide(static_cast<std::size_t>(length), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, path.c_str(),
                      static_cast<int>(path.size()), wide.data(), length);
  const DWORD attributes = GetFileAttributesW(wide.c_str());
  if (attributes == INVALID_FILE_ATTRIBUTES) return false;
  DWORD updated = attributes;
  if (readonly) {
    updated |= FILE_ATTRIBUTE_READONLY;
  } else {
    updated &= ~static_cast<DWORD>(FILE_ATTRIBUTE_READONLY);
  }
  return SetFileAttributesW(wide.c_str(), updated) != 0;
}
#endif

}  // namespace

TEST(AuditRuntimeTest, CompilerEmitUnconfiguredAndInvalidInput) {
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
  const NrqAuditStatus unconfigured = status();
  ASSERT_TRUE((unconfigured.flags & NRQ_AUDIT_STATUS_CONFIGURED) == 0);
  // A fresh process with no sink reports NOT_CONFIGURED; a sink previously
  // shut down in this process reports CLOSED. Neither silently accepts the
  // event or writes a record.
  const int32_t expected_unconfigured =
      (unconfigured.flags & NRQ_AUDIT_STATUS_CLOSED) != 0
          ? NRQ_AUDIT_ERR_CLOSED
          : NRQ_AUDIT_ERR_NOT_CONFIGURED;
  ASSERT_EQ(nrq_audit_emit_compiler_event(
                "compiler.provenance_recorded", "success",
                "provenance_written", "compiler.provenance", "/tmp/x", "c1",
                7),
            expected_unconfigured);

  AuditDir dir("compiler_invalid");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  const uint64_t records = status().records;
  ASSERT_EQ(nrq_audit_emit_compiler_event(nullptr, "success", "ok", "op",
                                          "", "c1", 0),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_emit_compiler_event("app.smoke", "success", "ok",
                                          "op", "", "c1", 0),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_emit_compiler_event("compiler.not_in_catalog",
                                          "success", "ok", "op", "", "c1",
                                          0),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_emit_compiler_event("compiler.lockfile_verified",
                                          "debug", "ok", "op", "", "c1", 0),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_emit_compiler_event("compiler.lockfile_verified",
                                          "success", "bad reason", "op", "",
                                          "c1", 0),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_emit_compiler_event("compiler.lockfile_verified",
                                          "success", "ok", "op\"quote", "",
                                          "c1", 0),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_emit_compiler_event("compiler.lockfile_verified",
                                          "success", "ok", "op", "", "c1\n",
                                          0),
            NRQ_AUDIT_ERR_INVALID);
  // Rejected compiler events leave the chain untouched.
  ASSERT_EQ(status().records, records);
  ASSERT_EQ(nrq_audit_emit_compiler_event(
                "compiler.lockfile_verified", "success", "lockfile_ok",
                "compiler.lockfile", "", "c2", 0),
            NRQ_AUDIT_OK);
  const NrqAuditVerification verification = verify();
  ASSERT_EQ(verification.status, NRQ_AUDIT_OK);
  ASSERT_EQ(verification.records, records + 1u);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, ApplicationEmitRejectsNullAndInvalidRequiredFields) {
  AuditDir dir("app_validation");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.valid"), NRQ_AUDIT_OK);
  const uint64_t records = status().records;

  ASSERT_EQ(nrq_audit_emit_application(nullptr, "info", "ok", "app.op", "",
                                       "c1"),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_emit_application("app.valid", nullptr, "ok", "app.op",
                                       "", "c1"),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_emit_application("app.valid", "info", nullptr, "app.op",
                                       "", "c1"),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_emit_application("app.valid", "debug", "ok", "app.op",
                                       "", "c1"),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_emit_application("app.", "info", "ok", "app.op", "",
                                       "c1"),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_emit_application("app.BadCase", "info", "ok", "app.op",
                                       "", "c1"),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_emit_application("runtime.init", "info", "ok", "app.op",
                                       "", "c1"),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_emit_application("app.valid", "info", "bad reason",
                                       "app.op", "", "c1"),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_emit_application("app.valid", "info", "ok", "app\"op",
                                       "", "c1"),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_emit_application("app.valid", "info", "ok", "app.op",
                                       "", "corr\n1"),
            NRQ_AUDIT_ERR_INVALID);

  // Rejected application events do not append records or mark the sink
  // degraded, and subsequent valid events continue the same chain.
  const NrqAuditStatus unchanged = status();
  ASSERT_EQ(unchanged.records, records);
  ASSERT_EQ(unchanged.last_error, NRQ_AUDIT_OK);
  ASSERT_FALSE((unchanged.flags & NRQ_AUDIT_STATUS_DEGRADED) != 0);
  ASSERT_EQ(emit("app.valid.two"), NRQ_AUDIT_OK);
  const NrqAuditVerification verification = verify();
  ASSERT_EQ(verification.status, NRQ_AUDIT_OK);
  ASSERT_EQ(verification.records, records + 1u);
  const std::string raw = read_text(dir.log());
  ASSERT_TRUE(raw.find("\"event\":\"app.valid\"") != std::string::npos);
  ASSERT_TRUE(raw.find("app.valid.two") != std::string::npos);
  ASSERT_TRUE(raw.find("BadCase") == std::string::npos);
  ASSERT_TRUE(raw.find("runtime.init") == std::string::npos);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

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

TEST(AuditRuntimeTest, MalformedAndNonCanonicalRecordsRejected) {
  AuditDir dir("malformed");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.one"), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.two"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  const std::string original = read_text(dir.log());
  const auto lines = split_lines(original);
  ASSERT_TRUE(lines.size() >= 4u);

  std::string malformed;
  for (std::size_t i = 0; i < lines.size(); ++i) {
    malformed += (i == 2 ? std::string("{\"body\":not-valid-json}") : lines[i]);
    malformed += "\n";
  }
  write_text(dir.log(), malformed);
  const NrqAuditVerification bad = verify();
  ASSERT_EQ(bad.status, NRQ_AUDIT_ERR_CORRUPT);
  ASSERT_TRUE(std::string(bad.failure_reason) == "malformed" ||
              std::string(bad.failure_reason) == "non_canonical");

  // Reordered fields or inserted whitespace are not accepted as canonical.
  std::string spaced = original;
  const std::size_t pos = spaced.find(",\"seq\":");
  ASSERT_TRUE(pos != std::string::npos);
  spaced.replace(pos, 7, ", \"seq\":");
  write_text(dir.log(), spaced);
  const NrqAuditVerification noncanonical = verify();
  ASSERT_EQ(noncanonical.status, NRQ_AUDIT_ERR_CORRUPT);
  ASSERT_TRUE(std::string(noncanonical.failure_reason) == "malformed" ||
              std::string(noncanonical.failure_reason) == "non_canonical");
}

TEST(AuditRuntimeTest, DuplicateEventIdRejected) {
  AuditDir dir("duplicate");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.one"), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.two"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  const auto lines = split_lines(read_text(dir.log()));
  ASSERT_TRUE(lines.size() >= 4u);
  std::string duplicated;
  for (std::size_t i = 0; i < lines.size(); ++i) {
    duplicated += (i == 2 ? lines[1] : lines[i]);
    duplicated += "\n";
  }
  write_text(dir.log(), duplicated);
  const NrqAuditVerification v = verify();
  ASSERT_EQ(v.status, NRQ_AUDIT_ERR_CORRUPT);
  ASSERT_EQ(std::string(v.failure_reason), "duplicate_id");
}

TEST(AuditRuntimeTest, UnanchoredAndUnavailableAnchorAreExplicit) {
  AuditDir unanchored_dir("unanchored");
  ASSERT_EQ(configure(unanchored_dir, 1, 101, 0, 0, false), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.one"), NRQ_AUDIT_OK);
  const NrqAuditVerification unanchored = verify();
  ASSERT_EQ(unanchored.status, NRQ_AUDIT_OK);
  ASSERT_TRUE((unanchored.flags & NRQ_AUDIT_VERIFY_UNANCHORED) != 0);
  ASSERT_TRUE((unanchored.flags & NRQ_AUDIT_VERIFY_ANCHORED) == 0);
  ASSERT_EQ(nrq_audit_checkpoint(), NRQ_AUDIT_ERR_CONFIG);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);

  AuditDir missing_dir("missing_anchor");
  ASSERT_EQ(configure(missing_dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.one"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  std::error_code ec;
  std::filesystem::remove(missing_dir.anchor(), ec);
  ASSERT_FALSE(std::filesystem::exists(missing_dir.anchor()));
  const NrqAuditVerification lost = verify();
  ASSERT_EQ(lost.status, NRQ_AUDIT_OK);
  ASSERT_TRUE((lost.flags & NRQ_AUDIT_VERIFY_UNANCHORED) != 0);
  // Reconfiguring honest local state regenerates the missing anchor while the
  // reduced-guarantee status remains observable through the configuration.
  ASSERT_EQ(configure(missing_dir), NRQ_AUDIT_OK);
  ASSERT_TRUE(std::filesystem::exists(missing_dir.anchor()));
  const NrqAuditVerification restored = verify();
  ASSERT_EQ(restored.status, NRQ_AUDIT_OK);
  ASSERT_TRUE((restored.flags & NRQ_AUDIT_VERIFY_ANCHORED) != 0);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, AnchorDetectsTruncationAndLogReplacement) {
  AuditDir dir("truncated");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.one"), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.two"), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.three"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_checkpoint(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  auto lines = split_lines(read_text(dir.log()));
  ASSERT_TRUE(lines.size() >= 5u);
  std::string truncated;
  for (std::size_t i = 1; i < lines.size(); ++i) {
    truncated += lines[i] + "\n";
  }
  write_text(dir.log(), truncated);
  const NrqAuditVerification cut = verify();
  ASSERT_EQ(cut.status, NRQ_AUDIT_ERR_TRUNCATED);
  ASSERT_TRUE(std::string(cut.failure_reason) == "missing_prefix" ||
              std::string(cut.failure_reason) == "anchor_prefix_missing");
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);

  AuditDir other("replacement");
  ASSERT_EQ(configure(other), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.other"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);

  AuditDir target("replaced");
  ASSERT_EQ(configure(target), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.target"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_checkpoint(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  write_text(target.log(), read_text(other.log()));
  const NrqAuditVerification replaced = verify();
  ASSERT_EQ(replaced.status, NRQ_AUDIT_ERR_INTEGRITY);
  ASSERT_EQ(std::string(replaced.failure_reason), "anchor_log_id");
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, KeyForgetBlocksEmitAndVerifyUntilReconfigured) {
  AuditDir dir("forget");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.before"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.after"), NRQ_AUDIT_ERR_KEY);
  const NrqAuditVerification keyless = verify();
  ASSERT_EQ(keyless.status, NRQ_AUDIT_ERR_KEY);
  ASSERT_TRUE(std::string(keyless.failure_reason) == "unknown_key" ||
              std::string(keyless.failure_reason) == "unknown_anchor_key");
  // Reconfiguring with the same key restores continuity and verification.
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(verify().status, NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.again"), NRQ_AUDIT_OK);
  ASSERT_EQ(verify().status, NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, RequiredModeSurfacesTrustedDeliveryFailure) {
  AuditDir dir("required");
  ASSERT_EQ(configure(dir, 1, 101, 0, 0, true, 1), NRQ_AUDIT_OK);
  const int32_t recorded = nirq::audit::emit_trusted(
      nirq::audit::Component::Runtime, "runtime.init", "success",
      "process_start", "runtime.init", nullptr, nullptr, nullptr);
  ASSERT_EQ(recorded, NRQ_AUDIT_OK);
  ASSERT_FALSE(nirq::audit::delivery_required_failure(recorded));
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  const int32_t closed = nirq::audit::emit_trusted(
      nirq::audit::Component::Runtime, "runtime.init", "success",
      "process_start", "runtime.init", nullptr, nullptr, nullptr);
  ASSERT_TRUE(closed != NRQ_AUDIT_OK);
  ASSERT_TRUE(nirq::audit::delivery_required_failure(closed));
  // Reset required mode to keep global test state clean for later cases.
  ASSERT_EQ(configure(dir, 1, 101, 0, 0, true, 0), NRQ_AUDIT_OK);
  const int32_t unblocked = nirq::audit::emit_trusted(
      nirq::audit::Component::Runtime, "runtime.init", "success",
      "process_start", "runtime.init", nullptr, nullptr, nullptr);
  ASSERT_EQ(unblocked, NRQ_AUDIT_OK);
  ASSERT_FALSE(nirq::audit::delivery_required_failure(unblocked));
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, ConcurrentEmitsProduceOneValidChain) {
  AuditDir dir("concurrent");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  constexpr int kThreads = 4;
  constexpr int kPerThread = 20;
  std::atomic<int> failures{0};
  std::vector<std::thread> workers;
  for (int t = 0; t < kThreads; ++t) {
    workers.emplace_back([t, &failures]() {
      for (int i = 0; i < kPerThread; ++i) {
        const int32_t status = emit("app.concurrent", "");
        if (status != NRQ_AUDIT_OK) failures.fetch_add(1);
      }
    });
  }
  for (auto& worker : workers) worker.join();
  ASSERT_EQ(failures.load(), 0);
  const NrqAuditStatus st = status();
  ASSERT_EQ(st.records, static_cast<uint64_t>(1 + kThreads * kPerThread));
  const NrqAuditVerification v = verify();
  ASSERT_EQ(v.status, NRQ_AUDIT_OK);
  ASSERT_EQ(v.records, st.records);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  const NrqAuditVerification closed = verify();
  ASSERT_EQ(closed.status, NRQ_AUDIT_OK);
  // Shutdown appends its own runtime lifecycle record before closing.
  ASSERT_EQ(closed.records, st.records + 1u);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, ControlCharactersAndSecretPayloadsAreRejectedOrHashed) {
  AuditDir dir("injection");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_emit_application("app.safe", "info", "bad\nreason",
                                       "app.op", "", "corr1"),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_emit_application("app.safe", "info", "ok", "app.op",
                                       "resource\"quote-with-newline\nvalue",
                                       "corr1"),
            NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_emit_application("app.safe", "info", "ok", "app.op", "",
                                       "bad\ncorr"),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_emit_application(
                "app.safe", "info", "ok", "app.op",
                "sk_live_SUPER_SECRET_VALUE_0123456789", "corr1"),
            NRQ_AUDIT_OK);
  const std::string raw = read_text(dir.log());
  ASSERT_TRUE(raw.find("SUPER_SECRET_VALUE") == std::string::npos);
  ASSERT_TRUE(raw.find("sk_live_") == std::string::npos);
  ASSERT_TRUE(raw.find("quote-with-newline") == std::string::npos);
  ASSERT_EQ(verify().status, NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, AnchorKeyRotationKeepsCheckpointsVerifiable) {
  AuditDir dir("anchor_rotate");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.before"), NRQ_AUDIT_OK);
  const auto next_anchor = key_bytes(202);
  ASSERT_EQ(nrq_audit_rotate_anchor_key(next_anchor.data(), next_anchor.size()),
            NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.after"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_checkpoint(), NRQ_AUDIT_OK);
  const NrqAuditVerification v = verify();
  ASSERT_EQ(v.status, NRQ_AUDIT_OK);
  ASSERT_TRUE((v.flags & NRQ_AUDIT_VERIFY_ANCHORED) != 0);
  const std::string exported = dir.path("export_rotated.json");
  ASSERT_EQ(nrq_audit_export_checkpoint(exported.c_str()), NRQ_AUDIT_OK);
  NrqAuditCheckpointInfo info{};
  ASSERT_EQ(nrq_audit_verify_checkpoint(exported.c_str(), next_anchor.data(),
                                        next_anchor.size(), &info),
            NRQ_AUDIT_OK);
  const auto old_anchor = key_bytes(101);
  ASSERT_EQ(nrq_audit_verify_checkpoint(exported.c_str(), old_anchor.data(),
                                        old_anchor.size(), &info),
            NRQ_AUDIT_ERR_KEY);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, ExplicitLogRotationContinuesChain) {
  AuditDir dir("explicit_rotate");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.before"), NRQ_AUDIT_OK);
  const uint64_t before = status().seq;
  ASSERT_EQ(nrq_audit_rotate_log(), NRQ_AUDIT_OK);
  ASSERT_TRUE(std::filesystem::exists(dir.log() + ".1"));
  ASSERT_TRUE(read_text(dir.log()).find("audit.rotation") != std::string::npos);
  const NrqAuditStatus rotated = status();
  ASSERT_TRUE(rotated.rotation_count >= 1u);
  ASSERT_EQ(rotated.seq, before + 1u);
  ASSERT_EQ(emit("app.after"), NRQ_AUDIT_OK);
  const NrqAuditVerification v = verify();
  ASSERT_EQ(v.status, NRQ_AUDIT_OK);
  ASSERT_EQ(v.first_seq, 1u);
  ASSERT_EQ(v.last_seq, before + 2u);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_rotate_log(), NRQ_AUDIT_ERR_NOT_CONFIGURED);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, CheckpointInfoTracksConfiguredAnchor) {
  AuditDir unanchored("info_unanchored");
  ASSERT_EQ(configure(unanchored, 1, 101, 0, 0, false), NRQ_AUDIT_OK);
  NrqAuditCheckpointInfo info{};
  ASSERT_EQ(nrq_audit_checkpoint_info(&info), NRQ_AUDIT_ERR_CONFIG);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);

  AuditDir dir("info_anchor");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.one"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_checkpoint(), NRQ_AUDIT_OK);
  const NrqAuditStatus st = status();
  const NrqAuditVerification v = verify();
  ASSERT_EQ(nrq_audit_checkpoint_info(&info), NRQ_AUDIT_OK);
  ASSERT_EQ(info.status, NRQ_AUDIT_OK);
  ASSERT_EQ(info.seq, st.seq);
  ASSERT_EQ(info.seq, v.last_seq);
  ASSERT_EQ(std::string(info.last_mac), std::string(v.last_mac));
  ASSERT_EQ(std::string(info.key_id), std::string(v.key_id));
  ASSERT_EQ(std::string(info.log_id), std::string(st.log_id));
  ASSERT_TRUE(std::string(info.anchor_id).rfind("ak-", 0) == 0);
  ASSERT_TRUE((v.flags & NRQ_AUDIT_VERIFY_ANCHORED) != 0);
  ASSERT_TRUE((v.flags & NRQ_AUDIT_VERIFY_TAIL_AFTER_ANCHOR) == 0);

  // A removed checkpoint is reported explicitly and can be recreated.
  std::error_code ec;
  std::filesystem::remove(dir.anchor(), ec);
  ASSERT_EQ(nrq_audit_checkpoint_info(&info), NRQ_AUDIT_ERR_STORAGE);
  ASSERT_EQ(nrq_audit_checkpoint(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_checkpoint_info(&info), NRQ_AUDIT_OK);
  ASSERT_EQ(info.seq, status().seq);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, ExportedCheckpointDoesNotAdvanceConfiguredAnchor) {
  AuditDir dir("export_anchor");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.one"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_checkpoint(), NRQ_AUDIT_OK);
  const uint64_t anchored_seq = status().anchor_seq;
  ASSERT_TRUE(anchored_seq >= 2u);
  ASSERT_EQ(emit("app.two"), NRQ_AUDIT_OK);
  const std::string exported = dir.path("export.json");
  ASSERT_EQ(nrq_audit_export_checkpoint(exported.c_str()), NRQ_AUDIT_OK);

  const auto anchor_key = key_bytes(101);
  NrqAuditCheckpointInfo exported_info{};
  ASSERT_EQ(nrq_audit_verify_checkpoint(exported.c_str(), anchor_key.data(),
                                        anchor_key.size(), &exported_info),
            NRQ_AUDIT_OK);
  ASSERT_EQ(exported_info.seq, anchored_seq + 1u);

  NrqAuditCheckpointInfo configured_info{};
  ASSERT_EQ(nrq_audit_checkpoint_info(&configured_info), NRQ_AUDIT_OK);
  ASSERT_EQ(configured_info.seq, anchored_seq);
  const NrqAuditVerification v = verify();
  ASSERT_EQ(v.status, NRQ_AUDIT_OK);
  ASSERT_TRUE((v.flags & NRQ_AUDIT_VERIFY_TAIL_AFTER_ANCHOR) != 0);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, HistoricalKeyRegistrationRestoresVerification) {
  AuditDir dir("historic_key");
  const auto old_key = key_bytes(1);
  const auto new_key = key_bytes(2);
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.history"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);

  // Without the historical key the old log cannot be verified.
  ASSERT_EQ(nrq_audit_configure(
                dir.log().c_str(), new_key.data(), new_key.size(), nullptr, 0,
                nullptr, 0, 0, NRQ_AUDIT_SYNC_DURABLE, 0),
            NRQ_AUDIT_ERR_KEY);
  ASSERT_EQ(nrq_audit_register_key(old_key.data(), old_key.size()),
            NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_configure(
                dir.log().c_str(), new_key.data(), new_key.size(), nullptr, 0,
                nullptr, 0, 0, NRQ_AUDIT_SYNC_DURABLE, 0),
            NRQ_AUDIT_OK);
  ASSERT_EQ(verify().status, NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.newkey"), NRQ_AUDIT_OK);
  ASSERT_EQ(verify().status, NRQ_AUDIT_OK);
  const NrqAuditStatus st = status();
  const std::string active_id(st.active_key_id);
  ASSERT_TRUE(active_id.rfind("rk-", 0) == 0);
  ASSERT_TRUE(read_text(dir.log()).find("\"key_id\":\"" + active_id +
                                        "\"") != std::string::npos);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, HistoricalAnchorKeyRegistrationRestoresAnchoring) {
  AuditDir dir("historic_anchor");
  const auto old_record_key = key_bytes(1);
  const auto new_record_key = key_bytes(2);
  const auto new_anchor_key = key_bytes(202);
  const auto old_anchor_key = key_bytes(101);
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.oldanchor"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_checkpoint(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);

  ASSERT_EQ(nrq_audit_register_key(old_record_key.data(),
                                   old_record_key.size()),
            NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_register_anchor_key(old_anchor_key.data(),
                                          old_anchor_key.size()),
            NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_configure(
                dir.log().c_str(), new_record_key.data(),
                new_record_key.size(), new_anchor_key.data(),
                new_anchor_key.size(), dir.anchor().c_str(), 0, 0,
                NRQ_AUDIT_SYNC_DURABLE, 0),
            NRQ_AUDIT_OK);
  const NrqAuditVerification v = verify();
  ASSERT_EQ(v.status, NRQ_AUDIT_OK);
  ASSERT_TRUE((v.flags & NRQ_AUDIT_VERIFY_ANCHORED) != 0);
  ASSERT_EQ(emit("app.newanchor"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_checkpoint(), NRQ_AUDIT_OK);
  NrqAuditCheckpointInfo info{};
  ASSERT_EQ(nrq_audit_checkpoint_info(&info), NRQ_AUDIT_OK);
  ASSERT_EQ(std::string(info.anchor_id),
            nirq::audit::anchor_key_id(new_anchor_key.data(),
                                       new_anchor_key.size()));
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, KeyRegistrationAndRotationValidateState) {
  AuditDir dir("key_validation");
  const auto short_key = key_bytes(1);
  const auto valid_key = key_bytes(9);
  ASSERT_EQ(nrq_audit_register_key(nullptr, 32), NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_register_key(short_key.data(), 15),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_register_key(short_key.data(), 65),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_register_key(valid_key.data(), 32), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_register_anchor_key(nullptr, 32),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_register_anchor_key(short_key.data(), 15),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_register_anchor_key(valid_key.data(), 32), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_rotate_key(valid_key.data(), 32),
            NRQ_AUDIT_ERR_NOT_CONFIGURED);
  ASSERT_EQ(nrq_audit_rotate_anchor_key(valid_key.data(), 32),
            NRQ_AUDIT_ERR_NOT_CONFIGURED);

  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_rotate_key(nullptr, 32), NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_rotate_key(short_key.data(), 15),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_rotate_anchor_key(nullptr, 32),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_rotate_anchor_key(short_key.data(), 15),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);

  AuditDir unanchored("rotate_no_anchor");
  ASSERT_EQ(configure(unanchored, 1, 101, 0, 0, false), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_rotate_anchor_key(valid_key.data(), 32),
            NRQ_AUDIT_ERR_CONFIG);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, MalformedCheckpointsRejectedExplicitly) {
  AuditDir dir("bad_checkpoint");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.one"), NRQ_AUDIT_OK);
  const std::string exported = dir.path("export.json");
  ASSERT_EQ(nrq_audit_export_checkpoint(exported.c_str()), NRQ_AUDIT_OK);
  const auto anchor_key = key_bytes(101);
  NrqAuditCheckpointInfo info{};

  // Invalid arguments and missing files fail without touching the log.
  ASSERT_EQ(nrq_audit_verify_checkpoint(nullptr, anchor_key.data(),
                                        anchor_key.size(), &info),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_verify_checkpoint("", anchor_key.data(),
                                        anchor_key.size(), &info),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_verify_checkpoint(dir.path("absent.json").c_str(),
                                        anchor_key.data(), anchor_key.size(),
                                        &info),
            NRQ_AUDIT_ERR_STORAGE);
  ASSERT_EQ(info.status, NRQ_AUDIT_ERR_STORAGE);
  ASSERT_EQ(nrq_audit_verify_checkpoint(exported.c_str(), nullptr, 0, &info),
            NRQ_AUDIT_ERR_KEY);
  ASSERT_EQ(info.status, NRQ_AUDIT_ERR_KEY);
  const auto short_key = key_bytes(1);
  ASSERT_EQ(nrq_audit_verify_checkpoint(exported.c_str(), short_key.data(), 15,
                                        &info),
            NRQ_AUDIT_ERR_KEY);
  const auto wrong_key = key_bytes(201);
  ASSERT_EQ(nrq_audit_verify_checkpoint(exported.c_str(), wrong_key.data(),
                                        wrong_key.size(), &info),
            NRQ_AUDIT_ERR_KEY);
  ASSERT_EQ(info.status, NRQ_AUDIT_ERR_KEY);

  const std::string valid = read_text(exported);
  const auto expect_integrity = [&](const std::string& text) {
    write_text(exported, text);
    ASSERT_EQ(nrq_audit_verify_checkpoint(exported.c_str(),
                                          anchor_key.data(),
                                          anchor_key.size(), &info),
              NRQ_AUDIT_ERR_INTEGRITY);
    ASSERT_EQ(info.status, NRQ_AUDIT_ERR_INTEGRITY);
  };
  expect_integrity("");
  expect_integrity(valid.substr(0, valid.size() / 2));
  expect_integrity(valid + " ");
  expect_integrity(valid + "\n\n");
  std::string future = valid;
  const auto version_pos = future.find("\"v\":1");
  ASSERT_TRUE(version_pos != std::string::npos);
  future.replace(version_pos, 5, "\"v\":2");
  expect_integrity(future);
  std::string bad_anchor_id = valid;
  const auto anchor_pos = bad_anchor_id.find("\"anchor_id\":\"ak-");
  ASSERT_TRUE(anchor_pos != std::string::npos);
  bad_anchor_id.replace(anchor_pos, 16, "\"anchor_id\":\"rk-");
  expect_integrity(bad_anchor_id);
  std::string tampered_mac = valid;
  const auto mac_pos = tampered_mac.rfind("\"mac\":\"");
  ASSERT_TRUE(mac_pos != std::string::npos);
  const std::size_t mac_char = tampered_mac.find('"', mac_pos + 7) - 1;
  tampered_mac[mac_char] =
      tampered_mac[mac_char] == '0' ? '1' : '0';
  expect_integrity(tampered_mac);

  write_text(exported, valid);
  ASSERT_EQ(nrq_audit_verify_checkpoint(exported.c_str(), anchor_key.data(),
                                        anchor_key.size(), &info),
            NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, StatusScalarsAndAvailabilityQuery) {
  AuditDir dir("scalars");
  ASSERT_EQ(nrq_audit_available(), int32_t{1});
  ASSERT_EQ(nrq_audit_status(nullptr), NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_status_scalars(nullptr, nullptr, nullptr, nullptr,
                                     nullptr, nullptr, nullptr),
            NRQ_AUDIT_OK);

  ASSERT_EQ(configure(dir, 1, 101, 1, 4), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.one"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_checkpoint(), NRQ_AUDIT_OK);
  const NrqAuditStatus full = status();
  uint32_t flags = 0;
  uint64_t records = 0;
  uint64_t dropped_mandatory = 0;
  uint64_t dropped_optional = 0;
  int32_t last_error = 0;
  uint64_t anchor_seq = 0;
  uint32_t rotation_count = 0;
  ASSERT_EQ(nrq_audit_status_scalars(&flags, &records, &dropped_mandatory,
                                     &dropped_optional, &last_error,
                                     &anchor_seq, &rotation_count),
            NRQ_AUDIT_OK);
  ASSERT_EQ(flags, full.flags);
  ASSERT_EQ(records, full.records);
  ASSERT_EQ(dropped_mandatory, full.dropped_mandatory);
  ASSERT_EQ(dropped_optional, full.dropped_optional);
  ASSERT_EQ(last_error, full.last_error);
  ASSERT_EQ(anchor_seq, full.anchor_seq);
  ASSERT_EQ(rotation_count, full.rotation_count);
  ASSERT_TRUE((flags & NRQ_AUDIT_STATUS_CONFIGURED) != 0);
  ASSERT_TRUE((flags & NRQ_AUDIT_STATUS_ANCHORED) != 0);
  ASSERT_TRUE(anchor_seq > 0u);

  const NrqAuditVerification v = verify();
  ASSERT_EQ(v.status, NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_verify(nullptr), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, ReadLogBridgeValidatesArgumentsAndReturnsBytes) {
  AuditDir dir("read_bridge");
  char* text = nullptr;
  size_t length = 0;
  ASSERT_EQ(nirq::audit::read_log_file(nullptr, &text, &length),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nirq::audit::read_log_file(dir.log().c_str(), nullptr, &length),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nirq::audit::read_log_file(dir.log().c_str(), &text, nullptr),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nirq::audit::read_log_file("", &text, &length),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nirq::audit::read_log_file(dir.path("missing.log").c_str(), &text,
                                       &length),
            NRQ_AUDIT_ERR_STORAGE);
  ASSERT_TRUE(text == nullptr);
  ASSERT_EQ(length, size_t{0});

  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.read"), NRQ_AUDIT_OK);
  const std::string expected = read_text(dir.log());
  ASSERT_FALSE(expected.empty());
  ASSERT_EQ(nirq::audit::read_log_file(dir.log().c_str(), &text, &length),
            NRQ_AUDIT_OK);
  ASSERT_TRUE(text != nullptr);
  ASSERT_EQ(length, expected.size());
  ASSERT_EQ(std::string(text, length), expected);
  ASSERT_EQ(text[length], '\0');
  ASSERT_TRUE(expected.rfind("{\"body\":", 0) == 0);
  nirq::audit::free_read_buffer(text);
  nirq::audit::free_read_buffer(nullptr);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, CleanRestartContinuesSequenceAndPreservesLogId) {
  AuditDir dir("clean_restart");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.restart.one"), NRQ_AUDIT_OK);
  const NrqAuditStatus first = status();
  const std::string log_id(first.log_id);
  ASSERT_EQ(log_id.size(), std::size_t{16});
  ASSERT_EQ(first.seq, 2u);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);

  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  const NrqAuditStatus reopened = status();
  ASSERT_EQ(std::string(reopened.log_id), log_id);
  ASSERT_EQ(reopened.seq, 4u);
  ASSERT_EQ(emit("app.restart.two"), NRQ_AUDIT_OK);
  ASSERT_EQ(status().seq, 5u);
  const NrqAuditVerification v = verify();
  ASSERT_EQ(v.status, NRQ_AUDIT_OK);
  ASSERT_EQ(v.first_seq, 1u);
  ASSERT_EQ(v.last_seq, 5u);
  ASSERT_EQ(v.records, 5u);
  const std::string raw = read_text(dir.log());
  ASSERT_TRUE(raw.find("app.restart.one") != std::string::npos);
  ASSERT_TRUE(raw.find("app.restart.two") != std::string::npos);
  const std::size_t second_init = raw.rfind("\"event\":\"audit.init\"");
  ASSERT_TRUE(second_init != std::string::npos);
  ASSERT_TRUE(raw.find("\"event\":\"audit.init\"") != second_init);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, LockedLogFailsConfigureAndRecoversAfterRelease) {
  AuditDir dir("locked_log");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.locked.previous"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);

  void* lock_handle = nullptr;
  ASSERT_EQ(nirq::audit::storage::open_append(dir.log(), &lock_handle),
            NRQ_AUDIT_OK);
  ASSERT_TRUE(lock_handle != nullptr);
  ASSERT_EQ(configure(dir), NRQ_AUDIT_ERR_LOCKED);
  NrqAuditStatus locked_status = status();
  ASSERT_TRUE((locked_status.flags & NRQ_AUDIT_STATUS_CONFIGURED) == 0);
  ASSERT_EQ(locked_status.last_error, NRQ_AUDIT_ERR_LOCKED);
  ASSERT_EQ(emit("app.locked.rejected"), NRQ_AUDIT_ERR_NOT_CONFIGURED);

  ASSERT_EQ(nirq::audit::storage::close_file(lock_handle), NRQ_AUDIT_OK);
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  const NrqAuditStatus recovered = status();
  ASSERT_TRUE((recovered.flags & NRQ_AUDIT_STATUS_CONFIGURED) != 0);
  ASSERT_EQ(recovered.last_error, NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.locked.after"), NRQ_AUDIT_OK);
  const NrqAuditVerification verification = verify();
  ASSERT_EQ(verification.status, NRQ_AUDIT_OK);
  ASSERT_TRUE((verification.flags & NRQ_AUDIT_VERIFY_ANCHORED) != 0);
  const std::string contents = read_text(dir.log());
  ASSERT_TRUE(contents.find("app.locked.previous") != std::string::npos);
  ASSERT_TRUE(contents.find("app.locked.rejected") == std::string::npos);
  ASSERT_TRUE(contents.find("app.locked.after") != std::string::npos);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, PendingHistoricalKeysVerifyLogAndAnchorOnConfigure) {
  AuditDir dir("pending_keys");
  const auto old_record = key_bytes(1);
  const auto old_anchor = key_bytes(101);
  ASSERT_EQ(configure(dir, 1, 101), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.pending.old"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);

  // A restarted process registers historical keys before configuring the
  // rotated active keys. Both pending rings must survive configure so the
  // existing log chain and anchor verify without disabling integrity checks.
  ASSERT_EQ(nrq_audit_register_key(old_record.data(), old_record.size()),
            NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_register_anchor_key(old_anchor.data(),
                                          old_anchor.size()),
            NRQ_AUDIT_OK);
  ASSERT_EQ(configure(dir, 2, 102), NRQ_AUDIT_OK);
  const NrqAuditStatus st = status();
  ASSERT_TRUE((st.flags & NRQ_AUDIT_STATUS_ANCHORED) != 0);
  ASSERT_EQ(std::string(st.active_key_id),
            nirq::audit::record_key_id(key_bytes(2).data(), 32));
  ASSERT_EQ(emit("app.pending.new"), NRQ_AUDIT_OK);
  const NrqAuditVerification verification = verify();
  ASSERT_EQ(verification.status, NRQ_AUDIT_OK);
  ASSERT_TRUE((verification.flags & NRQ_AUDIT_VERIFY_ANCHORED) != 0);
  ASSERT_TRUE(verification.records >= 5u);
  const std::string contents = read_text(dir.log());
  ASSERT_TRUE(contents.find("app.pending.old") != std::string::npos);
  ASSERT_TRUE(contents.find("app.pending.new") != std::string::npos);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, CheckpointWriteFailureIsExplicitAndDegraded) {
  AuditDir dir("checkpoint_failure");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.checkpoint.before"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_checkpoint(), NRQ_AUDIT_OK);

  // Replacing the anchor file with a directory makes the atomic replace fail.
  std::error_code ec;
  std::filesystem::remove(dir.anchor(), ec);
  ASSERT_FALSE(ec);
  std::filesystem::create_directory(dir.anchor(), ec);
  ASSERT_FALSE(ec);
  ASSERT_EQ(nrq_audit_checkpoint(), NRQ_AUDIT_ERR_STORAGE);
  NrqAuditStatus failed = status();
  ASSERT_TRUE((failed.flags & NRQ_AUDIT_STATUS_CONFIGURED) != 0);
  ASSERT_TRUE((failed.flags & NRQ_AUDIT_STATUS_DEGRADED) != 0);
  ASSERT_EQ(failed.last_error, NRQ_AUDIT_ERR_STORAGE);
  ASSERT_EQ(emit("app.checkpoint.after"), NRQ_AUDIT_OK);
  const NrqAuditVerification broken = verify();
  ASSERT_EQ(broken.status, NRQ_AUDIT_ERR_STORAGE);
  ASSERT_EQ(std::string(broken.failure_reason), "storage");

  // The log chain itself is intact; removing the obstructing directory and
  // reconfiguring regenerates the anchor and clears the degraded state.
  std::filesystem::remove_all(dir.anchor(), ec);
  ASSERT_FALSE(ec);
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  const NrqAuditStatus recovered = status();
  ASSERT_FALSE((recovered.flags & NRQ_AUDIT_STATUS_DEGRADED) != 0);
  ASSERT_EQ(recovered.last_error, NRQ_AUDIT_OK);
  ASSERT_TRUE((recovered.flags & NRQ_AUDIT_STATUS_ANCHORED) != 0);
  const NrqAuditVerification verification = verify();
  ASSERT_EQ(verification.status, NRQ_AUDIT_OK);
  ASSERT_TRUE((verification.flags & NRQ_AUDIT_VERIFY_ANCHORED) != 0);
  const std::string contents = read_text(dir.log());
  ASSERT_TRUE(contents.find("app.checkpoint.before") != std::string::npos);
  ASSERT_TRUE(contents.find("app.checkpoint.after") != std::string::npos);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

#ifdef _WIN32
TEST(AuditRuntimeTest, ReadOnlyLogFailsConfigureAndRecoversAfterRestore) {
  AuditDir dir("readonly_log");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.permission.saved"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  struct ReadOnlyRestore {
    std::string path;
    ~ReadOnlyRestore() { set_readonly_attribute(path, false); }
  } restore{dir.log()};
  ASSERT_TRUE(set_readonly_attribute(dir.log(), true));
  ASSERT_EQ(configure(dir), NRQ_AUDIT_ERR_STORAGE);
  const NrqAuditStatus failed = status();
  ASSERT_TRUE((failed.flags & NRQ_AUDIT_STATUS_CONFIGURED) == 0);
  ASSERT_EQ(failed.last_error, NRQ_AUDIT_ERR_STORAGE);

  ASSERT_TRUE(set_readonly_attribute(dir.log(), false));
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.permission.after"), NRQ_AUDIT_OK);
  const NrqAuditVerification verification = verify();
  ASSERT_EQ(verification.status, NRQ_AUDIT_OK);
  const std::string contents = read_text(dir.log());
  ASSERT_TRUE(contents.find("app.permission.saved") != std::string::npos);
  ASSERT_TRUE(contents.find("app.permission.after") != std::string::npos);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}
#endif

TEST(AuditRuntimeTest, MalformedConfiguredAnchorIsRejectedAndRecoverable) {
  AuditDir dir("malformed_anchor");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.anchor.before"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_checkpoint(), NRQ_AUDIT_OK);
  const std::string original_anchor = read_text(dir.anchor());
  ASSERT_FALSE(original_anchor.empty());
  ASSERT_TRUE((status().flags & NRQ_AUDIT_STATUS_ANCHORED) != 0);

  // A truncated external checkpoint fails verification with an integrity
  // error, makes checkpoint inspection explicit, and blocks reconfiguration
  // rather than silently regenerating a replacement anchor over local state.
  write_text(dir.anchor(), original_anchor.substr(0, original_anchor.size() / 2));
  const NrqAuditVerification broken = verify();
  ASSERT_EQ(broken.status, NRQ_AUDIT_ERR_INTEGRITY);
  const NrqAuditStatus degraded = status();
  ASSERT_TRUE((degraded.flags & NRQ_AUDIT_STATUS_DEGRADED) != 0);
  ASSERT_EQ(degraded.last_error, NRQ_AUDIT_ERR_INTEGRITY);
  // A failed anchor verification drops the stale anchored claim.
  ASSERT_TRUE((degraded.flags & NRQ_AUDIT_STATUS_ANCHORED) == 0);
  NrqAuditCheckpointInfo info{};
  ASSERT_EQ(nrq_audit_checkpoint_info(&info), NRQ_AUDIT_ERR_INTEGRITY);
  ASSERT_EQ(info.status, NRQ_AUDIT_ERR_INTEGRITY);
  // Restoring the checkpoint makes verification anchored again; a later
  // checkpoint inspection failure must also drop the anchored status.
  write_text(dir.anchor(), original_anchor);
  ASSERT_EQ(verify().status, NRQ_AUDIT_OK);
  ASSERT_TRUE((status().flags & NRQ_AUDIT_STATUS_ANCHORED) != 0);
  write_text(dir.anchor(), original_anchor.substr(0, original_anchor.size() / 2));
  ASSERT_EQ(nrq_audit_checkpoint_info(&info), NRQ_AUDIT_ERR_INTEGRITY);
  ASSERT_TRUE((status().flags & NRQ_AUDIT_STATUS_ANCHORED) == 0);
  ASSERT_EQ(configure(dir), NRQ_AUDIT_ERR_INTEGRITY);
  const std::string contents_before_restore = read_text(dir.log());
  ASSERT_TRUE(contents_before_restore.find("audit.checkpoint") != std::string::npos);

  // Restoring the authenticated checkpoint allows a clean reconfigure and
  // continued chain verification with the anchor back in agreement.
  write_text(dir.anchor(), original_anchor);
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  const NrqAuditStatus recovered = status();
  ASSERT_TRUE((recovered.flags & NRQ_AUDIT_STATUS_CONFIGURED) != 0);
  ASSERT_TRUE((recovered.flags & NRQ_AUDIT_STATUS_ANCHORED) != 0);
  ASSERT_FALSE((recovered.flags & NRQ_AUDIT_STATUS_DEGRADED) != 0);
  ASSERT_EQ(emit("app.anchor.after"), NRQ_AUDIT_OK);
  const NrqAuditVerification verification = verify();
  ASSERT_EQ(verification.status, NRQ_AUDIT_OK);
  ASSERT_TRUE((verification.flags & NRQ_AUDIT_VERIFY_ANCHORED) != 0);
  const std::string contents = read_text(dir.log());
  ASSERT_TRUE(contents.find("app.anchor.before") != std::string::npos);
  ASSERT_TRUE(contents.find("app.anchor.after") != std::string::npos);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, ShutdownRejectsStatefulOperationsUntilReconfigured) {
  AuditDir dir("shutdown_operations");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.before.close"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_checkpoint(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);

  const NrqAuditStatus closed = status();
  ASSERT_TRUE((closed.flags & NRQ_AUDIT_STATUS_CONFIGURED) == 0);
  ASSERT_TRUE((closed.flags & NRQ_AUDIT_STATUS_CLOSED) != 0);
  ASSERT_TRUE((closed.flags & NRQ_AUDIT_STATUS_ANCHORED) != 0);
  ASSERT_EQ(emit("app.closed"), NRQ_AUDIT_ERR_CLOSED);
  const NrqAuditVerification verification = verify();
  ASSERT_EQ(verification.status, NRQ_AUDIT_OK);
  ASSERT_TRUE((verification.flags & NRQ_AUDIT_VERIFY_ANCHORED) != 0);

  const auto next_key = key_bytes(202);
  NrqAuditCheckpointInfo info{};
  ASSERT_EQ(nrq_audit_checkpoint(), NRQ_AUDIT_ERR_NOT_CONFIGURED);
  ASSERT_EQ(nrq_audit_export_checkpoint(dir.path("closed.json").c_str()),
            NRQ_AUDIT_ERR_NOT_CONFIGURED);
  ASSERT_EQ(nrq_audit_checkpoint_info(&info), NRQ_AUDIT_ERR_NOT_CONFIGURED);
  ASSERT_EQ(nrq_audit_rotate_key(next_key.data(), next_key.size()),
            NRQ_AUDIT_ERR_NOT_CONFIGURED);
  ASSERT_EQ(nrq_audit_rotate_anchor_key(next_key.data(), next_key.size()),
            NRQ_AUDIT_ERR_NOT_CONFIGURED);
  ASSERT_EQ(nrq_audit_rotate_log(), NRQ_AUDIT_ERR_NOT_CONFIGURED);
  ASSERT_FALSE(std::filesystem::exists(dir.path("closed.json")));

  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  const NrqAuditStatus reopened = status();
  ASSERT_TRUE((reopened.flags & NRQ_AUDIT_STATUS_CONFIGURED) != 0);
  ASSERT_TRUE((reopened.flags & NRQ_AUDIT_STATUS_CLOSED) == 0);
  ASSERT_EQ(emit("app.reopened"), NRQ_AUDIT_OK);
  ASSERT_EQ(verify().status, NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, ReconfigureValidationPreservesActiveSink) {
  AuditDir dir("reconfigure_validation");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.before.invalid"), NRQ_AUDIT_OK);
  const NrqAuditStatus before = status();
  const auto key = key_bytes(1);
  const auto anchor_key = key_bytes(101);
  const std::string log = dir.log();
  const std::string anchor = dir.anchor();

  ASSERT_EQ(nrq_audit_configure(nullptr, key.data(), key.size(),
                                anchor_key.data(), anchor_key.size(),
                                anchor.c_str(), 0, 0, NRQ_AUDIT_SYNC_DURABLE,
                                0),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_configure("", key.data(), key.size(), anchor_key.data(),
                                anchor_key.size(), anchor.c_str(), 0, 0,
                                NRQ_AUDIT_SYNC_DURABLE, 0),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_configure(log.c_str(), nullptr, key.size(),
                                anchor_key.data(), anchor_key.size(),
                                anchor.c_str(), 0, 0, NRQ_AUDIT_SYNC_DURABLE,
                                0),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_configure(log.c_str(), key.data(), 15, anchor_key.data(),
                                anchor_key.size(), anchor.c_str(), 0, 0,
                                NRQ_AUDIT_SYNC_DURABLE, 0),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_configure(log.c_str(), key.data(), key.size(),
                                anchor_key.data(), anchor_key.size(),
                                anchor.c_str(), -1, 0, NRQ_AUDIT_SYNC_DURABLE,
                                0),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_configure(log.c_str(), key.data(), key.size(),
                                anchor_key.data(), anchor_key.size(),
                                anchor.c_str(), 0, -1, NRQ_AUDIT_SYNC_DURABLE,
                                0),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_configure(log.c_str(), key.data(), key.size(),
                                anchor_key.data(), anchor_key.size(),
                                anchor.c_str(), 0, 2, NRQ_AUDIT_SYNC_DURABLE,
                                0),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_configure(log.c_str(), key.data(), key.size(),
                                anchor_key.data(), anchor_key.size(),
                                anchor.c_str(), 0, 0, 7, 0),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_configure(log.c_str(), key.data(), key.size(), nullptr,
                                0, anchor.c_str(), 0, 0, NRQ_AUDIT_SYNC_DURABLE,
                                0),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(nrq_audit_configure(log.c_str(), key.data(), key.size(),
                                anchor_key.data(), 15, anchor.c_str(), 0, 0,
                                NRQ_AUDIT_SYNC_DURABLE, 0),
            NRQ_AUDIT_ERR_INVALID);

  const NrqAuditStatus after = status();
  ASSERT_TRUE((after.flags & NRQ_AUDIT_STATUS_CONFIGURED) != 0);
  ASSERT_TRUE((after.flags & NRQ_AUDIT_STATUS_ANCHORED) != 0);
  ASSERT_EQ(after.last_error, NRQ_AUDIT_OK);
  ASSERT_EQ(after.records, before.records);
  ASSERT_EQ(emit("app.after.invalid"), NRQ_AUDIT_OK);
  const NrqAuditVerification verification = verify();
  ASSERT_EQ(verification.status, NRQ_AUDIT_OK);
  ASSERT_TRUE((verification.flags & NRQ_AUDIT_VERIFY_ANCHORED) != 0);
  ASSERT_EQ(verification.records, before.records + 1u);
  const std::string contents = read_text(log);
  ASSERT_TRUE(contents.find("app.before.invalid") != std::string::npos);
  ASSERT_TRUE(contents.find("app.after.invalid") != std::string::npos);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, ShutdownIsBestEffortWhenCheckpointCannotPersist) {
  AuditDir dir("shutdown_best_effort");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.shutdown.before"), NRQ_AUDIT_OK);

  // Obstruct the anchor so the shutdown checkpoint fails after the shutdown
  // record was appended. Shutdown still closes the sink, reports the failure
  // through status, and returns OK because it is a best-effort teardown path.
  std::error_code ec;
  std::filesystem::remove(dir.anchor(), ec);
  ASSERT_FALSE(ec);
  std::filesystem::create_directory(dir.anchor(), ec);
  ASSERT_FALSE(ec);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  const NrqAuditStatus st = status();
  ASSERT_TRUE((st.flags & NRQ_AUDIT_STATUS_CONFIGURED) == 0);
  ASSERT_TRUE((st.flags & NRQ_AUDIT_STATUS_CLOSED) != 0);
  ASSERT_TRUE((st.flags & NRQ_AUDIT_STATUS_DEGRADED) != 0);
  ASSERT_EQ(st.last_error, NRQ_AUDIT_ERR_STORAGE);
  ASSERT_EQ(emit("app.shutdown.after"), NRQ_AUDIT_ERR_CLOSED);
  const std::string contents = read_text(dir.log());
  ASSERT_TRUE(contents.find("app.shutdown.before") != std::string::npos);
  ASSERT_TRUE(contents.find("audit.shutdown") != std::string::npos);

  std::filesystem::remove_all(dir.anchor(), ec);
  ASSERT_FALSE(ec);
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  const NrqAuditVerification verification = verify();
  ASSERT_EQ(verification.status, NRQ_AUDIT_OK);
  ASSERT_TRUE((verification.flags & NRQ_AUDIT_VERIFY_ANCHORED) != 0);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, StorageFailureIsExplicitAndRecoverable) {
  AuditDir dir("storage_fail");
  const std::string bad_log = dir.path("missing_parent/audit.log");
  const auto key = key_bytes(1);
  const int32_t failed = nrq_audit_configure(
      bad_log.c_str(), key.data(), key.size(), nullptr, 0, nullptr, 0, 0,
      NRQ_AUDIT_SYNC_DURABLE, 0);
  ASSERT_TRUE(failed != NRQ_AUDIT_OK);
  const NrqAuditStatus st = status();
  ASSERT_TRUE((st.flags & NRQ_AUDIT_STATUS_CONFIGURED) == 0);
  ASSERT_EQ(st.last_error, failed);
  // Invalid parameters are rejected without corrupting state.
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_configure(dir.log().c_str(), key.data(), 8, nullptr, 0,
                                nullptr, 0, 0, NRQ_AUDIT_SYNC_DURABLE, 0),
            NRQ_AUDIT_ERR_INVALID);
  ASSERT_EQ(emit("app.ok"), NRQ_AUDIT_OK);
  ASSERT_EQ(verify().status, NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, CompilerEventsAreChainedHashedAndDoNotLeakResource) {
  AuditDir dir("compiler_events");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  const std::string raw_resource =
      "/home/alice/private/hmac-key-material.bin";
  ASSERT_EQ(nrq_audit_emit_compiler_event(
                "compiler.provenance_recorded", "success",
                "provenance_written", "compiler.provenance",
                raw_resource.c_str(), "corr-s6", 42),
            NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_emit_compiler_event(
                "compiler.signature_verification_failure", "failure",
                "signature_mismatch", "compiler.signature", "payload.bin",
                "corr-s6", 7),
            NRQ_AUDIT_OK);
  const NrqAuditVerification verification = verify();
  ASSERT_EQ(verification.status, NRQ_AUDIT_OK);
  const std::string log = read_text(dir.log());
  ASSERT_TRUE(log.find("\"origin\":\"compiler\"") != std::string::npos);
  ASSERT_TRUE(log.find("\"component\":\"compiler\"") != std::string::npos);
  ASSERT_TRUE(log.find("\"category\":\"compiler\"") != std::string::npos);
  ASSERT_TRUE(log.find("compiler.provenance_recorded") != std::string::npos);
  ASSERT_TRUE(log.find("compiler.signature_verification_failure") !=
              std::string::npos);
  // The raw resource path never reaches the log; only its digest does.
  ASSERT_TRUE(log.find(raw_resource) == std::string::npos);
  ASSERT_TRUE(log.find("payload.bin") == std::string::npos);
  ASSERT_TRUE(log.find("\"resource\":\"sha256:") != std::string::npos);
  ASSERT_TRUE(log.find("\"correlation\":\"corr-s6\"") != std::string::npos);
  ASSERT_TRUE(log.find("\"detail\":42") != std::string::npos);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, S13EverySampledLogByteTamperDetected) {
  AuditDir dir("s13_tamper");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.one"), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.two"), NRQ_AUDIT_OK);
  ASSERT_EQ(emit("app.three"), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  const std::string original = read_text(dir.log());
  ASSERT_TRUE(original.size() > 40u);
  ASSERT_EQ(verify().status, NRQ_AUDIT_OK);
  size_t sampled = 0;
  for (size_t pos = 0; pos < original.size(); pos += 13) {
    std::string tampered = original;
    tampered[pos] = static_cast<char>(
        static_cast<unsigned char>(tampered[pos]) ^ 0x01u);
    write_text(dir.log(), tampered);
    const NrqAuditVerification bad = verify();
    ASSERT_TRUE(bad.status != NRQ_AUDIT_OK);
    ++sampled;
  }
  ASSERT_TRUE(sampled >= 4u);
  // Restoring the exact log restores a valid chain and anchored checkpoint.
  write_text(dir.log(), original);
  const NrqAuditVerification restored = verify();
  ASSERT_EQ(restored.status, NRQ_AUDIT_OK);
  ASSERT_EQ(restored.records, uint64_t{5});
  ASSERT_TRUE((restored.flags & NRQ_AUDIT_VERIFY_ANCHORED) != 0);
  // Truncating mid-record never reports a valid chain.
  write_text(dir.log(), original.substr(0, original.size() - 7));
  ASSERT_TRUE(verify().status != NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}

TEST(AuditRuntimeTest, CompilerEmitOnClosedSinkFailsClosed) {
  AuditDir dir("compiler_closed");
  ASSERT_EQ(configure(dir), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_shutdown(), NRQ_AUDIT_OK);
  ASSERT_EQ(nrq_audit_emit_compiler_event(
                "compiler.artifact_verified", "success", "artifact_ok",
                "compiler.artifact", "", "", 1),
            NRQ_AUDIT_ERR_CLOSED);
  ASSERT_EQ(nrq_audit_forget_keys(), NRQ_AUDIT_OK);
}
