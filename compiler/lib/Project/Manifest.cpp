#include "nirqoba/Project/Manifest.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

#include "nirqoba/Diagnostics/Diagnostic.h"

namespace nirq {
using namespace std;
namespace {

namespace fs = filesystem;

string trim(const string& text) {
  size_t begin = 0;
  size_t end = text.size();
  while (begin < end && isspace(static_cast<unsigned char>(text[begin])))
    ++begin;
  while (end > begin && isspace(static_cast<unsigned char>(text[end - 1])))
    --end;
  return text.substr(begin, end - begin);
}

// True when the quote at `index` is preceded by an odd number of backslashes:
// the backslash escapes the quote. `\\"` is an escaped backslash followed by a
// closing quote, so the quote still ends the string.
bool quote_is_escaped(const string& text, size_t index) {
  size_t backslashes = 0;
  while (index > backslashes && text[index - backslashes - 1] == '\\')
    ++backslashes;
  return (backslashes % 2) != 0;
}

// Removes a trailing comment. A `#` inside a quoted string is text, so the
// scanner tracks one level of quoting while looking for the comment marker.
string strip_comment(const string& line) {
  bool in_string = false;
  for (size_t i = 0; i < line.size(); ++i) {
    const char c = line[i];
    if (c == '"' && !quote_is_escaped(line, i)) in_string = !in_string;
    if (c == '#' && !in_string) return line.substr(0, i);
  }
  return line;
}

string unquote(const string& text) {
  if (text.size() < 2 || text.front() != '"' || text.back() != '"')
    return {};
  string value;
  for (size_t i = 1; i + 1 < text.size(); ++i) {
    if (text[i] == '\\' && i + 2 < text.size()) {
      const char escaped = text[++i];
      if (escaped == 'n') value.push_back('\n');
      else if (escaped == 't') value.push_back('\t');
      else value.push_back(escaped);
      continue;
    }
    value.push_back(text[i]);
  }
  return value;
}

// Splits `text` at commas that are not inside a quoted string.
vector<string> split_list(const string& text) {
  vector<string> parts;
  string current;
  bool in_string = false;
  for (size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    if (c == '"' && !quote_is_escaped(text, i)) in_string = !in_string;
    if (c == ',' && !in_string) {
      parts.push_back(trim(current));
      current.clear();
      continue;
    }
    current.push_back(c);
  }
  const string last = trim(current);
  if (!last.empty()) parts.push_back(last);
  return parts;
}

// Splits `key = value` at the first `=` that is not inside a quoted string.
bool split_assignment(const string& line, string& key, string& value) {
  bool in_string = false;
  for (size_t i = 0; i < line.size(); ++i) {
    const char c = line[i];
    if (c == '"' && !quote_is_escaped(line, i)) in_string = !in_string;
    if (c == '=' && !in_string) {
      key = trim(line.substr(0, i));
      value = trim(line.substr(i + 1));
      return !key.empty();
    }
  }
  return false;
}

bool is_string_value(const string& value) {
  return value.size() >= 2 && value.front() == '"' && value.back() == '"';
}

bool is_array_value(const string& value) {
  return value.size() >= 2 && value.front() == '[' && value.back() == ']';
}

bool is_table_value(const string& value) {
  return value.size() >= 2 && value.front() == '{' && value.back() == '}';
}

}  // namespace

bool load_manifest(const fs::path& project_dir, Manifest& out,
                   DiagnosticEngine& diagnostics) {
  out = Manifest{};
  out.root = project_dir;

  const fs::path path = out.manifest_path();
  ifstream file(path);
  if (!file.is_open()) {
    diagnostics.error(diag::kInvalidManifest, SourceLocation{},
                      "cannot open project manifest '" + path.string() + "'");
    return false;
  }

  auto fail = [&](int line_number, const string& message) {
    diagnostics.error(diag::kInvalidManifest, SourceLocation{},
                      path.string() + ":" + to_string(line_number) + ": " +
                          message);
    return false;
  };

  string section;
  bool ignored_section = false;
  string text;
  int line_number = 0;
  while (getline(file, text)) {
    ++line_number;
    // A UTF-8 byte-order mark is part of the encoding, not the first key: left
    // in place it makes `[package]` read as an unknown character.
    if (line_number == 1 && text.size() >= 3 &&
        static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF)
      text.erase(0, 3);
    const string line = trim(strip_comment(text));
    if (line.empty()) continue;

    if (line.front() == '[') {
      if (line.back() != ']')
        return fail(line_number, "expected ']' to close the section header");
      section = trim(line.substr(1, line.size() - 2));
      if (section == "package" || section == "bin" || section == "lib" ||
          section == "dependencies" || section == "build" ||
          section == "nve" || section == "nve.trust" ||
          section == "capability") {
        ignored_section = false;
        if (section == "bin") out.has_bin = true;
        if (section == "lib") out.has_lib = true;
      } else {
        // A section this release does not use (such as a future registry table)
        // is skipped, so adding one is not an error here.
        ignored_section = true;
      }
      continue;
    }
    if (ignored_section) continue;

    string key;
    string value;
    if (!split_assignment(line, key, value))
      return fail(line_number, "expected 'key = value'");

    // A key outside any table has no owner. Ignoring it hides a typo in the
    // section header, which is exactly the mistake a manifest check should name.
    if (section.empty())
      return fail(line_number, "expected a '[section]' header before '" + key +
                                   "'");

    if (section == "package") {
      if (key == "authors") {
        if (!is_array_value(value))
          return fail(line_number, "expected an array of strings for 'authors'");
        out.authors = split_list(value.substr(1, value.size() - 2));
        for (string& author : out.authors) {
          if (!is_string_value(author))
            return fail(line_number, "expected a quoted author name");
          author = unquote(author);
        }
        continue;
      }
      if (key != "name" && key != "version") continue;
      if (!is_string_value(value))
        return fail(line_number, "expected a quoted string for '" + key + "'");
      if (key == "name") out.package_name = unquote(value);
      else out.version = unquote(value);
      continue;
    }

    if (section == "bin" || section == "lib") {
      if (key != "path" && key != "name") continue;
      if (!is_string_value(value))
        return fail(line_number, "expected a quoted string for '" + key + "'");
      if (key == "path") {
        if (section == "bin") out.bin_path = unquote(value);
        else out.lib_path = unquote(value);
      } else if (section == "lib") {
        out.lib_name = unquote(value);
      }
      continue;
    }

    if (section == "nve") {
      if (key == "policy") {
        if (!is_string_value(value))
          return fail(line_number, "expected a quoted string for 'policy'");
        const string mode_text = unquote(value);
        if (!nve::parse_nve_policy_mode(mode_text, out.nve_policy))
          return fail(line_number, "invalid [nve] policy '" + mode_text +
                                       "'; expected advisory or enforce");
        out.has_nve_policy = true;
      }
      continue;
    }

    if (section == "capability") {
      if (key == "runtime") {
        if (!is_string_value(value))
          return fail(line_number, "expected a quoted string for 'runtime'");
        const string mode_text = unquote(value);
        if (!nve::parse_capability_runtime_mode(
                mode_text, out.capability_runtime))
          return fail(line_number, "invalid [capability] runtime '" + mode_text +
                                       "'; expected optional or require");
        out.has_capability_runtime = true;
      }
      continue;
    }

    if (section == "nve.trust") {
      if (key == "mode") {
        if (!is_string_value(value))
          return fail(line_number, "expected a quoted string for 'mode'");
        const string mode_text = unquote(value);
        if (!nve::ffi::parse_trust_policy_mode(mode_text, out.nve_trust_mode))
          return fail(line_number, "invalid [nve.trust] mode '" + mode_text +
                                       "'; expected advisory or strict");
        out.has_nve_trust_policy = true;
      } else if (key == "min_level") {
        if (!is_string_value(value))
          return fail(line_number, "expected a quoted string for 'min_level'");
        const string level_text = unquote(value);
        if (!nve::ffi::parse_trust_level(level_text, out.nve_trust_min))
          return fail(line_number, "invalid [nve.trust] min_level '" +
                                       level_text + "'");
        out.has_nve_trust_min = true;
      } else if (key == "metadata") {
        if (!is_array_value(value))
          return fail(line_number,
                      "expected an array of strings for 'metadata'");
        for (const string& item :
             split_list(value.substr(1, value.size() - 2))) {
          if (!is_string_value(item))
            return fail(line_number,
                        "expected a quoted string inside 'metadata'");
          const fs::path p(unquote(item));
          const fs::path resolved =
              (p.is_absolute() ? p : out.root / p).lexically_normal();
          out.nve_trust_metadata.push_back(resolved.string());
        }
      }
      continue;
    }

    if (section == "dependencies") {
      if (!is_table_value(value))
        return fail(line_number,
                    "expected an inline table like { path = \"../name\" }");
      const string body = value.substr(1, value.size() - 2);
      string path_value;
      string dep_version;
      string dep_sha256;
      string dep_metadata;
      bool dep_has_trust = false;
      nve::ffi::TrustLevel dep_trust = nve::ffi::TrustLevel::Unspecified;
      vector<string> seen_fields;
      for (const string& entry : split_list(body)) {
        string field_key;
        string field_value;
        if (!split_assignment(entry, field_key, field_value))
          return fail(line_number, "expected 'key = value' in the dependency");
        // A repeated field would silently let the last spelling win; an
        // unknown field would silently be ignored. Both are rejected so the
        // dependency pin is exactly what the manifest says it is.
        if (find(seen_fields.begin(), seen_fields.end(), field_key) !=
            seen_fields.end())
          return fail(line_number, "dependency '" + key +
                                       "' repeats field '" + field_key + "'");
        seen_fields.push_back(field_key);
        if (field_key != "path" && field_key != "version" &&
            field_key != "sha256" && field_key != "metadata" &&
            field_key != "trust")
          return fail(line_number, "unknown dependency field '" + field_key +
                                       "' for dependency '" + key + "'");
        if (field_key == "path") {
          if (!is_string_value(field_value))
            return fail(line_number, "expected a quoted path");
          path_value = unquote(field_value);
        } else if (field_key == "version") {
          if (!is_string_value(field_value))
            return fail(line_number, "expected a quoted version");
          dep_version = unquote(field_value);
        } else if (field_key == "sha256") {
          if (!is_string_value(field_value))
            return fail(line_number, "expected a quoted sha256");
          dep_sha256 = unquote(field_value);
        } else if (field_key == "metadata") {
          if (!is_string_value(field_value))
            return fail(line_number, "expected a quoted metadata path");
          const fs::path p(unquote(field_value));
          dep_metadata =
              (p.is_absolute() ? p : out.root / p).lexically_normal().string();
        } else if (field_key == "trust") {
          if (!is_string_value(field_value))
            return fail(line_number, "expected a quoted trust level");
          const string t = unquote(field_value);
          if (!nve::ffi::parse_trust_level(t, dep_trust))
            return fail(line_number,
                        "invalid dependency trust level '" + t + "'");
          dep_has_trust = true;
        }
      }
      if (path_value.empty())
        return fail(line_number, "dependency '" + key + "' has no 'path'");
      if (!dep_sha256.empty()) {
        bool valid_sha = dep_sha256.size() == 64;
        for (const char ch : dep_sha256)
          valid_sha = valid_sha &&
                      ((ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f'));
        if (!valid_sha)
          return fail(line_number, "dependency '" + key +
                                       "' sha256 must be 64 lowercase hex digits");
      }
      for (const ManifestDependency& dependency : out.dependencies)
        if (dependency.name == key)
          return fail(line_number, "dependency '" + key +
                                       "' is listed more than once");
      ManifestDependency dep;
      dep.name = key;
      dep.path = path_value;
      dep.version = dep_version;
      dep.sha256 = dep_sha256;
      dep.metadata_path = dep_metadata;
      dep.has_trust = dep_has_trust;
      dep.trust = dep_trust;
      out.dependencies.push_back(std::move(dep));
      continue;
    }

    if (section == "build") {
      if (key == "link_libs" || key == "link_search_paths" ||
          key == "link_args") {
        if (!is_array_value(value))
          return fail(line_number,
                      "expected an array of strings for '" + key + "'");
        for (const string& item : split_list(value.substr(1, value.size() - 2))) {
          if (!is_string_value(item))
            return fail(line_number,
                        "expected a quoted string inside '" + key + "'");
          const string entry = unquote(item);
          if (key == "link_libs") {
            out.link_libs.push_back(entry);
          } else if (key == "link_args") {
            out.link_args.push_back(entry);
          } else {
            // A library directory is read from the manifest that declares it,
            // so a dependency's relative path keeps pointing at its own tree.
            const fs::path directory(entry);
            const fs::path resolved =
                (directory.is_absolute() ? directory
                                         : out.root / directory)
                    .lexically_normal();
            out.link_search_paths.push_back(resolved.string());
          }
        }
      }
      continue;
    }
  }

  if (out.package_name.empty())
    diagnostics.error(diag::kInvalidManifest, SourceLocation{},
                      path.string() +
                          ": [package] must name the package with 'name'");
  if (out.version.empty())
    diagnostics.error(diag::kInvalidManifest, SourceLocation{},
                      path.string() +
                          ": [package] must name the package 'version'");
  return out.package_name.empty() || out.version.empty() ? false
                                                         : !diagnostics.has_errors();
}

fs::path bin_entry_point(const Manifest& manifest) {
  if (!manifest.bin_path.empty()) return manifest.root / manifest.bin_path;
  return manifest.root / "src" / "main.nrqba";
}

fs::path lib_entry_point(const Manifest& manifest) {
  if (!manifest.lib_path.empty()) return manifest.root / manifest.lib_path;
  return manifest.root / "src" / "lib.nrqba";
}

string lib_module_name(const Manifest& manifest) {
  if (!manifest.lib_name.empty()) return manifest.lib_name;
  return manifest.package_name;
}

}  // namespace nirq

