#include "nirqoba/SupplyChain/BuildProvenance.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <set>
#include <system_error>
#include <utility>

#include "nirqoba/NVE/ProofCrypto.h"
#include "nirqoba/SupplyChain/Canonical.h"

namespace nirq::supplychain {
namespace {

namespace fs = std::filesystem;

using nirq::nve::proof::constant_time_equal;
using nirq::nve::proof::sha256_hex;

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

std::string trim_line(std::string_view text) {
  std::size_t start = 0;
  std::size_t end = text.size();
  while (start < end && (text[start] == ' ' || text[start] == '\t' ||
                         text[start] == '\r' || text[start] == '\n')) {
    ++start;
  }
  while (end > start && (text[end - 1] == ' ' || text[end - 1] == '\t' ||
                         text[end - 1] == '\r' || text[end - 1] == '\n')) {
    --end;
  }
  return std::string(text.substr(start, end - start));
}

bool is_git_sha(std::string_view text) {
  if (text.size() != 40) return false;
  for (const char ch : text) {
    if (!((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'))) return false;
  }
  return true;
}

bool valid_git_ref(std::string_view ref) {
  if (ref.empty() || ref.size() > 256) return false;
  if (ref.front() == '/' || ref.back() == '/' || ref.find('\\') != std::string_view::npos) {
    return false;
  }
  if (ref.find("..") != std::string_view::npos) return false;
  for (const char ch : ref) {
    if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
          (ch >= '0' && ch <= '9') || ch == '/' || ch == '-' || ch == '_' ||
          ch == '.')) {
      return false;
    }
  }
  return true;
}

bool read_git_dir(const fs::path& project_root, fs::path& git_dir) {
  const fs::path dot_git = project_root / ".git";
  std::error_code ec;
  const fs::file_status link_status = fs::symlink_status(dot_git, ec);
  if (ec) return false;
  if (fs::is_directory(link_status)) {
    git_dir = dot_git;
    return true;
  }
  if (!fs::is_regular_file(link_status)) return false;
  std::string text;
  std::string error;
  if (!read_bounded_file(dot_git, 4096, text, error)) return false;
  const std::string line = trim_line(text);
  const std::string prefix = "gitdir:";
  if (line.rfind(prefix, 0) != 0) return false;
  const std::string target = trim_line(std::string_view(line).substr(prefix.size()));
  if (target.empty()) return false;
  fs::path resolved(target);
  if (resolved.is_relative()) resolved = project_root / resolved;
  git_dir = resolved.lexically_normal();
  return true;
}

bool resolve_ref(const fs::path& git_dir, std::string_view ref,
                 std::string& revision) {
  std::string content;
  std::string error;
  if (read_bounded_file(git_dir / fs::path(std::string(ref)), 4096, content,
                        error)) {
    const std::string value = trim_line(content);
    if (is_git_sha(value)) {
      revision = value;
      return true;
    }
    return false;
  }
  // Loose refs are absent in packed or fresh repositories; fall back to the
  // bounded packed-refs index.
  std::string packed;
  if (!read_bounded_file(git_dir / "packed-refs", 1024u * 1024u, packed, error)) {
    return false;
  }
  std::size_t start = 0;
  while (start < packed.size()) {
    std::size_t end = packed.find('\n', start);
    if (end == std::string::npos) end = packed.size();
    const std::string line = trim_line(std::string_view(packed).substr(start, end - start));
    start = end + 1;
    if (line.empty() || line[0] == '#' || line[0] == '^') continue;
    const std::size_t space = line.find(' ');
    if (space == std::string::npos) continue;
    if (line.compare(space + 1, std::string::npos, ref) == 0 &&
        is_git_sha(std::string_view(line).substr(0, space))) {
      revision = line.substr(0, space);
      return true;
    }
  }
  return false;
}

}  // namespace

bool BuildProvenance::to_text(std::string& out, std::string& error) const {
  out.clear();
  error.clear();
  if (format_version != "1") {
    error = "unsupported provenance format version";
    return false;
  }
  if (!bounded_text(compiler_name, 64) || !bounded_text(compiler_version, 128)) {
    error = "provenance requires a compiler name and version";
    return false;
  }
  if (!is_known_state_token(compiler_digest_state)) {
    error = "invalid compiler digest state";
    return false;
  }
  if (compiler_digest_state == "present" && !is_sha256_hex(compiler_sha256)) {
    error = "present compiler digest state requires a SHA-256 digest";
    return false;
  }
  if (compiler_digest_state != "present" && !compiler_sha256.empty()) {
    error = "compiler digest must be empty unless its state is present";
    return false;
  }
  if (source_revision_state != "commit" && source_revision_state != "unavailable") {
    error = "invalid source revision state";
    return false;
  }
  if (source_revision_state == "commit" && !is_git_sha(source_revision)) {
    error = "commit revision state requires a 40-hex revision";
    return false;
  }
  if (source_revision_state == "unavailable" && !source_revision.empty()) {
    error = "revision must be empty when unavailable";
    return false;
  }
  if (source_worktree_state != "not-checked") {
    error = "source worktree state must be 'not-checked'";
    return false;
  }
  if (reproducibility != "not-verified") {
    error = "reproducibility must be reported as 'not-verified'";
    return false;
  }
  if (!bounded_text(build_target, 128) || !bounded_text(build_optimization, 64) ||
      !bounded_text(build_ipo, 64) || !bounded_text(build_pgo, 64) ||
      !bounded_text(build_runtime, 64)) {
    error = "provenance build configuration fields are incomplete";
    return false;
  }
  if (!is_sha256_hex(artifact_sha256)) {
    error = "provenance requires a SHA-256 digest for the primary artifact";
    return false;
  }

  CanonicalWriter writer(kProvenanceHeader);
  writer.add("format_version", format_version);
  writer.add("compiler_name", compiler_name);
  writer.add("compiler_version", compiler_version);
  writer.add("compiler_digest_state", compiler_digest_state);
  if (compiler_digest_state == "present") {
    writer.add("compiler_sha256", compiler_sha256);
  }
  writer.add("source_revision_state", source_revision_state);
  if (source_revision_state == "commit") {
    writer.add("source_revision", source_revision);
  }
  writer.add("source_worktree_state", source_worktree_state);
  writer.add("build_target", build_target);
  writer.add("build_optimization", build_optimization);
  writer.add("build_ipo", build_ipo);
  writer.add("build_pgo", build_pgo);
  writer.add("build_fast_math", build_fast_math ? "true" : "false");
  writer.add("build_debug_info", build_debug_info ? "true" : "false");
  writer.add("build_debug_runtime", build_debug_runtime ? "true" : "false");
  writer.add("build_runtime", build_runtime);
  writer.add("reproducibility", reproducibility);

  std::vector<std::string> sorted_caps = capabilities;
  std::sort(sorted_caps.begin(), sorted_caps.end());
  for (const auto& value : sorted_caps) {
    if (!bounded_text(value, 128)) {
      error = "invalid capability entry";
      return false;
    }
    writer.add("capability", value);
  }
  std::vector<std::string> sorted_cfg = cfg_symbols;
  std::sort(sorted_cfg.begin(), sorted_cfg.end());
  for (const auto& value : sorted_cfg) {
    if (!bounded_text(value, 128)) {
      error = "invalid cfg symbol entry";
      return false;
    }
    writer.add("cfg", value);
  }
  std::vector<std::string> sorted_libs = link_libs;
  std::sort(sorted_libs.begin(), sorted_libs.end());
  for (const auto& value : sorted_libs) {
    if (!bounded_text(value, 256)) {
      error = "invalid link library entry";
      return false;
    }
    writer.add("link_lib", value);
  }
  for (const auto& value : link_args) {
    if (!bounded_text(value, 512)) {
      error = "invalid link argument entry";
      return false;
    }
    writer.add("link_arg", value);
  }

  std::vector<ProvenanceInput> sorted_inputs = inputs;
  std::sort(sorted_inputs.begin(), sorted_inputs.end(),
            [](const ProvenanceInput& a, const ProvenanceInput& b) {
              if (a.role != b.role) return a.role < b.role;
              return a.path < b.path;
            });
  for (const auto& input : sorted_inputs) {
    if (!is_valid_identifier(input.role) || !bounded_text(input.path, 1024) ||
        !is_sha256_hex(input.digest.sha256)) {
      error = "invalid provenance input entry";
      return false;
    }
    const std::string joined = join_components(
        {input.role, input.path, input.digest.sha256,
         std::to_string(input.digest.size_bytes)});
    writer.add_encoded("input", joined);
  }

  std::vector<ProvenanceTool> sorted_tools = tools;
  std::sort(sorted_tools.begin(), sorted_tools.end(),
            [](const ProvenanceTool& a, const ProvenanceTool& b) {
              if (a.role != b.role) return a.role < b.role;
              return a.path < b.path;
            });
  for (const auto& tool : sorted_tools) {
    if (!is_valid_identifier(tool.role) || !bounded_text(tool.path, 1024)) {
      error = "invalid provenance tool entry";
      return false;
    }
    if (tool.state == "present") {
      if (!is_sha256_hex(tool.digest.sha256)) {
        error = "present tool requires a SHA-256 digest";
        return false;
      }
    } else if (tool.state == "unavailable") {
      if (!tool.digest.sha256.empty() || tool.digest.size_bytes != 0) {
        error = "unavailable tool must not carry a digest";
        return false;
      }
    } else {
      error = "invalid provenance tool state";
      return false;
    }
    const std::string joined = join_components(
        {tool.role, tool.path, tool.state, tool.digest.sha256,
         std::to_string(tool.digest.size_bytes)});
    writer.add_encoded("tool", joined);
  }

  std::vector<ProvenanceEnv> sorted_env = environment;
  std::sort(sorted_env.begin(), sorted_env.end(),
            [](const ProvenanceEnv& a, const ProvenanceEnv& b) {
              return a.name < b.name;
            });
  for (const auto& env : sorted_env) {
    if (!is_allowlisted_environment_name(env.name) ||
        !is_sha256_hex(env.value_sha256)) {
      error = "invalid environment hash entry";
      return false;
    }
    writer.add_encoded("env", join_components({env.name, env.value_sha256}));
  }

  std::vector<ProvenanceDependency> sorted_deps = dependencies;
  std::sort(sorted_deps.begin(), sorted_deps.end(),
            [](const ProvenanceDependency& a, const ProvenanceDependency& b) {
              return a.name < b.name;
            });
  for (const auto& dep : sorted_deps) {
    if (!is_valid_identifier(dep.name) || !bounded_text(dep.version, 128) ||
        !is_sha256_hex(dep.tree_sha256)) {
      error = "invalid dependency provenance entry";
      return false;
    }
    writer.add_encoded(
        "dependency", join_components({dep.name, dep.version, dep.tree_sha256}));
  }

  writer.add_encoded(
      "artifact",
      join_components({artifact_role, artifact_sha256,
                       std::to_string(artifact_size)}));
  if (has_object) {
    if (!is_sha256_hex(object_sha256)) {
      error = "object artifact requires a SHA-256 digest";
      return false;
    }
    writer.add_encoded(
        "artifact",
        join_components({"object", object_sha256,
                         std::to_string(object_size)}));
  }
  if (!writer.ok()) {
    error = "provenance exceeds canonical document bounds";
    return false;
  }
  out = writer.finish();
  return true;
}

bool BuildProvenance::parse(std::string_view text, BuildProvenance& out,
                            std::string& error) {
  out = BuildProvenance{};
  error.clear();
  static const std::set<std::string> kAllowed = {
      "format_version",      "compiler_name",        "compiler_version",
      "compiler_digest_state", "compiler_sha256",    "source_revision_state",
      "source_revision",     "source_worktree_state", "build_target",
      "build_optimization",  "build_ipo",            "build_pgo",
      "build_fast_math",     "build_debug_info",     "build_debug_runtime",
      "build_runtime",       "reproducibility",      "capability",
      "cfg",                 "link_lib",             "link_arg",
      "input",               "tool",                 "env",
      "dependency",          "artifact",
  };
  CanonicalObject object;
  if (!object.parse(text, std::string(kProvenanceHeader), kAllowed, error)) {
    return false;
  }
  auto required = [&](std::string_view key, std::string& value) {
    return object.required(key, value, error);
  };
  if (!required("format_version", out.format_version) ||
      !required("compiler_name", out.compiler_name) ||
      !required("compiler_version", out.compiler_version) ||
      !required("compiler_digest_state", out.compiler_digest_state) ||
      !required("source_revision_state", out.source_revision_state) ||
      !required("source_worktree_state", out.source_worktree_state) ||
      !required("build_target", out.build_target) ||
      !required("build_optimization", out.build_optimization) ||
      !required("build_ipo", out.build_ipo) ||
      !required("build_pgo", out.build_pgo) ||
      !required("build_runtime", out.build_runtime) ||
      !required("reproducibility", out.reproducibility)) {
    return false;
  }
  bool present = false;
  if (!object.optional("compiler_sha256", out.compiler_sha256, present, error))
    return false;
  if (!object.optional("source_revision", out.source_revision, present, error))
    return false;
  auto required_bool = [&](std::string_view key, bool& target) {
    std::string token;
    if (!object.required(key, token, error)) return false;
    if (!parse_bool_token(token, target)) {
      error = "field '" + std::string(key) + "' is not a boolean token";
      return false;
    }
    return true;
  };
  if (!required_bool("build_fast_math", out.build_fast_math) ||
      !required_bool("build_debug_info", out.build_debug_info) ||
      !required_bool("build_debug_runtime", out.build_debug_runtime)) {
    return false;
  }
  auto read_list = [&](std::string_view key, std::vector<std::string>& values) {
    return object.list(key, values, error);
  };
  if (!read_list("capability", out.capabilities) ||
      !read_list("cfg", out.cfg_symbols) ||
      !read_list("link_lib", out.link_libs) ||
      !read_list("link_arg", out.link_args)) {
    return false;
  }

  std::vector<std::string> entries;
  if (!object.list_encoded("input", entries, error)) return false;
  for (const auto& entry : entries) {
    std::vector<std::string> parts;
    if (!split_components(entry, parts, error) || parts.size() != 4 ||
        !is_valid_identifier(parts[0]) || !is_sha256_hex(parts[2])) {
      error = error.empty() ? "malformed provenance input entry" : error;
      return false;
    }
    std::uint64_t size = 0;
    if (!canonical_uint(parts[3], size)) {
      error = "non-canonical input size";
      return false;
    }
    ProvenanceInput input;
    input.role = parts[0];
    input.path = parts[1];
    input.digest.sha256 = parts[2];
    input.digest.size_bytes = size;
    out.inputs.push_back(std::move(input));
  }

  entries.clear();
  if (!object.list_encoded("tool", entries, error)) return false;
  for (const auto& entry : entries) {
    std::vector<std::string> parts;
    if (!split_components(entry, parts, error) || parts.size() != 5 ||
        !is_valid_identifier(parts[0])) {
      error = error.empty() ? "malformed provenance tool entry" : error;
      return false;
    }
    std::uint64_t size = 0;
    if (!canonical_uint(parts[4], size)) {
      error = "non-canonical tool size";
      return false;
    }
    ProvenanceTool tool;
    tool.role = parts[0];
    tool.path = parts[1];
    tool.state = parts[2];
    tool.digest.sha256 = parts[3];
    tool.digest.size_bytes = size;
    out.tools.push_back(std::move(tool));
  }

  entries.clear();
  if (!object.list_encoded("env", entries, error)) return false;
  for (const auto& entry : entries) {
    std::vector<std::string> parts;
    if (!split_components(entry, parts, error) || parts.size() != 2 ||
        !is_allowlisted_environment_name(parts[0]) ||
        !is_sha256_hex(parts[1])) {
      error = error.empty() ? "malformed environment hash entry" : error;
      return false;
    }
    out.environment.push_back(ProvenanceEnv{parts[0], parts[1]});
  }

  entries.clear();
  if (!object.list_encoded("dependency", entries, error)) return false;
  for (const auto& entry : entries) {
    std::vector<std::string> parts;
    if (!split_components(entry, parts, error) || parts.size() != 3 ||
        !is_valid_identifier(parts[0]) || !is_sha256_hex(parts[2])) {
      error = error.empty() ? "malformed dependency provenance entry" : error;
      return false;
    }
    out.dependencies.push_back(
        ProvenanceDependency{parts[0], parts[1], parts[2]});
  }

  entries.clear();
  if (!object.list_encoded("artifact", entries, error)) return false;
  bool saw_primary = false;
  for (const auto& entry : entries) {
    std::vector<std::string> parts;
    if (!split_components(entry, parts, error) || parts.size() != 3 ||
        !is_sha256_hex(parts[1])) {
      error = error.empty() ? "malformed artifact entry" : error;
      return false;
    }
    std::uint64_t size = 0;
    if (!canonical_uint(parts[2], size)) {
      error = "non-canonical artifact size";
      return false;
    }
    if (parts[0] == "primary") {
      if (saw_primary) {
        error = "duplicate primary artifact entry";
        return false;
      }
      saw_primary = true;
      out.artifact_role = "primary";
      out.artifact_sha256 = parts[1];
      out.artifact_size = size;
    } else if (parts[0] == "object") {
      if (out.has_object) {
        error = "duplicate object artifact entry";
        return false;
      }
      out.has_object = true;
      out.object_sha256 = parts[1];
      out.object_size = size;
    } else {
      error = "unknown artifact role";
      return false;
    }
  }
  if (!saw_primary) {
    error = "provenance lacks a primary artifact entry";
    return false;
  }
  // Re-serialize and require byte-identical canonical form. This rejects
  // duplicate scalar fields, unsorted lists and any non-canonical encoding.
  std::string canonical;
  BuildProvenance normalized = out;
  if (!normalized.to_text(canonical, error)) return false;
  if (canonical != object.canonical_text()) {
    if (error.empty()) error = "provenance document is not canonical";
    return false;
  }
  return true;
}

bool BuildProvenance::content_digest(FileDigest& out, std::string& error) const {
  std::string text;
  if (!to_text(text, error)) return false;
  return digest_bytes(text, out);
}

bool is_allowlisted_environment_name(std::string_view name) {
  static constexpr std::string_view kNames[] = {
      "CC", "CXX", "LLVM_CONFIG", "NIRQOBA_LLVM_ROOT", "NIRQOBA_LINKER",
      "NIRQOBA_PROFILE_RUNTIME", "SOURCE_DATE_EPOCH", "VULKAN_SDK",
  };
  for (const auto candidate : kNames) {
    if (name == candidate) return true;
  }
  return false;
}

void capture_environment_hashes(std::vector<ProvenanceEnv>& out) {
  out.clear();
  static constexpr const char* kNames[] = {
      "CC", "CXX", "LLVM_CONFIG", "NIRQOBA_LLVM_ROOT", "NIRQOBA_LINKER",
      "NIRQOBA_PROFILE_RUNTIME", "SOURCE_DATE_EPOCH", "VULKAN_SDK",
  };
  for (const char* name : kNames) {
    const char* value = std::getenv(name);
    if (value == nullptr) continue;
    out.push_back(ProvenanceEnv{name, sha256_hex(std::string_view(value))});
  }
}

void capture_git_revision(const std::filesystem::path& project_root,
                          std::string& revision, std::string& state) {
  revision.clear();
  state = "unavailable";
  fs::path git_dir;
  if (!read_git_dir(project_root, git_dir)) return;
  std::string head;
  std::string error;
  if (!read_bounded_file(git_dir / "HEAD", 4096, head, error)) return;
  const std::string trimmed = trim_line(head);
  if (is_git_sha(trimmed)) {
    revision = trimmed;
    state = "commit";
    return;
  }
  const std::string ref_prefix = "ref:";
  if (trimmed.rfind(ref_prefix, 0) != 0) return;
  const std::string ref = trim_line(std::string_view(trimmed).substr(ref_prefix.size()));
  if (!valid_git_ref(ref)) return;
  std::string resolved;
  if (!resolve_ref(git_dir, ref, resolved)) return;
  revision = resolved;
  state = "commit";
}

std::string path_label(const std::filesystem::path& path,
                       const std::filesystem::path& project_root) {
  std::error_code path_ec;
  std::error_code root_ec;
  const fs::path absolute_path = fs::weakly_canonical(path, path_ec);
  const fs::path absolute_root = fs::weakly_canonical(project_root, root_ec);
  if (!path_ec && !root_ec) {
    const fs::path relative = absolute_path.lexically_relative(absolute_root);
    if (!relative.empty() && !relative.is_absolute()) {
      const std::string generic = relative.generic_string();
      if (generic != ".." && generic.rfind("../", 0) != 0) return generic;
    }
    return absolute_path.generic_string();
  }
  return path.lexically_normal().generic_string();
}

}  // namespace nirq::supplychain
