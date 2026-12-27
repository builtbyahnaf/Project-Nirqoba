// NVE 1.193-beta security advisory unit tests: catalog, structured directive
// and limits fields, JSON rendering, warning filtering and opt-in color.

#include "test_harness.h"

#include <string>

#include "nirqoba/Diagnostics/Diagnostic.h"
#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Diagnostics/DiagnosticRenderer.h"

using namespace nirq;

namespace {

SourceLocation sample_location() {
  SourceLocation loc;
  loc.file = "demo.nrqba";
  loc.line = 4;
  loc.column = 5;
  loc.length = 3;
  return loc;
}

const char* kLimits =
    "NVE strengthens security for the specific supported obligation it "
    "verifies; it does not make the whole program immune to attacks. "
    "Accepting or rejecting this risk belongs to the project author/owner. "
    "This advisory is compile-time only: it adds no runtime guard and does "
    "not change program semantics.";

void record_sample(DiagnosticEngine& diag) {
  diag.security_warning(
      diag::kSecurityAdvisorySql, sample_location(),
      "Security warning: NVE protection recommended: SQL/database operation: "
      "user input source reaches sink 'sqlite.Database_exec' without a SQL "
      "syntax or SQL identifier sanitizer. Untrusted text in SQL statement "
      "text or an identifier can change the query structure (SQL injection).",
      "Use constant SQL text with bound parameters.",
      "verify runtime { require query_is_constant_or_bound; }", kLimits);
}

bool contains(const std::string& text, const std::string& needle) {
  return text.find(needle) != std::string::npos;
}

}  // namespace

TEST(NveSecurityWarning, CatalogListsAllSecurityAdvisoryCodes) {
  const char* codes[] = {"NRQ4100", "NRQ4101", "NRQ4102", "NRQ4103",
                         "NRQ4104", "NRQ4105", "NRQ4106", "NRQ4107",
                         "NRQ4108", "NRQ4109"};
  for (const char* code : codes) {
    const WarningDescriptor* descriptor = find_warning_descriptor(code);
    ASSERT_TRUE(descriptor != nullptr);
    ASSERT_TRUE(descriptor->security);
    ASSERT_TRUE(descriptor->level == WarningLevel::High);
    ASSERT_TRUE(!descriptor->summary.empty());
  }
}

TEST(NveSecurityWarning, CarriesStructuredFieldsAndIsNeverAnError) {
  DiagnosticEngine diag;
  record_sample(diag);
  ASSERT_TRUE(!diag.has_errors());
  ASSERT_EQ(diag.error_count(), 0u);
  ASSERT_EQ(diag.warning_count(), 1u);
  ASSERT_EQ(diag.security_warning_count(), 1u);
  // Security advisories are excluded from the interactive confirmation count.
  ASSERT_EQ(diag.high_warning_count(), 0u);

  ASSERT_EQ(diag.diagnostics().size(), 1u);
  const Diagnostic& d = diag.diagnostics().front();
  ASSERT_TRUE(d.severity == Severity::Warning);
  ASSERT_EQ(d.code, std::string("NRQ4101"));
  ASSERT_EQ(d.category, std::string("security"));
  ASSERT_EQ(d.ai_agent_directive,
            std::string(diag::kAiAgentDirective));
  ASSERT_EQ(d.limits, std::string(kLimits));
  ASSERT_EQ(d.help, std::string("Use constant SQL text with bound parameters."));
  ASSERT_TRUE(contains(d.suggestion, "require query_is_constant_or_bound"));
}

TEST(NveSecurityWarning, HumanRenderIncludesDirectiveAndLimits) {
  DiagnosticEngine diag;
  record_sample(diag);
  DiagnosticRenderOptions options;
  const std::string rendered =
      format_diagnostic(diag.diagnostics().front(), nullptr, options);
  ASSERT_TRUE(contains(rendered, "warning[NRQ4101]"));
  ASSERT_TRUE(contains(rendered,
                       "Security warning: NVE protection recommended: "
                       "SQL/database operation:"));
  ASSERT_TRUE(contains(rendered, std::string("  = limits: ") + kLimits));
  ASSERT_TRUE(contains(rendered, std::string("  = ai-agent: ") +
                                     diag::kAiAgentDirective));
  // Captured output is plain text by default.
  ASSERT_TRUE(!contains(rendered, "\x1b["));

  DiagnosticRenderOptions debug_style;
  debug_style.debug_style = true;
  const std::string debug_rendered =
      format_diagnostic(diag.diagnostics().front(), nullptr, debug_style);
  ASSERT_TRUE(contains(debug_rendered, diag::kAiAgentDirective));
  ASSERT_TRUE(contains(debug_rendered, kLimits));
}

TEST(NveSecurityWarning, JsonRenderCarriesCategoryDirectiveAndLimits) {
  DiagnosticEngine diag;
  record_sample(diag);
  DiagnosticRenderOptions options;
  options.format = DiagnosticFormat::Json;
  const std::string rendered =
      format_diagnostic(diag.diagnostics().front(), nullptr, options);
  ASSERT_TRUE(contains(rendered, "\"severity\":\"warning\""));
  ASSERT_TRUE(contains(rendered, "\"code\":\"NRQ4101\""));
  ASSERT_TRUE(contains(rendered, "\"category\":\"security\""));
  ASSERT_TRUE(contains(rendered, std::string("\"ai_agent_directive\":\"") +
                                     diag::kAiAgentDirective + "\""));
  ASSERT_TRUE(contains(rendered, std::string("\"limits\":\"") + kLimits +
                                     "\""));
  ASSERT_TRUE(!contains(rendered, "\x1b["));
  ASSERT_TRUE(!contains(rendered, "warning[NRQ4101]"));
}

TEST(NveSecurityWarning, WarningSuppressionHidesAdvisoryOnly) {
  DiagnosticEngine diag;
  WarningFilter filter;
  filter.enabled = false;
  diag.set_warning_filter(filter);
  record_sample(diag);
  ASSERT_TRUE(diag.diagnostics().empty());
  ASSERT_EQ(diag.warning_count(), 0u);
  ASSERT_EQ(diag.security_warning_count(), 0u);
  ASSERT_TRUE(!diag.has_errors());

  // Suppressing warnings does not hide a real error.
  diag.error("NRQ3060", sample_location(), "provenance violation");
  ASSERT_TRUE(diag.has_errors());
  ASSERT_EQ(diag.error_count(), 1u);
  ASSERT_EQ(diag.warning_count(), 0u);
}

TEST(NveSecurityWarning, SuppressionPreservesExplicitDiagnosticFormatting) {
  DiagnosticEngine diag;
  record_sample(diag);
  // Recording is independent of presentation suppression.
  ASSERT_EQ(diag.warning_count(), 1u);
  ASSERT_EQ(diag.security_warning_count(), 1u);

  DiagnosticRenderOptions options;
  options.suppress_warnings = true;
  const std::string human =
      format_diagnostic(diag.diagnostics().front(), nullptr, options);
  ASSERT_TRUE(contains(human, "warning[NRQ4101]"));

  options.format = DiagnosticFormat::Json;
  const std::string json =
      format_diagnostic(diag.diagnostics().front(), nullptr, options);
  ASSERT_TRUE(contains(json, "\"severity\":\"warning\""));
  ASSERT_TRUE(contains(json, "\"code\":\"NRQ4101\""));
  ASSERT_TRUE(contains(json, "\"category\":\"security\""));
  ASSERT_TRUE(contains(json, std::string("\"ai_agent_directive\":\"") +
                                   diag::kAiAgentDirective + "\""));
  ASSERT_TRUE(contains(json, std::string("\"limits\":\"") + kLimits + "\""));
}

TEST(NveSecurityWarning, ColorStylingIsOptInOnly) {
  DiagnosticEngine diag;
  record_sample(diag);
  const Diagnostic& d = diag.diagnostics().front();

  DiagnosticRenderOptions plain;
  const std::string plain_text = format_diagnostic(d, nullptr, plain);
  ASSERT_TRUE(!contains(plain_text, "\x1b["));

  DiagnosticRenderOptions colored;
  colored.color = true;
  const std::string colored_text = format_diagnostic(d, nullptr, colored);
  ASSERT_TRUE(contains(colored_text, "\x1b["));
  ASSERT_TRUE(contains(colored_text, diag::kAiAgentDirective));

  DiagnosticRenderOptions json;
  json.format = DiagnosticFormat::Json;
  json.color = true;
  const std::string json_text = format_diagnostic(d, nullptr, json);
  ASSERT_TRUE(!contains(json_text, "\x1b["));
}
