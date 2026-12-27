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

TEST(DiagnosticsTest, WarningCatalogAndLevelsAreStable) {
  ASSERT_EQ(std::string(warning_level_name(WarningLevel::Low)), "low");
  ASSERT_EQ(std::string(warning_level_name(WarningLevel::Medium)), "medium");
  ASSERT_EQ(std::string(warning_level_name(WarningLevel::High)), "high");

  const WarningDescriptor* qualification =
      find_warning_descriptor(diag::kRedundantModuleQualification);
  ASSERT_TRUE(qualification != nullptr);
  ASSERT_EQ(qualification->level, WarningLevel::High);
  const WarningDescriptor* alias =
      find_warning_descriptor(diag::kRedundantModuleAlias);
  ASSERT_TRUE(alias != nullptr);
  ASSERT_EQ(alias->level, WarningLevel::Medium);
  const WarningDescriptor* duplicate =
      find_warning_descriptor(diag::kDuplicateSelectiveImport);
  ASSERT_TRUE(duplicate != nullptr);
  ASSERT_EQ(duplicate->level, WarningLevel::Low);
  ASSERT_TRUE(find_warning_descriptor("NRQ9999") == nullptr);
}

TEST(DiagnosticsTest, WarningFilterHonorsThresholdAndCodeOverrides) {
  WarningFilter filter;
  ASSERT_TRUE(filter.allows(diag::kDuplicateSelectiveImport));
  ASSERT_TRUE(filter.allows(diag::kRedundantModuleAlias));
  ASSERT_TRUE(filter.allows(diag::kRedundantModuleQualification));

  filter.minimum_level = WarningLevel::High;
  ASSERT_FALSE(filter.allows(diag::kDuplicateSelectiveImport));
  ASSERT_FALSE(filter.allows(diag::kRedundantModuleAlias));
  ASSERT_TRUE(filter.allows(diag::kRedundantModuleQualification));

  filter.selected_codes.insert(diag::kDuplicateSelectiveImport);
  ASSERT_TRUE(filter.allows(diag::kDuplicateSelectiveImport));
  filter.disabled_codes.insert(diag::kDuplicateSelectiveImport);
  ASSERT_FALSE(filter.allows(diag::kDuplicateSelectiveImport));

  WarningFilter selected_only;
  selected_only.selection_only = true;
  selected_only.selected_codes.insert(diag::kRedundantModuleAlias);
  ASSERT_FALSE(selected_only.allows(diag::kDuplicateSelectiveImport));
  ASSERT_TRUE(selected_only.allows(diag::kRedundantModuleAlias));
  selected_only.selected_codes.insert(diag::kRedundantModuleQualification);
  selected_only.disabled_codes.insert(diag::kRedundantModuleQualification);
  ASSERT_FALSE(selected_only.allows(diag::kRedundantModuleQualification));

  WarningFilter disabled;
  disabled.enabled = false;
  ASSERT_FALSE(disabled.allows(diag::kRedundantModuleQualification));
}

TEST(DiagnosticsTest, EngineWarningsAreFilteredAndNeverErrors) {
  DiagnosticEngine diag;
  SourceLocation loc;
  loc.file = "warn.nrqba";
  loc.line = 1;
  loc.column = 1;

  diag.warning(diag::kRedundantModuleQualification, loc, "qualified",
               "use the unqualified name", "add(1, 2)");
  ASSERT_EQ(diag.warning_count(), 1u);
  ASSERT_EQ(diag.high_warning_count(), 1u);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(diag.error_count(), 0u);

  WarningFilter high_only;
  high_only.minimum_level = WarningLevel::High;
  diag.set_warning_filter(high_only);
  diag.warning(diag::kDuplicateSelectiveImport, loc, "duplicate");
  ASSERT_EQ(diag.warning_count(), 1u);

  WarningFilter none;
  none.enabled = false;
  diag.set_warning_filter(none);
  diag.warning(diag::kRedundantModuleQualification, loc, "qualified again");
  ASSERT_EQ(diag.warning_count(), 1u);

  diag.mark_warnings_rendered();
  ASSERT_EQ(diag.rendered_warning_count(), 1u);
}

TEST(DiagnosticsTest, ReleaseWarningsRenderSuggestions) {
  Diagnostic d;
  d.severity = Severity::Warning;
  d.code = diag::kRedundantModuleQualification;
  d.message = "qualified reference 'mathlib.add' is unnecessary";
  d.help = "use the unqualified imported name";
  d.suggestion = "add";
  DiagnosticRenderOptions options;
  options.debug_style = false;
  const std::string rendered = format_diagnostic(d, nullptr, options);
  ASSERT_TRUE(rendered.find("warning[NRQ4001]") != std::string::npos);
  ASSERT_TRUE(rendered.find("= help: use the unqualified imported name") !=
              std::string::npos);
  ASSERT_TRUE(rendered.find("= suggestion: add") != std::string::npos);

  d.severity = Severity::Error;
  const std::string error_rendered = format_diagnostic(d, nullptr, options);
  ASSERT_TRUE(error_rendered.find("= help:") == std::string::npos);
  ASSERT_TRUE(error_rendered.find("= suggestion:") == std::string::npos);
}

TEST(DiagnosticsTest, CapsReportedErrorsAndCountsSuppressed) {
  DiagnosticEngine diag;
  SourceLocation loc;
  loc.file = "flood.nrqba";
  loc.line = 1;
  loc.column = 1;
  loc.length = 1;

  const size_t extra = 25;
  for (size_t i = 0; i < DiagnosticEngine::kMaxReportedErrors + extra; ++i) {
    diag.error("NRQ2004", loc, "bad token");
  }
  ASSERT_EQ(diag.error_count(), DiagnosticEngine::kMaxReportedErrors);
  ASSERT_EQ(diag.diagnostics().size(), DiagnosticEngine::kMaxReportedErrors);
  ASSERT_EQ(diag.suppressed_error_count(), extra);
  ASSERT_TRUE(diag.has_errors());

  // Notes and warnings are not error-budget items and stay visible.
  diag.note("NRQ0001", loc, "still recorded");
  ASSERT_EQ(diag.diagnostics().size(), DiagnosticEngine::kMaxReportedErrors + 1);
}

TEST(DiagnosticsTest, JsonRendererProducesStableOneLineObject) {
  Diagnostic d;
  d.severity = Severity::Error;
  d.code = "NRQ5002";
  d.location.file = "src\\demo.nrqba";
  d.location.line = 4;
  d.location.column = 7;
  d.message = "bad \"token\"\nhere";
  d.help = "try \\path";
  d.suggestion = "other";

  DiagnosticRenderOptions options;
  options.format = DiagnosticFormat::Json;
  const std::string rendered = format_diagnostic(d, nullptr, options);
  ASSERT_EQ(rendered,
            std::string("{\"severity\":\"error\",\"code\":\"NRQ5002\","
                        "\"file\":\"src\\\\demo.nrqba\",\"line\":4,"
                        "\"column\":7,\"message\":\"bad \\\"token\\\"\\nhere\","
                        "\"help\":\"try \\\\path\",\"suggestion\":\"other\","
                        "\"category\":\"\",\"ai_agent_directive\":\"\","
                        "\"limits\":\"\"}\n"));

  Diagnostic no_location;
  no_location.severity = Severity::Warning;
  no_location.code = "NRQ4001";
  no_location.message = "plain";
  const std::string no_loc_rendered =
      format_diagnostic(no_location, nullptr, options);
  ASSERT_EQ(no_loc_rendered,
            std::string("{\"severity\":\"warning\",\"code\":\"NRQ4001\","
                        "\"file\":\"\",\"line\":0,\"column\":0,"
                        "\"message\":\"plain\",\"help\":\"\","
                        "\"suggestion\":\"\",\"category\":\"\","
                        "\"ai_agent_directive\":\"\",\"limits\":\"\"}\n"));
}

TEST(DiagnosticsTest, LongSourceLinesUseWindowedSnippet) {
  const std::string line(2000, 'a');
  SourceFile src("long.nrqba", line + "\n");
  Diagnostic d;
  d.severity = Severity::Error;
  d.code = "NRQ2004";
  d.location = src.location(1500, 1);
  d.message = "long line";

  DiagnosticRenderOptions release_options;
  release_options.debug_style = false;
  const std::string rendered = format_diagnostic(d, &src, release_options);
  ASSERT_TRUE(rendered.size() < 700u);
  ASSERT_TRUE(rendered.find("...") != std::string::npos);

  DiagnosticRenderOptions debug_options;
  debug_options.debug_style = true;
  debug_options.base_dir = ".";
  const std::string debug_rendered = format_diagnostic(d, &src, debug_options);
  ASSERT_TRUE(debug_rendered.size() < 800u);
  ASSERT_TRUE(debug_rendered.find("...") != std::string::npos);
}
