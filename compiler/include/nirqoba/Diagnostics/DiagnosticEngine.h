// Collects diagnostics produced by any compiler stage.
//
// The engine owns no source text; rendering needs a SourceFile, which the
// renderer receives explicitly. Thread-safety: not thread-safe by design, one
// engine per compilation, which is stated in the phase report.
#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "nirqoba/Diagnostics/Diagnostic.h"

namespace nirq {

class DiagnosticEngine {
 public:
  // A malformed program can trigger an error at every token of a huge
  // expression. Keep the first errors useful and count the rest so the
  // renderer can print one terminal notice instead of a multi-megabyte flood.
  static constexpr std::size_t kMaxReportedErrors = 100;

  void report(Severity severity, std::string code, SourceLocation location,
              std::string message, std::string help = {},
              std::string suggestion = {}) {
    const bool is_error = severity == Severity::Error || severity == Severity::Fatal;
    if (is_error && recorded_error_count_ >= kMaxReportedErrors) {
      ++suppressed_error_count_;
      return;
    }
    diagnostics_.push_back(Diagnostic{severity, std::move(code),
                                      std::move(location), std::move(message),
                                      std::move(help), std::move(suggestion)});
    if (is_error) ++recorded_error_count_;
  }

  // Reports a catalog warning if the active filter accepts its code. Warnings
  // never contribute to error_count() or has_errors().
  void warning(std::string code, SourceLocation location, std::string message,
               std::string help = {}, std::string suggestion = {}) {
    if (!warning_filter_.allows(code)) return;
    report(Severity::Warning, std::move(code), std::move(location),
           std::move(message), std::move(help), std::move(suggestion));
  }

  // Reports a dedicated NVE security advisory. It is always a Warning, carries
  // the exact AI-agent directive and the limits disclosure as structured data,
  // and is subject to the normal warning filter so --warnings/--no-warnings
  // can suppress its presentation without affecting enforcement.
  void security_warning(std::string code, SourceLocation location,
                        std::string message, std::string recommendation,
                        std::string suggestion, std::string limits) {
    if (!warning_filter_.allows(code)) return;
    if (recorded_error_count_ >= kMaxReportedErrors) {
      ++suppressed_error_count_;
      return;
    }
    Diagnostic diagnostic;
    diagnostic.severity = Severity::Warning;
    diagnostic.code = std::move(code);
    diagnostic.location = std::move(location);
    diagnostic.message = std::move(message);
    diagnostic.help = std::move(recommendation);
    diagnostic.suggestion = std::move(suggestion);
    diagnostic.category = "security";
    diagnostic.ai_agent_directive = diag::kAiAgentDirective;
    diagnostic.limits = std::move(limits);
    diagnostics_.push_back(std::move(diagnostic));
  }

  void set_warning_filter(WarningFilter filter) {
    warning_filter_ = std::move(filter);
  }
  const WarningFilter& warning_filter() const { return warning_filter_; }

  void error(std::string code, SourceLocation location, std::string message) {
    report(Severity::Error, std::move(code), std::move(location), std::move(message));
  }

  void error_with_fix(std::string code, SourceLocation location,
                      std::string message, std::string help,
                      std::string suggestion = {}) {
    report(Severity::Error, std::move(code), std::move(location),
           std::move(message), std::move(help), std::move(suggestion));
  }

  void note(std::string code, SourceLocation location, std::string message) {
    report(Severity::Note, std::move(code), std::move(location), std::move(message));
  }

  // True when at least one error or fatal diagnostic was recorded. Warnings and
  // notes never stop compilation in Phase 1.
  bool has_errors() const {
    for (const Diagnostic& diagnostic : diagnostics_) {
      if (diagnostic.is_error()) return true;
    }
    return false;
  }

  std::size_t error_count() const { return recorded_error_count_; }
  std::size_t suppressed_error_count() const { return suppressed_error_count_; }

  std::size_t warning_count() const {
    std::size_t count = 0;
    for (const Diagnostic& diagnostic : diagnostics_) {
      if (diagnostic.severity == Severity::Warning) ++count;
    }
    return count;
  }

  std::size_t high_warning_count() const {
    std::size_t count = 0;
    for (const Diagnostic& diagnostic : diagnostics_) {
      if (diagnostic.severity != Severity::Warning) continue;
      const WarningDescriptor* descriptor =
          find_warning_descriptor(diagnostic.code);
      if (descriptor != nullptr && descriptor->level == WarningLevel::High &&
          !descriptor->security)
        ++count;
    }
    return count;
  }

  // Advisory security warnings recorded in this compilation. Used by the
  // compiler policy report; they never contribute to error_count().
  std::size_t security_warning_count() const {
    std::size_t count = 0;
    for (const Diagnostic& diagnostic : diagnostics_) {
      if (diagnostic.severity == Severity::Warning &&
          diagnostic.category == "security")
        ++count;
    }
    return count;
  }

  // Records that every warning currently in the engine has been written to
  // stderr. Later renderer calls skip those warnings but still print errors and
  // any diagnostics added after this call.
  void mark_warnings_rendered() { rendered_warning_count_ = warning_count(); }
  std::size_t rendered_warning_count() const {
    return rendered_warning_count_;
  }

  const std::vector<Diagnostic>& diagnostics() const { return diagnostics_; }

 private:
  std::vector<Diagnostic> diagnostics_;
  WarningFilter warning_filter_;
  std::size_t rendered_warning_count_ = 0;
  std::size_t recorded_error_count_ = 0;
  std::size_t suppressed_error_count_ = 0;
};

}  // namespace nirq
