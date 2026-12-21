// Phase 12 TIR tests: comptime functions never reach lowering, folded aggregate
// constants materialize at their use sites, static assertions disappear from
// runtime code, and introspection constants fold to literal operations.
#include "test_harness.h"

#include <memory>
#include <string>

#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Frontend/Lexer.h"
#include "nirqoba/Frontend/Parser.h"
#include "nirqoba/Frontend/SourceFile.h"
#include "nirqoba/Sema/TypeChecker.h"
#include "nirqoba/TIR/Builder.h"
#include "nirqoba/TIR/IR.h"
#include "nirqoba/TIR/Verifier.h"

using namespace nirq;
using namespace std;

namespace {

unique_ptr<tir::Module> lower_source(const string& name, const string& source,
                                     DiagnosticEngine& diag) {
  SourceFile file(name, source);
  Lexer lexer(file, diag);
  Parser parser(lexer.tokenize(), diag);
  auto program = parser.parse_program();
  if (program == nullptr || diag.has_errors()) return nullptr;
  TypeChecker checker(diag);
  if (!checker.check(*program) || diag.has_errors()) return nullptr;
  TirBuilder builder(diag);
  return builder.lower(*program);
}

const tir::Function* find_function(const tir::Module& module,
                                   const string& name) {
  for (const auto& function : module.functions()) {
    if (function->name() == name) return function.get();
  }
  return nullptr;
}

int count_kind(const tir::Function& function, tir::OpKind kind) {
  int count = 0;
  for (const tir::Op& op : function.operations()) {
    if (op.kind == kind) ++count;
  }
  return count;
}

int count_integer_constant(const tir::Function& function, long long value) {
  int count = 0;
  for (const tir::Op& op : function.operations()) {
    if (op.kind == tir::OpKind::ConstantInt && op.integer_value == value) ++count;
  }
  return count;
}

bool has_string_constant(const tir::Function& function, const string& value) {
  for (const tir::Op& op : function.operations()) {
    if (op.kind == tir::OpKind::ConstantString && op.string_value == value)
      return true;
  }
  return false;
}

int count_calls(const tir::Function& function, const string& callee) {
  int count = 0;
  for (const tir::Op& op : function.operations()) {
    if (op.kind == tir::OpKind::Call && op.callee == callee) ++count;
  }
  return count;
}

}  // namespace

TEST(ComptimeTirTest, ComptimeFunctionsAreNotLowered) {
  DiagnosticEngine diag;
  auto module = lower_source(
      "comptime_tir_comptime_fn.nrqba",
      "comptime int function twice(int n) { return n * 2; }\n"
      "comptime int function unused(int n) { return n + 7; }\n"
      "const int DOUBLE = twice(21);\n"
      "int function main() {\n"
      "  print(DOUBLE);\n"
      "  return 0;\n"
      "}\n",
      diag);
  ASSERT_TRUE(module != nullptr);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_TRUE(verify_tir_module(*module, diag));

  ASSERT_TRUE(find_function(*module, "twice") == nullptr);
  ASSERT_TRUE(find_function(*module, "unused") == nullptr);
  const tir::Function* main_fn = find_function(*module, "main");
  ASSERT_TRUE(main_fn != nullptr);
  // The call was folded into a literal before lowering.
  ASSERT_EQ(count_integer_constant(*main_fn, 42), 1);
  ASSERT_EQ(count_calls(*main_fn, "twice"), 0);
  ASSERT_TRUE(count_kind(*main_fn, tir::OpKind::Print) >= 1);
}

TEST(ComptimeTirTest, FoldedAggregateConstantsLowerAtUseSites) {
  DiagnosticEngine diag;
  auto module = lower_source(
      "comptime_tir_aggregates.nrqba",
      "struct Point { int x; int y; }\n"
      "enum Shape { Dot, Circle(int) }\n"
      "const Point P = Point { x: 3, y: 4 };\n"
      "const int[3] ROW = [1, 2, 3];\n"
      "const (int, char) PAIR = (7, 'q');\n"
      "const Shape DISC = Shape.Circle(5);\n"
      "int function main() {\n"
      "  print(P.x);\n"
      "  print(ROW[1]);\n"
      "  let (int number, char letter) = PAIR;\n"
      "  print(number);\n"
      "  print(match DISC {\n"
      "    Shape.Dot => 0,\n"
      "    Shape.Circle(int r) => r * 2\n"
      "  });\n"
      "  return 0;\n"
      "}\n",
      diag);
  ASSERT_TRUE(module != nullptr);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_TRUE(verify_tir_module(*module, diag));

  const tir::Function* main_fn = find_function(*module, "main");
  ASSERT_TRUE(main_fn != nullptr);
  // Struct and tuple packs, array storage plus element stores, and an ADT
  // constructor for the folded variant.
  ASSERT_TRUE(count_kind(*main_fn, tir::OpKind::AggregatePack) >= 2);
  ASSERT_EQ(count_kind(*main_fn, tir::OpKind::ArrayAlloca), 1);
  ASSERT_TRUE(count_kind(*main_fn, tir::OpKind::Store) >= 3);
  ASSERT_EQ(count_kind(*main_fn, tir::OpKind::AdtConstruct), 1);
  // Folded literals from the struct, array and variant payload survive.
  ASSERT_TRUE(count_integer_constant(*main_fn, 3) >= 1);
  ASSERT_TRUE(count_integer_constant(*main_fn, 4) >= 1);
  ASSERT_TRUE(count_integer_constant(*main_fn, 5) >= 1);
  ASSERT_TRUE(count_integer_constant(*main_fn, 7) >= 1);
}

TEST(ComptimeTirTest, StaticAssertionsDisappearAndIntrospectionBecomesLiterals) {
  DiagnosticEngine diag;
  auto module = lower_source(
      "comptime_tir_static_assert_valid.nrqba",
      "struct Header { int value; }\n"
      "static_assert(sizeof(Header) == 8, \"module layout\");\n"
      "static_assert(!is_float_type(Header), \"predicate\");\n"
      "const int SIZE = sizeof(int);\n"
      "const string NAME = type_name(int);\n"
      "int function main() {\n"
      "  static_assert(sizeof(double) == 8);\n"
      "  print(NAME);\n"
      "  return SIZE;\n"
      "}\n",
      diag);
  ASSERT_TRUE(module != nullptr);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_TRUE(verify_tir_module(*module, diag));

  const tir::Function* main_fn = find_function(*module, "main");
  ASSERT_TRUE(main_fn != nullptr);
  ASSERT_EQ(count_calls(*main_fn, "static_assert"), 0);
  ASSERT_EQ(count_integer_constant(*main_fn, 8), 1);
  ASSERT_TRUE(has_string_constant(*main_fn, "int"));
  ASSERT_TRUE(count_kind(*main_fn, tir::OpKind::Return) >= 1);
}

TEST(ComptimeTirTest, FoldedStringConstantLowersToConstantString) {
  DiagnosticEngine diag;
  auto module = lower_source(
      "comptime_tir_string.nrqba",
      "const string GREETING = \"hello\" + \" \" + \"world\";\n"
      "const int LENGTH = GREETING.length;\n"
      "int function main() {\n"
      "  print(GREETING);\n"
      "  return LENGTH;\n"
      "}\n",
      diag);
  ASSERT_TRUE(module != nullptr);
  ASSERT_FALSE(diag.has_errors());
  ASSERT_TRUE(verify_tir_module(*module, diag));

  const tir::Function* main_fn = find_function(*module, "main");
  ASSERT_TRUE(main_fn != nullptr);
  ASSERT_TRUE(has_string_constant(*main_fn, "hello world"));
  ASSERT_TRUE(count_integer_constant(*main_fn, 11) >= 1);
}
