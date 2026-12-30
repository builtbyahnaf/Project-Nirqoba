// Canonical build provenance record (NIRQOBA-PROVENANCE-V1, S6, 1.262-beta).
//
// Provenance describes how an artifact was produced: compiler identity, source
// and tool digests, build configuration, allowlisted environment hashes and
// dependency tree digests. It is integrity-checked (SHA-256 footer) but not
// authenticated until signed or attested. Provenance is NOT a safety claim,
// and reproducibility is explicitly reported as "not-verified" unless a
// separate independent rebuild proves otherwise.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "nirqoba/SupplyChain/Digest.h"

namespace nirq::supplychain {

inline constexpr std::string_view kProvenanceHeader = "NIRQOBA-PROVENANCE-V1";

struct ProvenanceInput {
  std::string role;  // e.g. "source", "manifest"
  std::string path;  // project-relative label or stable path
  FileDigest digest;
};

struct ProvenanceTool {
  std::string role;  // e.g. "linker", "compiler"
  std::string path;
  std::string state = "unavailable";  // "present" | "unavailable"
  FileDigest digest;
};

struct ProvenanceEnv {
  std::string name;
  std::string value_sha256;
};

struct ProvenanceDependency {
  std::string name;
  std::string version;
  std::string tree_sha256;
};

struct BuildProvenance {
  std::string format_version = "1";
  std::string compiler_name = "nirqoba";
  std::string compiler_version;
  std::string compiler_digest_state = "unavailable";
  std::string compiler_sha256;
  // Git revision resolved by reading repository metadata only; no git process
  // is required and absence is recorded as "unavailable".
  std::string source_revision_state = "unavailable";
  std::string source_revision;
  // Dirty-worktree inspection is not performed here; the field is recorded as
  // "not-checked" instead of guessing.
  std::string source_worktree_state = "not-checked";
  std::string build_target;
  std::string build_optimization;
  std::string build_ipo;
  std::string build_pgo;
  bool build_fast_math = false;
  bool build_debug_info = false;
  bool build_debug_runtime = false;
  std::string build_runtime;
  std::string reproducibility = "not-verified";
  std::vector<std::string> capabilities;
  std::vector<std::string> cfg_symbols;
  std::vector<std::string> link_libs;
  std::vector<std::string> link_args;
  std::vector<ProvenanceInput> inputs;
  std::vector<ProvenanceTool> tools;
  std::vector<ProvenanceEnv> environment;
  std::vector<ProvenanceDependency> dependencies;
  // Artifacts: "primary" is required; "object" and "runtime-library" optional.
  std::string artifact_role = "primary";
  std::string artifact_sha256;
  std::uint64_t artifact_size = 0;
  bool has_object = false;
  std::string object_sha256;
  std::uint64_t object_size = 0;

  bool to_text(std::string& out, std::string& error) const;
  static bool parse(std::string_view text, BuildProvenance& out,
                    std::string& error);
  // SHA-256 of the canonical provenance text.
  bool content_digest(FileDigest& out, std::string& error) const;
};

// Allowlist of environment variable names whose values may be hashed into a
// provenance record. Values themselves are never stored.
bool is_allowlisted_environment_name(std::string_view name);
// Captures name + SHA-256(value) only for allowlisted variables that are set.
void capture_environment_hashes(std::vector<ProvenanceEnv>& out);

// Resolves the repository HEAD commit by reading .git metadata with bounded
// reads. Missing, malformed or unreadable metadata yields state "unavailable"
// (never fails the build).
void capture_git_revision(const std::filesystem::path& project_root,
                          std::string& revision, std::string& state);

// Formats a stable label for an input path: project-relative when inside the
// project root, otherwise a generic absolute path. Both use '/' separators.
std::string path_label(const std::filesystem::path& path,
                       const std::filesystem::path& project_root);

}  // namespace nirq::supplychain
