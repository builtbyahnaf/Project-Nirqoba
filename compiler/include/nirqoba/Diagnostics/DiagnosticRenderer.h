// DiagnosticRenderer.h — renders collected Diagnostics to stderr.
//
// The renderer formats each diagnostic as:
//
//   file:line:col: severity[NRQxxxx]: message
//   <source line>
//   <caret underline>
//
// It needs the SourceFile to fetch the source line for the underline.
// The engine is kept separate from rendering so unit tests can inspect
// diagnostics as data without performing any I/O.
#pragma once

#include <string>
#include <vector>

#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Frontend/SourceFile.h"

namespace nirq {

// Controls diagnostic formatting. Release builds leave `debug_style` false to
// preserve compact output with zero fix-suggestion overhead; development
// (`--debug-enabled`) builds enable relocatable Rust-style diagnostics with
// line gutters and fix suggestions.
enum class DiagnosticFormat {
  Human,  // compact or Rust-style human-readable diagnostic
  Json,   // one JSON object per line (newline-delimited JSON)
};

struct DiagnosticRenderOptions {
  bool debug_style = false;
  DiagnosticFormat format = DiagnosticFormat::Human;
  std::string base_dir;
  // When true, human output may use ANSI styling: security warning headers are
  // orange and the AI-agent directive is bold red. JSON output is never
  // styled. Callers enable this only when stderr is an interactive terminal
  // and NO_COLOR is unset; tests capture plain text and leave it false.
  bool color = false;
  // When true, human rendering omits Warning-severity diagnostics. JSON
  // rendering never drops records; callers use this only for console output
  // suppression (`--ignore-warnings`).
  bool suppress_warnings = false;
};

// True when stderr is an interactive terminal and NO_COLOR is not set.
bool diagnostic_color_enabled();

// Formats a single diagnostic to a string without performing I/O.
std::string format_diagnostic(const Diagnostic& diag, const SourceFile* source,
                              const DiagnosticRenderOptions& options = {});

// Renders all diagnostics in `engine` to stderr. Call after every compilation
// stage that may have added diagnostics; duplicates are not filtered.
//
// `source` may be nullptr when no source file is available (e.g. for toolchain
// errors before a file is opened); in that case the source-line underline is
// skipped. Locations whose `file` field is empty are rendered without position.
void render_diagnostics(const DiagnosticEngine& engine, const SourceFile* source,
                        const DiagnosticRenderOptions& options = {});

// Multi-file variant: each diagnostic is underlined against the file recorded
// in its location. Used once compilation can span several modules, where a
// single SourceFile is no longer enough to render a caret line.
void render_diagnostics(const DiagnosticEngine& engine,
                        const std::vector<const SourceFile*>& sources,
                        const DiagnosticRenderOptions& options = {});

}  // namespace nirq
