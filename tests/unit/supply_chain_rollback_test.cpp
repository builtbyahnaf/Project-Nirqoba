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
