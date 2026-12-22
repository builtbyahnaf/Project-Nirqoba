#include "nirqoba/Diagnostics/DiagnosticRenderer.h"

#include <cstdio>
#include <sstream>
#include <string>

namespace nirq {
using namespace std;

namespace {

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

string format_release(const Diagnostic& diag, const SourceFile* source) {
  ostringstream out;
  const bool is_note = (diag.severity == Severity::Note);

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
  } else {
    out << header << "\n";
  }

  if (source != nullptr && diag.location.is_valid() && diag.location.line > 0) {
    const string_view line_text = source->line_text(diag.location.line);
    if (!line_text.empty()) {
      out << line_text << "\n";
      const size_t col = diag.location.column > 0 ? diag.location.column - 1 : 0;
      const size_t span = diag.location.length > 0 ? diag.location.length : 1;
      string underline(col, ' ');
      underline.push_back('^');
      if (span > 1) underline.append(span - 1, '~');
      out << underline << "\n";
    }
  }
  // Warnings carry actionable help and replacement suggestions even on the
  // compact release path; error output keeps its historical shape.
  if (diag.severity == Severity::Warning) {
    if (!diag.help.empty()) out << "  = help: " << diag.help << "\n";
    if (!diag.suggestion.empty())
      out << "  = suggestion: " << diag.suggestion << "\n";
  }
  return out.str();
}

string format_debug_rust_style(const Diagnostic& diag, const SourceFile* source,
                               const DiagnosticRenderOptions& options) {
  ostringstream out;
  out << severity_name(diag.severity);
  if (!diag.code.empty()) {
    out << "[" << diag.code << "]";
  }
  out << ": " << diag.message << "\n";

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
      string carets(col, ' ');
      carets.append(span, '^');
      out << pad << " |\n";
      out << line_num << " | " << line_text << "\n";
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
  return out.str();
}

}  // namespace

string format_diagnostic(const Diagnostic& diag, const SourceFile* source,
                         const DiagnosticRenderOptions& options) {
  if (options.debug_style) {
    return format_debug_rust_style(diag, source, options);
  }
  return format_release(diag, source);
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
    }
    const string rendered = format_diagnostic(diag, source, options);
    fwrite(rendered.data(), 1, rendered.size(), stderr);
  }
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
}

}  // namespace nirq
