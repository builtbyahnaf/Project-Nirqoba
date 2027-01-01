// Artifact manifest for distribution/payload integrity (S6, 1.262-beta).
//
// NIRQOBA-ARTIFACT-MANIFEST-V1 lists role, safe relative path, size and SHA-256
// for each file in a package payload. Verification digests the files beneath a
// chosen root and rejects missing, changed, linked or path-escaping entries.
// Integrity is not authenticity; sign the manifest when authenticity matters.
#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include "nirqoba/SupplyChain/Digest.h"

namespace nirq::supplychain {

inline constexpr std::string_view kArtifactManifestHeader =
    "NIRQOBA-ARTIFACT-MANIFEST-V1";

struct ArtifactEntry {
  std::string role;
  std::string path;
  FileDigest digest;
};

struct ArtifactManifest {
  std::string format_version = "1";
  std::vector<ArtifactEntry> entries;

  bool to_text(std::string& out, std::string& error) const;
  static bool parse(std::string_view text, ArtifactManifest& out,
                    std::string& error);
};

// True for a non-empty '/'-separated relative path with no '.', '..', drive,
// backslash, control, absolute component, trailing dot/space alias or Windows
// reserved device name.
bool is_safe_relative_path(std::string_view path);

// Digests every listed file under root and compares size and SHA-256. Any
// mismatch, missing file, symlink or reparse point fails closed.
bool verify_artifact_manifest(const ArtifactManifest& manifest,
                              const std::filesystem::path& root,
                              std::string& error);

}  // namespace nirq::supplychain
