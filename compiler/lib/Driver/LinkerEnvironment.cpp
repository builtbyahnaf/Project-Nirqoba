#include "nirqoba/Driver/LinkerEnvironment.h"

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>
#endif

#include <fstream>
#include <sstream>

// Very small JSON field extractor to avoid introducing a third-party JSON
// library dependency. toolchain.json is machine-written (by bootstrap.ps1)
// and has a flat, well-known structure, so a regex-free string scan suffices.
//
// Algorithm: scan the JSON text for the key pattern:
//   "key" : "value"
// and extract the value string. Works for string-valued keys only, which is
// all toolchain.json contains.

namespace nirq {
using namespace std;
namespace {

// Extracts the value of a JSON string field named `key` from `json_text`.
// Returns an empty string if the field is missing or the value is not a string.
static string extract_json_string(const string& json_text,
                                  const string& key) {
  const string search = "\"" + key + "\"";
  size_t pos = json_text.find(search);
  if (pos == string::npos) return {};
  pos += search.size();
  // Skip whitespace and ':'
  while (pos < json_text.size() && (json_text[pos] == ' ' || json_text[pos] == ':' || json_text[pos] == '\t' || json_text[pos] == '\n' || json_text[pos] == '\r')) ++pos;
  if (pos >= json_text.size() || json_text[pos] != '"') return {};
  ++pos;  // skip opening quote
  string result;
  while (pos < json_text.size() && json_text[pos] != '"') {
    if (json_text[pos] == '\\' && pos + 1 < json_text.size()) {
      ++pos;
      if (json_text[pos] == '\\') result.push_back('\\');
      else if (json_text[pos] == '"') result.push_back('"');
      else if (json_text[pos] == '/') result.push_back('/');
      else if (json_text[pos] == 'n') result.push_back('\n');
      else if (json_text[pos] == 't') result.push_back('\t');
      else if (json_text[pos] == 'r') result.push_back('\r');
      else { result.push_back('\\'); result.push_back(json_text[pos]); }
    } else {
      result.push_back(json_text[pos]);
    }
    ++pos;
  }
  return result;
}

static string read_file(const string& path) {
  ifstream file(path);
  if (!file.is_open()) return {};
  ostringstream buf;
  buf << file.rdbuf();
  return buf.str();
}

// UTF-16 to UTF-8. Casting each wchar_t to char keeps only its low byte, which
// turns any non-ASCII Windows path into a different path.
#ifdef _WIN32
static string to_utf8(const wchar_t* text, size_t length) {
  if (text == nullptr || length == 0) return {};
  const int needed = WideCharToMultiByte(
      CP_UTF8, 0, text, static_cast<int>(length), nullptr, 0, nullptr, nullptr);
  if (needed <= 0) return {};
  string result(static_cast<size_t>(needed), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text, static_cast<int>(length),
                      result.data(), needed, nullptr, nullptr);
  return result;
}

// Best-effort: walk up from the executable's directory to find the repo root
// (the directory containing toolchain/versions.lock.json). Returns empty if
// not found.
static string find_repo_root() {
  wchar_t buf[4096] = {};
  if (GetModuleFileNameW(nullptr, buf, 4096) == 0) return {};
  string path = to_utf8(buf, wcslen(buf));
  // Walk up to find the directory containing toolchain/
  while (!path.empty()) {
    const auto sep = path.find_last_of("/\\");
    if (sep == string::npos) break;
    path = path.substr(0, sep);
    const string candidate = path + "\\toolchain\\versions.lock.json";
    ifstream probe(candidate);
    if (probe.is_open()) return path;
  }
  return {};
}
#else
bool file_exists(const string& path) {
  struct stat info {};
  return ::stat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode);
}

bool executable_file(const string& path) {
  struct stat info {};
  if (::stat(path.c_str(), &info) != 0) return false;
  if (!S_ISREG(info.st_mode)) return false;
  return ::access(path.c_str(), X_OK) == 0;
}

// Resolves an executable name against PATH. A value containing '/' is treated
// as an explicit path and verified directly.
string resolve_executable(const string& name) {
  if (name.empty()) return {};
  if (name.find('/') != string::npos) {
    return executable_file(name) ? name : string{};
  }
  const char* path_env = ::getenv("PATH");
  if (path_env == nullptr) return {};
  const string path(path_env);
  size_t start = 0;
  while (true) {
    const size_t colon = path.find(':', start);
    string directory = colon == string::npos
                           ? path.substr(start)
                           : path.substr(start, colon - start);
    if (directory.empty()) directory = ".";
    const string candidate =
        directory.back() == '/' ? directory + name : directory + "/" + name;
    if (executable_file(candidate)) return candidate;
    if (colon == string::npos) break;
    start = colon + 1;
  }
  return {};
}

string executable_directory() {
  char buffer[4096] = {};
  const ssize_t length = ::readlink("/proc/self/exe", buffer, sizeof(buffer) - 1);
  if (length <= 0) return ".";
  string path(buffer, static_cast<size_t>(length));
  const size_t separator = path.find_last_of('/');
  if (separator == string::npos) return ".";
  if (separator == 0) return "/";
  return path.substr(0, separator);
}

string default_toolchain_json() {
  const string exe_dir = executable_directory();
  const vector<string> candidates = {
      exe_dir + "/../toolchain/toolchain.json",
      exe_dir + "/../../toolchain/toolchain.json",
      "toolchain/toolchain.json",
  };
  for (const string& candidate : candidates) {
    if (file_exists(candidate)) return candidate;
  }
  return {};
}

bool load_from_json(const string& json_path,
                    const string& json_text,
                    LinkerEnvironment& env,
                    DiagnosticEngine& diagnostics) {
  string linker = extract_json_string(json_text, "linker");
  if (linker.empty()) linker = extract_json_string(json_text, "linkerFallback");
  if (linker.empty()) {
    diagnostics.error(diag::kToolchainUnavailable, SourceLocation{},
                      "toolchain.json at '" + json_path +
                          "' contains no linker path (expected a 'linker' or "
                          "'linkerFallback' string) (NRQ5003)");
    return false;
  }
  const string resolved = resolve_executable(linker);
  if (resolved.empty()) {
    diagnostics.error(diag::kToolchainUnavailable, SourceLocation{},
                      "cannot execute linker '" + linker + "' from '" +
                          json_path +
                          "'; install the compiler toolchain or point "
                          "'linker' at a C++ driver such as /usr/bin/c++ "
                          "(NRQ5003)");
    return false;
  }
  env.linker_path = resolved;
  for (const char* key : {"msvcLib", "sdkUcrtLib", "sdkUmLib"}) {
    const string dir = extract_json_string(json_text, key);
    if (!dir.empty()) env.lib_dirs.push_back(dir);
  }
  env.is_valid = true;
  return true;
}
#endif

}  // namespace

LinkerEnvironment load_linker_environment(const string& toolchain_json_path,
                                          DiagnosticEngine& diagnostics) {
  LinkerEnvironment env;
#ifdef _WIN32
  // Determine the toolchain.json path.
  string json_path = toolchain_json_path;
  if (json_path.empty()) {
    const string root = find_repo_root();
    if (root.empty()) {
      diagnostics.error(diag::kToolchainUnavailable, SourceLocation{},
                        "toolchain/toolchain.json not found; run scripts/bootstrap.ps1");
      return env;
    }
    json_path = root + "\\toolchain\\toolchain.json";
  }

  const string json_text = read_file(json_path);
  if (json_text.empty()) {
    diagnostics.error(diag::kToolchainUnavailable, SourceLocation{},
                      "toolchain configuration not found at '" + json_path +
                          "'; run scripts/bootstrap.ps1 (NRQ5003)");
    return env;
  }

  // Prefer lld-link; fall back to MSVC link.exe.
  string linker = extract_json_string(json_text, "linker");
  if (linker.empty()) {
    linker = extract_json_string(json_text, "linkerFallback");
  }
  if (linker.empty()) {
    diagnostics.error(diag::kToolchainUnavailable, SourceLocation{},
                      "toolchain.json contains no linker path; re-run scripts/bootstrap.ps1");
    return env;
  }
  env.linker_path = linker;

  // Library directories: MSVC, UCRT, and UM (Windows SDK).
  for (const char* key : {"msvcLib", "sdkUcrtLib", "sdkUmLib"}) {
    const string dir = extract_json_string(json_text, key);
    if (!dir.empty()) env.lib_dirs.push_back(dir);
  }

  env.is_valid = true;
  return env;
#else
  if (!toolchain_json_path.empty()) {
    if (!file_exists(toolchain_json_path)) {
      diagnostics.error(diag::kToolchainUnavailable, SourceLocation{},
                        "toolchain configuration not found at '" +
                            toolchain_json_path + "' (NRQ5003)");
      return env;
    }
    const string json_text = read_file(toolchain_json_path);
    if (json_text.empty()) {
      diagnostics.error(diag::kToolchainUnavailable, SourceLocation{},
                        "cannot read toolchain configuration at '" +
                            toolchain_json_path + "' (NRQ5003)");
      return env;
    }
    if (!load_from_json(toolchain_json_path, json_text, env, diagnostics)) {
      return LinkerEnvironment{};
    }
    return env;
  }

  // Explicit environment override is useful when testing a compiler driver
  // that is not on PATH under one of the default names.
  if (const char* override_linker = ::getenv("NIRQOBA_LINKER");
      override_linker != nullptr && override_linker[0] != '\0') {
    const string resolved = resolve_executable(override_linker);
    if (resolved.empty()) {
      diagnostics.error(diag::kToolchainUnavailable, SourceLocation{},
                        "NIRQOBA_LINKER points at '" +
                            string(override_linker) +
                            "', which is not an executable file (NRQ5003)");
      return env;
    }
    env.linker_path = resolved;
    env.is_valid = true;
    return env;
  }

  // A toolchain/toolchain.json shipped beside an installed compiler takes
  // precedence over PATH discovery. Missing file is normal for installed
  // builds that rely on the system compiler.
  const string json_path = default_toolchain_json();
  if (!json_path.empty()) {
    const string json_text = read_file(json_path);
    if (json_text.empty()) {
      diagnostics.error(diag::kToolchainUnavailable, SourceLocation{},
                        "cannot read toolchain configuration at '" +
                            json_path + "' (NRQ5003)");
      return env;
    }
    if (!load_from_json(json_path, json_text, env, diagnostics)) {
      return LinkerEnvironment{};
    }
    return env;
  }

  for (const char* name : {"c++", "g++", "clang++"}) {
    const string resolved = resolve_executable(name);
    if (!resolved.empty()) {
      env.linker_path = resolved;
      env.is_valid = true;
      return env;
    }
  }

  diagnostics.error(
      diag::kToolchainUnavailable, SourceLocation{},
      "no C++ compiler/linker found on PATH (tried c++, g++, clang++); "
      "install g++ or clang, set NIRQOBA_LINKER, or provide "
      "toolchain/toolchain.json with a 'linker' entry (NRQ5003)");
  return env;
#endif
}

}  // namespace nirq
