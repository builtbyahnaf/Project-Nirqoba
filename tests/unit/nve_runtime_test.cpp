// NVE 1.185-beta runtime enforcement unit tests: runtime/hybrid modes,
// runtime-enforced proof state, manifest V4, guard lowering and classification.

#include "test_harness.h"

#include <memory>
#include <string>
#include <vector>

#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Diagnostics/SourceLocation.h"
#include "nirqoba/Frontend/Lexer.h"
#include "nirqoba/Frontend/Parser.h"
#include "nirqoba/Frontend/SourceFile.h"
#include "nirqoba/NVE/VerificationIR.h"
#include "nirqoba/Sema/TypeChecker.h"
#include "nirqoba/TIR/Builder.h"
#include "nirqoba/TIR/IR.h"
#include "nirqoba/TIR/Verifier.h"

using namespace nirq;

namespace {

std::unique_ptr<Program> parse_source(const std::string& code,
                                      DiagnosticEngine& diag) {
  SourceFile source("nve_runtime_test.nrqba", code);
  Lexer lexer(source, diag);
  Parser parser(lexer.tokenize(), diag);
  return parser.parse_program();
}

const Diagnostic* find_diagnostic(const DiagnosticEngine& diag,
                                  const std::string& code) {
  for (const Diagnostic& diagnostic : diag.diagnostics()) {
    if (diagnostic.code == code) return &diagnostic;
  }
  return nullptr;
}

std::string wrap_main(const std::string& body) {
  return "int function main() {\n" + body + "\n  return 0;\n}\n";
}

struct Checked {
  DiagnosticEngine diag;
  std::unique_ptr<Program> program;
  bool checked = false;
};

void check_program(Checked& result, const std::string& source) {
  result.program = parse_source(source, result.diag);
  if (result.diag.has_errors() || !result.program) return;
  TypeChecker checker(result.diag);
  result.checked = checker.check(*result.program);
}

std::size_t count_guard_calls(const tir::Module& module,
                              const std::string& function_name) {
  std::size_t count = 0;
  for (const auto& function : module.functions()) {
    if (!function || function->name() != function_name) continue;
    for (const tir::Op& op : function->operations()) {
      if (op.kind == tir::OpKind::Call && op.callee == "nve.runtime_guard")
        ++count;
    }
  }
  return count;
}

std::size_t count_reject_guard_calls(const tir::Module& module,
                                     const std::string& function_name) {
  std::size_t count = 0;
  for (const auto& function : module.functions()) {
    if (!function || function->name() != function_name) continue;
    for (const tir::Op& op : function->operations()) {
      if (op.kind == tir::OpKind::Call && op.callee == "nve.reject_guard")
        ++count;
    }
  }
  return count;
}

}  // namespace

TEST(NveRuntimeMode, UnprovenRuntimeClauseLowersMandatoryGuard) {
  Checked result;
  check_program(result,
                "int function check(int x) {\n"
                "  verify runtime { assert x > 0; }\n"
                "  return x;\n"
                "}\n" +
                    wrap_main("  return check(3) - 3;"));
  ASSERT_FALSE(result.diag.has_errors());
  ASSERT_TRUE(result.checked);
  const nve::Obligation* guard = nullptr;
  for (const nve::FunctionVerification& verification :
       result.program->verifications()) {
    if (verification.function_symbol != "check") continue;
    for (const nve::Obligation& obligation : verification.obligations)
      guard = &obligation;
  }
  ASSERT_TRUE(guard != nullptr);
  ASSERT_TRUE(guard->state == nve::ProofState::RuntimeEnforced);
  ASSERT_EQ(guard->rule, "runtime_guard");
  ASSERT_EQ(guard->failure_category, "runtime_guard");
  ASSERT_FALSE(nve::obligation_failed(*guard));

  TirBuilder builder(result.diag);
  auto module = builder.lower(*result.program);
  ASSERT_TRUE(module != nullptr);
  ASSERT_FALSE(result.diag.has_errors());
  ASSERT_TRUE(verify_tir_module(*module, result.diag));
  ASSERT_FALSE(result.diag.has_errors());
  ASSERT_EQ(count_guard_calls(*module, "check"), 1u);
  for (const auto& function : module->functions()) {
    if (!function || function->name() != "check") continue;
    for (const tir::Op& op : function->operations()) {
      if (op.kind == tir::OpKind::VerifyObligation)
        ASSERT_EQ(op.verification_state, "runtime_enforced");
      if (op.kind == tir::OpKind::Call && op.callee == "nve.runtime_guard")
        ASSERT_EQ(op.arguments.size(), 4u);
    }
  }
  bool saw_function = false;
  bool saw_context = false;
  for (const auto& function : module->functions()) {
    if (!function || function->name() != "check") continue;
    for (const tir::Op& op : function->operations()) {
      if (op.kind != tir::OpKind::ConstantString) continue;
      if (op.string_value.find("function=check") != std::string::npos)
        saw_function = true;
      if (op.string_value.find("context=\"entry\"") != std::string::npos)
        saw_context = true;
    }
  }
  ASSERT_TRUE(saw_function);
  ASSERT_TRUE(saw_context);
}

TEST(NveRuntimeMode, StaticProofEliminatesGuardInHybridAndRuntime) {
  for (const std::string mode : {"runtime", "hybrid"}) {
    Checked result;
    check_program(result,
                  wrap_main("  int x = 5;\n  verify " + mode +
                            " { assert x == 5; }"));
    ASSERT_FALSE(result.diag.has_errors());
    ASSERT_TRUE(result.checked);
    const nve::Obligation& obligation =
        result.program->verifications().front().obligations.front();
    ASSERT_TRUE(obligation.state == nve::ProofState::Proven);
    TirBuilder builder(result.diag);
    auto module = builder.lower(*result.program);
    ASSERT_TRUE(module != nullptr);
    ASSERT_FALSE(result.diag.has_errors());
    ASSERT_EQ(count_guard_calls(*module, "main"), 0u);
  }
}

TEST(NveRuntimeMode, ContradictedRuntimeClauseFailsAtCompileTime) {
  Checked result;
  check_program(result,
                wrap_main("  int x = 5;\n  verify runtime { assert x == 6; }"));
  ASSERT_TRUE(find_diagnostic(result.diag, "NRQ3051") != nullptr);
}

TEST(NveRuntimeMode, RejectGuardInvertsForbiddenPredicate) {
  Checked result;
  check_program(result,
                "int function check(int x) {\n"
                "  verify runtime { reject x < 0; }\n"
                "  return x;\n"
                "}\n" +
                    wrap_main("  return check(1) - 1;"));
  ASSERT_FALSE(result.diag.has_errors());
  bool found_guard = false;
  for (const nve::FunctionVerification& verification :
       result.program->verifications()) {
    if (verification.function_symbol != "check") continue;
    for (const nve::Obligation& obligation : verification.obligations) {
      found_guard = obligation.kind == nve::ObligationKind::Reject &&
                    obligation.state == nve::ProofState::RuntimeEnforced &&
                    obligation.rule == "runtime_guard";
    }
  }
  ASSERT_TRUE(found_guard);
  TirBuilder builder(result.diag);
  auto module = builder.lower(*result.program);
  ASSERT_TRUE(module != nullptr);
  ASSERT_FALSE(result.diag.has_errors());
  ASSERT_TRUE(verify_tir_module(*module, result.diag));
  ASSERT_FALSE(result.diag.has_errors());
  // Explicit runtime reject clauses use the fixed-event non-fatal entry point,
  // never the fatal runtime guard used by require/assert.
  ASSERT_EQ(count_guard_calls(*module, "check"), 0u);
  ASSERT_EQ(count_reject_guard_calls(*module, "check"), 1u);
  bool saw_negation = false;
  for (const auto& function : module->functions()) {
    if (!function || function->name() != "check") continue;
    for (const tir::Op& op : function->operations()) {
      if (op.kind == tir::OpKind::Unary &&
          op.unary_op == tir::UnaryOp::LogicalNot)
        saw_negation = true;
    }
  }
  ASSERT_TRUE(saw_negation);
}

TEST(NveRuntimeMode, RejectGuardUsesFixedEventAndSafeReturn) {
  Checked result;
  check_program(result,
                "int function check(int x) {\n"
                "  reject runtime { forbid x < 0; }\n"
                "  return x + 1;\n"
                "}\n" +
                    wrap_main("  return check(-1);"));
  ASSERT_FALSE(result.diag.has_errors());
  ASSERT_TRUE(result.checked);

  TirBuilder builder(result.diag);
  auto module = builder.lower(*result.program);
  ASSERT_TRUE(module != nullptr);
  ASSERT_FALSE(result.diag.has_errors());
  ASSERT_TRUE(verify_tir_module(*module, result.diag));
  ASSERT_FALSE(result.diag.has_errors());

  std::size_t reject_guards = 0;
  std::size_t fatal_guards = 0;
  std::size_t conditional_branches = 0;
  std::size_t returns = 0;
  std::size_t labels = 0;
  for (const auto& function : module->functions()) {
    if (!function || function->name() != "check") continue;
    for (const tir::Op& op : function->operations()) {
      if (op.kind == tir::OpKind::Call && op.callee == "nve.reject_guard") {
        ++reject_guards;
        ASSERT_EQ(op.arguments.size(), 1u);
      }
      if (op.kind == tir::OpKind::Call && op.callee == "nve.runtime_guard")
        ++fatal_guards;
      if (op.kind == tir::OpKind::BranchCond) ++conditional_branches;
      if (op.kind == tir::OpKind::Return) ++returns;
      if (op.kind == tir::OpKind::Label) ++labels;
    }
  }
  // The reject clause calls the fixed-event non-fatal entry point, branches on
  // its status into two labelled paths, and returns safely on the rejected
  // path instead of falling through or invoking the fatal runtime guard.
  ASSERT_EQ(reject_guards, 1u);
  ASSERT_EQ(fatal_guards, 0u);
  ASSERT_EQ(conditional_branches, 1u);
  ASSERT_EQ(labels, 2u);
  ASSERT_TRUE(returns >= 2u);
}

TEST(NveRuntimeMode, CapabilityPolicyAndTrustCategories) {
  struct Case {
    std::string name;
    std::string category;
  };
  for (const Case& entry :
       {Case{"capability", "capability"}, Case{"policy", "policy"},
        Case{"trust_boundary", "trust_boundary"},
        Case{"provenance", "provenance"}}) {
    Checked result;
    check_program(
        result,
        "extern \"C\" __cdecl int32 function nrq_probe(ptr byte name);\n"
        "bool function " +
            entry.name +
            "(string value) { return nrq_probe(value) != (0 as int32); }\n" +
            wrap_main("  string value = \"deploy\";\n  verify runtime "
                      "{ assert " +
                      entry.name + "(value); }"));
    ASSERT_FALSE(result.diag.has_errors());
    const nve::Obligation& obligation =
        result.program->verifications().front().obligations.front();
    ASSERT_TRUE(obligation.state == nve::ProofState::RuntimeEnforced);
    ASSERT_EQ(obligation.failure_category, entry.category);
  }
}

TEST(NveRuntimeMode, ResourceCategoryForPolicyHelpers) {
  struct Case {
    std::string helper;
    std::string declaration;
  };
  for (const Case& entry :
       {Case{"deadline_ok", "bool function deadline_ok() { return nrq_probe() != (0 as int32); }\n"},
        Case{"guard_budget_ok", "bool function guard_budget_ok() { return nrq_probe() != (0 as int32); }\n"},
        Case{"remaining_guards", "int function remaining_guards() { return nrq_probe() as int; }\n"}}) {
    Checked result;
    const bool returns_bool = entry.helper != "remaining_guards";
    check_program(
        result,
        "extern \"C\" __cdecl int32 function nrq_probe();\n" +
            entry.declaration +
            wrap_main("  verify runtime { assert " + entry.helper +
                      "()" + (returns_bool ? "" : " > 0") + "; }"));
    ASSERT_FALSE(result.diag.has_errors());
    const nve::Obligation& obligation =
        result.program->verifications().front().obligations.front();
    ASSERT_TRUE(obligation.state == nve::ProofState::RuntimeEnforced);
    ASSERT_EQ(obligation.failure_category, "resource_limit");
  }
}

TEST(NveRuntimeMode, UserFunctionsWithSimilarNamesKeepRuntimeGuardCategory) {
  Checked result;
  check_program(
      result,
      "extern \"C\" __cdecl int32 function nrq_probe(ptr byte name);\n"
      "bool function my_capability(string value) {"
      " return nrq_probe(value) != (0 as int32); }\n"
      "bool function policy_check(string value) {"
      " return nrq_probe(value) != (0 as int32); }\n" +
          wrap_main("  string value = \"deploy\";\n  verify runtime "
                    "{ assert my_capability(value) && policy_check(value); }"));
  ASSERT_FALSE(result.diag.has_errors());
  const nve::Obligation& obligation =
      result.program->verifications().front().obligations.front();
  ASSERT_TRUE(obligation.state == nve::ProofState::RuntimeEnforced);
  ASSERT_EQ(obligation.failure_category, "runtime_guard");
}

TEST(NveRuntimeMode, RuntimeGuardRefinesStateAndEliminatesLaterGuard) {
  Checked result;
  check_program(result,
                "int function check(int x) {\n"
                "  verify runtime { require x > 0; }\n"
                "  verify hybrid { assert x > 0; }\n"
                "  return x;\n"
                "}\n" +
                    wrap_main("  return check(3) - 3;"));
  ASSERT_FALSE(result.diag.has_errors());
  std::size_t guarded = 0;
  std::size_t proven = 0;
  for (const nve::FunctionVerification& verification :
       result.program->verifications()) {
    if (verification.function_symbol != "check") continue;
    for (const nve::Obligation& obligation : verification.obligations) {
      if (obligation.state == nve::ProofState::RuntimeEnforced) ++guarded;
      if (obligation.state == nve::ProofState::Proven) ++proven;
    }
  }
  ASSERT_EQ(guarded, 1u);
  ASSERT_EQ(proven, 1u);
  TirBuilder builder(result.diag);
  auto module = builder.lower(*result.program);
  ASSERT_TRUE(module != nullptr);
  ASSERT_FALSE(result.diag.has_errors());
  ASSERT_EQ(count_guard_calls(*module, "check"), 1u);
}

TEST(NveRuntimeMode, ManifestV4RoundTripsRuntimeEnforcedState) {
  nve::FunctionVerification verification;
  verification.function_symbol = "main";
  verification.function_name = "main";
  nve::Obligation obligation;
  obligation.id = 1;
  obligation.kind = nve::ObligationKind::Require;
  obligation.function_symbol = "main";
  obligation.function_name = "main";
  obligation.source_text = "x > 0";
  obligation.state = nve::ProofState::RuntimeEnforced;
  obligation.failure_category = "capability";
  obligation.rule = "runtime_guard";
  obligation.contract_id = "nve-runtime";
  obligation.location.file = "nve_runtime_test.nrqba";
  obligation.location.line = 2;
  obligation.location.column = 3;
  obligation.location.offset = 10;
  verification.obligations.push_back(obligation);
  const std::string manifest = nve::encode_manifest({verification});
  ASSERT_TRUE(manifest.rfind("NVE-MANIFEST-V5|", 0) == 0);
  ASSERT_TRUE(manifest.find("|runtime_enforced|capability|runtime_guard|") !=
              std::string::npos);
  std::vector<nve::Obligation> decoded;
  ASSERT_TRUE(nve::decode_manifest(manifest, decoded));
  ASSERT_EQ(decoded.size(), 1u);
  ASSERT_TRUE(decoded[0].state == nve::ProofState::RuntimeEnforced);
  ASSERT_EQ(decoded[0].failure_category, "capability");
  const nve::VerificationSummary summary =
      nve::summarize_verifications({verification});
  ASSERT_EQ(summary.runtime_enforced, 1u);
  ASSERT_EQ(summary.proven, 0u);
  std::string stale = manifest;
  const std::size_t version = stale.find("NVE-MANIFEST-V5");
  ASSERT_TRUE(version != std::string::npos);
  stale.replace(version, 15, "NVE-MANIFEST-V3");
  ASSERT_FALSE(nve::decode_manifest(stale, decoded));
  std::string tampered = manifest;
  const std::size_t state = tampered.find("|runtime_enforced|");
  ASSERT_TRUE(state != std::string::npos);
  tampered.replace(state, 18, "|unsupported_state|");
  ASSERT_FALSE(nve::decode_manifest(tampered, decoded));
  std::string difference;
  ASSERT_FALSE(nve::compare_manifests(manifest, stale, difference));
}

TEST(NveRuntimeMode, RuntimeClauseRejectsEnsureAndInvariant) {
  for (const std::string mode : {"runtime", "hybrid"}) {
    Checked result;
    check_program(result,
                  "int function check(int x) {\n"
                  "  verify " + mode + " { ensure x > 0; }\n"
                  "  return x;\n"
                  "}\n" +
                      wrap_main("  return check(1) - 1;"));
    ASSERT_TRUE(find_diagnostic(result.diag, "NRQ2022") != nullptr);
  }
}

TEST(NveRuntimeMode, RuntimeRequireIsNotAssumedPrecondition) {
  Checked result;
  check_program(result,
                "int function check(int x) {\n"
                "  verify runtime { require x > 0; }\n"
                "  return x;\n"
                "}\n" +
                    wrap_main("  return 0;"));
  ASSERT_FALSE(result.diag.has_errors());
  for (const nve::FunctionVerification& verification :
       result.program->verifications()) {
    if (verification.function_symbol != "check") continue;
    for (const nve::Obligation& obligation : verification.obligations) {
      ASSERT_TRUE(obligation.state == nve::ProofState::RuntimeEnforced);
      ASSERT_TRUE(obligation.trust != nve::TrustClassification::Assumed);
    }
  }
}
