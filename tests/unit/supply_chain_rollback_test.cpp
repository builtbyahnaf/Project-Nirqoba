// S6 authenticated rollback state unit tests (1.262-beta).
#include "test_harness.h"

#include <string>
#include <vector>

#include "nirqoba/SupplyChain/RollbackState.h"

using namespace nirq::supplychain;

namespace {

std::vector<std::uint8_t> rollback_key(std::uint8_t seed) {
  std::vector<std::uint8_t> key(32);
  for (std::size_t i = 0; i < key.size(); ++i) {
    key[i] = static_cast<std::uint8_t>(seed + i * 7);
  }
  return key;
}

RollbackState signed_state(const std::vector<std::uint8_t>& key,
                           const std::string& version,
                           const std::string& digest) {
  RollbackState state;
  state.product = "nirqoba";
  state.version = version;
  state.epoch = 7;
  state.artifact_sha256 = digest;
  std::string error;
  ASSERT_TRUE(sign_rollback_state(key, state, error));
  return state;
}

}  // namespace

TEST(SupplyChainRollback, SignVerifyAndTamperRejection) {
  const auto key = rollback_key(5);
  const std::string digest = std::string(64, 'a');
  RollbackState state = signed_state(key, "1.262-beta", digest);
  std::string error;
  ASSERT_TRUE(verify_rollback_state(key, state, error));
  std::string text;
  ASSERT_TRUE(state.to_text(text, error));
  RollbackState parsed;
  ASSERT_TRUE(RollbackState::parse(text, parsed, error));
  ASSERT_TRUE(verify_rollback_state(key, parsed, error));

  // Different key, modified field and modified MAC all fail verification.
  ASSERT_FALSE(verify_rollback_state(rollback_key(9), parsed, error));
  RollbackState modified = parsed;
  modified.version = "1.263-beta";
  ASSERT_FALSE(verify_rollback_state(key, modified, error));
  modified = parsed;
  modified.epoch = 8;
  ASSERT_FALSE(verify_rollback_state(key, modified, error));
  modified = parsed;
  modified.state_mac[0] = modified.state_mac[0] == 'a' ? 'b' : 'a';
  ASSERT_FALSE(verify_rollback_state(key, modified, error));
  ASSERT_FALSE(sign_rollback_state(std::vector<std::uint8_t>(5, 1), modified,
                                   error));

  // Tampering without updating the integrity footer fails parse.
  std::string tampered = text;
  tampered[tampered.find("epoch=7")] = '8';
  RollbackState parse_bad;
  ASSERT_FALSE(RollbackState::parse(tampered, parse_bad, error));
}

TEST(SupplyChainRollback, S13MalformedStateAndVersionBoundaryFuzz) {
  const auto key = rollback_key(13);
  RollbackState state = signed_state(key, "1.262-beta", std::string(64, 'd'));
  std::string text;
  std::string error;
  ASSERT_TRUE(state.to_text(text, error));

  for (std::size_t len = 0; len < text.size(); ++len) {
    RollbackState parsed;
    std::string e;
    EXPECT_FALSE(RollbackState::parse(text.substr(0, len), parsed, e));
  }
  for (std::size_t pos = 0; pos < text.size(); pos += 9) {
    RollbackState parsed;
    std::string e;
    std::string nul = text;
    nul.insert(pos, 1, '\0');
    EXPECT_FALSE(RollbackState::parse(nul, parsed, e));
    std::string cr = text;
    cr.insert(pos, 1, '\r');
    EXPECT_FALSE(RollbackState::parse(cr, parsed, e));
    std::string mutated = text;
    mutated[pos] = mutated[pos] == 'X' ? 'Y' : 'X';
    if (RollbackState::parse(mutated, parsed, e)) {
      EXPECT_TRUE(verify_rollback_state(key, parsed, e));
    }
  }

  for (std::size_t key_len : {std::size_t{0}, std::size_t{15}, std::size_t{65}}) {
    std::vector<std::uint8_t> bad_key(key_len, 1);
    EXPECT_FALSE(sign_rollback_state(bad_key, state, error));
  }
  const char* bad_versions[] = {"", "01.0.0", "1..0", "1.0.0.0.0",
                                "1.0.0-", "a.b.c",
                                "1.0.0.184467440737095516160"};
  for (const char* version : bad_versions) {
    std::vector<std::uint64_t> parts;
    std::string e;
    EXPECT_FALSE(parse_version(version, parts, e));
    if (version[0] != '\0') {
      int cmp = 0;
      EXPECT_FALSE(compare_versions(version, "1.0.0", cmp, e));
    }
  }
  std::vector<std::uint64_t> parts;
  ASSERT_TRUE(parse_version("1.262-beta", parts, error));
  ASSERT_EQ(parts.size(), std::size_t{2});
  int cmp = 0;
  ASSERT_TRUE(compare_versions("1.262", "1.262.0", cmp, error));
  EXPECT_EQ(cmp, 0);
  ASSERT_TRUE(compare_versions("1.10.0", "1.9.9", cmp, error));
  EXPECT_EQ(cmp, 1);
  ASSERT_TRUE(compare_versions("1.2.0", "1.10.0", cmp, error));
  EXPECT_EQ(cmp, -1);

  RollbackDecision decision = RollbackDecision::Allow;
  EXPECT_FALSE(check_rollback(state, "other-product", "2.0.0",
                              std::string(64, 'd'), decision, error));
  EXPECT_TRUE(decision == RollbackDecision::RejectState);
  EXPECT_FALSE(check_rollback(state, "nirqoba", "1.262-beta",
                              std::string(63, 'd'), decision, error));
  EXPECT_TRUE(decision == RollbackDecision::RejectState);
}

TEST(SupplyChainRollback, RejectsDowngradeAndSameVersionReplacement) {
  const auto key = rollback_key(11);
  const std::string digest = std::string(64, 'b');
  const RollbackState state = signed_state(key, "1.10.0", digest);
  std::string error;
  RollbackDecision decision = RollbackDecision::RejectState;

  ASSERT_TRUE(check_rollback(state, "nirqoba", "1.10.0", digest, decision, error));
  ASSERT_TRUE(decision == RollbackDecision::Allow);
  ASSERT_TRUE(check_rollback(state, "nirqoba", "1.11.0", std::string(64, 'c'),
                             decision, error));
  ASSERT_TRUE(decision == RollbackDecision::Allow);
  ASSERT_TRUE(check_rollback(state, "nirqoba", "1.9.9", std::string(64, 'c'),
                             decision, error));
  ASSERT_TRUE(decision == RollbackDecision::RejectDowngrade);
  ASSERT_TRUE(check_rollback(state, "nirqoba", "1.10.0", std::string(64, 'c'),
                             decision, error));
  ASSERT_TRUE(decision == RollbackDecision::RejectReplacement);
  ASSERT_FALSE(check_rollback(state, "other-product", "1.11.0", digest,
                              decision, error));
  ASSERT_FALSE(check_rollback(state, "nirqoba", "1.11.0", "not-a-digest",
                              decision, error));
  // Unparseable stored state is rejected.
  RollbackState bad = state;
  bad.version = "01.2";
  ASSERT_FALSE(check_rollback(bad, "nirqoba", "2.0.0", digest, decision, error));
}

TEST(SupplyChainRollback, NumericVersionComparison) {
  std::string error;
  int order = 0;
  ASSERT_TRUE(compare_versions("1.9", "1.10", order, error));
  ASSERT_TRUE(order < 0);
  ASSERT_TRUE(compare_versions("1.10.0", "1.10", order, error));
  ASSERT_EQ(order, 0);
  ASSERT_TRUE(compare_versions("2", "1.99.99", order, error));
  ASSERT_TRUE(order > 0);
  std::vector<std::uint64_t> parts;
  ASSERT_TRUE(parse_version("1.262-beta", parts, error));
  ASSERT_EQ(parts.size(), std::size_t{2});
  ASSERT_EQ(parts[1], std::uint64_t{262});
  ASSERT_TRUE(parse_version("1.262+build7", parts, error));
  ASSERT_FALSE(parse_version("1.02", parts, error));
  ASSERT_FALSE(parse_version("1.", parts, error));
  ASSERT_FALSE(parse_version("", parts, error));
  ASSERT_FALSE(parse_version("1.2.3.4.5", parts, error));
  ASSERT_FALSE(parse_version("x.y", parts, error));
  ASSERT_FALSE(parse_version("1.2-", parts, error));
  ASSERT_FALSE(parse_version("1.2+", parts, error));
  ASSERT_FALSE(parse_version("1.2-rc 1", parts, error));
  ASSERT_FALSE(parse_version("1.2-rc/1", parts, error));
  ASSERT_FALSE(parse_version("1.2-\x01", parts, error));
  ASSERT_FALSE(parse_version(std::string("1.2-") + std::string(65, 'a'),
                            parts, error));
  ASSERT_FALSE(parse_version(std::string(129, '1'), parts, error));
  ASSERT_TRUE(parse_version("1.2-rc.1+build_7", parts, error));
}
