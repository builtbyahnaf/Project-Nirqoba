#include "nirqoba/NVE/Policy.h"

#include <string>

namespace nirq {
namespace nve {
namespace {

std::string lower_ascii(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (const char ch : text) {
    if (ch >= 'A' && ch <= 'Z') {
      out.push_back(static_cast<char>(ch - 'A' + 'a'));
    } else {
      out.push_back(ch);
    }
  }
  return out;
}

}  // namespace

const char* nve_policy_mode_name(NvePolicyMode mode) {
  switch (mode) {
    case NvePolicyMode::Advisory:
      return "advisory";
    case NvePolicyMode::Enforce:
      return "enforce";
  }
  return "advisory";
}

const char* nve_policy_source_name(NvePolicySource source) {
  switch (source) {
    case NvePolicySource::Default:
      return "default";
    case NvePolicySource::Manifest:
      return "manifest";
    case NvePolicySource::CommandLine:
      return "command-line";
  }
  return "default";
}

bool parse_nve_policy_mode(std::string_view text, NvePolicyMode& mode) {
  const std::string lower = lower_ascii(text);
  if (lower == "advisory") {
    mode = NvePolicyMode::Advisory;
    return true;
  }
  if (lower == "enforce") {
    mode = NvePolicyMode::Enforce;
    return true;
  }
  return false;
}

bool parse_nve_policy_flag(std::string_view text, NvePolicy& policy,
                           std::string_view& error) {
  NvePolicyMode parsed = NvePolicyMode::Advisory;
  if (!parse_nve_policy_mode(text, parsed)) {
    error = "invalid NVE policy '" + std::string(text) +
            "'; expected advisory or enforce";
    return false;
  }
  policy.mode = parsed;
  policy.source = NvePolicySource::CommandLine;
  return true;
}

}  // namespace nve
}  // namespace nirq
