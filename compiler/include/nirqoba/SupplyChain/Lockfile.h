// Deterministic dependency lockfile and project tree digest (S6, 1.262-beta).
//
// NIRQOBA-LOCK-V1 records the exact content digest of the root project and
// every path dependency. The tree digest covers Nirqoba.toml plus every plain
// regular file under src/ and lib/, sorted by normalized relative path, so any
// source, manifest or library change invalidates the lock entry. The tree
// digest is an integrity identifier, not an authenticity proof; authenticity
// requires a signature over the document.
#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace nirq::supplychain {

inline constexpr std::string_view kLockfileHeader = "NIRQOBA-LOCK-V1";

struct LockedDependency {
  std::string name;
  std::string version;
  std::string tree_sha256;
};

struct Lockfile {
  std::string format_version = "1";
  std::string root_name;
  std::string root_version;
  std::string root_tree_sha256;
  std::vector<LockedDependency> dependencies;

  bool to_text(std::string& out, std::string& error) const;
  static bool parse(std::string_view text, Lockfile& out, std::string& error);
};

// Computes the deterministic tree digest of a project directory. Fails on
// symbolic links or reparse points inside the covered trees, on missing
// Nirqoba.toml, and when the file-count or depth bounds are exceeded.
bool compute_tree_digest(const std::filesystem::path& project_root,
                         std::string& out_sha256, std::string& error);

// Compares a freshly computed lockfile with the recorded one. Returns false and
// names the first mismatch (missing, extra, version or tree digest).
bool lockfiles_match(const Lockfile& expected, const Lockfile& recorded,
                     std::string& error);

}  // namespace nirq::supplychain
