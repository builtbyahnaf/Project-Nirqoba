// Project/Manifest.h — the `Nirqoba.toml` project manifest.
//
// A project is a directory with a manifest at its root. The manifest names the
// package, its binary and library entry points, and the path dependencies the
// project builds against. Only the subset of TOML a manifest needs is accepted:
// sections, strings, arrays of strings and inline tables. A malformed value is
// reported with its line number rather than being guessed at.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/NVE/CapabilityRuntime.h"
#include "nirqoba/NVE/FfiTrust.h"
#include "nirqoba/NVE/Policy.h"

namespace nirq {

struct ManifestDependency {
  // The key in `[dependencies]`. It is also the module name the dependency
  // exposes: `utils = { path = "../utils" }` makes `import utils;` resolve to
  // the dependency's library entry point.
  std::string name;
  // The dependency's project directory, as written in the manifest. It is
  // relative to the manifest that declared it.
  std::filesystem::path path;
  // Optional Phase 12 trust classification & verification metadata pins.
  std::string version;
  std::string sha256;
  std::string metadata_path;
  bool has_trust = false;
  nve::ffi::TrustLevel trust = nve::ffi::TrustLevel::Unspecified;
};

struct Manifest {
  // The directory the manifest was read from.
  std::filesystem::path root;
  std::string package_name;
  std::string version;
  std::vector<std::string> authors;
  // `[bin]` / `[lib]`. A section without a `path` keeps the default entry
  // point; the flag records that the section was written.
  bool has_bin = false;
  std::string bin_path;
  bool has_lib = false;
  std::string lib_path;
  // The module name the library publishes. `[lib].name` names it explicitly;
  // otherwise the package name does, which is also the name a consumer writes
  // as the key in its `[dependencies]` table.
  std::string lib_name;
  std::vector<ManifestDependency> dependencies;
  std::vector<std::string> link_libs;
  // Library search directories, resolved relative to the declaring manifest.
  std::vector<std::string> link_search_paths;
  std::vector<std::string> link_args;
  // `[nve] policy = "advisory" | "enforce"`. When absent, the compiler default
  // (advisory) applies; a command-line flag overrides this value.
  bool has_nve_policy = false;
  nve::NvePolicyMode nve_policy = nve::NvePolicyMode::Advisory;
  // `[capability] runtime = "optional" | "require"`. When absent, optional
  // runtime enforcement is the default; a command-line flag overrides this.
  bool has_capability_runtime = false;
  nve::CapabilityRuntimeMode capability_runtime =
      nve::CapabilityRuntimeMode::Optional;
  // `[nve.trust]` section (NVE Phase 12): policy mode, minimum trust level, and
  // optional metadata files.
  bool has_nve_trust_policy = false;
  nve::ffi::TrustPolicyMode nve_trust_mode = nve::ffi::TrustPolicyMode::Advisory;
  bool has_nve_trust_min = false;
  nve::ffi::TrustLevel nve_trust_min = nve::ffi::TrustLevel::ExplicitlyTrusted;
  std::vector<std::string> nve_trust_metadata;

  std::filesystem::path manifest_path() const {
    return root / "Nirqoba.toml";
  }
};

// Reads `<project_dir>/Nirqoba.toml` into `out`. Reports `NRQ5011` when the
// manifest is missing, unreadable or malformed.
bool load_manifest(const std::filesystem::path& project_dir, Manifest& out,
                   DiagnosticEngine& diagnostics);

// The binary entry point: `[bin].path`, or `src/main.nrqba` when the section
// names no path.
std::filesystem::path bin_entry_point(const Manifest& manifest);

// The library entry point: `[lib].path`, or `src/lib.nrqba` when the section
// names no path.
std::filesystem::path lib_entry_point(const Manifest& manifest);

// The module a project's library publishes: `[lib].name`, or the package name.
std::string lib_module_name(const Manifest& manifest);

}  // namespace nirq
