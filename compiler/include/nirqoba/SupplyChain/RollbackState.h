// Authenticated rollback state (NIRQOBA-ROLLBACK-V1, S6, 1.262-beta).
//
// The state records the highest accepted artifact version and digest for one
// product and is authenticated with HMAC-SHA256 through the S4 runtime. It
// rejects a lower version and a same-version artifact with a different digest.
//
// LIMITATION: an attacker able to restore an older, still-authentic state file
// within the same trust domain is not detected by this local record alone.
// Anti-rollback therefore requires the state file to live outside the
// attacker's writable storage or to be anchored externally; this milestone
// does not claim protection against arbitrary state-file rollback.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace nirq::supplychain {

inline constexpr std::string_view kRollbackHeader = "NIRQOBA-ROLLBACK-V1";

struct RollbackState {
  std::string format_version = "1";
  std::string product;
  std::string version;
  std::uint64_t epoch = 0;
  std::string artifact_sha256;
  std::string state_mac;

  bool to_text(std::string& out, std::string& error) const;
  static bool parse(std::string_view text, RollbackState& out,
                    std::string& error);
};

enum class RollbackDecision {
  Allow,
  RejectDowngrade,
  RejectReplacement,
  RejectState,
};

// Parses the numeric dotted version prefix (before '-' or '+'). Requires 1..4
// canonical decimal components; leading zeros are rejected.
bool parse_version(std::string_view version, std::vector<std::uint64_t>& parts,
                   std::string& error);

// Compares numeric version prefixes, padding shorter vectors with zero.
bool compare_versions(std::string_view candidate, std::string_view baseline,
                      int& result, std::string& error);

// Computes and stores the HMAC-SHA256 state MAC. Key must be 16..64 bytes.
bool sign_rollback_state(const std::vector<std::uint8_t>& key,
                         RollbackState& state, std::string& error);

// Verifies the state MAC and field shapes. Fails closed on tampering, wrong key
// or malformed content.
bool verify_rollback_state(const std::vector<std::uint8_t>& key,
                           const RollbackState& state, std::string& error);

// Evaluates a candidate artifact against authenticated state.
bool check_rollback(const RollbackState& state, std::string_view product,
                    std::string_view candidate_version,
                    std::string_view candidate_sha256,
                    RollbackDecision& decision, std::string& error);

}  // namespace nirq::supplychain
