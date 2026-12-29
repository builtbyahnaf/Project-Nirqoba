#include "nirqoba/NVE/CapabilityRuntime.h"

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

const char* capability_runtime_mode_name(CapabilityRuntimeMode mode) {
  switch (mode) {
    case CapabilityRuntimeMode::Optional:
      return "optional";
    case CapabilityRuntimeMode::Require:
      return "require";
  }
  return "optional";
}

const char* capability_runtime_source_name(CapabilityRuntimeSource source) {
  switch (source) {
    case CapabilityRuntimeSource::Default:
      return "default";
    case CapabilityRuntimeSource::Manifest:
      return "manifest";
    case CapabilityRuntimeSource::CommandLine:
      return "command-line";
  }
  return "default";
}

bool parse_capability_runtime_mode(std::string_view text,
                                   CapabilityRuntimeMode& mode) {
  const std::string lower = lower_ascii(text);
  if (lower == "optional") {
    mode = CapabilityRuntimeMode::Optional;
    return true;
  }
  if (lower == "require") {
    mode = CapabilityRuntimeMode::Require;
    return true;
  }
  return false;
}

bool parse_capability_runtime_flag(std::string_view text,
                                   CapabilityRuntimePolicy& policy,
                                   std::string& error) {
  CapabilityRuntimeMode parsed = CapabilityRuntimeMode::Optional;
  if (!parse_capability_runtime_mode(text, parsed)) {
    error = "invalid capability runtime mode '" + std::string(text) +
            "'; expected optional or require";
    return false;
  }
  policy.mode = parsed;
  policy.source = CapabilityRuntimeSource::CommandLine;
  return true;
}

}  // namespace nve
}  // namespace nirq
