// Phase 12 compile-time programming tests: parsing of comptime declarations,
// lazy constant folding through the evaluator, folded aggregate payloads,
// introspection builtins, static assertions, diagnostics, determinism and the
// compile-time/runtime boundary.
#include "test_harness.h"

#include <memory>
#include <string>

#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Frontend/Ast.h"
#include "nirqoba/Frontend/Lexer.h"
#include "nirqoba/Frontend/Parser.h"
#include "nirqoba/Frontend/SourceFile.h"
#include "nirqoba/Sema/TypeChecker.h"

using namespace nirq;
using namespace std;

namespace {

struct Analysis {
  DiagnosticEngine diag;
  unique_ptr<Program> program;
  unique_ptr<TypeChecker> checker;
};

unique_ptr<Analysis> analyze(const string& source, bool* checked = nullptr) {
  auto result = make_unique<Analysis>();
  SourceFile file("comptime_test.nrqba", source);
  Lexer lexer(file, result->diag);
  Parser parser(lexer.tokenize(), result->diag);
  result->program = parser.parse_program();
  bool ok = false;
  if (result->program != nullptr && !result->diag.has_errors()) {
    result->checker = make_unique<TypeChecker>(result->diag);
    ok = result->checker->check(*result->program);
  }
  if (checked != nullptr) *checked = ok;
  return result;
}

bool message_seen(const DiagnosticEngine& diag, const string& needle) {
  for (const Diagnostic& diagnostic : diag.diagnostics()) {
    if (diagnostic.message.find(needle) != string::npos) return true;
  }
  return false;
}

bool same_folded(const FoldedConstant& a, const FoldedConstant& b) {
  if (a.kind != b.kind || a.int_value != b.int_value ||
      a.float_value != b.float_value || a.bool_value != b.bool_value ||
      a.char_value != b.char_value || a.string_value != b.string_value ||
      a.type_name != b.type_name || a.variant_name != b.variant_name ||
      a.variant_tag != b.variant_tag ||
      a.elements.size() != b.elements.size())
    return false;
  for (size_t i = 0; i < a.elements.size(); ++i) {
    if (!same_folded(a.elements[i], b.elements[i])) return false;
  }
  return true;
}

}  // namespace

TEST(ComptimeTest, ParserMarksComptimeFunctionsAndModuleAssertions) {
  auto analysis = analyze(
      "comptime int function twice(int n) { return n * 2; }\n"
      "static_assert(twice(2) == 4, \"twice\");\n"
      "int function main() {\n"
      "  static_assert(true);\n"
      "  return 0;\n"
      "}\n");
  ASSERT_FALSE(analysis->diag.has_errors());
  ASSERT_TRUE(analysis->program != nullptr);
  ASSERT_EQ(analysis->program->functions().size(), 2u);
  const FunctionDecl& twice = *analysis->program->functions()[0];
  ASSERT_EQ(twice.name(), string("twice"));
  ASSERT_TRUE(twice.is_comptime());
  const FunctionDecl& main_fn = *analysis->program->functions()[1];
  ASSERT_EQ(main_fn.name(), string("main"));
  ASSERT_FALSE(main_fn.is_comptime());

  // Only the module-scope assertion is collected; the one inside main is a
  // statement handled by Sema.
  ASSERT_EQ(analysis->program->static_asserts().size(), 1u);
  const StaticAssertDecl& assertion = analysis->program->static_asserts()[0];
  ASSERT_TRUE(assertion.has_message);
  ASSERT_EQ(assertion.message, string("twice"));
  ASSERT_TRUE(assertion.condition != nullptr);
}

TEST(ComptimeTest, SemaFoldsComptimeFunctionResults) {
  bool checked = false;
  auto analysis = analyze(
      "comptime int function fact(int n) {\n"
      "  if (n <= 1) { return 1; }\n"
      "  return n * fact(n - 1);\n"
      "}\n"
      "const int FIVE = fact(5);\n"
      "int function main() { return FIVE; }\n",
      &checked);
  ASSERT_TRUE(checked);
  ASSERT_FALSE(analysis->diag.has_errors());
  const ConstInfo* five = analysis->checker->find_const("FIVE");
  ASSERT_TRUE(five != nullptr);
  ASSERT_EQ(five->value.kind, FoldedConstant::Kind::Int);
  ASSERT_EQ(five->value.int_value, 120LL);
  ASSERT_TRUE(!analysis->program->functions().empty());
  ASSERT_TRUE(analysis->program->functions()[0]->is_comptime());
}

TEST(ComptimeTest, SemaFoldsAggregateConstants) {
  bool checked = false;
  auto analysis = analyze(
      "struct Point { int x; int y; }\n"
      "comptime Point function make(int x, int y) {\n"
      "  return Point { x: x, y: y };\n"
      "}\n"
      "const Point P = make(3, 4);\n"
      "const int[3] ROW = [1, 2, 3];\n"
      "const (int, char) PAIR = (7, 'q');\n"
      "int function main() { return P.x + ROW[0]; }\n",
      &checked);
  ASSERT_TRUE(checked);
  ASSERT_FALSE(analysis->diag.has_errors());

  const ConstInfo* point = analysis->checker->find_const("P");
  ASSERT_TRUE(point != nullptr);
  ASSERT_EQ(point->value.kind, FoldedConstant::Kind::Struct);
  ASSERT_TRUE(point->value.is_aggregate());
  ASSERT_TRUE(point->value.type_name.find("Point") != string::npos);
  ASSERT_EQ(point->value.elements.size(), 2u);
  ASSERT_EQ(point->value.elements[0].int_value, 3LL);
  ASSERT_EQ(point->value.elements[1].int_value, 4LL);

  const ConstInfo* row = analysis->checker->find_const("ROW");
  ASSERT_TRUE(row != nullptr);
  ASSERT_EQ(row->value.kind, FoldedConstant::Kind::Array);
  ASSERT_EQ(row->value.elements.size(), 3u);
  ASSERT_EQ(row->value.elements[0].int_value, 1LL);
  ASSERT_EQ(row->value.elements[2].int_value, 3LL);

  const ConstInfo* pair = analysis->checker->find_const("PAIR");
  ASSERT_TRUE(pair != nullptr);
  ASSERT_EQ(pair->value.kind, FoldedConstant::Kind::Tuple);
  ASSERT_EQ(pair->value.elements.size(), 2u);
  ASSERT_EQ(pair->value.elements[0].int_value, 7LL);
  ASSERT_EQ(pair->value.elements[1].kind, FoldedConstant::Kind::Char);
  ASSERT_EQ(pair->value.elements[1].char_value, static_cast<uint32_t>('q'));
}

TEST(ComptimeTest, SemaFoldsEnumVariantsAndPayloads) {
  bool checked = false;
  auto analysis = analyze(
      "enum Color { Red, Green, Blue }\n"
      "enum Shape { Dot, Circle(int), Rect(int, int) }\n"
      "const Color PICK = Color.Blue;\n"
      "const Shape DOT = Shape.Dot;\n"
      "const Shape DISC = Shape.Circle(5);\n"
      "const Shape BOX = Shape.Rect(2, 9);\n"
      "int function main() {\n"
      "  if (PICK == Color.Blue) { return 1; }\n"
      "  return 0;\n"
      "}\n",
      &checked);
  ASSERT_TRUE(checked);
  ASSERT_FALSE(analysis->diag.has_errors());

  // A C-style enum variant is an integer constant numbered from zero, not an
  // ADT variant.
  const ConstInfo* pick = analysis->checker->find_const("PICK");
  ASSERT_TRUE(pick != nullptr);
  ASSERT_EQ(pick->value.kind, FoldedConstant::Kind::Int);
  ASSERT_EQ(pick->value.int_value, 2LL);

  const ConstInfo* dot = analysis->checker->find_const("DOT");
  ASSERT_TRUE(dot != nullptr);
  ASSERT_EQ(dot->value.variant_name, string("Dot"));
  ASSERT_EQ(dot->value.variant_tag, 0);
  ASSERT_TRUE(dot->value.elements.empty());

  const ConstInfo* disc = analysis->checker->find_const("DISC");
  ASSERT_TRUE(disc != nullptr);
  ASSERT_EQ(disc->value.variant_name, string("Circle"));
  ASSERT_EQ(disc->value.variant_tag, 1);
  ASSERT_EQ(disc->value.elements.size(), 1u);
  ASSERT_EQ(disc->value.elements[0].int_value, 5LL);

  const ConstInfo* box = analysis->checker->find_const("BOX");
  ASSERT_TRUE(box != nullptr);
  ASSERT_EQ(box->value.variant_name, string("Rect"));
  ASSERT_EQ(box->value.variant_tag, 2);
  ASSERT_EQ(box->value.elements.size(), 2u);
  ASSERT_EQ(box->value.elements[0].int_value, 2LL);
  ASSERT_EQ(box->value.elements[1].int_value, 9LL);
}

TEST(ComptimeTest, SemaFoldsIntrospectionConstants) {
  bool checked = false;
  auto analysis = analyze(
      "struct Header { int value; }\n"
      "enum Mode { Idle, Busy }\n"
      "const int SIZE_INT = sizeof(int);\n"
      "const int SIZE_HEADER = sizeof(Header);\n"
      "const int ALIGN_DOUBLE = alignof(double);\n"
      "const string NAME_INT = type_name(int);\n"
      "const bool PRED_STRUCT = is_struct_type(Header);\n"
      "const bool PRED_ENUM = is_enum_type(Mode);\n"
      "const bool PRED_MIX = is_integer_type(int) && !is_float_type(int);\n"
      "const bool PRED_PTR = is_pointer_type(ptr int);\n"
      "const bool PRED_ARRAY = is_array_type(int[4]);\n"
      "const bool PRED_BOOL = is_bool_type(bool);\n"
      "const bool PRED_UNSIGNED = is_unsigned_type(uint8);\n"
      "const bool PRED_SIGNED = is_unsigned_type(int);\n"
      "int function main() { return SIZE_INT; }\n",
      &checked);
  ASSERT_TRUE(checked);
  ASSERT_FALSE(analysis->diag.has_errors());

  auto int_value = [&](const char* name, long long expected) {
    const ConstInfo* info = analysis->checker->find_const(name);
    ASSERT_TRUE(info != nullptr);
    ASSERT_EQ(info->value.kind, FoldedConstant::Kind::Int);
    ASSERT_EQ(info->value.int_value, expected);
  };
  auto bool_value = [&](const char* name, bool expected) {
    const ConstInfo* info = analysis->checker->find_const(name);
    ASSERT_TRUE(info != nullptr);
    ASSERT_EQ(info->value.kind, FoldedConstant::Kind::Bool);
    ASSERT_EQ(info->value.bool_value, expected);
  };
  int_value("SIZE_INT", 8);
  int_value("SIZE_HEADER", 8);
  int_value("ALIGN_DOUBLE", 8);
  bool_value("PRED_STRUCT", true);
  bool_value("PRED_ENUM", true);
  bool_value("PRED_MIX", true);
  bool_value("PRED_PTR", true);
  bool_value("PRED_ARRAY", true);
  bool_value("PRED_BOOL", true);
  bool_value("PRED_UNSIGNED", true);
  bool_value("PRED_SIGNED", false);

  const ConstInfo* name = analysis->checker->find_const("NAME_INT");
  ASSERT_TRUE(name != nullptr);
  ASSERT_EQ(name->value.kind, FoldedConstant::Kind::String);
  ASSERT_EQ(name->value.string_value, string("int"));
}

TEST(ComptimeTest, SemaFoldsStringsCharsAndCasts) {
  bool checked = false;
  auto analysis = analyze(
      "const string JOINED = \"ab\" + \"cd\";\n"
      "const int LEN = JOINED.length;\n"
      "const char SECOND = JOINED[1];\n"
      "const bool ORDER = \"abc\" < \"abd\";\n"
      "const int CASTED = (3.9 as int);\n"
      "const double WIDENED = (7 as double) * 1.5;\n"
      "const double NEGATED = -(-12.5);\n"
      "int function main() { return LEN; }\n",
      &checked);
  ASSERT_TRUE(checked);
  ASSERT_FALSE(analysis->diag.has_errors());

  const ConstInfo* joined = analysis->checker->find_const("JOINED");
  ASSERT_TRUE(joined != nullptr);
  ASSERT_EQ(joined->value.kind, FoldedConstant::Kind::String);
  ASSERT_EQ(joined->value.string_value, string("abcd"));

  const ConstInfo* len = analysis->checker->find_const("LEN");
  ASSERT_TRUE(len != nullptr);
  ASSERT_EQ(len->value.int_value, 4LL);

  const ConstInfo* second = analysis->checker->find_const("SECOND");
  ASSERT_TRUE(second != nullptr);
  ASSERT_EQ(second->value.kind, FoldedConstant::Kind::Char);
  ASSERT_EQ(second->value.char_value, static_cast<uint32_t>('b'));

  const ConstInfo* order = analysis->checker->find_const("ORDER");
  ASSERT_TRUE(order != nullptr);
  ASSERT_EQ(order->value.kind, FoldedConstant::Kind::Bool);
  ASSERT_TRUE(order->value.bool_value);

  const ConstInfo* casted = analysis->checker->find_const("CASTED");
  ASSERT_TRUE(casted != nullptr);
  ASSERT_EQ(casted->value.int_value, 3LL);

  const ConstInfo* widened = analysis->checker->find_const("WIDENED");
  ASSERT_TRUE(widened != nullptr);
  ASSERT_EQ(widened->value.kind, FoldedConstant::Kind::Float);
  ASSERT_TRUE(widened->value.float_value == 10.5);

  const ConstInfo* negated = analysis->checker->find_const("NEGATED");
  ASSERT_TRUE(negated != nullptr);
  ASSERT_TRUE(negated->value.float_value == 12.5);
}

TEST(ComptimeTest, SemaAcceptsPassingStaticAssertions) {
  bool checked = false;
  auto analysis = analyze(
      "comptime int function positive(int n) {\n"
      "  static_assert(n > 0, \"argument must be positive\");\n"
      "  return n;\n"
      "}\n"
      "const int X = positive(4);\n"
      "static_assert(X == 4, \"folded value\");\n"
      "static_assert(X == 4);\n"
      "int function main() {\n"
      "  static_assert(sizeof(int) == 8);\n"
      "  return X;\n"
      "}\n",
      &checked);
  ASSERT_TRUE(checked);
  ASSERT_FALSE(analysis->diag.has_errors());
  const ConstInfo* x = analysis->checker->find_const("X");
  ASSERT_TRUE(x != nullptr);
  ASSERT_EQ(x->value.int_value, 4LL);
}

TEST(ComptimeTest, SemaRejectsFailedStaticAssertions) {
  {
    auto analysis = analyze(
        "static_assert(1 == 2, \"one is not two\");\n"
        "int function main() { return 0; }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(analysis->diag, "static_assert failed: one is not two"));
  }
  {
    auto analysis = analyze(
        "int function main() {\n"
        "  static_assert(2 + 2 == 5, \"two plus two is not five\");\n"
        "  return 0;\n"
        "}\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(analysis->diag, "two plus two is not five"));
  }
  {
    auto analysis = analyze(
        "int function main() {\n"
        "  let int x = 3;\n"
        "  static_assert(x == 3, \"local values are not compile-time\");\n"
        "  return 0;\n"
        "}\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(analysis->diag, "unknown name 'x' in compile-time expression"));
  }
  {
    auto analysis = analyze(
        "int function runtime_value() { return 3; }\n"
        "static_assert(runtime_value() == 3, \"runtime operand\");\n"
        "int function main() { return 0; }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(
        analysis->diag,
        "runtime function 'runtime_value' cannot be called at compile time"));
  }
  {
    auto analysis = analyze(
        "static_assert(true, 42);\n"
        "int function main() { return 0; }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(
        analysis->diag, "expected a string literal message in 'static_assert'"));
  }
}

TEST(ComptimeTest, SemaRejectsCompileTimeRuntimeBoundaryViolations) {
  {
    auto analysis = analyze(
        "int function helper(int n) { return n + 1; }\n"
        "comptime int function bad(int n) { return helper(n); }\n"
        "const int X = bad(1);\n"
        "int function main() { return X; }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(
        analysis->diag,
        "comptime function may only call comptime functions and compile-time builtins"));
  }
  {
    auto analysis = analyze(
        "comptime int function twice(int n) { return n * 2; }\n"
        "int function main() { return twice(21); }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(analysis->diag, "comptime function 'twice' cannot be called at run time"));
  }
  {
    auto analysis = analyze(
        "int function runtime_value() { return 3; }\n"
        "const int X = runtime_value();\n"
        "int function main() { return X; }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(
        analysis->diag,
        "runtime function 'runtime_value' cannot be called at compile time"));
  }
  {
    // Match expressions and statements are evaluated at compile time, including
    // literal, range and wildcard patterns.
    auto analysis = analyze(
        "comptime int function pick(int n) {\n"
        "  return match n {\n"
        "    0 => 1,\n"
        "    1..=4 => 3,\n"
        "    _ => 2\n"
        "  };\n"
        "}\n"
        "comptime int function statement_pick(int n) {\n"
        "  var int result = 0;\n"
        "  match n {\n"
        "    0 => { result = 10; }\n"
        "    _ => { result = 20; }\n"
        "  }\n"
        "  return result;\n"
        "}\n"
        "const int X = pick(0);\n"
        "const int Y = pick(3);\n"
        "const int Z = statement_pick(1);\n"
        "int function main() { return X + Y + Z; }\n");
    ASSERT_FALSE(analysis->diag.has_errors());
    ASSERT_EQ(analysis->checker->find_const("X")->value.int_value, 1LL);
    ASSERT_EQ(analysis->checker->find_const("Y")->value.int_value, 3LL);
    ASSERT_EQ(analysis->checker->find_const("Z")->value.int_value, 20LL);
  }
  {
    // Generic comptime templates are interpreted directly during constant
    // evaluation instead of being rejected at the boundary.
    bool checked = false;
    auto analysis = analyze(
        "comptime T function identity<T>(T value) { return value; }\n"
        "const int X = identity<int>(5);\n"
        "int function main() { return X; }\n",
        &checked);
    ASSERT_TRUE(checked);
    ASSERT_FALSE(analysis->diag.has_errors());
    const ConstInfo* x = analysis->checker->find_const("X");
    ASSERT_TRUE(x != nullptr);
    ASSERT_EQ(x->value.kind, FoldedConstant::Kind::Int);
    ASSERT_EQ(x->value.int_value, 5LL);
  }
  {
    auto analysis = analyze(
        "comptime int function maybe(int n) {\n"
        "  if (n > 0) { return 1; }\n"
        "}\n"
        "const int X = maybe(0);\n"
        "int function main() { return X; }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(
        analysis->diag, "comptime function 'maybe' finished without returning a value"));
  }
}

TEST(ComptimeTest, SemaRejectsCompileTimeCyclesAndInvalidExpressions) {
  {
    auto analysis = analyze(
        "const int A = A + 1;\n"
        "int function main() { return A; }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(
        analysis->diag, "cyclic compile-time constant definition involving 'A'"));
  }
  {
    auto analysis = analyze(
        "const int A = B + 1;\n"
        "const int B = A + 1;\n"
        "int function main() { return A; }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(
        analysis->diag, "cyclic compile-time constant definition involving 'A'"));
  }
  {
    auto analysis = analyze(
        "const string BAD = (3 as string);\n"
        "int function main() { return 0; }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(
        analysis->diag, "cast from 'int' to 'string' is not supported at compile time"));
  }
  {
    auto analysis = analyze(
        "const int[3] SMALL = [1, 2, 3];\n"
        "const int PICKED = SMALL[5];\n"
        "int function main() { return PICKED; }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(analysis->diag, "compile-time index 5 is out of range"));
  }
  {
    auto analysis = analyze(
        "const int ZERO = 0;\n"
        "const int BAD = 10 / ZERO;\n"
        "int function main() { return BAD; }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(analysis->diag, "division by zero in compile-time expression"));
  }
  {
    auto analysis = analyze(
        "int function main() {\n"
        "  static_assert(2 + 2 == 5, \"never\");\n"
        "  return 0;\n"
        "}\n");
    // A known-false statement assertion is still an error, not silently kept.
    ASSERT_TRUE(analysis->diag.has_errors());
  }
}

TEST(ComptimeTest, SemaStopsRunawayCompileTimeEvaluation) {
  {
    auto analysis = analyze(
        "comptime int function spin(int n) { return spin(n + 1); }\n"
        "const int X = spin(0);\n"
        "int function main() { return X; }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(
        analysis->diag, "compile-time recursion depth limit (64) exceeded while calling 'spin'"));
  }
  {
    auto analysis = analyze(
        "comptime int function forever_loop() {\n"
        "  int i = 0;\n"
        "  while (true) { i += 1; }\n"
        "  return i;\n"
        "}\n"
        "const int X = forever_loop();\n"
        "int function main() { return X; }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(
        analysis->diag, "compile-time evaluation exceeded the expression limit (100000)"));
  }
}

TEST(ComptimeTest, SemaRejectsOversizedCompileTimeAggregates) {
  string literal = "[";
  for (int i = 0; i < 1025; ++i) {
    if (i != 0) literal += ", ";
    literal += "0";
  }
  literal += "]";
  auto analysis = analyze(
      "const int[1025] BIG = " + literal + ";\n"
      "int function main() { return BIG[0]; }\n");
  ASSERT_TRUE(analysis->diag.has_errors());
  ASSERT_TRUE(message_seen(
      analysis->diag,
      "module-level 'const' 'BIG' has a type that cannot be constructed at compile time: 'int[1025]'"));
}

TEST(ComptimeTest, SemaRejectsUnknownAndUnmeasurableIntrospectionTypes) {
  {
    auto analysis = analyze(
        "const int SIZE = sizeof(MissingType);\n"
        "int function main() { return SIZE; }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(
        analysis->diag, "'sizeof' was given a type it cannot resolve"));
  }
  {
    auto analysis = analyze(
        "const string NAME = type_name(MissingType);\n"
        "int function main() { return NAME.length; }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(
        analysis->diag, "'type_name' was given a type it cannot resolve"));
  }
  {
    auto analysis = analyze(
        "const int SIZE = sizeof(MissingType[3]);\n"
        "int function main() { return SIZE; }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(
        analysis->diag, "'sizeof' was given a type it cannot resolve"));
  }
  {
    auto analysis = analyze(
        "const int SIZE = sizeof(void);\n"
        "int function main() { return SIZE; }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(
        analysis->diag, "'sizeof' needs a type with a fixed layout, found void"));
  }
  {
    auto analysis = analyze(
        "const int SIZE = sizeof(array_view<int>);\n"
        "int function main() { return SIZE; }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(
        analysis->diag, "'sizeof' needs a type with a fixed layout, found array_view<int>"));
  }
}

TEST(ComptimeTest, SemaFoldsDeterministicallyAcrossRuns) {
  bool checked = false;
  const string source =
      "comptime int function fold(int start, int iterations) {\n"
      "  var int value = start;\n"
      "  for (var int i = 0; i < iterations; i += 1) {\n"
      "    value = (value * 33 + (i % 7) * 11 + 5) % 65521;\n"
      "  }\n"
      "  return value;\n"
      "}\n"
      "comptime int[8] function row(int seed) {\n"
      "  var int[8] values = [0, 0, 0, 0, 0, 0, 0, 0];\n"
      "  for (var int i = 0; i < 8; i += 1) {\n"
      "    values[i] = fold(seed + i, 12 + i);\n"
      "  }\n"
      "  return values;\n"
      "}\n"
      "const int FIRST = fold(7, 40);\n"
      "const int[8] ROW = row(1);\n"
      "static_assert(FIRST == fold(7, 40), \"repeated evaluation\");\n"
      "int function main() { return ROW[0]; }\n";
  auto first_run = analyze(source, &checked);
  ASSERT_TRUE(checked);
  ASSERT_FALSE(first_run->diag.has_errors());
  bool second_checked = false;
  auto second_run = analyze(source, &second_checked);
  ASSERT_TRUE(second_checked);
  ASSERT_FALSE(second_run->diag.has_errors());

  const ConstInfo* first_a = first_run->checker->find_const("FIRST");
  const ConstInfo* first_b = second_run->checker->find_const("FIRST");
  ASSERT_TRUE(first_a != nullptr && first_b != nullptr);
  ASSERT_EQ(first_a->value.int_value, 25396LL);
  ASSERT_TRUE(same_folded(first_a->value, first_b->value));

  const ConstInfo* row_a = first_run->checker->find_const("ROW");
  const ConstInfo* row_b = second_run->checker->find_const("ROW");
  ASSERT_TRUE(row_a != nullptr && row_b != nullptr);
  ASSERT_EQ(row_a->value.elements.size(), 8u);
  ASSERT_EQ(row_a->value.elements[0].int_value, 34697LL);
  ASSERT_EQ(row_a->value.elements[3].int_value, 4555LL);
  ASSERT_EQ(row_a->value.elements[7].int_value, 57678LL);
  ASSERT_TRUE(same_folded(row_a->value, row_b->value));
}

TEST(ComptimeTest, SemaKeepsCallerFrameStableAcrossNestedCallsInAssignment) {
  bool checked = false;
  auto analysis = analyze(
      "comptime int function inner(int x) { return x + 1; }\n"
      "comptime int[2] function outer(int seed) {\n"
      "  var int[2] v = [seed, seed];\n"
      "  v[0] = inner(seed);\n"
      "  return v;\n"
      "}\n"
      "const int[2] V = outer(1);\n"
      "int function main() { return V[0]; }\n",
      &checked);
  ASSERT_TRUE(checked);
  ASSERT_FALSE(analysis->diag.has_errors());
  const ConstInfo* v = analysis->checker->find_const("V");
  ASSERT_TRUE(v != nullptr);
  ASSERT_EQ(v->value.kind, FoldedConstant::Kind::Array);
  ASSERT_EQ(v->value.elements.size(), 2u);
  ASSERT_EQ(v->value.elements[0].int_value, 2LL);
  ASSERT_EQ(v->value.elements[1].int_value, 1LL);
}

TEST(ComptimeTest, SemaFindsForwardReferencesRegardlessOfDeclarationOrder) {
  bool checked = false;
  auto analysis = analyze(
      "const int TOTAL = A + B + double_value(3);\n"
      "const int A = 10;\n"
      "comptime int function double_value(int n) { return n * 2; }\n"
      "const int B = double_value(A);\n"
      "static_assert(TOTAL == 36, \"forward references resolve\");\n"
      "int function main() { return TOTAL; }\n",
      &checked);
  ASSERT_TRUE(checked);
  ASSERT_FALSE(analysis->diag.has_errors());
  const ConstInfo* total = analysis->checker->find_const("TOTAL");
  ASSERT_TRUE(total != nullptr);
  ASSERT_EQ(total->value.int_value, 36LL);
}

TEST(ComptimeTest, SemaFoldsGenericComptimeTemplates) {
  bool checked = false;
  auto analysis = analyze(
      "comptime T function identity<T>(T value) { return value; }\n"
      "comptime int function add_n<const N: int>(int x) { return x + N; }\n"
      "comptime int function countdown<const N: int>() {\n"
      "  if (N == 0) { return 0; }\n"
      "  return countdown<N - 1>() + 1;\n"
      "}\n"
      "comptime T function first<T, const N: int>(T[N] values) {\n"
      "  return values[0];\n"
      "}\n"
      "const int A = identity<int>(5);\n"
      "const int B = identity(7);\n"
      "const int C = add_n<4>(3);\n"
      "const int D = countdown<5>();\n"
      "const int E = first<int, 3>([4, 5, 6]);\n"
      "const int F = identity<int>(A);\n"
      "static_assert(F == 5, \"generic comptime constants fold\");\n"
      "int function main() { return 0; }\n",
      &checked);
  ASSERT_TRUE(checked);
  ASSERT_FALSE(analysis->diag.has_errors());
  const struct {
    const char* name;
    long long value;
  } expected[] = {{"A", 5}, {"B", 7}, {"C", 7}, {"D", 5}, {"E", 4}, {"F", 5}};
  for (const auto& entry : expected) {
    const ConstInfo* constant = analysis->checker->find_const(entry.name);
    ASSERT_TRUE(constant != nullptr);
    ASSERT_EQ(constant->value.kind, FoldedConstant::Kind::Int);
    ASSERT_EQ(constant->value.int_value, entry.value);
  }
}

TEST(ComptimeTest, SemaReportsGenericComptimeTemplateErrors) {
  {
    auto analysis = analyze(
        "comptime int function add_n<const N: int>(int x) { return x + N; }\n"
        "const int X = add_n<-1>(3);\n"
        "int function main() { return X; }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(
        analysis->diag,
        "compile-time value argument for 'N' of 'add_n' must be non-negative, found -1"));
  }
  {
    auto analysis = analyze(
        "comptime T function identity<T>(T value) { return value; }\n"
        "const int X = identity<3>(5);\n"
        "int function main() { return X; }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(
        analysis->diag,
        "generic argument 1 of 'identity' for parameter 'T' must be a type, but a "
        "compile-time value was given"));
  }
  {
    auto analysis = analyze(
        "comptime int function add_n<const N: int>(int x) { return x + N; }\n"
        "const int X = add_n<4, 5>(3);\n"
        "int function main() { return X; }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(
        analysis->diag,
        "generic comptime function 'add_n' expects 1 generic argument, found 2"));
  }
  {
    auto analysis = analyze(
        "comptime T function same<T>(T a, T b) { return a; }\n"
        "const int X = same(1, 2.5);\n"
        "int function main() { return X; }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(
        analysis->diag,
        "cannot infer type argument for 'T' in call to 'same': it would have to "
        "be both 'int' and 'double'"));
  }
  {
    auto analysis = analyze(
        "int function runtime_id<T>(T value) { return value; }\n"
        "const int X = runtime_id<int>(5);\n"
        "int function main() { return X; }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(
        analysis->diag,
        "runtime function 'runtime_id' cannot be called at compile time"));
  }
  {
    auto analysis = analyze(
        "interface Show { int function show(); }\n"
        "comptime int function reveal<T>(T value) where T: Show {\n"
        "  return value.show();\n"
        "}\n"
        "const int X = reveal<int>(5);\n"
        "int function main() { return X; }\n");
    ASSERT_TRUE(analysis->diag.has_errors());
    ASSERT_TRUE(message_seen(analysis->diag, "no 'impl Show for int' exists"));
  }
}