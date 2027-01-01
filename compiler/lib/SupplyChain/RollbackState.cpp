#include "nirqoba/SupplyChain/RollbackState.h"

#include <set>
#include <string>

#include "nirqoba/NVE/ProofCrypto.h"
#include "nirqoba/SupplyChain/Canonical.h"
#include "nirqoba/runtime/crypto.h"

namespace nirq::supplychain {
namespace {

using nirq::nve::proof::constant_time_equal;

bool bounded_text(std::string_view text, std::size_t max_len) {
  if (text.empty() || text.size() > max_len) return false;
  for (const unsigned char ch : text) {
    if (ch < 0x20u || ch == 0x7fu) return false;
  }
  return true;
}

bool canonical_uint(std::string_view text, std::uint64_t& out) {
  if (text.empty() || (text.size() > 1 && text[0] == '0')) return false;
  return parse_uint64_decimal(text, out);
}

bool validate_fields(const RollbackState& state, std::string& error) {
  if (state.format_version != "1") {
    error = "unsupported rollback state format version";
    return false;
  }
  if (!is_valid_identifier(state.product)) {
    error = "rollback state product must be an identifier";
    return false;
  }
  std::vector<std::uint64_t> parts;
  if (!parse_version(state.version, parts, error)) {
    error = "invalid rollback state version: " + error;
    return false;
  }
  if (!is_sha256_hex(state.artifact_sha256)) {
    error = "rollback state requires an artifact SHA-256 digest";
    return false;
  }
  return true;
}

std::string mac_material(const RollbackState& state) {
  CanonicalWriter writer(kRollbackHeader);
  writer.add("format_version", state.format_version);
  writer.add("product", state.product);
  writer.add("version", state.version);
  writer.add("epoch", std::to_string(state.epoch));
  writer.add("artifact_sha256", state.artifact_sha256);
  if (!writer.ok()) return {};
  return std::string(kRollbackHeader) + "\n" + writer.body_without_footer();
}

bool compute_mac(const std::vector<std::uint8_t>& key,
                 const std::string& material, std::string& out_hex,
                 std::string& error) {
  out_hex.clear();
  if (key.size() < 16 || key.size() > 64) {
    error = "rollback HMAC key must be 16..64 bytes";
    return false;
  }
  std::uint8_t mac[32] = {};
  const int32_t status = nrq_crypto_hmac_sha256(
      key.data(), key.size(),
      reinterpret_cast<const std::uint8_t*>(material.data()), material.size(),
      mac);
  if (status != NRQ_CRYPTO_OK) {
    error = "S4 provider HMAC-SHA256 failed with status " +
            std::to_string(status);
    return false;
  }
  static constexpr char kHex[] = "0123456789abcdef";
  out_hex.resize(64);
  for (std::size_t i = 0; i < 32; ++i) {
    out_hex[i * 2] = kHex[(mac[i] >> 4u) & 0x0fu];
    out_hex[i * 2 + 1] = kHex[mac[i] & 0x0fu];
  }
  return true;
}

}  // namespace

bool parse_version(std::string_view version,
                   std::vector<std::uint64_t>& parts, std::string& error) {
  parts.clear();
  error.clear();
  if (version.size() > 128) {
    error = "overlong version";
    return false;
  }
  std::size_t end = version.find_first_of("-+");
  const std::string_view core =
      end == std::string_view::npos ? version : version.substr(0, end);
  if (core.empty() || core.size() > 64) {
    error = "empty or overlong version";
    return false;
  }
  if (end != std::string_view::npos) {
    // Suffixes separate otherwise equal numeric cores, so validate them
    // strictly instead of ignoring arbitrary trailing bytes.
    const std::string_view suffix = version.substr(end + 1);
    if (suffix.empty() || suffix.size() > 64) {
      error = "empty or overlong version suffix";
      return false;
    }
    for (const char ch : suffix) {
      if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9') || ch == '.' || ch == '-' ||
            ch == '+' || ch == '_')) {
        error = "invalid character in version suffix";
        return false;
      }
    }
  }
  std::size_t start = 0;
  while (true) {
    const std::size_t dot = core.find('.', start);
    const std::string_view component =
        dot == std::string_view::npos ? core.substr(start)
                                      : core.substr(start, dot - start);
    if (component.empty() || component[0] == '0' && component.size() > 1) {
      error = "non-canonical numeric version component";
      return false;
    }
    std::uint64_t value = 0;
    if (!parse_uint64_decimal(component, value)) {
      error = "invalid numeric version component";
      return false;
    }
    parts.push_back(value);
    if (parts.size() > 4) {
      error = "version has more than four numeric components";
      return false;
    }
    if (dot == std::string_view::npos) break;
    start = dot + 1;
    if (start == core.size()) {
      error = "version has a trailing dot";
      return false;
    }
  }
  return true;
}

bool compare_versions(std::string_view candidate, std::string_view baseline,
                      int& result, std::string& error) {
  result = 0;
  std::vector<std::uint64_t> left;
  std::vector<std::uint64_t> right;
  if (!parse_version(candidate, left, error)) return false;
  if (!parse_version(baseline, right, error)) return false;
  const std::size_t count = left.size() > right.size() ? left.size() : right.size();
  for (std::size_t i = 0; i < count; ++i) {
    const std::uint64_t a = i < left.size() ? left[i] : 0u;
    const std::uint64_t b = i < right.size() ? right[i] : 0u;
    if (a < b) {
      result = -1;
      return true;
    }
    if (a > b) {
      result = 1;
      return true;
    }
  }
  return true;
}

bool RollbackState::to_text(std::string& out, std::string& error) const {
  out.clear();
  error.clear();
  if (!validate_fields(*this, error)) return false;
  if (!is_sha256_hex(state_mac)) {
    error = "rollback state is not signed";
    return false;
  }
  CanonicalWriter writer(kRollbackHeader);
  writer.add("format_version", format_version);
  writer.add("product", product);
  writer.add("version", version);
  writer.add("epoch", std::to_string(epoch));
  writer.add("artifact_sha256", artifact_sha256);
  writer.add("state_mac", state_mac);
  if (!writer.ok()) {
    error = "rollback state exceeds canonical document bounds";
    return false;
  }
  out = writer.finish();
  return true;
}

bool RollbackState::parse(std::string_view text, RollbackState& out,
                          std::string& error) {
  out = RollbackState{};
  error.clear();
  static const std::set<std::string> kAllowed = {
      "format_version", "product", "version", "epoch", "artifact_sha256",
      "state_mac",
  };
  CanonicalObject object;
  if (!object.parse(text, std::string(kRollbackHeader), kAllowed, error)) {
    return false;
  }
  std::string epoch_text;
  if (!object.required("format_version", out.format_version, error) ||
      !object.required("product", out.product, error) ||
      !object.required("version", out.version, error) ||
      !object.required("epoch", epoch_text, error) ||
      !object.required("artifact_sha256", out.artifact_sha256, error) ||
      !object.required("state_mac", out.state_mac, error)) {
    return false;
  }
  if (!canonical_uint(epoch_text, out.epoch)) {
    error = "non-canonical rollback epoch";
    return false;
  }
  std::string canonical;
  RollbackState normalized = out;
  if (!normalized.to_text(canonical, error)) return false;
  if (canonical != object.canonical_text()) {
    if (error.empty()) error = "rollback state is not canonical";
    return false;
  }
  return true;
}

bool sign_rollback_state(const std::vector<std::uint8_t>& key,
                         RollbackState& state, std::string& error) {
  error.clear();
  state.state_mac.clear();
  if (!validate_fields(state, error)) return false;
  const std::string material = mac_material(state);
  if (material.empty()) {
    error = "cannot build rollback state MAC material";
    return false;
  }
  std::string mac;
  if (!compute_mac(key, material, mac, error)) return false;
  state.state_mac = mac;
  return true;
}

bool verify_rollback_state(const std::vector<std::uint8_t>& key,
                           const RollbackState& state, std::string& error) {
  error.clear();
  if (!validate_fields(state, error)) return false;
  if (!is_sha256_hex(state.state_mac)) {
    error = "rollback state MAC is missing or malformed";
    return false;
  }
  const std::string material = mac_material(state);
  if (material.empty()) {
    error = "cannot build rollback state MAC material";
    return false;
  }
  std::string expected;
  if (!compute_mac(key, material, expected, error)) return false;
  if (!constant_time_equal(expected, state.state_mac)) {
    error = "rollback state MAC verification failed";
    return false;
  }
  return true;
}

bool check_rollback(const RollbackState& state, std::string_view product,
                    std::string_view candidate_version,
                    std::string_view candidate_sha256,
                    RollbackDecision& decision, std::string& error) {
  decision = RollbackDecision::RejectState;
  error.clear();
  if (!validate_fields(state, error)) return false;
  if (product != state.product) {
    error = "rollback state belongs to a different product";
    return false;
  }
  if (!is_sha256_hex(candidate_sha256)) {
    error = "candidate artifact digest is malformed";
    return false;
  }
  int order = 0;
  if (!compare_versions(candidate_version, state.version, order, error)) {
    error = "cannot compare candidate version: " + error;
    return false;
  }
  if (order < 0) {
    decision = RollbackDecision::RejectDowngrade;
    return true;
  }
  if (order == 0 &&
      !constant_time_equal(std::string(candidate_sha256), state.artifact_sha256)) {
    decision = RollbackDecision::RejectReplacement;
    return true;
  }
  decision = RollbackDecision::Allow;
  return true;
}

}  // namespace nirq::supplychain
