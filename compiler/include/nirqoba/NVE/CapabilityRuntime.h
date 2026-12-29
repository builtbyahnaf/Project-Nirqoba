// CapabilityRuntime.h — deployment selection for explicit runtime capability
// enforcement (S2, 1.234-beta).
//
// The existing static capability model (module @capability ceilings, @requires
// annotations, tokens, attenuation, revocation) remains compile-time only and
// adds no runtime guard. This policy selects whether protected operations must
// use the runtime-mediated API:
//
//   optional (default): static-only protected operations keep zero runtime
//                       overhead; source may explicitly select a runtime-
//                       mediated operation with a runtime authority handle.
//   require:            every protected catalog operation in the compilation
//                       must be runtime-mediated; static-only calls and FFI
//                       calls are rejected instead of silently downgraded.
//
// A command-line --capability-runtime flag overrides the project manifest's
// [capability] runtime setting, which overrides the default.
#pragma once

#include <string>
#include <string_view>

namespace nirq {
namespace nve {

enum class CapabilityRuntimeMode { Optional, Require };

enum class CapabilityRuntimeSource { Default, Manifest, CommandLine };

struct CapabilityRuntimePolicy {
  CapabilityRuntimeMode mode = CapabilityRuntimeMode::Optional;
  CapabilityRuntimeSource source = CapabilityRuntimeSource::Default;
};

const char* capability_runtime_mode_name(CapabilityRuntimeMode mode);
const char* capability_runtime_source_name(CapabilityRuntimeSource source);
bool parse_capability_runtime_mode(std::string_view text,
                                   CapabilityRuntimeMode& mode);

// Parses `--capability-runtime=<mode>` (or the separated form). Returns false
// and fills `error` for an unknown mode so the CLI fails instead of guessing.
bool parse_capability_runtime_flag(std::string_view text,
                                   CapabilityRuntimePolicy& policy,
                                   std::string& error);

}  // namespace nve
}  // namespace nirq
