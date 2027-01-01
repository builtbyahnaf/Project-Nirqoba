#include "nirqoba/Diagnostics/DiagnosticRenderer.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace nirq {
using namespace std;

namespace {

constexpr const char* kAnsiOrange = "\x1b[38;5;208m";
constexpr const char* kAnsiBoldRed = "\x1b[1;31m";
constexpr const char* kAnsiReset = "\x1b[0m";

bool is_security_diagnostic(const Diagnostic& diag) {
  return diag.category == "security" || !diag.ai_agent_directive.empty();
}

// Snippets are capped so one very long generated line cannot make every
// diagnostic huge. The window stays centered near the reported column and the
// underline is capped independently.
constexpr size_t kMaxSnippetLineLength = 200;
constexpr size_t kMaxSnippetSpan = 80;

struct SourceSnippet {
  string line;
  size_t column = 0;
  size_t span = 1;
};

SourceSnippet make_snippet(const string_view& text, size_t column, size_t span) {
  SourceSnippet snippet;
  column = std::min(column, text.size());
  const size_t requested_span = span > 0 ? span : 1;
  const size_t visible_span = std::min(requested_span, kMaxSnippetSpan);
  size_t start = 0;
  size_t end = text.size();
  if (text.size() > kMaxSnippetLineLength) {
    const size_t context_before = kMaxSnippetLineLength / 2;
    if (column > context_before) start = column - context_before;
    if (start + kMaxSnippetLineLength > text.size())
      start = text.size() - kMaxSnippetLineLength;
    end = std::min(text.size(), start + kMaxSnippetLineLength);
  }
  const string prefix = start > 0 ? "..." : "";
  const string suffix = end < text.size() ? "..." : "";
  snippet.line = prefix + string(text.substr(start, end - start)) + suffix;
  snippet.column = prefix.size() + (column >= start ? column - start : 0);
  const size_t available = end > column ? end - column : 0;
  snippet.span = std::min(visible_span, std::max<size_t>(1, available));
  return snippet;
}

// Extracts the first single-quoted identifier/token from a diagnostic message
// so debug-mode help hints can name the exact symbol or token involved.
string extract_quoted(const string& message) {
  const size_t start = message.find('\'');
  if (start == string::npos) return {};
  const size_t end = message.find('\'', start + 1);
  if (end == string::npos || end <= start + 1) return {};
  return message.substr(start + 1, end - start - 1);
}

// Synthesizes contextual Rust-style fix guidance strictly on the debug path
// when the emitter did not already attach an explicit `help` or `suggestion`.
void derive_debug_fix(const Diagnostic& diag, string& help, string& suggestion) {
  help = diag.help;
  suggestion = diag.suggestion;
  if (!help.empty() || !suggestion.empty()) return;
  if (diag.severity == Severity::Note) return;

  const string symbol = extract_quoted(diag.message);
  if (diag.code == diag::kImmutableAssignment) {
    help = symbol.empty()
               ? "declare the binding with `var` instead of `let` to allow reassignment"
               : "declare '" + symbol + "' with `var` instead of `let` to make it mutable";
  } else if (diag.code == diag::kUndefinedName) {
    help = symbol.empty()
               ? "declare the identifier with `let` or `var`, or import the module that defines it"
               : "declare '" + symbol + "' with `let` or `var` before use, or check the spelling / imports";
  } else if (diag.code == diag::kPrivateAccessViolation) {
    help = symbol.empty()
               ? "mark the target declaration `public` to access it across module or class boundaries"
               : "mark '" + symbol + "' as `public` to allow access from outside its defining module or class";
  } else if (diag.code == diag::kUseBeforeInit) {
    help = symbol.empty()
               ? "assign an initial value before reading this binding"
               : "initialize '" + symbol + "' on every control-flow path before reading it";
  } else if (diag.code == diag::kTypeMismatch) {
    help = "align the expression type with the expected type, or use an explicit `as` conversion where permitted";
  } else if (diag.code == diag::kMissingReturn || diag.code == diag::kReturnValueRequired) {
    help = "add a `return <value>;` statement covering all paths out of the function";
  } else if (diag.code == diag::kModuleNotFound) {
    help = symbol.empty()
               ? "pass `--module-path <dir>` or verify the imported module filename"
               : "ensure '" + symbol + ".nrqba' is on the search path or pass `--module-path <dir>`";
  } else if (diag.code == diag::kUseAfterFree) {
    help = "borrow the value with `borrow ptr` instead of moving ownership, or stop using it after release/move";
  } else if (diag.code == diag::kExpectedToken) {
    help = "insert the missing token shown above to complete the syntactic construct";
  }
}

void append_security_details(ostringstream& out, const Diagnostic& diag,
                             const string& prefix, bool options_color) {
  if (!is_security_diagnostic(diag)) return;
  if (!diag.limits.empty()) {
    out << prefix << "limits: " << diag.limits << "\n";
  }
  if (!diag.ai_agent_directive.empty()) {
    out << prefix << "ai-agent: ";
    if (options_color) out << kAnsiBoldRed;
    out << diag.ai_agent_directive;
    if (options_color) out << kAnsiReset;
    out << "\n";
  }
}

string format_release(const Diagnostic& diag, const SourceFile* source,
                      bool options_color) {
  ostringstream out;
  const bool is_note = (diag.severity == Severity::Note);
  const bool is_nve_diagnostic =
      diag.code == "NRQ2021" || diag.code == "NRQ2022" ||
      diag.code == "NRQ3049" || diag.code == "NRQ3050" ||
      diag.code == "NRQ3051" || diag.code == "NRQ3052" ||
      diag.code == "NRQ3053" || diag.code == "NRQ3060" ||
      diag.code == "NRQ3061" || diag.code == "NRQ3078";

  string header;
  if (diag.location.is_valid()) {
    header = diag.location.to_string() + ": ";
  }
  header += string(severity_name(diag.severity));
  if (!diag.code.empty()) {
    header += "[" + diag.code + "]";
  }
  header += ": " + diag.message;

  if (is_note) {
    out << "  " << header << "\n";
  } else if (is_security_diagnostic(diag) && options_color) {
    out << kAnsiOrange << header << kAnsiReset << "\n";
  } else {
    out << header << "\n";
  }

  if (source != nullptr && diag.location.is_valid() && diag.location.line > 0) {
    const string_view line_text = source->line_text(diag.location.line);
    if (!line_text.empty()) {
      const size_t col = diag.location.column > 0 ? diag.location.column - 1 : 0;
      const size_t span = diag.location.length > 0 ? diag.location.length : 1;
      const SourceSnippet snippet = make_snippet(line_text, col, span);
      out << snippet.line << "\n";
      string underline(snippet.column, ' ');
      underline.push_back('^');
      if (snippet.span > 1) underline.append(snippet.span - 1, '~');
      out << underline << "\n";
    }
  }
  // Warnings carry actionable help and replacement suggestions even on the
  // compact release path; error output keeps its historical shape except for
  // NVE diagnostics, which always include proof status, explanation and fix
  // guidance in both human and structured output.
  if (diag.severity == Severity::Warning || is_nve_diagnostic ||
      is_security_diagnostic(diag)) {
    if (!diag.help.empty()) out << "  = help: " << diag.help << "\n";
    if (!diag.suggestion.empty())
      out << "  = suggestion: " << diag.suggestion << "\n";
  }
  append_security_details(out, diag, "  = ", options_color);
  return out.str();
}

string format_debug_rust_style(const Diagnostic& diag, const SourceFile* source,
                               const DiagnosticRenderOptions& options) {
  ostringstream out;
  const bool styled_security =
      is_security_diagnostic(diag) && options.color;
  if (styled_security) out << kAnsiOrange;
  out << severity_name(diag.severity);
  if (!diag.code.empty()) {
    out << "[" << diag.code << "]";
  }
  out << ": " << diag.message;
  if (styled_security) out << kAnsiReset;
  out << "\n";

  const string line_num = diag.location.is_valid() && diag.location.line > 0
                              ? to_string(diag.location.line)
                              : string("1");
  const size_t gutter_width = line_num.size();
  const string pad(gutter_width, ' ');

  if (diag.location.is_valid()) {
    const string rel_file =
        relocatable_source_path(diag.location.file, options.base_dir);
    out << pad << "--> " << rel_file << ":" << diag.location.line << ":"
        << diag.location.column << "\n";
  }

  if (source != nullptr && diag.location.is_valid() && diag.location.line > 0) {
    const string_view line_text = source->line_text(diag.location.line);
    if (!line_text.empty()) {
      const size_t col = diag.location.column > 0 ? diag.location.column - 1 : 0;
      const size_t span = diag.location.length > 0 ? diag.location.length : 1;
      const SourceSnippet snippet = make_snippet(line_text, col, span);
      string carets(snippet.column, ' ');
      carets.append(snippet.span, '^');
      out << pad << " |\n";
      out << line_num << " | " << snippet.line << "\n";
      out << pad << " | " << carets << "\n";
    }
  }

  string help;
  string suggestion;
  derive_debug_fix(diag, help, suggestion);
  if (!help.empty() || !suggestion.empty()) {
    out << pad << " |\n";
    if (!help.empty()) {
      out << pad << " = help: " << help << "\n";
    }
    if (!suggestion.empty()) {
      out << pad << " = fix: " << suggestion << "\n";
    }
  }
  if (is_security_diagnostic(diag)) {
    if (!help.empty() || !suggestion.empty()) out << pad << " |\n";
    append_security_details(out, diag, pad + " = ", options.color);
  }
  return out.str();
}

string json_escape(const string& text) {
  string out;
  out.reserve(text.size() + 8);
  for (const unsigned char c : text) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          static const char* kHex = "0123456789abcdef";
          out += "\\u00";
          out.push_back(kHex[(c >> 4) & 0xF]);
          out.push_back(kHex[c & 0xF]);
        } else {
          out.push_back(static_cast<char>(c));
        }
        break;
    }
  }
  return out;
}

// One newline-delimited JSON object per diagnostic. All fields are always
// present so consumers get a stable schema within a release line; diagnostics
// without a source location report file "" and line/column 0.
string format_diagnostic_json(const Diagnostic& diag) {
  ostringstream out;
  out << "{\"severity\":\"" << json_escape(string(severity_name(diag.severity)))
      << "\",\"code\":\"" << json_escape(diag.code) << "\",\"file\":\""
      << json_escape(diag.location.file) << "\",\"line\":"
      << (diag.location.is_valid() ? diag.location.line : 0)
      << ",\"column\":"
      << (diag.location.is_valid() ? diag.location.column : 0)
      << ",\"message\":\"" << json_escape(diag.message) << "\",\"help\":\""
      << json_escape(diag.help) << "\",\"suggestion\":\""
      << json_escape(diag.suggestion) << "\",\"category\":\""
      << json_escape(diag.category) << "\",\"ai_agent_directive\":\""
      << json_escape(diag.ai_agent_directive) << "\",\"limits\":\""
      << json_escape(diag.limits) << "\"}\n";
  return out.str();
}

string format_suppressed_notice(size_t count,
                                const DiagnosticRenderOptions& options) {
  if (options.format == DiagnosticFormat::Json) {
    Diagnostic notice;
    notice.severity = Severity::Error;
    notice.message = "too many errors emitted; further diagnostics suppressed (" +
                     to_string(count) + " additional)";
    return format_diagnostic_json(notice);
  }
  return "error: too many errors emitted; further diagnostics suppressed (" +
         to_string(count) + " additional)\n";
}

}  // namespace

string format_diagnostic(const Diagnostic& diag, const SourceFile* source,
                         const DiagnosticRenderOptions& options) {
  if (options.format == DiagnosticFormat::Json) {
    return format_diagnostic_json(diag);
  }
  if (options.debug_style) {
    return format_debug_rust_style(diag, source, options);
  }
  return format_release(diag, source, options.color);
}

void render_diagnostics(const DiagnosticEngine& engine, const SourceFile* source,
                        const DiagnosticRenderOptions& options) {
  size_t warning_index = 0;
  for (const Diagnostic& diag : engine.diagnostics()) {
    if (diag.severity == Severity::Warning) {
      if (warning_index < engine.rendered_warning_count()) {
        ++warning_index;
        continue;
      }
      ++warning_index;
      if (options.suppress_warnings &&
          options.format == DiagnosticFormat::Human) {
        continue;
      }
    }
    const string rendered = format_diagnostic(diag, source, options);
    fwrite(rendered.data(), 1, rendered.size(), stderr);
  }
  if (engine.suppressed_error_count() > 0) {
    const string tail =
        format_suppressed_notice(engine.suppressed_error_count(), options);
    fwrite(tail.data(), 1, tail.size(), stderr);
  }
}

bool diagnostic_color_enabled() {
  const char* no_color = std::getenv("NO_COLOR");
  if (no_color != nullptr && no_color[0] != '\0') return false;
#ifdef _WIN32
  return _isatty(_fileno(stderr)) != 0;
#else
  return isatty(fileno(stderr)) != 0;
#endif
}

void render_diagnostics(const DiagnosticEngine& engine,
                        const vector<const SourceFile*>& sources,
                        const DiagnosticRenderOptions& options) {
  size_t warning_index = 0;
  for (const Diagnostic& diag : engine.diagnostics()) {
    if (diag.severity == Severity::Warning) {
      if (warning_index < engine.rendered_warning_count()) {
        ++warning_index;
        continue;
      }
      ++warning_index;
      if (options.suppress_warnings &&
          options.format == DiagnosticFormat::Human) {
        continue;
      }
    }
    const SourceFile* match = nullptr;
    for (const SourceFile* source : sources) {
      if (source != nullptr && source->path() == diag.location.file) {
        match = source;
        break;
      }
    }
    const string rendered = format_diagnostic(diag, match, options);
    fwrite(rendered.data(), 1, rendered.size(), stderr);
  }
  if (engine.suppressed_error_count() > 0) {
    const string tail =
        format_suppressed_notice(engine.suppressed_error_count(), options);
    fwrite(tail.data(), 1, tail.size(), stderr);
  }
}

}  // namespace nirq
