#include "nirqoba/SupplyChain/Lockfile.h"

#include <algorithm>
#include <set>
#include <system_error>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#include "nirqoba/NVE/ProofCrypto.h"
#include "nirqoba/SupplyChain/Canonical.h"
#include "nirqoba/SupplyChain/Digest.h"

namespace nirq::supplychain {
namespace {

namespace fs = std::filesystem;

constexpr std::size_t kMaxTreeFiles = 100000;
constexpr int kMaxTreeDepth = 32;

bool bounded_text(std::string_view text, std::size_t max_len) {
  if (text.empty() || text.size() > max_len) return false;
  for (const unsigned char ch : text) {
    if (ch < 0x20u || ch == 0x7fu) return false;
  }
  return true;
}

bool collect_tree_files(const fs::path& root, const fs::path& directory,
                        int depth, std::vector<std::string>& relative_paths,
                        std::string& error) {
  if (depth > kMaxTreeDepth) {
    error = "project tree exceeds the directory depth limit";
    return false;
  }
  std::error_code ec;
  fs::directory_iterator iterator(directory, ec);
  if (ec) {
    error = "cannot read project directory '" + directory.generic_string() + "'";
    return false;
  }
  std::vector<fs::path> children;
  for (const auto& entry : iterator) {
    children.push_back(entry.path());
  }
  std::sort(children.begin(), children.end());
  for (const auto& child : children) {
    std::error_code link_ec;
    const fs::file_status status = fs::symlink_status(child, link_ec);
    if (link_ec) {
      error = "cannot inspect '" + child.generic_string() + "'";
      return false;
    }
    if (fs::is_symlink(status)) {
      error = "symbolic links are not allowed in the project tree: '" +
              child.generic_string() + "'";
      return false;
    }
#ifdef _WIN32
    const DWORD attributes = GetFileAttributesW(child.wstring().c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES &&
        (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
      error = "reparse points are not allowed in the project tree: '" +
              child.generic_string() + "'";
      return false;
    }
#endif
    if (fs::is_directory(status)) {
      if (!collect_tree_files(root, child, depth + 1, relative_paths, error)) {
        return false;
      }
    } else if (fs::is_regular_file(status)) {
      if (relative_paths.size() >= kMaxTreeFiles) {
        error = "project tree exceeds the file-count limit";
        return false;
      }
      const fs::path relative = child.lexically_relative(root);
      relative_paths.push_back(relative.generic_string());
    }
  }
  return true;
}

}  // namespace

bool compute_tree_digest(const std::filesystem::path& project_root,
                         std::string& out_sha256, std::string& error) {
  out_sha256.clear();
  error.clear();
  const fs::path manifest = project_root / "Nirqoba.toml";
  if (!is_plain_regular_file(manifest)) {
    error = "project manifest '" + manifest.generic_string() +
            "' is missing or not a plain regular file";
    return false;
  }
  std::vector<std::string> relative_paths;
  relative_paths.push_back("Nirqoba.toml");
  for (const char* subdirectory : {"src", "lib"}) {
    const fs::path directory = project_root / subdirectory;
    std::error_code ec;
    const fs::file_status status = fs::symlink_status(directory, ec);
    if (ec || !fs::exists(status)) continue;
    if (fs::is_symlink(status)) {
      error = "symbolic links are not allowed in the project tree: '" +
              directory.generic_string() + "'";
      return false;
    }
#ifdef _WIN32
    const DWORD attributes = GetFileAttributesW(directory.wstring().c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES ||
        (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
      error = "reparse points are not allowed in the project tree: '" +
              directory.generic_string() + "'";
      return false;
    }
#endif
    if (!fs::is_directory(status)) continue;
    if (!collect_tree_files(project_root, directory, 0, relative_paths, error)) {
      return false;
    }
  }
  std::sort(relative_paths.begin(), relative_paths.end());
  nirq::nve::proof::Sha256 hasher;
  hasher.update("nirqoba-tree-v1\n");
  for (const auto& relative : relative_paths) {
    FileDigest digest;
    if (!digest_file(project_root / fs::path(relative), digest, error)) {
      return false;
    }
    const std::string line = percent_encode(relative) + "|" +
                             std::to_string(digest.size_bytes) + "|" +
                             digest.sha256 + "\n";
    hasher.update(line);
  }
  out_sha256 = hasher.hex_digest();
  return out_sha256.size() == 64;
}

bool Lockfile::to_text(std::string& out, std::string& error) const {
  out.clear();
  error.clear();
  if (format_version != "1") {
    error = "unsupported lockfile format version";
    return false;
  }
  if (!is_valid_identifier(root_name) || !bounded_text(root_version, 128) ||
      !is_sha256_hex(root_tree_sha256)) {
    error = "lockfile root entry is incomplete or malformed";
    return false;
  }
  std::vector<LockedDependency> sorted = dependencies;
  std::sort(sorted.begin(), sorted.end(),
            [](const LockedDependency& a, const LockedDependency& b) {
              return a.name < b.name;
            });
  for (std::size_t i = 1; i < sorted.size(); ++i) {
    if (sorted[i - 1].name == sorted[i].name) {
      error = "duplicate dependency in lockfile";
      return false;
    }
  }
  CanonicalWriter writer(kLockfileHeader);
  writer.add("format_version", format_version);
  writer.add("root_name", root_name);
  writer.add("root_version", root_version);
  writer.add("root_tree_sha256", root_tree_sha256);
  for (const auto& dep : sorted) {
    if (!is_valid_identifier(dep.name) || !bounded_text(dep.version, 128) ||
        !is_sha256_hex(dep.tree_sha256)) {
      error = "malformed dependency entry in lockfile";
      return false;
    }
    writer.add_encoded(
        "dependency",
        join_components({dep.name, dep.version, dep.tree_sha256}));
  }
  if (!writer.ok()) {
    error = "lockfile exceeds canonical document bounds";
    return false;
  }
  out = writer.finish();
  return true;
}

bool Lockfile::parse(std::string_view text, Lockfile& out,
                     std::string& error) {
  out = Lockfile{};
  error.clear();
  static const std::set<std::string> kAllowed = {
      "format_version", "root_name", "root_version", "root_tree_sha256",
      "dependency",
  };
  CanonicalObject object;
  if (!object.parse(text, std::string(kLockfileHeader), kAllowed, error)) {
    return false;
  }
  if (!object.required("format_version", out.format_version, error) ||
      !object.required("root_name", out.root_name, error) ||
      !object.required("root_version", out.root_version, error) ||
      !object.required("root_tree_sha256", out.root_tree_sha256, error)) {
    return false;
  }
  std::vector<std::string> entries;
  if (!object.list_encoded("dependency", entries, error)) return false;
  for (const auto& entry : entries) {
    std::vector<std::string> parts;
    if (!split_components(entry, parts, error) || parts.size() != 3) {
      error = error.empty() ? "malformed lockfile dependency entry" : error;
      return false;
    }
    out.dependencies.push_back(
        LockedDependency{parts[0], parts[1], parts[2]});
  }
  std::string canonical;
  Lockfile normalized = out;
  if (!normalized.to_text(canonical, error)) return false;
  if (canonical != object.canonical_text()) {
    if (error.empty()) error = "lockfile is not canonical";
    return false;
  }
  return true;
}

bool lockfiles_match(const Lockfile& expected, const Lockfile& recorded,
                     std::string& error) {
  error.clear();
  if (expected.root_name != recorded.root_name ||
      expected.root_version != recorded.root_version) {
    error = "lockfile root package name or version does not match the project";
    return false;
  }
  if (expected.root_tree_sha256 != recorded.root_tree_sha256) {
    error = "root project tree changed since the lockfile was written";
    return false;
  }
  auto find_dep = [](const Lockfile& lock, std::string_view name)
      -> const LockedDependency* {
    for (const auto& dep : lock.dependencies) {
      if (dep.name == name) return &dep;
    }
    return nullptr;
  };
  for (const auto& dep : expected.dependencies) {
    const LockedDependency* existing = find_dep(recorded, dep.name);
    if (existing == nullptr) {
      error = "lockfile is missing dependency '" + dep.name + "'";
      return false;
    }
    if (existing->version != dep.version) {
      error = "lockfile version for dependency '" + dep.name +
              "' does not match its manifest";
      return false;
    }
    if (existing->tree_sha256 != dep.tree_sha256) {
      error = "dependency '" + dep.name +
              "' tree changed since the lockfile was written";
      return false;
    }
  }
  for (const auto& dep : recorded.dependencies) {
    if (find_dep(expected, dep.name) == nullptr) {
      error = "lockfile records unexpected dependency '" + dep.name + "'";
      return false;
    }
  }
  return true;
}

}  // namespace nirq::supplychain
