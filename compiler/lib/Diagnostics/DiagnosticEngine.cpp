#include "nirqoba/Diagnostics/Diagnostic.h"

#include <filesystem>

namespace nirq {
using namespace std;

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

}  // namespace nirq
