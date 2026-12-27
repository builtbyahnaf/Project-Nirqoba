// Compiler-only policy for advisory security diagnostics versus enforced
// provenance rejection (Nirqoba 1.193-beta).
//
// The policy controls only what the compiler does when its own static
// provenance analysis finds an untrusted flow to a sensitive sink. It is not a
// source-level annotation, never adds a runtime guard, never changes program
// semantics, and never weakens or disables an explicit `verify` or `reject`
// clause written in source.
//
// Default is Advisory: the compiler emits an advisory security warning with an
// AI-agent directive and the program still builds. Enforce restores the
// fail-closed NRQ3060 compile error. Command line flags override the project
// manifest, which overrides the default.
#pragma once

#include <string>
#include <string_view>

namespace nirq {
namespace nve {

enum class NvePolicyMode { Advisory, Enforce };

enum class NvePolicySource { Default, Manifest, CommandLine };

struct NvePolicy {
  NvePolicyMode mode = NvePolicyMode::Advisory;
  NvePolicySource source = NvePolicySource::Default;
};

const char* nve_policy_mode_name(NvePolicyMode mode);
const char* nve_policy_source_name(NvePolicySource source);
bool parse_nve_policy_mode(std::string_view text, NvePolicyMode& mode);

// Parses `--nve-policy=<mode>`. Returns false and fills `error` for an unknown
// mode so the CLI reports a command-line error instead of guessing.
bool parse_nve_policy_flag(std::string_view text, NvePolicy& policy,
                           std::string& error);

}  // namespace nve
}  // namespace nirq
