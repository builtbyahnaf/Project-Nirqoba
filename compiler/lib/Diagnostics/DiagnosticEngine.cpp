#include "nirqoba/Diagnostics/Diagnostic.h"

#include <algorithm>
#include <cctype>
#include <filesystem>

namespace nirq {
using namespace std;

namespace {

string lower_ascii(string_view text) {
  string result;
  result.reserve(text.size());
  for (const char ch : text) {
    result.push_back(static_cast<char>(
        std::tolower(static_cast<unsigned char>(ch))));
  }
  return result;
}

string upper_ascii(string_view text) {
  string result;
  result.reserve(text.size());
  for (const char ch : text) {
    result.push_back(static_cast<char>(
        std::toupper(static_cast<unsigned char>(ch))));
  }
  return result;
}

}  // namespace

string relocatable_source_path(const string& path, const string& base_dir) {
  if (path.empty()) return {};
  error_code ec;
  const filesystem::path input = filesystem::path(path).lexically_normal();
  if (!input.is_absolute()) {
    return input.generic_string();
  }
  filesystem::path base =
      base_dir.empty() ? filesystem::current_path(ec) : filesystem::path(base_dir);
  if (!ec && !base.empty()) {
    const filesystem::path rel = filesystem::relative(input, base, ec);
    if (!ec && !rel.empty()) {
      const string rel_str = rel.generic_string();
      if (rel_str != "." && rel_str.rfind("..", 0) != 0) {
        return rel_str;
      }
    }
  }
  const filesystem::path no_root = input.relative_path();
  const string tail = no_root.empty() ? input.filename().generic_string()
                                      : no_root.generic_string();
  return tail;
}

string_view severity_name(Severity severity) {
  switch (severity) {
    case Severity::Note:
      return "note";
    case Severity::Warning:
      return "warning";
    case Severity::Error:
      return "error";
    case Severity::Fatal:
      return "fatal";
  }
  return "error";
}

string_view warning_level_name(WarningLevel level) {
  switch (level) {
    case WarningLevel::Low:
      return "low";
    case WarningLevel::Medium:
      return "medium";
    case WarningLevel::High:
      return "high";
  }
  return "low";
}

bool parse_warning_level(string_view text, WarningLevel& level) {
  const string lowered = lower_ascii(text);
  if (lowered == "low") {
    level = WarningLevel::Low;
    return true;
  }
  if (lowered == "medium" || lowered == "med") {
    level = WarningLevel::Medium;
    return true;
  }
  if (lowered == "high") {
    level = WarningLevel::High;
    return true;
  }
  return false;
}

string_view warning_confirmation_name(WarningConfirmation mode) {
  switch (mode) {
    case WarningConfirmation::Auto:
      return "auto";
    case WarningConfirmation::Always:
      return "always";
    case WarningConfirmation::Never:
      return "never";
  }
  return "auto";
}

bool parse_warning_confirmation(string_view text, WarningConfirmation& mode) {
  const string lowered = lower_ascii(text);
  if (lowered == "auto") {
    mode = WarningConfirmation::Auto;
    return true;
  }
  if (lowered == "always" || lowered == "prompt") {
    mode = WarningConfirmation::Always;
    return true;
  }
  if (lowered == "never" || lowered == "off") {
    mode = WarningConfirmation::Never;
    return true;
  }
  return false;
}

const vector<WarningDescriptor>& warning_catalog() {
  static const vector<WarningDescriptor> catalog = {
      {diag::kRedundantModuleQualification, WarningLevel::High,
       "a qualified name is already available unqualified through an imported module"},
      {diag::kRedundantModuleAlias, WarningLevel::Medium,
       "an import alias repeats the module's existing name"},
      {diag::kDuplicateSelectiveImport, WarningLevel::Low,
       "the same selective import is written more than once"},
      {diag::kSecurityAdvisoryGeneric, WarningLevel::High,
       "sensitive operation accepts an untrusted value without an NVE guarantee",
       true},
      {diag::kSecurityAdvisorySql, WarningLevel::High,
       "untrusted value reaches a SQL/database statement or identifier", true},
      {diag::kSecurityAdvisoryProcess, WarningLevel::High,
       "untrusted value selects a process executable or shell context", true},
      {diag::kSecurityAdvisoryNetwork, WarningLevel::High,
       "untrusted value reaches a network destination, query or path", true},
      {diag::kSecurityAdvisoryDeserialization, WarningLevel::High,
       "untrusted value reaches a parser or deserialization boundary", true},
      {diag::kSecurityAdvisoryFilesystem, WarningLevel::High,
       "untrusted value reaches a filesystem path", true},
      {diag::kSecurityAdvisoryFfiUnsafe, WarningLevel::High,
       "unsafe memory index or FFI-derived value reaches a sensitive operation",
       true},
      {diag::kSecurityAdvisorySecrets, WarningLevel::High,
       "secret or sensitive data flows into an operation that may expose it",
       true},
      {diag::kSecurityAdvisoryAuth, WarningLevel::High,
       "untrusted value crosses an authentication or authorization boundary",
       true},
      {diag::kSecurityAdvisoryResource, WarningLevel::High,
       "untrusted value controls resource consumption or blocking work", true},
      {diag::kSecurityAdvisorySecretDisclosure, WarningLevel::High,
       "explicitly classified secret reaches a disclosure boundary without "
       "explicit declassification or redaction",
       true},
      {diag::kSecurityAdvisoryCapability, WarningLevel::High,
       "operation uses or requires a capability that is not authorized by the "
       "enclosing function or module declaration",
       true},
      {diag::kSecurityAdvisoryResourceGuarantee, WarningLevel::High,
       "operation violates or exceeds a declared resource budget, deadline, "
       "or lock ordering guarantee",
       true},
      {diag::kSecurityAdvisoryConcurrency, WarningLevel::High,
       "shared-state access, atomic ordering, or lock ordering violates or "
       "cannot be proven under the declared concurrency guarantee",
       true},
      {diag::kSecurityAdvisoryProgress, WarningLevel::High,
       "termination, liveness, resource-bound, or timing obligation is "
       "violated or unproven under the declared progress guarantee",
       true},
      {diag::kSecurityAdvisoryConstantTime, WarningLevel::High,
       "secret-dependent control flow, memory access, or timing-sensitive "
       "operation violates or cannot be proven under a constant-time guarantee",
       true},
      {diag::kSecurityAdvisoryFfiBoundary, WarningLevel::High,
       "external FFI boundary crossing lacks an independently verified "
       "contract or is explicitly trusted outside NVE's proof boundary",
       true},
      {diag::kSecurityAdvisoryDependencyTrust, WarningLevel::High,
       "dependency is unverified or relies on non-proof integrity metadata "
       "such as a checksum, signature, or registry claim",
       true},
  };
  return catalog;
}

const WarningDescriptor* find_warning_descriptor(string_view code) {
  const string normalized = upper_ascii(code);
  for (const WarningDescriptor& descriptor : warning_catalog()) {
    if (descriptor.code == normalized) return &descriptor;
  }
  return nullptr;
}

bool WarningFilter::allows(string_view code) const {
  const string normalized = upper_ascii(code);
  if (disabled_codes.count(normalized) != 0) return false;
  if (selection_only) return selected_codes.count(normalized) != 0;
  if (selected_codes.count(normalized) != 0) return true;
  if (!enabled) return false;
  const WarningDescriptor* descriptor = find_warning_descriptor(normalized);
  if (descriptor == nullptr) return false;
  return static_cast<int>(descriptor->level) >=
         static_cast<int>(minimum_level);
}

}  // namespace nirq
