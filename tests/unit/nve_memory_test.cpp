// NVE 1.189-beta memory-safety unit tests: obligation kinds and static
// bounds, analyzer proof classification, runtime guard binding, and
// adversarial alias/external/closure cases.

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
  SourceFile source("nve_memory_test.nrqba", code);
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

const nve::Obligation* find_obligation(
    const Program& program, nve::ObligationKind kind, const std::string& rule,
    bool require_match) {
  for (const nve::FunctionVerification& verification : program.verifications()) {
    for (const nve::Obligation& obligation : verification.obligations) {
      if (obligation.kind != kind) continue;
      if (require_match && obligation.rule != rule) continue;
      return &obligation;
    }
  }
  return nullptr;
}

std::size_t count_kind(const Program& program, nve::ObligationKind kind) {
  std::size_t count = 0;
  for (const nve::FunctionVerification& verification : program.verifications()) {
    for (const nve::Obligation& obligation : verification.obligations) {
      if (obligation.kind == kind) ++count;
    }
  }
  return count;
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

}  // namespace

TEST(NveMemoryManifest, V5EncodesMemoryKindsAndStaticBound) {
  for (const nve::ObligationKind kind :
       {nve::ObligationKind::MemoryNullability,
        nve::ObligationKind::MemoryBounds,
        nve::ObligationKind::MemoryLifetime,
        nve::ObligationKind::MemoryOwnership,
        nve::ObligationKind::MemoryAliasing,
        nve::ObligationKind::MemoryInitialization,
        nve::ObligationKind::MemoryDeallocation,
        nve::ObligationKind::MemoryPermission}) {
    nve::ObligationKind parsed = nve::ObligationKind::Assert;
    ASSERT_TRUE(nve::parse_obligation_kind(nve::obligation_kind_name(kind),
                                           parsed));
    ASSERT_TRUE(parsed == kind);
  }

  nve::FunctionVerification function;
  function.function_symbol = "pick";
  function.function_name = "pick";
  nve::Obligation obligation;
  obligation.id = 1;
  obligation.kind = nve::ObligationKind::MemoryBounds;
  obligation.function_symbol = "pick";
  obligation.function_name = "pick";
  obligation.source_text = "a[index]";
  obligation.state = nve::ProofState::RuntimeEnforced;
  obligation.failure_category = "out_of_bounds";
  obligation.rule = "runtime_guard";
  obligation.contract_id = "nve-test";
  obligation.contract_scope = "memory";
  obligation.trust = nve::TrustClassification::Verified;
  obligation.static_bound = 4;
  function.obligations.push_back(obligation);

  const std::string manifest = nve::encode_manifest({function});
  ASSERT_TRUE(manifest.rfind("NVE-MANIFEST-V5|", 0) == 0);
  ASSERT_TRUE(manifest.find("|memory_bounds|runtime_enforced|") !=
              std::string::npos);

  std::vector<nve::Obligation> decoded;
  ASSERT_TRUE(nve::decode_manifest(manifest, decoded));
  ASSERT_EQ(decoded.size(), std::size_t{1});
  ASSERT_TRUE(decoded[0].kind == nve::ObligationKind::MemoryBounds);
  ASSERT_TRUE(decoded[0].state == nve::ProofState::RuntimeEnforced);
  ASSERT_EQ(decoded[0].static_bound, std::int64_t{4});
  ASSERT_EQ(decoded[0].contract_scope, std::string("memory"));
  ASSERT_EQ(decoded[0].failure_category, std::string("out_of_bounds"));
}

TEST(NveMemoryAnalyzer, ProvenAllocationPathEmitsNoGuards) {
  Checked result;
  check_program(result,
                "int function fill_and_read() {\n"
                "  verify { assert 1 == 1; }\n"
                "  var ptr int p = memory.allocate<int>(32);\n"
                "  p[0] = 11;\n"
                "  p[3] = 42;\n"
                "  int v = p[0] + p[3];\n"
                "  memory.deallocate(p);\n"
                "  return v;\n"
                "}\n"
                "int function main() { return fill_and_read() - 53; }\n");
  ASSERT_FALSE(result.diag.has_errors());
  ASSERT_TRUE(result.checked);

  const nve::Obligation* bounds = find_obligation(
      *result.program, nve::ObligationKind::MemoryBounds, "", false);
  ASSERT_TRUE(bounds != nullptr);
  ASSERT_TRUE(bounds->state == nve::ProofState::Proven);
  ASSERT_EQ(bounds->contract_scope, std::string("memory"));
  ASSERT_TRUE(bounds->contract_id.rfind("nve-", 0) == 0);

  const nve::Obligation* deallocation = find_obligation(
      *result.program, nve::ObligationKind::MemoryDeallocation, "", false);
  ASSERT_TRUE(deallocation != nullptr);
  ASSERT_TRUE(deallocation->state == nve::ProofState::Proven);

  const nve::Obligation* lifetime = find_obligation(
      *result.program, nve::ObligationKind::MemoryLifetime, "live_object", true);
  ASSERT_TRUE(lifetime != nullptr);
  ASSERT_TRUE(lifetime->state == nve::ProofState::Proven);

  const nve::Obligation* permission = find_obligation(
      *result.program, nve::ObligationKind::MemoryPermission,
      "writable_access", true);
  ASSERT_TRUE(permission != nullptr);
  ASSERT_TRUE(permission->state == nve::ProofState::Proven);

  TirBuilder builder(result.diag);
  auto module = builder.lower(*result.program);
  ASSERT_TRUE(module != nullptr);
  ASSERT_FALSE(result.diag.has_errors());
  ASSERT_TRUE(verify_tir_module(*module, result.diag));
  ASSERT_FALSE(result.diag.has_errors());
  ASSERT_EQ(count_guard_calls(*module, "fill_and_read"), 0u);
}

TEST(NveMemoryAnalyzer, ContradictedAllocationBoundsReportsNRQ3051) {
  Checked result;
  check_program(result,
                "int function bad_index() {\n"
                "  verify { assert 1 == 1; }\n"
                "  var ptr int p = memory.allocate<int>(32);\n"
                "  p[4] = 1;\n"
                "  memory.deallocate(p);\n"
                "  return 0;\n"
                "}\n"
                "int function main() { return bad_index(); }\n");
  ASSERT_TRUE(find_diagnostic(result.diag, "NRQ3051") != nullptr);
  ASSERT_FALSE(result.checked);

  const nve::Obligation* bounds = find_obligation(
      *result.program, nve::ObligationKind::MemoryBounds,
      "constant_index_out_of_bounds", true);
  ASSERT_TRUE(bounds != nullptr);
  ASSERT_TRUE(bounds->state == nve::ProofState::Contradicted);
  ASSERT_EQ(bounds->failure_category, std::string("out_of_bounds"));
  ASSERT_EQ(bounds->source_text, std::string("p[4]"));
  ASSERT_EQ(bounds->static_bound, std::int64_t{4});
  ASSERT_TRUE(nve::obligation_failed(*bounds));
}

TEST(NveMemoryAnalyzer, RuntimeIndexBoundsBindsGuardAtProtectedOperation) {
  Checked result;
  check_program(result,
                "int function pick(int index) {\n"
                "  verify runtime { assert 1 == 1; }\n"
                "  var int[4] a = [10, 20, 30, 40];\n"
                "  return a[index];\n"
                "}\n"
                "int function main() { return pick(2) - 30; }\n");
  ASSERT_FALSE(result.diag.has_errors());
  ASSERT_TRUE(result.checked);

  const nve::Obligation* bounds = find_obligation(
      *result.program, nve::ObligationKind::MemoryBounds, "runtime_guard",
      true);
  ASSERT_TRUE(bounds != nullptr);
  ASSERT_TRUE(bounds->state == nve::ProofState::RuntimeEnforced);
  ASSERT_EQ(bounds->failure_category, std::string("out_of_bounds"));
  ASSERT_EQ(bounds->static_bound, std::int64_t{4});
  ASSERT_EQ(bounds->contract_scope, std::string("memory"));
  ASSERT_FALSE(nve::obligation_failed(*bounds));

  TirBuilder builder(result.diag);
  auto module = builder.lower(*result.program);
  ASSERT_TRUE(module != nullptr);
  ASSERT_FALSE(result.diag.has_errors());
  ASSERT_TRUE(verify_tir_module(*module, result.diag));
  ASSERT_FALSE(result.diag.has_errors());
  ASSERT_EQ(count_guard_calls(*module, "pick"), 1u);

  bool saw_lower_bound = false;
  bool saw_upper_bound = false;
  bool saw_conjunction = false;
  bool saw_marker = false;
  for (const auto& function : module->functions()) {
    if (!function || function->name() != "pick") continue;
    for (const tir::Op& op : function->operations()) {
      if (op.kind == tir::OpKind::VerifyObligation &&
          op.verification_state == "runtime_enforced")
        saw_marker = true;
      if (op.kind == tir::OpKind::Binary &&
          op.binary_op == tir::BinaryOp::GreaterEqual)
        saw_lower_bound = true;
      if (op.kind == tir::OpKind::Binary && op.binary_op == tir::BinaryOp::Less)
        saw_upper_bound = true;
      if (op.kind == tir::OpKind::Binary &&
          op.binary_op == tir::BinaryOp::BitwiseAnd)
        saw_conjunction = true;
      if (op.kind == tir::OpKind::Call && op.callee == "nve.runtime_guard")
        ASSERT_EQ(op.arguments.size(), 4u);
    }
  }
  ASSERT_TRUE(saw_marker);
  ASSERT_TRUE(saw_lower_bound);
  ASSERT_TRUE(saw_upper_bound);
  ASSERT_TRUE(saw_conjunction);
}

TEST(NveMemoryAnalyzer, StaticModeRejectsUnprovenNullabilityAtDeref) {
  Checked result;
  check_program(result,
                "int function nullable_conditional(bool flag) {\n"
                "  verify { assert 1 == 1; }\n"
                "  int x = 7;\n"
                "  @Nullable var ptr int p = nullptr;\n"
                "  if (flag) { p = &x; }\n"
                "  return *(flag ? p : p);\n"
                "}\n"
                "int function main() { return nullable_conditional(true); }\n");
  ASSERT_TRUE(find_diagnostic(result.diag, "NRQ3050") != nullptr);
  ASSERT_FALSE(result.checked);

  const nve::Obligation* nullability = find_obligation(
      *result.program, nve::ObligationKind::MemoryNullability,
      "nullability_unknown", true);
  ASSERT_TRUE(nullability != nullptr);
  ASSERT_TRUE(nullability->state == nve::ProofState::Unproven);
  ASSERT_EQ(nullability->failure_category, std::string("null_dereference"));
  ASSERT_EQ(nullability->source_text, std::string("*flag ? p : p"));
  ASSERT_TRUE(nve::obligation_failed(*nullability));

  // The same expression in a pointer whose storage is still known has a
  // proven lifetime: only the nullability obligation is the obstacle.
  const nve::Obligation* lifetime = find_obligation(
      *result.program, nve::ObligationKind::MemoryLifetime, "live_object", true);
  ASSERT_TRUE(lifetime != nullptr);
  ASSERT_TRUE(lifetime->state == nve::ProofState::Proven);
}

TEST(NveMemoryAnalyzer, RuntimeNullabilityGuardAndStaticProvenElimination) {
  {
    Checked result;
    check_program(result,
                  "int function nullable_conditional(bool flag) {\n"
                  "  verify runtime { assert 1 == 1; }\n"
                  "  int x = 7;\n"
                  "  @Nullable var ptr int p = nullptr;\n"
                  "  if (flag) { p = &x; }\n"
                  "  return *(flag ? p : p);\n"
                  "}\n"
                  "int function main() { return nullable_conditional(true); }\n");
    ASSERT_FALSE(result.diag.has_errors());
    ASSERT_TRUE(result.checked);
    const nve::Obligation* nullability = find_obligation(
        *result.program, nve::ObligationKind::MemoryNullability,
        "runtime_guard", true);
    ASSERT_TRUE(nullability != nullptr);
    ASSERT_TRUE(nullability->state == nve::ProofState::RuntimeEnforced);
    ASSERT_EQ(nullability->failure_category, std::string("null_dereference"));

    TirBuilder builder(result.diag);
    auto module = builder.lower(*result.program);
    ASSERT_TRUE(module != nullptr);
    ASSERT_FALSE(result.diag.has_errors());
    ASSERT_TRUE(verify_tir_module(*module, result.diag));
    ASSERT_FALSE(result.diag.has_errors());
    ASSERT_EQ(count_guard_calls(*module, "nullable_conditional"), 1u);
  }
  {
    Checked result;
    check_program(result,
                  "int function read_local() {\n"
                  "  verify runtime { assert 1 == 1; }\n"
                  "  int x = 7;\n"
                  "  var ptr int p = &x;\n"
                  "  return *p;\n"
                  "}\n"
                  "int function main() { return read_local() - 7; }\n");
    ASSERT_FALSE(result.diag.has_errors());
    ASSERT_TRUE(result.checked);
    const nve::Obligation* nullability = find_obligation(
        *result.program, nve::ObligationKind::MemoryNullability,
        "non_null_pointer", true);
    ASSERT_TRUE(nullability != nullptr);
    ASSERT_TRUE(nullability->state == nve::ProofState::Proven);
    ASSERT_EQ(count_kind(*result.program,
                         nve::ObligationKind::MemoryAliasing),
              std::size_t{1});

    TirBuilder builder(result.diag);
    auto module = builder.lower(*result.program);
    ASSERT_TRUE(module != nullptr);
    ASSERT_FALSE(result.diag.has_errors());
    ASSERT_EQ(count_guard_calls(*module, "read_local"), 0u);
  }
}

TEST(NveMemoryAnalyzer, AliasConflictContradictsExclusiveAddress) {
  Checked result;
  check_program(result,
                "int function aliases() {\n"
                "  verify { assert 1 == 1; }\n"
                "  int x = 5;\n"
                "  var ptr int a = &x;\n"
                "  var ptr int b = &x;\n"
                "  return *a + *b;\n"
                "}\n"
                "int function main() { return aliases(); }\n");
  ASSERT_TRUE(find_diagnostic(result.diag, "NRQ3051") != nullptr);
  ASSERT_FALSE(result.checked);

  const nve::Obligation* aliasing = find_obligation(
      *result.program, nve::ObligationKind::MemoryAliasing, "alias_conflict",
      true);
  ASSERT_TRUE(aliasing != nullptr);
  ASSERT_TRUE(aliasing->state == nve::ProofState::Contradicted);
  ASSERT_EQ(aliasing->failure_category, std::string("aliasing_violation"));
  ASSERT_EQ(aliasing->source_text, std::string("&x"));
  ASSERT_TRUE(aliasing->inferred.find("local:x") != std::string::npos);
}

TEST(NveMemoryAnalyzer, ExternalPointerArgumentIsUnsupportedOwnership) {
  Checked result;
  check_program(result,
                "extern \"C\" __cdecl int function ext_sum(ptr int data, int count);\n"
                "int function call_external() {\n"
                "  verify { assert 1 == 1; }\n"
                "  int x = 7;\n"
                "  var ptr int p = &x;\n"
                "  return ext_sum(p, 1);\n"
                "}\n"
                "int function main() { return call_external(); }\n");
  ASSERT_TRUE(find_diagnostic(result.diag, "NRQ3052") != nullptr);
  ASSERT_FALSE(result.checked);

  const nve::Obligation* ownership = find_obligation(
      *result.program, nve::ObligationKind::MemoryOwnership, "unverified_call",
      true);
  ASSERT_TRUE(ownership != nullptr);
  ASSERT_TRUE(ownership->state == nve::ProofState::Unsupported);
  ASSERT_EQ(ownership->failure_category, std::string("unverified_call"));
  ASSERT_TRUE(ownership->source_text.find("pointer argument 1") !=
              std::string::npos);
}

TEST(NveMemoryAnalyzer, ClosurePointerCaptureIsUnsupportedLifetime) {
  Checked result;
  check_program(result,
                "int function capture_ptr() {\n"
                "  verify { assert 1 == 1; }\n"
                "  int x = 7;\n"
                "  var ptr int p = &x;\n"
                "  let read = fn () -> int { return *p; };\n"
                "  return read();\n"
                "}\n"
                "int function main() { return capture_ptr(); }\n");
  ASSERT_TRUE(find_diagnostic(result.diag, "NRQ3052") != nullptr);
  ASSERT_FALSE(result.checked);

  const nve::Obligation* lifetime = find_obligation(
      *result.program, nve::ObligationKind::MemoryLifetime,
      "closure_pointer_capture", true);
  ASSERT_TRUE(lifetime != nullptr);
  ASSERT_TRUE(lifetime->state == nve::ProofState::Unsupported);
  ASSERT_EQ(lifetime->failure_category, std::string("unsupported_expression"));
  ASSERT_TRUE(lifetime->source_text.find("capture 'p'") != std::string::npos);
}
