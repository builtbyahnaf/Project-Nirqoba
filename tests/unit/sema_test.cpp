#include "test_harness.h"

#include "nirqoba/Frontend/Lexer.h"
#include "nirqoba/Frontend/Parser.h"
#include "nirqoba/Frontend/SourceFile.h"
#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Sema/TypeChecker.h"

using namespace nirq;
using namespace std;

static std::unique_ptr<Program> parse_string(const std::string& code, DiagnosticEngine& diag) {
  SourceFile src("test.nrqba", code);
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();
  Parser parser(std::move(tokens), diag);
  return parser.parse_program();
}

TEST(SemaTest, AcceptsIntAndVoidMain) {
  {
    DiagnosticEngine diag;
    auto prog = parse_string("int function main() { return 0; }", diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_TRUE(checker.check(*prog));
    ASSERT_FALSE(diag.has_errors());
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string("void function main() { print(\"Hi\"); return; }", diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_TRUE(checker.check(*prog));
    ASSERT_FALSE(diag.has_errors());
  }
}

TEST(SemaTest, RejectsMissingMain) {
  DiagnosticEngine diag;
  auto prog = parse_string("int function foo() { return 1; }", diag);
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_FALSE(checker.check(*prog));
  ASSERT_TRUE(diag.has_errors());
  ASSERT_EQ(diag.diagnostics()[0].code, diag::kMissingMain);
}

TEST(SemaTest, RejectsDuplicateMain) {
  DiagnosticEngine diag;
  auto prog = parse_string("int function main() { return 1; }\nint function main() { return 2; }", diag);
  TypeChecker checker(diag);
  ASSERT_FALSE(checker.check(*prog));
  ASSERT_TRUE(diag.has_errors());
}

TEST(SemaTest, RejectsInvalidPrintType) {
  DiagnosticEngine diag;
  auto prog = parse_string("void function foo() {}\nint function main() { print(foo()); return 0; }", diag);
  TypeChecker checker(diag);
  ASSERT_FALSE(checker.check(*prog));
  ASSERT_TRUE(diag.has_errors());
  ASSERT_EQ(diag.diagnostics()[0].code, diag::kTypeMismatch);
}

TEST(SemaTest, RejectsUndefinedVariable) {
  DiagnosticEngine diag;
  auto prog = parse_string("int function main() { return x; }", diag);
  TypeChecker checker(diag);
  ASSERT_FALSE(checker.check(*prog));
  ASSERT_TRUE(diag.has_errors());
  ASSERT_EQ(diag.diagnostics()[0].code, diag::kUndefinedName);
}

TEST(SemaTest, RejectsDuplicateDeclarationInSameScope) {
  DiagnosticEngine diag;
  auto prog = parse_string("int function main() { let x = 1; let x = 2; return 0; }", diag);
  TypeChecker checker(diag);
  ASSERT_FALSE(checker.check(*prog));
  ASSERT_TRUE(diag.has_errors());
  ASSERT_EQ(diag.diagnostics()[0].code, diag::kDuplicateName);
}

TEST(SemaTest, RejectsMainParameters) {
  DiagnosticEngine diag;
  auto prog = parse_string("int function main(int argc) { return 0; }", diag);
  TypeChecker checker(diag);
  ASSERT_FALSE(checker.check(*prog));
  ASSERT_TRUE(diag.has_errors());
  ASSERT_EQ(diag.diagnostics()[0].code, diag::kMainParameters);
}

TEST(SemaTest, AcceptsNamespacedGcControl) {
  {
    DiagnosticEngine diag;
    auto prog = parse_string("int function main() { gc.enable(); gc.disable(); gc.collect(); return 0; }", diag);
    TypeChecker checker(diag);
    ASSERT_TRUE(checker.check(*prog));
    ASSERT_FALSE(diag.has_errors());
  }
}

TEST(SemaTest, AcceptsTypedMemoryAllocateDeallocate) {
  {
    DiagnosticEngine diag;
    auto prog = parse_string("int function main() { let p = memory.allocate<byte>(16); memory.deallocate(p); return 0; }", diag);
    TypeChecker checker(diag);
    ASSERT_TRUE(checker.check(*prog));
    ASSERT_FALSE(diag.has_errors());
  }
}

TEST(SemaTest, ClosureCaptureSynthesizesEnvAndFunction) {
  DiagnosticEngine diag;
  auto prog = parse_string(
      "int function main() {\n"
      "  let offset = 10;\n"
      "  var f = fn (x: int) -> int { return x + offset; };\n"
      "  return f(5);\n"
      "}",
      diag);
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  ASSERT_FALSE(diag.has_errors());
  // Closure body was synthesized into an implicit function with leading __env.
  ASSERT_EQ(prog->functions().size(), 2u);
  ASSERT_EQ(prog->functions()[1]->parameters().size(), 2u);
  ASSERT_EQ(prog->functions()[1]->parameters()[0].name, "__env");
  ASSERT_TRUE(checker.struct_field_table().count("ClosureEnv_0") == 1);
}

TEST(SemaTest, ClosureRejectsMutatingImmutableCapture) {
  DiagnosticEngine diag;
  auto prog = parse_string(
      "int function main() {\n"
      "  let k = 7;\n"
      "  let f = fn () -> int { k = 8; return k; };\n"
      "  return f();\n"
      "}",
      diag);
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_FALSE(checker.check(*prog));
  ASSERT_TRUE(diag.has_errors());
  ASSERT_EQ(diag.diagnostics()[0].code, diag::kImmutableAssignment);
}

TEST(SemaTest, ClosureRejectsCapturingCallbackToFFI) {
  DiagnosticEngine diag;
  auto prog = parse_string(
      "extern void function qsort(ptr int base, u64 n, u64 sz, ptr function cmp);\n"
      "int function main() {\n"
      "  let dir = 1;\n"
      "  var arr = [2, 1];\n"
      "  qsort(&arr[0], 2u64, 8u64, fn (a: ptr int, b: ptr int) -> i32 { return dir as i32; });\n"
      "  return 0;\n"
      "}",
      diag);
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_FALSE(checker.check(*prog));
  ASSERT_TRUE(diag.has_errors());
  ASSERT_EQ(diag.diagnostics()[0].code, diag::kTypeMismatch);
}

TEST(SemaTest, GenericStructAndAdtMonomorphizeLazily) {
  DiagnosticEngine diag;
  auto prog = parse_string(
      "struct Box<T> { T value; }\n"
      "enum Option<T> { Some(T), None }\n"
      "int function main() {\n"
      "  let Box<int> b = Box<int> { value: 12 };\n"
      "  let Option<Box<int>> opt = Option.Some(b);\n"
      "  switch (opt) {\n"
      "    case Option.Some(inner): { return inner.value; }\n"
      "    case Option.None: { return 0; }\n"
      "  }\n"
      "}",
      diag);
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  ASSERT_TRUE(checker.find_adt("Option<Box<int>>") != nullptr);
}

TEST(SemaTest, AdtSwitchRejectsMissingVariant) {
  DiagnosticEngine diag;
  auto prog = parse_string(
      "enum Option<T> { Some(T), None }\n"
      "int function main() {\n"
      "  let Option<int> o = Option.None;\n"
      "  switch (o) {\n"
      "    case Option.Some(v): { return v; }\n"
      "  }\n"
      "}",
      diag);
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_FALSE(checker.check(*prog));
  ASSERT_TRUE(diag.has_errors());
  ASSERT_EQ(diag.diagnostics()[0].code, diag::kNonExhaustiveSwitch);
}

TEST(SemaTest, GenericStructRejectsWrongTypeArity) {
  DiagnosticEngine diag;
  auto prog = parse_string(
      "struct Box<T> { T value; }\n"
      "int function main() {\n"
      "  let Box<int, int> b = Box<int, int> { value: 1 };\n"
      "  return b.value;\n"
      "}",
      diag);
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_FALSE(checker.check(*prog));
  ASSERT_TRUE(diag.has_errors());
  ASSERT_EQ(diag.diagnostics()[0].code, diag::kTypeMismatch);
}
