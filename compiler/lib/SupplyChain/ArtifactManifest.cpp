#include "nirqoba/SupplyChain/ArtifactManifest.h"

#include <algorithm>
#include <set>
#include <utility>

#include "nirqoba/NVE/ProofCrypto.h"
#include "nirqoba/SupplyChain/Canonical.h"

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

bool is_reserved_device_component(std::string_view component) {
  // Windows resolves device names in any directory and strips trailing dots
  // and spaces, so a manifest component must not collapse into such a name.
  if (component.empty()) return true;
  const char last = component.back();
  if (last == '.' || last == ' ') return true;
  const std::size_t dot = component.find('.');
  const std::string_view base =
      dot == std::string_view::npos ? component : component.substr(0, dot);
  char upper[8] = {};
  if (base.empty() || base.size() > 4) return false;
  for (std::size_t i = 0; i < base.size(); ++i) {
    char ch = base[i];
    if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
    upper[i] = ch;
  }
  const std::string_view name(upper, base.size());
  if (name == "CON" || name == "PRN" || name == "AUX" || name == "NUL") {
    return true;
  }
  if (name.size() == 4 && (name.substr(0, 3) == "COM" || name.substr(0, 3) == "LPT")) {
    return name[3] >= '1' && name[3] <= '9';
  }
  return false;
}

}  // namespace

bool is_safe_relative_path(std::string_view path) {
  if (path.empty() || path.size() > 1024) return false;
  if (path.front() == '/') return false;
  if (path.find('\\') != std::string_view::npos ||
      path.find(':') != std::string_view::npos) {
    return false;
  }
  std::size_t start = 0;
  while (start <= path.size()) {
    const std::size_t slash = path.find('/', start);
    const std::string_view component =
        slash == std::string_view::npos ? path.substr(start)
                                        : path.substr(start, slash - start);
    if (component.empty() || component == "." || component == "..") return false;
    if (is_reserved_device_component(component)) return false;
    for (const unsigned char ch : component) {
      if (ch < 0x20u || ch == 0x7fu) return false;
    }
    if (slash == std::string_view::npos) break;
    start = slash + 1;
    if (start == path.size()) return false;
  }
  return true;
}

bool ArtifactManifest::to_text(std::string& out, std::string& error) const {
  out.clear();
  error.clear();
  if (format_version != "1") {
    error = "unsupported artifact manifest format version";
    return false;
  }
  if (entries.empty()) {
    error = "artifact manifest requires at least one entry";
    return false;
  }
  std::vector<ArtifactEntry> sorted = entries;
  std::sort(sorted.begin(), sorted.end(),
            [](const ArtifactEntry& a, const ArtifactEntry& b) {
              if (a.role != b.role) return a.role < b.role;
              return a.path < b.path;
            });
  for (std::size_t i = 1; i < sorted.size(); ++i) {
    if (sorted[i - 1].role == sorted[i].role &&
        sorted[i - 1].path == sorted[i].path) {
      error = "duplicate artifact manifest entry";
      return false;
    }
  }
  CanonicalWriter writer(kArtifactManifestHeader);
  writer.add("format_version", format_version);
  for (const auto& entry : sorted) {
    if (!is_valid_identifier(entry.role) ||
        !is_safe_relative_path(entry.path) ||
        !is_sha256_hex(entry.digest.sha256)) {
      error = "malformed artifact manifest entry";
      return false;
    }
    writer.add_encoded(
        "entry", join_components({entry.role, entry.path,
                                  entry.digest.sha256,
                                  std::to_string(entry.digest.size_bytes)}));
  }
  if (!writer.ok()) {
    error = "artifact manifest exceeds canonical document bounds";
    return false;
  }
  out = writer.finish();
  return true;
}

bool ArtifactManifest::parse(std::string_view text, ArtifactManifest& out,
                             std::string& error) {
  out = ArtifactManifest{};
  error.clear();
  static const std::set<std::string> kAllowed = {"format_version", "entry"};
  CanonicalObject object;
  if (!object.parse(text, std::string(kArtifactManifestHeader), kAllowed,
                    error)) {
    return false;
  }
  if (!object.required("format_version", out.format_version, error)) {
    return false;
  }
  std::vector<std::string> raw_entries;
  if (!object.list_encoded("entry", raw_entries, error)) return false;
  for (const auto& raw : raw_entries) {
    std::vector<std::string> parts;
    if (!split_components(raw, parts, error) || parts.size() != 4) {
      error = error.empty() ? "malformed artifact manifest entry" : error;
      return false;
    }
    std::uint64_t size = 0;
    if (!canonical_uint(parts[3], size)) {
      error = "non-canonical artifact manifest entry size";
      return false;
    }
    out.entries.push_back(
        ArtifactEntry{parts[0], parts[1], FileDigest{parts[2], size}});
  }
  std::string canonical;
  ArtifactManifest normalized = out;
  if (!normalized.to_text(canonical, error)) return false;
  if (canonical != object.canonical_text()) {
    if (error.empty()) error = "artifact manifest is not canonical";
    return false;
  }
  return true;
}

bool verify_artifact_manifest(const ArtifactManifest& manifest,
                              const std::filesystem::path& root,
                              std::string& error) {
  error.clear();
  if (manifest.entries.empty()) {
    error = "artifact manifest contains no entries";
    return false;
  }
  for (const auto& entry : manifest.entries) {
    if (!is_safe_relative_path(entry.path)) {
      error = "artifact manifest contains an unsafe path";
      return false;
    }
    if (!is_sha256_hex(entry.digest.sha256)) {
      error = "artifact manifest contains a malformed digest";
      return false;
    }
    FileDigest actual;
    std::string digest_error;
    if (!digest_file(root / std::filesystem::path(entry.path), actual,
                     digest_error)) {
      error = "artifact '" + entry.role + ":" + entry.path +
              "' failed verification: " + digest_error;
      return false;
    }
    if (actual.size_bytes != entry.digest.size_bytes ||
        !constant_time_equal(actual.sha256, entry.digest.sha256)) {
      error = "artifact '" + entry.role + ":" + entry.path +
              "' digest does not match the manifest";
      return false;
    }
  }
  return true;
}

}  // namespace nirq::supplychain
