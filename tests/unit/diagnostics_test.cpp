#include "test_harness.h"

#include "nirqoba/Diagnostics/Diagnostic.h"
#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Diagnostics/DiagnosticRenderer.h"
#include "nirqoba/Frontend/SourceFile.h"

using namespace nirq;

TEST(DiagnosticsTest, CollectsErrorsAndNotes) {
  DiagnosticEngine diag;
  SourceLocation loc;
  loc.file = "test.nrqba";
  loc.line = 10;
  loc.column = 5;
  loc.length = 3;

  diag.error("NRQ3011", loc, "undefined variable 'foo'");
  diag.note("NRQ0001", loc, "did you mean 'bar'?");

  ASSERT_TRUE(diag.has_errors());
  ASSERT_EQ(diag.error_count(), 1u);
  ASSERT_EQ(diag.diagnostics().size(), 2u);

  ASSERT_EQ(diag.diagnostics()[0].severity, Severity::Error);
  ASSERT_EQ(diag.diagnostics()[0].code, "NRQ3011");
  ASSERT_EQ(diag.diagnostics()[1].severity, Severity::Note);
}

TEST(DiagnosticsTest, RenderingWithSourceFile) {
  DiagnosticEngine diag;
  SourceFile src("example.nrqba", "let x = 1;\nlet y = z + 2;\n");
  SourceLocation loc = src.location(19, 1); // points to 'z'

  diag.error("NRQ3011", loc, "use of undeclared variable 'z'");

  // Render to stderr should not throw or crash
  render_diagnostics(diag, &src);
}

TEST(DiagnosticsTest, DebugRendererProducesRelocatableRustStyleAndFixHints) {
#if defined(_WIN32)
  const std::string source_path = "D:\\workspace\\proj\\src\\demo.nrqba";
  const std::string base_dir = "D:\\workspace\\proj";
  const std::string absolute_prefix = "D:\\";
#else
  const std::string source_path = "/workspace/proj/src/demo.nrqba";
  const std::string base_dir = "/workspace/proj";
  const std::string absolute_prefix = "/workspace";
#endif
  SourceFile src(source_path,
                 "int function main() {\n"
                 "    let x = 1;\n"
                 "    x = 2;\n"
                 "    return x;\n"
                 "}\n");
  SourceLocation loc;
  loc.file = source_path;
  loc.line = 3;
  loc.column = 5;
  loc.length = 1;

  Diagnostic d;
  d.severity = Severity::Error;
  d.code = diag::kImmutableAssignment;
  d.location = loc;
  d.message = "cannot assign to immutable variable 'x'";

  DiagnosticRenderOptions release_opts;
  release_opts.debug_style = false;
  const std::string release_out = format_diagnostic(d, &src, release_opts);
  ASSERT_TRUE(release_out.find("error[NRQ3014]: cannot assign to immutable variable 'x'") !=
              std::string::npos);
  ASSERT_TRUE(release_out.find("--> ") == std::string::npos);
  ASSERT_TRUE(release_out.find("= help:") == std::string::npos);

  DiagnosticRenderOptions debug_opts;
  debug_opts.debug_style = true;
  debug_opts.base_dir = base_dir;
  const std::string debug_out = format_diagnostic(d, &src, debug_opts);
  ASSERT_TRUE(debug_out.find("error[NRQ3014]: cannot assign to immutable variable 'x'") !=
              std::string::npos);
  ASSERT_TRUE(debug_out.find("--> src/demo.nrqba:3:5") != std::string::npos);
  ASSERT_TRUE(debug_out.find("3 |     x = 2;") != std::string::npos);
  ASSERT_TRUE(debug_out.find("= help: declare 'x' with `var` instead of `let`") !=
              std::string::npos);
  ASSERT_TRUE(debug_out.find(absolute_prefix) == std::string::npos);
}
