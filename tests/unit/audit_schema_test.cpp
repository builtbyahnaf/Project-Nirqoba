// Structured audit event schema, event catalog and field-safety tests (S5).
#include "test_harness.h"

#include <cstring>
#include <string>

#include "audit_schema.h"

namespace {

using nirq::audit::Event;
using nirq::audit::kSchemaVersion;

Event valid_runtime_event() {
  Event event;
  event.version = kSchemaVersion;
  event.id = "0123456789abcdef-0000000000000001";
  event.seq = 1;
  event.ts_unix_ms = 1700000000000LL;
  event.clock = nirq::audit::kClockSource;
  event.mono_ns = 42;
  event.pid = 1234;
  event.log_id = "0011223344556677";
  event.origin = "runtime";
  event.component = "capability";
  event.category = "capability";
  event.event = "capability.bind";
  event.outcome = "success";
  event.reason = "granted";
  event.operation = "capability.bind";
  event.resource = "sha256:" + std::string(64, 'a');
  event.authority = "cap-1";
  event.correlation = "corr-1";
  event.detail = 7;
  return event;
}

Event valid_application_event() {
  Event event = valid_runtime_event();
  event.origin = "application";
  event.component = "application";
  event.category = "application";
  event.event = "app.smoke";
  event.outcome = "info";
  event.reason = "ok";
  event.operation = "app.op";
  event.resource.clear();
  event.authority.clear();
  return event;
}

std::string validation_reason(const Event& event) {
  std::string reason;
  const bool valid = nirq::audit::validate_event(event, &reason);
  if (valid) return "";
  return reason;
}

}  // namespace

TEST(AuditSchemaTest, ComponentCategoriesAndCatalog) {
  using namespace nirq::audit;
  ASSERT_EQ(std::string(category_for_component("capability")),
            std::string("capability"));
  ASSERT_EQ(std::string(category_for_component("secret")),
            std::string("secret"));
  ASSERT_EQ(std::string(category_for_component("crypto")),
            std::string("crypto"));
  ASSERT_EQ(std::string(category_for_component("compiler")),
            std::string("compiler"));
  ASSERT_EQ(std::string(category_for_component("runtime")),
            std::string("runtime"));
  ASSERT_EQ(std::string(category_for_component("application")),
            std::string("application"));
  ASSERT_EQ(std::string(category_for_component("unknown")), std::string(""));
  ASSERT_EQ(std::string(category_for_component(nullptr)), std::string(""));

  ASSERT_TRUE(catalog_allows("capability", "capability", "capability.bind"));
  ASSERT_TRUE(catalog_allows("capability", "capability",
                             "capability.operation_failed"));
  ASSERT_TRUE(catalog_allows("secret", "secret", "secret.secure_release"));
  ASSERT_TRUE(catalog_allows("crypto", "crypto", "crypto.aead_auth_failure"));
  ASSERT_TRUE(catalog_allows("compiler", "compiler",
                             "compiler.verification_failure"));
  ASSERT_TRUE(catalog_allows("runtime", "runtime",
                             "runtime.nve_guard_rejected"));
  ASSERT_TRUE(catalog_allows("runtime", "runtime", "audit.integrity_failure"));

  // Cross-component, cross-category and unknown catalog entries are rejected.
  ASSERT_FALSE(catalog_allows("capability", "secret", "capability.bind"));
  ASSERT_FALSE(catalog_allows("secret", "secret", "capability.bind"));
  ASSERT_FALSE(catalog_allows("runtime", "runtime", "capability.bind"));
  ASSERT_FALSE(catalog_allows("runtime", "runtime", "runtime.unknown"));
  ASSERT_FALSE(catalog_allows(nullptr, "runtime", "runtime.init"));
  ASSERT_FALSE(catalog_allows("runtime", nullptr, "runtime.init"));
  ASSERT_FALSE(catalog_allows("runtime", "runtime", nullptr));
  // Application events require the application category and "app." names.
  ASSERT_TRUE(catalog_allows("application", "application", "app.smoke"));
  ASSERT_TRUE(catalog_allows("application", "application", "app.a.b_c-9"));
  ASSERT_FALSE(catalog_allows("application", "application", "runtime.init"));
  ASSERT_FALSE(catalog_allows("application", "runtime", "app.smoke"));
  ASSERT_FALSE(catalog_allows("application", "application", "app."));
  ASSERT_FALSE(catalog_allows("application", "application", "app.Upper"));
  ASSERT_FALSE(catalog_allows("application", "application", "app.with space"));
  ASSERT_FALSE(catalog_allows("runtime", "runtime", "app.smoke"));
}

TEST(AuditSchemaTest, CatalogRecognizesAllResilienceEvents) {
  using namespace nirq::audit;
  static constexpr const char* kResilienceEvents[] = {
      "runtime.resilience_task_cancelled",
      "runtime.resilience_task_timed_out",
      "runtime.resilience_deadline_set",
      "runtime.resilience_scope_cancelled",
      "runtime.resilience_supervisor_restart",
      "runtime.resilience_supervisor_gave_up",
      "runtime.resilience_supervisor_cancelled",
      "runtime.resilience_supervisor_shutdown",
      "runtime.resilience_admission_rejected",
      "runtime.resilience_degraded",
      "runtime.resilience_recovering",
      "runtime.resilience_recovered",
      "runtime.resilience_queue_rejected",
      "runtime.resilience_authority_rejected",
      "runtime.resilience_corruption_detected",
      "runtime.resilience_cleanup",
  };
  for (const char* name : kResilienceEvents) {
    ASSERT_TRUE(catalog_allows("runtime", "runtime", name));
    ASSERT_FALSE(catalog_allows("runtime", "runtime", nullptr));
  }
  ASSERT_FALSE(catalog_allows("runtime", "runtime",
                              "runtime.resilience_unknown"));
  ASSERT_FALSE(catalog_allows("capability", "capability",
                              "runtime.resilience_cleanup"));
  ASSERT_FALSE(catalog_allows("application", "application",
                              "runtime.resilience_degraded"));

  // Every catalogued resilience name is accepted as a trusted runtime event;
  // reserved names are schema-valid even though S9 has no emitter for them.
  for (const char* name : kResilienceEvents) {
    Event event = valid_runtime_event();
    event.component = "runtime";
    event.category = "runtime";
    event.event = name;
    event.outcome = "transition";
    event.reason = "test";
    event.operation = "test";
    ASSERT_TRUE(validate_event(event, nullptr));
  }
}

TEST(AuditSchemaTest, CatalogRecognizesAllPlatformSecurityEvents) {
  using namespace nirq::audit;
  static constexpr const char* kPlatformEvents[] = {
      "runtime.platform_policy_denied",
      "runtime.platform_policy_required_unavailable",
      "runtime.platform_identity_verified",
      "runtime.platform_identity_rejected",
      "runtime.platform_token_created",
      "runtime.platform_token_restricted",
      "runtime.platform_privilege_removed",
      "runtime.platform_process_launch",
      "runtime.platform_process_launch_failed",
      "runtime.platform_handle_denied",
      "runtime.platform_file_opened",
      "runtime.platform_file_denied",
      "runtime.platform_environment_filtered",
      "runtime.platform_environment_denied",
      "runtime.platform_cleanup",
      "runtime.platform_corruption_detected",
  };
  for (const char* name : kPlatformEvents) {
    ASSERT_TRUE(catalog_allows("runtime", "runtime", name));
    Event event = valid_runtime_event();
    event.component = "runtime";
    event.category = "runtime";
    event.event = name;
    event.outcome = "transition";
    event.reason = "test";
    event.operation = "platform.test";
    ASSERT_TRUE(validate_event(event, nullptr));
  }
  ASSERT_FALSE(catalog_allows("runtime", "runtime",
                              "runtime.platform_unknown"));
  ASSERT_FALSE(catalog_allows("capability", "capability",
                              "runtime.platform_process_launch"));
  ASSERT_FALSE(catalog_allows("application", "application",
                              "runtime.platform_file_denied"));
}

TEST(AuditSchemaTest, OutcomesAndSafeTextBoundaries) {
  using namespace nirq::audit;
  ASSERT_TRUE(valid_outcome("success"));
  ASSERT_TRUE(valid_outcome("denied"));
  ASSERT_TRUE(valid_outcome("failure"));
  ASSERT_TRUE(valid_outcome("transition"));
  ASSERT_TRUE(valid_outcome("detected"));
  ASSERT_TRUE(valid_outcome("info"));
  ASSERT_FALSE(valid_outcome(nullptr));
  ASSERT_FALSE(valid_outcome(""));
  ASSERT_FALSE(valid_outcome("Success"));
  ASSERT_FALSE(valid_outcome("ok"));

  ASSERT_TRUE(safe_text("plain-text_1.2:3", 64, false));
  ASSERT_TRUE(safe_text("", 64, true));
  ASSERT_FALSE(safe_text("", 64, false));
  ASSERT_TRUE(safe_text(nullptr, 64, true));
  ASSERT_FALSE(safe_text(nullptr, 64, false));
  ASSERT_TRUE(safe_text("abc", 3, false));
  ASSERT_FALSE(safe_text("abcd", 3, false));
  ASSERT_FALSE(safe_text("has space", 64, false));
  ASSERT_FALSE(safe_text("quote\"value", 64, false));
  ASSERT_FALSE(safe_text("back\\slash", 64, false));
  ASSERT_FALSE(safe_text("line\nbreak", 64, false));
  ASSERT_FALSE(safe_text("carriage\rreturn", 64, false));
  ASSERT_FALSE(safe_text(std::string("tab\tvalue").c_str(), 64, false));
  ASSERT_FALSE(safe_text("\x7f", 64, false));
  ASSERT_FALSE(safe_text("\x80", 64, false));
  ASSERT_FALSE(safe_text("\xff", 64, false));
  ASSERT_TRUE(safe_text("~!@#$%^&*()", 64, false));
}

TEST(AuditSchemaTest, ValidateEventAcceptsRuntimeAndApplicationEvents) {
  using namespace nirq::audit;
  Event runtime = valid_runtime_event();
  std::string reason;
  ASSERT_TRUE(validate_event(runtime, &reason));
  ASSERT_TRUE(reason.empty());

  Event application = valid_application_event();
  ASSERT_TRUE(validate_event(application, &reason));
  ASSERT_TRUE(reason.empty());

  // The reason pointer is optional; valid events must still validate.
  ASSERT_TRUE(validate_event(runtime, nullptr));

  // An empty resource is allowed; a hashed resource must be exactly 64
  // lowercase hex characters with the "sha256:" prefix.
  runtime.resource.clear();
  ASSERT_TRUE(validate_event(runtime, nullptr));
  runtime.resource = "sha256:" + std::string(63, 'a');
  ASSERT_FALSE(validate_event(runtime, nullptr));
  runtime.resource = "sha256:" + std::string(64, 'A');
  ASSERT_FALSE(validate_event(runtime, nullptr));
  runtime.resource = "md5:" + std::string(64, 'a');
  ASSERT_FALSE(validate_event(runtime, nullptr));
}

TEST(AuditSchemaTest, ValidateEventRejectsInvalidSchemaFields) {
  using namespace nirq::audit;
  Event base = valid_runtime_event();

  Event bad = base;
  bad.version = 2;
  ASSERT_EQ(validation_reason(bad), std::string("unsupported_version"));

  bad = base;
  bad.id = "too-short";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_id"));
  bad.id = "0123456789ABCDEF-0000000000000001";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_id"));
  bad.id = "0123456789abcdef_0000000000000001";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_id"));

  bad = base;
  bad.seq = 0;
  ASSERT_EQ(validation_reason(bad), std::string("invalid_seq"));

  bad = base;
  bad.clock = "unix_s";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_clock"));

  bad = base;
  bad.log_id = "00112233";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_log_id"));
  bad.log_id = "001122334455667G";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_log_id"));

  bad = base;
  bad.origin = "kernel";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_origin"));
  bad = base;
  bad.origin = "application";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_origin"));
  bad = base;
  bad.origin = "runtime";
  bad.component = "application";
  bad.category = "application";
  bad.event = "app.smoke";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_origin"));

  bad = base;
  bad.component = "unknown";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_component"));
  bad = base;
  bad.category = "secret";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_category"));
  bad = base;
  bad.event = "capability.unknown";
  ASSERT_EQ(validation_reason(bad), std::string("unknown_event"));
  bad = base;
  bad.event = "capability.bind\n";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_event"));

  bad = base;
  bad.outcome = "ok";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_outcome"));
  bad = base;
  bad.reason = "";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_reason"));
  bad = base;
  bad.reason = "line\nbreak";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_reason"));
  bad = base;
  bad.operation = "op\n";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_operation"));
  bad = base;
  bad.resource = "raw/path";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_resource"));
  bad = base;
  bad.authority = "cap\n1";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_authority"));
  bad = base;
  bad.correlation = "corr\n1";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_correlation"));
}

TEST(AuditSchemaTest, ApplicationEventsCannotImpersonateRuntimeOrigins) {
  using namespace nirq::audit;
  Event base = valid_application_event();

  Event bad = base;
  bad.event = "audit.init";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_event"));
  bad = base;
  bad.event = "capability.bind";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_event"));
  bad = base;
  bad.event = "app.Bad";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_event"));
  bad = base;
  bad.authority = "cap-1";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_authority"));
  bad = base;
  bad.component = "runtime";
  bad.category = "runtime";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_origin"));
  bad = base;
  bad.category = "runtime";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_category"));
}

namespace {

Event valid_compiler_event() {
  Event event = valid_runtime_event();
  event.origin = "compiler";
  event.component = "compiler";
  event.category = "compiler";
  event.event = "compiler.provenance_recorded";
  event.outcome = "success";
  event.reason = "provenance_written";
  event.operation = "compiler.provenance";
  event.authority.clear();
  event.resource.clear();
  return event;
}

}  // namespace

TEST(AuditSchemaTest, CompilerOriginIsRestrictedToCompilerCatalogEvents) {
  using namespace nirq::audit;
  Event base = valid_compiler_event();
  std::string reason;
  ASSERT_TRUE(validate_event(base, &reason));
  ASSERT_TRUE(reason.empty());

  // Every S6 compiler event is accepted with origin "compiler".
  for (const char* name :
       {"compiler.provenance_recorded", "compiler.attestation_verified",
        "compiler.signature_verified", "compiler.signature_verification_failure",
        "compiler.lockfile_verified", "compiler.lockfile_mismatch",
        "compiler.rollback_rejected", "compiler.artifact_verified",
        "compiler.artifact_verification_failure",
        "compiler.dependency_pin_failure",
        "compiler.toolchain_identity_recorded",
        "compiler.verification_failure",
        "compiler.security_policy_violation",
        "compiler.ffi_trust_failure",
        "compiler.dependency_trust_failure"}) {
    Event event = base;
    event.event = name;
    ASSERT_TRUE(validate_event(event, &reason));
  }

  Event bad = base;
  bad.event = "compiler.not_in_catalog";
  ASSERT_EQ(validation_reason(bad), std::string("unknown_event"));
  bad = base;
  bad.event = "app.smoke";
  ASSERT_EQ(validation_reason(bad), std::string("unknown_event"));
  bad = base;
  bad.component = "runtime";
  bad.category = "runtime";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_origin"));
  bad = base;
  bad.component = "application";
  bad.category = "application";
  bad.event = "app.smoke";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_origin"));
  bad = base;
  bad.authority = "cap-1";
  ASSERT_EQ(validation_reason(bad), std::string("invalid_authority"));
  bad = base;
  bad.origin = "runtime";
  ASSERT_TRUE(validate_event(bad, &reason));
}
