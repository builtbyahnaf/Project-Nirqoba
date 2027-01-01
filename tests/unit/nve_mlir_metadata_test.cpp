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
