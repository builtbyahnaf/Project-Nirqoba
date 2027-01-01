// NVE 1.287-beta Phase S11 per-function MLIR obligation metadata tests:
// collection, cross-stage comparison and malformed/duplicate attribute handling.

#include "test_harness.h"

#include <memory>
#include <string>
#include <vector>

#include "mlir/Dialect/Func/IR/FuncOps.h"
#include "mlir/IR/BuiltinOps.h"
#include "mlir/IR/Diagnostics.h"
#include "mlir/IR/MLIRContext.h"
#include "mlir/Parser/Parser.h"

#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Frontend/Lexer.h"
#include "nirqoba/Frontend/Parser.h"
#include "nirqoba/Frontend/SourceFile.h"
#include "nirqoba/Driver/RuntimeConfiguration.h"
#include "nirqoba/Lowering/RegisterDialects.h"
#include "nirqoba/Lowering/TirToMlir.h"
#include "nirqoba/NVE/VerificationIR.h"
#include "nirqoba/Sema/TypeChecker.h"
#include "nirqoba/TIR/Builder.h"
#include "nirqoba/TIR/Verifier.h"

using namespace nirq;
using namespace nirq::nve;

namespace {

constexpr const char* kTwoFunctions = R"nrqba(
int function helper(int x) {
    verify { assert 1 == 1; }
    return x;
}
int function main() {
    int y = 7;
    verify { assert y == 7; }
    return helper(y) - y;
}
)nrqba";

constexpr const char* kOneFunction = R"nrqba(
int function unused(int x) { return x; }
int function main() {
    int y = 5;
    verify { assert y == 5; }
    return 0;
}
)nrqba";

std::vector<FunctionVerification> collect_expected(const tir::Module& module) {
  std::vector<FunctionVerification> records;
  for (const auto& function : module.functions()) {
    if (!function || function->verification() == nullptr) continue;
    if (function->verification()->obligations.empty()) continue;
    records.push_back(*function->verification());
  }
  return records;
}

mlir::OwningOpRef<mlir::ModuleOp> lower_to_mlir(
    const std::string& source, mlir::MLIRContext& context,
    DiagnosticEngine& diagnostics,
    std::vector<FunctionVerification>& expected) {
  SourceFile file("metadata_probe.nrqba", source);
  Lexer lexer(file, diagnostics);
  Parser parser(lexer.tokenize(), diagnostics);
  auto program = parser.parse_program();
  if (!program || diagnostics.has_errors()) return nullptr;
  TypeChecker checker(diagnostics);
  if (!checker.check(*program)) return nullptr;
  TirBuilder builder(diagnostics);
  auto tir_module = builder.lower(*program);
  if (!tir_module) return nullptr;
  if (!verify_tir_module(*tir_module, diagnostics)) return nullptr;
  expected = collect_expected(*tir_module);
  return translate_tir_to_mlir(*tir_module, context, diagnostics,
                               /*fast_math=*/false,
                               RuntimeConfiguration::Production);
}

mlir::Operation* find_function_op(mlir::ModuleOp module,
                                  const std::string& name) {
  mlir::Operation* found = nullptr;
  module.walk([&](mlir::Operation* op) {
    if (!op->hasAttr("sym_name")) return;
    auto symbol = op->getAttrOfType<mlir::StringAttr>("sym_name");
    if (symbol && symbol.getValue() == name) found = op;
  });
  return found;
}

void set_obligation_attribute(mlir::Operation* op, const std::string& value) {
  op->setAttr("nirqoba.nve_obligations",
              mlir::StringAttr::get(op->getContext(), value));
}

}  // namespace

TEST(NveMlirObligations, CollectsAndMatchesPerFunctionAttributes) {
  mlir::DialectRegistry registry;
  register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  DiagnosticEngine diagnostics;
  std::vector<FunctionVerification> expected;
  auto module = lower_to_mlir(kTwoFunctions, context, diagnostics, expected);
  ASSERT_TRUE(static_cast<bool>(module));
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_EQ(expected.size(), 2u);

  const std::vector<FunctionVerification> collected =
      collect_mlir_nve_obligations(*module);
  ASSERT_EQ(collected.size(), 2u);
  ASSERT_EQ(collected[0].function_symbol, expected[0].function_symbol);
  ASSERT_EQ(collected[1].function_symbol, expected[1].function_symbol);
  for (const FunctionVerification& record : collected) {
    ASSERT_FALSE(record.obligations.empty());
    ASSERT_EQ(record.obligations.front().function_symbol,
              record.function_symbol);
    ASSERT_FALSE(record.obligations.front().contract_id.empty());
  }

  std::string difference = "stale";
  ASSERT_TRUE(compare_mlir_nve_obligations(*module, expected, difference));
  ASSERT_TRUE(difference.empty());
}

TEST(NveMlirObligations, RejectsMissingExtraAndChangedFunctions) {
  mlir::DialectRegistry registry;
  register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  DiagnosticEngine diagnostics;
  std::vector<FunctionVerification> expected;
  auto module = lower_to_mlir(kOneFunction, context, diagnostics, expected);
  ASSERT_TRUE(static_cast<bool>(module));
  ASSERT_EQ(expected.size(), 1u);
  ASSERT_EQ(expected[0].function_symbol, "main");

  // Missing: the pipeline expects a function the module does not carry.
  std::vector<FunctionVerification> missing = expected;
  FunctionVerification ghost;
  ghost.function_symbol = "ghost";
  ghost.function_name = "ghost";
  Obligation obligation;
  obligation.id = 1;
  obligation.function_symbol = "ghost";
  obligation.function_name = "ghost";
  obligation.source_text = "1 == 1";
  obligation.contract_id = "contract-ghost";
  obligation.contract_scope = "function";
  obligation.state = ProofState::Proven;
  ghost.obligations.push_back(obligation);
  missing.push_back(ghost);
  std::string difference;
  ASSERT_FALSE(
      compare_mlir_nve_obligations(*module, missing, difference));
  ASSERT_TRUE(difference.find("missing from MLIR") != std::string::npos);

  // Extra: the module carries an attribute the pipeline did not expect.
  ASSERT_FALSE(compare_mlir_nve_obligations(*module, {}, difference));
  ASSERT_TRUE(difference.find("unexpected per-function NVE obligations") !=
              std::string::npos);

  // Changed: the function record differs from the engine result.
  std::vector<FunctionVerification> changed = expected;
  changed[0].obligations[0].source_text = "y == 6";
  ASSERT_FALSE(
      compare_mlir_nve_obligations(*module, changed, difference));
  ASSERT_TRUE(difference.find("changed during MLIR lowering") !=
              std::string::npos);
}

TEST(NveMlirObligations, S13RepeatedLoweringIsDeterministicAndValidated) {
  std::vector<FunctionVerification> first;
  {
    mlir::DialectRegistry registry;
    register_all_dialects(registry);
    mlir::MLIRContext context(registry);
    context.loadAllAvailableDialects();
    DiagnosticEngine diagnostics;
    auto module = lower_to_mlir(kTwoFunctions, context, diagnostics, first);
    ASSERT_TRUE(static_cast<bool>(module));
    ASSERT_FALSE(diagnostics.has_errors());
    ASSERT_EQ(first.size(), 2u);
  }
  mlir::DialectRegistry registry;
  register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  DiagnosticEngine diagnostics;
  std::vector<FunctionVerification> second;
  auto module = lower_to_mlir(kTwoFunctions, context, diagnostics, second);
  ASSERT_TRUE(static_cast<bool>(module));
  ASSERT_FALSE(diagnostics.has_errors());
  ASSERT_EQ(second.size(), first.size());
  for (size_t i = 0; i < first.size(); ++i) {
    ASSERT_EQ(first[i].function_symbol, second[i].function_symbol);
    ASSERT_EQ(first[i].function_name, second[i].function_name);
    ASSERT_EQ(first[i].obligations.size(), second[i].obligations.size());
    for (size_t j = 0; j < first[i].obligations.size(); ++j) {
      const Obligation& a = first[i].obligations[j];
      const Obligation& b = second[i].obligations[j];
      ASSERT_TRUE(a.id == b.id);
      ASSERT_EQ(a.function_symbol, b.function_symbol);
      ASSERT_EQ(a.source_text, b.source_text);
      ASSERT_EQ(a.contract_id, b.contract_id);
      ASSERT_EQ(a.contract_scope, b.contract_scope);
      ASSERT_TRUE(a.state == b.state);
      ASSERT_TRUE(a.trust == b.trust);
      ASSERT_TRUE(a.reachable == b.reachable);
    }
  }
  const std::vector<FunctionVerification> collected =
      collect_mlir_nve_obligations(*module);
  std::string difference = "stale";
  ASSERT_TRUE(compare_mlir_nve_obligations(*module, first, difference));
  ASSERT_TRUE(difference.empty());
  ASSERT_EQ(collected.size(), first.size());
}

TEST(NveMlirObligations, RejectsMalformedAndEmptyAttributes) {
  mlir::DialectRegistry registry;
  register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  DiagnosticEngine diagnostics;
  std::vector<FunctionVerification> expected;
  auto module = lower_to_mlir(kOneFunction, context, diagnostics, expected);
  ASSERT_TRUE(static_cast<bool>(module));
  mlir::Operation* main_op = find_function_op(*module, "main");
  ASSERT_TRUE(main_op != nullptr);
  std::string difference;

  set_obligation_attribute(main_op, "not-a-manifest");
  ASSERT_FALSE(compare_mlir_nve_obligations(*module, expected, difference));
  ASSERT_TRUE(difference.find("malformed") != std::string::npos);

  set_obligation_attribute(main_op, encode_manifest({}));
  ASSERT_FALSE(compare_mlir_nve_obligations(*module, expected, difference));
  ASSERT_TRUE(difference.find("is empty") != std::string::npos);
}

TEST(NveMlirObligations, RejectsMixedAndDuplicateAttributes) {
  mlir::DialectRegistry registry;
  register_all_dialects(registry);
  mlir::MLIRContext context(registry);
  context.loadAllAvailableDialects();
  DiagnosticEngine diagnostics;
  std::vector<FunctionVerification> expected;
  auto module = lower_to_mlir(kOneFunction, context, diagnostics, expected);
  ASSERT_TRUE(static_cast<bool>(module));
  ASSERT_EQ(expected.size(), 1u);
  mlir::Operation* main_op = find_function_op(*module, "main");
  mlir::Operation* unused_op = find_function_op(*module, "unused");
  ASSERT_TRUE(main_op != nullptr);
  ASSERT_TRUE(unused_op != nullptr);
  std::string difference;

  // Mixed: one attribute carries obligations from two functions.
  FunctionVerification other = expected[0];
  other.function_symbol = "different";
  other.function_name = "different";
  other.obligations[0].function_symbol = "different";
  other.obligations[0].function_name = "different";
  set_obligation_attribute(main_op,
                           encode_manifest({expected[0], other}));
  ASSERT_FALSE(compare_mlir_nve_obligations(*module, expected, difference));
  ASSERT_TRUE(difference.find("mixes obligations from different functions") !=
              std::string::npos);

  // Duplicate: two operations carry the same function's attribute.
  set_obligation_attribute(main_op, encode_manifest({expected[0]}));
  set_obligation_attribute(unused_op, encode_manifest({expected[0]}));
  ASSERT_FALSE(compare_mlir_nve_obligations(*module, expected, difference));
  ASSERT_TRUE(difference.find("duplicate per-function MLIR NVE obligation") !=
              std::string::npos);
}
