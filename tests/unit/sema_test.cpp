#include "test_harness.h"

#include "nirqoba/Frontend/Lexer.h"
#include "nirqoba/Frontend/Parser.h"
#include "nirqoba/Frontend/SourceFile.h"
#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Sema/TypeChecker.h"
#include "nirqoba/Sema/GenericInstantiation.h"

using namespace nirq;
using namespace std;

static std::unique_ptr<Program> parse_string(const std::string& code, DiagnosticEngine& diag) {
  SourceFile src("test.nrqba", code);
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();
  Parser parser(std::move(tokens), diag);
  return parser.parse_program();
}

static bool sema_diagnostic_contains(const DiagnosticEngine& diag,
                                     const std::string& needle) {
  for (const auto& d : diag.diagnostics())
    if (d.message.find(needle) != std::string::npos) return true;
  return false;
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

TEST(SemaTest, ClosureMatchEscapeLooksThroughWrapper) {
  DiagnosticEngine diag;
  auto prog = parse_string(
      "fn() -> int function make_reader() {\n"
      "  let arena = memory.arena(1024);\n"
      "  let buffer = memory.allocate<int>(4, arena);\n"
      "  return match 1 {\n"
      "    1 => fn () -> int { return *buffer; },\n"
      "    _ => fn () -> int { return 0; }\n"
      "  };\n"
      "}\n"
      "int function main() { let r = make_reader(); return r(); }",
      diag);
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_FALSE(checker.check(*prog));
  ASSERT_TRUE(diag.has_errors());
  ASSERT_EQ(diag.diagnostics()[0].code, diag::kClosureCaptureEscape);
  ASSERT_TRUE(sema_diagnostic_contains(diag, "arena-bound storage 'buffer'"));
}

TEST(SemaTest, ClosureCallArgumentEscapeLooksThroughNamedBinding) {
  DiagnosticEngine diag;
  auto prog = parse_string(
      "int function apply(fn() -> int f) { return f(); }\n"
      "int function main() {\n"
      "  let arena = memory.arena(1024);\n"
      "  let buffer = memory.allocate<int>(4, arena);\n"
      "  let f = fn () -> int { return *buffer; };\n"
      "  return apply(f);\n"
      "}",
      diag);
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_FALSE(checker.check(*prog));
  ASSERT_TRUE(diag.has_errors());
  ASSERT_EQ(diag.diagnostics()[0].code, diag::kClosureCaptureEscape);
  ASSERT_TRUE(sema_diagnostic_contains(diag, "arena-bound storage 'buffer'"));
}

TEST(SemaTest, ClosureStructFieldEscapeRejectsArenaCapture) {
  DiagnosticEngine diag;
  auto prog = parse_string(
      "struct Handler { fn() -> int cb; }\n"
      "int function main() {\n"
      "  let arena = memory.arena(1024);\n"
      "  let buffer = memory.allocate<int>(4, arena);\n"
      "  var h = Handler { cb: fn () -> int { return *buffer; } };\n"
      "  return h.cb();\n"
      "}",
      diag);
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_FALSE(checker.check(*prog));
  ASSERT_TRUE(diag.has_errors());
  ASSERT_EQ(diag.diagnostics()[0].code, diag::kClosureCaptureEscape);
  ASSERT_TRUE(sema_diagnostic_contains(diag, "field 'cb'"));
}

TEST(SemaTest, ClosureOwnedCaptureCanBeReturnedByValue) {
  DiagnosticEngine diag;
  auto prog = parse_string(
      "struct Guard { int id; }\n"
      "impl Drop for Guard { void function drop() { print(self.id); } }\n"
      "fn() -> Guard function make_returner() {\n"
      "  var Guard g = Guard { id: 8 };\n"
      "  return fn () -> Guard { return g; };\n"
      "}\n"
      "int function main() {\n"
      "  let r = make_returner();\n"
      "  let Guard got = r();\n"
      "  return got.id;\n"
      "}",
      diag);
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  ASSERT_FALSE(diag.has_errors());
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

TEST(SemaTest, PatternsResolveNestedTypesAndArrayRestIndices) {
  DiagnosticEngine diag;
  auto prog = parse_string(
      "enum Option<T> { Some(T), None }\n"
      "int function main() {\n"
      "  let Option<int> o = Option<int>.Some(4);\n"
      "  let int n = match o {\n"
      "    Option.Some(v) if v > 0 => v,\n"
      "    Option.Some(v) => 0,\n"
      "    Option.None => 0\n"
      "  };\n"
      "  let int[3] arr = [1, 2, 3];\n"
      "  let [head, .., tail] = arr;\n"
      "  return n + head + tail;\n"
      "}",
      diag);
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  ASSERT_FALSE(diag.has_errors());
  const BlockStmt& body = prog->functions()[0]->body();
  ASSERT_EQ(body.statements().size(), 5u);
  const auto& match_decl =
      static_cast<const VariableDeclarationStmt&>(*body.statements()[1]);
  ASSERT_EQ(match_decl.initializer().kind(), Expr::Kind::Match);
  const auto& match = static_cast<const MatchExpr&>(match_decl.initializer());
  ASSERT_EQ(match.arms().size(), 3u);
  ASSERT_TRUE(match.arms()[0].pattern != nullptr);
  const Pattern& variant = *match.arms()[0].pattern;
  ASSERT_EQ(variant.kind, PatternKind::Variant);
  ASSERT_TRUE(variant.resolved_type.is_valid());
  ASSERT_EQ(variant.resolved_adt_tag, 0);
  ASSERT_EQ(variant.elements.size(), 1u);
  ASSERT_EQ(variant.elements[0]->kind, PatternKind::Binding);
  ASSERT_TRUE(variant.elements[0]->resolved_type.is_int());
  ASSERT_EQ(variant.elements[0]->binding.name, "v");
  const auto& dest =
      static_cast<const DestructuringStmt&>(*body.statements()[3]);
  ASSERT_TRUE(dest.pattern_ptr() != nullptr);
  const Pattern& array = dest.pattern();
  ASSERT_EQ(array.kind, PatternKind::Array);
  ASSERT_TRUE(array.has_rest);
  ASSERT_EQ(array.elements.size(), 3u);
  ASSERT_EQ(array.elements[0]->resolved_field_index, 0);
  ASSERT_EQ(array.elements[1]->kind, PatternKind::Rest);
  ASSERT_EQ(array.elements[2]->resolved_field_index, 2);
  ASSERT_TRUE(array.elements[2]->resolved_type.is_int());
}

TEST(SemaTest, RejectsNonExhaustiveEnumAndGuardedBoolSwitch) {
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "enum Color { Red, Green, Blue }\n"
        "int function main() {\n"
        "  Color c = Color.Red;\n"
        "  switch (c) {\n"
        "    case Color.Red: { return 1; }\n"
        "    case Color.Blue: { return 2; }\n"
        "  }\n"
        "  return 0;\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(diag.has_errors());
    ASSERT_EQ(diag.diagnostics()[0].code, diag::kNonExhaustiveSwitch);
    ASSERT_TRUE(diag.diagnostics()[0].message.find("does not cover Green") !=
                std::string::npos);
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "int function main() {\n"
        "  bool flag = true;\n"
        "  switch (flag) {\n"
        "    case true if flag: { return 1; }\n"
        "    case false: { return 0; }\n"
        "  }\n"
        "  return 0;\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(diag.has_errors());
    ASSERT_TRUE(diag.diagnostics()[0].message.find("must cover both 'true' and 'false'") !=
                std::string::npos);
  }
}

TEST(SemaTest, RejectsDuplicateBindingsInMatchSwitchAndOrPatterns) {
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "int function main() {\n"
        "  return match (1, 2) {\n"
        "    (a, a) => a,\n"
        "    _ => 0\n"
        "  };\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(diag.has_errors());
    ASSERT_TRUE(diag.diagnostics()[0].message.find("duplicate binding name in 'match' pattern") !=
                std::string::npos);
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "int function main() {\n"
        "  var x = 0;\n"
        "  switch ((1, 2)) {\n"
        "    case (a, a): { x = a; }\n"
        "    default: { x = 0; }\n"
        "  }\n"
        "  return x;\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(diag.has_errors());
    ASSERT_TRUE(diag.diagnostics()[0].message.find("duplicate binding name in 'switch' pattern") !=
                std::string::npos);
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "int function main() {\n"
        "  int n = 2;\n"
        "  return match n {\n"
        "    (a @ 1) | (b @ 7) => 0,\n"
        "    _ => 0\n"
        "  };\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(diag.has_errors());
    ASSERT_TRUE(diag.diagnostics()[0].message.find("every alternative of '|' must bind the same names") !=
                std::string::npos);
  }
}

TEST(SemaTest, RejectsUnreachableMatchArmsAndWildcardTail) {
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "int function main() {\n"
        "  return match (1, 2) {\n"
        "    (a, b) => a + b,\n"
        "    (1, 2) => 0\n"
        "  };\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(diag.has_errors());
    ASSERT_TRUE(diag.diagnostics()[0].message.find("this 'match' arm is unreachable") !=
                std::string::npos);
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "int function main() {\n"
        "  int n = 2;\n"
        "  return match n {\n"
        "    _ => 0,\n"
        "    1 => 1\n"
        "  };\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(diag.has_errors());
    ASSERT_TRUE(diag.diagnostics()[0].message.find("already has a '_' arm") !=
                std::string::npos);
  }
}

TEST(SemaTest, RejectsEmptyMixedAndNonIntegerRangePatterns) {
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "int function main() {\n"
        "  int n = 2;\n"
        "  return match n {\n"
        "    5..=1 => 1,\n"
        "    _ => 0\n"
        "  };\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(diag.diagnostics()[0].message.find("its lower bound is greater than its upper bound") !=
                std::string::npos);
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "int function main() {\n"
        "  int n = 2;\n"
        "  return match n {\n"
        "    5..5 => 1,\n"
        "    _ => 0\n"
        "  };\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(diag.diagnostics()[0].message.find("its lower bound is not less than its upper bound") !=
                std::string::npos);
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "int function main() {\n"
        "  int n = 2;\n"
        "  return match n {\n"
        "    1..='c' => 1,\n"
        "    _ => 0\n"
        "  };\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(diag.diagnostics()[0].message.find("both bounds of a range pattern must have the same type") !=
                std::string::npos);
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "int function main() {\n"
        "  int n = 2;\n"
        "  return match n {\n"
        "    1..=2.5 => 1,\n"
        "    _ => 0\n"
        "  };\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(diag.diagnostics()[0].message.find("a range bound must be an integer or char constant") !=
                std::string::npos);
  }
}

TEST(SemaTest, RejectsRefutableAndOwnedDestructuringAndAtBindings) {
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "int function main() {\n"
        "  let (1, y) = (1, 2);\n"
        "  return y;\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(diag.diagnostics()[0].message.find("destructuring patterns are irrefutable") !=
                std::string::npos);
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "struct Box { string_owned text; int n; }\n"
        "int function take(Box box) {\n"
        "  let Box { n, .. } = box;\n"
        "  return n;\n"
        "}\n"
        "int function main() { return 0; }\n",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(diag.diagnostics()[0].message.find("resource-bearing aggregates cannot be destructured") !=
                std::string::npos);
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "enum Holder { Item(string_owned), Empty }\n"
        "int function consume(Holder h) {\n"
        "  return match h {\n"
        "    whole @ Holder.Item(text) => 0,\n"
        "    Holder.Empty => 1\n"
        "  };\n"
        "}\n"
        "int function main() { return 0; }\n",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(diag.diagnostics()[0].message.find("cannot bind the whole resource-owning value 'whole'") !=
                std::string::npos);
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "int function read(borrow array_view<int> view) {\n"
        "  let [a, b] = view;\n"
        "  return a + b;\n"
        "}\n"
        "int function main() { return 0; }\n",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(diag.diagnostics()[0].message.find("borrowed array views cannot escape") !=
                std::string::npos);
  }
}

TEST(SemaTest, RejectsGuardRestAndStructFieldPatternErrors) {
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "int function main() {\n"
        "  return match 5 { k if k => 1, _ => 0 };\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(diag.diagnostics()[0].message.find("a 'match' arm guard must be 'bool', not 'int'") !=
                std::string::npos);
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "int function main() {\n"
        "  int n = 5;\n"
        "  switch (n) {\n"
        "    case k if k: { return 1; }\n"
        "    default: { return 0; }\n"
        "  }\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(diag.diagnostics()[0].message.find("a 'switch' arm guard must be 'bool', not 'int'") !=
                std::string::npos);
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "int function main() {\n"
        "  int n = 2;\n"
        "  return match n { .. => 1, _ => 0 };\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(diag.diagnostics()[0].message.find("the rest pattern '..' is only allowed inside an array or struct pattern") !=
                std::string::npos);
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "int function main() {\n"
        "  let int[3] arr = [1, 2, 3];\n"
        "  return match arr { [.., ..] => 1, _ => 0 };\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(diag.diagnostics()[0].message.find("an array pattern may contain at most one '..' rest pattern") !=
                std::string::npos);
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "struct Point { int x; int y; }\n"
        "int function main() {\n"
        "  let Point p = Point { x: 1, y: 2 };\n"
        "  return match p { Point { z } => z, _ => 0 };\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(diag.diagnostics()[0].message.find("struct 'Point' has no field 'z'") !=
                std::string::npos);
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "struct Point { int x; int y; }\n"
        "int function main() {\n"
        "  let Point p = Point { x: 1, y: 2 };\n"
        "  return match p { Point { x, x: y } => x + y, _ => 0 };\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(diag.diagnostics()[0].message.find("duplicate field 'x' in struct pattern") !=
                std::string::npos);
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "struct Point { int x; int y; }\n"
        "int function main() {\n"
        "  let Point p = Point { x: 1, y: 2 };\n"
        "  let Point { x } = p;\n"
        "  return x;\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(diag.diagnostics()[0].message.find("missing field(s) y; add them or '..'") !=
                std::string::npos);
  }
}

TEST(SemaTest, AcceptsGuardedSwitchFallthroughAndBorrowedNestedIs) {
  DiagnosticEngine diag;
  auto prog = parse_string(
      "enum Option<T> { Some(T), None }\n"
      "int function classify(Option<int> value) {\n"
      "  switch (value) {\n"
      "    case Option.Some(v) if v > 5: { return 1; }\n"
      "    case Option.Some(v): { return 2; }\n"
      "    case Option.None: { return 0; }\n"
      "  }\n"
      "  return -1;\n"
      "}\n"
      "int function main() {\n"
      "  let Option<Option<int>> nested = Option.Some(Option.Some(7));\n"
      "  var int total = 0;\n"
      "  if (nested is Option.Some(Option.Some(int v))) {\n"
      "    total = v + classify(Option<int>.Some(v));\n"
      "  }\n"
      "  return total;\n"
      "}",
      diag);
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  ASSERT_FALSE(diag.has_errors());
}

TEST(SemaTest, SubstitutionPreservesQualifiersAndResolvedShapes) {
  const TypeSubstitution int_for_t{{"T", Type::int_type()}};

  // `readonly T[3]&` keeps its readonly qualifier and array length while the
  // element becomes concrete.
  const Type readonly_array = Type::readonly_reference_type(
      Type::array_type(Type::struct_type("T"), 3));
  const Type concrete_array = substitute_type_variables(readonly_array, int_for_t);
  ASSERT_TRUE(concrete_array.is_readonly_reference());
  ASSERT_TRUE(concrete_array.element_type().is_array());
  ASSERT_EQ(concrete_array.element_type().array_length(), static_cast<std::size_t>(3));
  ASSERT_TRUE(concrete_array.element_type().element_type().is_int());

  // A resolved generic struct stays a struct with its fields and generic shape
  // instead of collapsing back to an unresolved placeholder.
  const Type boxed = Type::struct_type("Box<int>", {{"value", Type::int_type()}},
                                       "Box", {Type::int_type()});
  const Type concrete_box =
      substitute_type_variables(Type::owned_pointer_type(boxed), int_for_t);
  ASSERT_TRUE(concrete_box.is_owned_pointer());
  ASSERT_TRUE(concrete_box.element_type().is_struct());
  ASSERT_EQ(concrete_box.element_type().struct_fields().size(), static_cast<std::size_t>(1));
  ASSERT_EQ(concrete_box.element_type().struct_fields()[0].first, std::string("value"));

  // An ADT keeps its variants, and an owned pointer keeps its resource domain.
  AdtVariant some;
  some.name = "Some";
  const Type adt = Type::adt_type("Option<int>", {some}, "Option", {Type::int_type()});
  const Type concrete_adt = substitute_type_variables(adt, int_for_t);
  ASSERT_TRUE(concrete_adt.is_adt());
  ASSERT_EQ(concrete_adt.adt_variants().size(), static_cast<std::size_t>(1));
  ASSERT_EQ(concrete_adt.adt_variants()[0].name, std::string("Some"));
  const Type owned = substitute_type_variables(
      Type::owned_pointer_type(Type::struct_type("T"), "network"), int_for_t);
  ASSERT_TRUE(owned.is_owned_pointer());
  ASSERT_EQ(owned.resource_domain(), std::string("network"));
}

TEST(SemaTest, GenericTypeAliasExpandsAndChecksArity) {
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "struct Box<T> { T value; }\n"
        "type Alias<T> = Box<T>;\n"
        "type Again<T> = Alias<T>;\n"
        "type IntBox = Again<int>;\n"
        "int function main() {\n"
        "  let IntBox box = IntBox { value: 7 };\n"
        "  let Again<string> text = Again<string> { value: \"ok\" };\n"
        "  return box.value;\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_TRUE(checker.check(*prog));
    ASSERT_FALSE(diag.has_errors());
    ASSERT_EQ(prog->type_aliases().size(), static_cast<std::size_t>(3));
    ASSERT_EQ(prog->type_aliases()[0].type_parameters.size(),
              static_cast<std::size_t>(1));
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "struct Box<T> { T value; }\n"
        "type Pair<T, U> = Box<T>;\n"
        "int function main() {\n"
        "  let Pair<int> value = Box<int> { value: 1 };\n"
        "  return 0;\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    bool reported = false;
    for (const auto& d : diag.diagnostics()) {
      if (d.message.find("generic type alias 'Pair' expects 2 type argument(s), found 1") !=
          std::string::npos)
        reported = true;
    }
    ASSERT_TRUE(reported);
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "struct Box<T> { T value; }\n"
        "type Loop<T> = Loop<T>;\n"
        "int function main() {\n"
        "  let Loop<int> value = Box<int> { value: 1 };\n"
        "  return 0;\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    bool reported = false;
    for (const auto& d : diag.diagnostics()) {
      if (d.message.find("refers to itself through its target") != std::string::npos)
        reported = true;
    }
    ASSERT_TRUE(reported);
  }
}

TEST(SemaTest, CompoundAndAggregateBounds) {
  const std::string declarations =
      "interface Describable { string function label(); }\n"
      "interface Sized { int function size(); }\n"
      "struct Tag { int n; }\n"
      "impl Describable for Tag { string function label() { return \"tag\"; } }\n"
      "impl Sized for Tag { int function size() { return 7; } }\n"
      "struct Plain { int n; }\n"
      "impl Describable for Plain { string function label() { return \"plain\"; } }\n";
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        declarations +
            "struct Box<T> where T: Describable + Sized { T value; }\n"
            "class Holder<T> where T: Describable + Sized { public T value; }\n"
            "enum Maybe<T> where T: Describable + Sized { Some(T), None }\n"
            "int function show<T>(T value) where T: Describable + Sized {\n"
            "  return value.size();\n"
            "}\n"
            "int function main() {\n"
            "  let Box<Tag> box = Box<Tag> { value: Tag { n: 1 } };\n"
            "  let Holder<Tag> holder = Holder<Tag> { value: Tag { n: 2 } };\n"
            "  let Maybe<Tag> maybe = Maybe.Some(Tag { n: 3 });\n"
            "  return show<Tag>(box.value) + show<Tag>(holder.value);\n"
            "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_TRUE(checker.check(*prog));
    ASSERT_FALSE(diag.has_errors());
    const StructDecl* box_decl = nullptr;
    for (const auto& declaration : prog->structs())
      if (declaration->name() == "Box") box_decl = declaration.get();
    ASSERT_TRUE(box_decl != nullptr);
    ASSERT_EQ(box_decl->bounds().size(), static_cast<std::size_t>(2));
    ASSERT_EQ(box_decl->bounds()[1].trait_name, std::string("Sized"));
    ASSERT_TRUE(box_decl->bounds()[1].continued);
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        declarations +
            "struct Box<T> where T: Describable + Sized { T value; }\n"
            "int function show<T>(T value) where T: Describable + Sized { return 1; }\n"
            "int function main() {\n"
            "  let Box<Plain> box = Box<Plain> { value: Plain { n: 1 } };\n"
            "  return show<Plain>(box.value);\n"
            "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    bool struct_bound = false;
    bool function_bound = false;
    for (const auto& d : diag.diagnostics()) {
      if (d.message.find("generic struct 'Box' requires the type argument for 'T' to implement 'Sized'") !=
          std::string::npos)
        struct_bound = true;
      if (d.message.find("generic function 'show' requires the type argument for 'T' to implement 'Sized'") !=
          std::string::npos)
        function_bound = true;
    }
    ASSERT_TRUE(struct_bound);
    ASSERT_TRUE(function_bound);
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        declarations +
            "struct Box<T> { T value; }\n"
            "impl<T> Describable for Box<T> where T: Describable + Sized {\n"
            "  string function label() { return self.value.label(); }\n"
            "}\n"
            "int function main() {\n"
            "  let Box<Tag> good = Box<Tag> { value: Tag { n: 1 } };\n"
            "  let Box<Plain> plain = Box<Plain> { value: Plain { n: 2 } };\n"
            "  return good.value.n + plain.value.n;\n"
            "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    // `Box<Plain>` is a valid struct even though the conditional impl does not
    // apply to it; the impl is simply absent, not a compile error by itself.
    ASSERT_TRUE(checker.check(*prog));
    ASSERT_FALSE(diag.has_errors());
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        declarations +
            "struct Box<T> where T: Describable, T: Sized { T value; }\n"
            "int function main() { return 0; }",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    bool reported = false;
    for (const auto& d : diag.diagnostics()) {
      if (d.message.find("constrains 'T' more than once") != std::string::npos)
        reported = true;
    }
    ASSERT_TRUE(reported);
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        declarations +
            "struct Box<T> where T: Describable + Describable { T value; }\n"
            "int function main() { return 0; }",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    bool reported = false;
    for (const auto& d : diag.diagnostics()) {
      if (d.message.find("repeats the trait 'Describable' on 'T'") != std::string::npos)
        reported = true;
    }
    ASSERT_TRUE(reported);
  }
}

TEST(SemaTest, GenericImplInterfaceTemplatesAndEnumTargets) {
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "interface Into<T> { T function into(T fallback); }\n"
        "interface Sized { int function size(); }\n"
        "struct Box<T> { T value; }\n"
        "enum Maybe<T> { Some(T), None }\n"
        "impl<T> Into<T> for Box<T> {\n"
        "  T function into(T fallback) { return self.value; }\n"
        "}\n"
        "impl<T> Sized for Maybe<T> {\n"
        "  int function size() { return 3; }\n"
        "}\n"
        "impl<T> Into<T> for Maybe<T> {\n"
        "  T function into(T fallback) {\n"
        "    switch (*self) {\n"
        "      case Maybe.Some(v): { return v; }\n"
        "      case Maybe.None: { return fallback; }\n"
        "    }\n"
        "  }\n"
        "}\n"
        "int function read(Into<int> value) { return value.into(0); }\n"
        "int function measure(Sized value) { return value.size(); }\n"
        "int function main() {\n"
        "  let Box<int> box = Box<int> { value: 7 };\n"
        "  let Maybe<int> some = Maybe.Some(5);\n"
        "  return box.into(0) + read(box) + some.size() + measure(some) +\n"
        "         some.into(0);\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_TRUE(checker.check(*prog));
    ASSERT_FALSE(diag.has_errors());
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "interface Into<T> { T function into(); }\n"
        "struct Box<T> { T value; }\n"
        "impl<T> Into<int> for Box<T> {\n"
        "  int function into() { return self.value; }\n"
        "}\n"
        "int function main() { return 0; }",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    bool reported = false;
    for (const auto& d : diag.diagnostics()) {
      if (d.message.find(
              "names an interface argument that is not built from the block's "
              "type parameters") != std::string::npos)
        reported = true;
    }
    ASSERT_TRUE(reported);
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "interface Pair<T> { T function first(); T function second(); }\n"
        "struct Box<T> { T value; }\n"
        "impl<T> Pair<T> for Box<T> {\n"
        "  T function first() { return self.value; }\n"
        "}\n"
        "int function main() {\n"
        "  let Box<int> box = Box<int> { value: 1 };\n"
        "  return box.first();\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    bool reported = false;
    for (const auto& d : diag.diagnostics()) {
      if (d.message.find("is incomplete: it does not implement 'second'") !=
          std::string::npos)
        reported = true;
    }
    ASSERT_TRUE(reported);
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "interface Pick<T> { T function pick(T value); }\n"
        "struct Box<T> { T value; }\n"
        "impl<T> Pick<T> for Box<T> {\n"
        "  T function pick(bool value) { return self.value; }\n"
        "}\n"
        "int function main() {\n"
        "  let Box<int> box = Box<int> { value: 1 };\n"
        "  return box.pick(0);\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    bool reported = false;
    for (const auto& d : diag.diagnostics()) {
      if (d.message.find(
              "parameter 1 of 'pick' is 'bool', but the interface declares "
              "'int'") != std::string::npos)
        reported = true;
    }
    ASSERT_TRUE(reported);
  }
}

TEST(SemaTest, GenericFunctionCallSiteInference) {
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "struct Box<T> { T value; }\n"
        "struct Pair<A, B> { A first; B second; }\n"
        "Pair<A, B> function pair<A, B>(A first, B second) {\n"
        "  return Pair<A, B> { first: first, second: second };\n"
        "}\n"
        "T function unwrap<T>(Box<T> box) { return box.value; }\n"
        "T function zero<T>() { return 0; }\n"
        "T function first_of<T>(readonly T[3]& values) { return values[0]; }\n"
        "T function through<T>(T value) { return pair(value, 1).first; }\n"
        "int function main() {\n"
        "  let Box<Box<int>> nested =\n"
        "      Box<Box<int>> { value: Box<int> { value: 9 } };\n"
        "  let both = pair(3, \"three\");\n"
        "  let int sum = zero();\n"
        "  var int[3] a = [4, 5, 6];\n"
        "  readonly int[3]& ar = a;\n"
        "  return unwrap(nested).value + both.first + sum + first_of(ar) +\n"
        "         through(11);\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_TRUE(checker.check(*prog));
    ASSERT_FALSE(diag.has_errors());
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "T function same<T>(T first, T second) { return first; }\n"
        "int function main() { return same(1, 2.5); }",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    bool reported = false;
    for (const auto& d : diag.diagnostics()) {
      if (d.message.find(
              "cannot infer type argument for 'T' in call to 'same': it would "
              "have to be both 'int' and 'double'") != std::string::npos)
        reported = true;
    }
    ASSERT_TRUE(reported);
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "T function make<T>() { return 0; }\n"
        "int function main() { print(make()); return 0; }",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    bool reported = false;
    for (const auto& d : diag.diagnostics()) {
      if (d.message.find(
              "name the types this call is written for: 'make<T>(...)'") !=
          std::string::npos)
        reported = true;
    }
    ASSERT_TRUE(reported);
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "struct Box<T> { T value; }\n"
        "T function unwrap<T>(Box<T> box) { return box.value; }\n"
        "int function main() { return unwrap(4); }",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    bool reported = false;
    for (const auto& d : diag.diagnostics()) {
      if (d.message.find(
              "cannot infer the type arguments of 'unwrap' from argument 1 of "
              "type 'int'") != std::string::npos)
        reported = true;
    }
    ASSERT_TRUE(reported);
  }
}

TEST(SemaTest, GenericMethodLevelTypeParameters) {
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        R"NRQ(
class Rec {
    public int tag;

    public function echo<T>(T value) -> T { return value; }

    public static function twice<T>(T value) -> T { return value; }

    public function drop_by<U>(U value, int limit) -> U {
        if (limit <= 0) { return value; }
        return self.drop_by<U>(value, limit - 1);
    }
}

class Box<T> {
    public T value;

    public function echo<U>(U value) -> U { return value; }

    public function first_with<U>(U other, T fallback) -> T { return fallback; }

    public static function pickup<U>(T stored, U other) -> U { return other; }
}

interface Sized {
    int function size();
}

impl<T> Sized for Box<T> {
    function size() -> int { return 1; }

    function keep<U>(U other) -> T { return self.value; }
}

interface Named {
    string function name();
}

class Tag {
    public string label;
}

impl Named for Tag {
    function name() -> string { return self.label; }
}

class Holder {
    public int tag;

    public function label_of<T>(T value) -> string where T: Named {
        return value.name();
    }
}

class ArrayTool {
    public int tag;

    public function first<T>(readonly T[3]& values) -> T {
        return values[0];
    }
}

int function main() {
    var Rec r = Rec { tag: 1 };
    let int id = r.echo(7);
    let bool flag = r.echo<bool>(true);
    let int doubled = Rec.twice(9);
    let int counted = r.drop_by<int>(7, 2);

    var Box<int> b = Box<int> { value: 11 };
    let int echoed = b.echo(7);
    let string text = b.echo("hi");
    let int kept = b.first_with(true, 5);
    let string picked = Box<int>.pickup(5, "ok");
    let string explicit_pick = Box<int>.pickup<string>(5, "explicit");
    let int size = b.size();
    let int kept_again = b.keep(3);

    var Tag tag = Tag { label: "ok" };
    var Holder holder = Holder { tag: 0 };
    let string label = holder.label_of(tag);

    var int[3] numbers = [4, 5, 6];
    readonly int[3]& nums = numbers;
    var ArrayTool tool = ArrayTool { tag: 0 };
    let int first = tool.first(nums);

    return id + doubled + echoed + kept + size + kept_again + first +
           counted + (flag ? 1 : 0) + (text == "hi" ? 1 : 0) +
           (picked == "ok" ? 1 : 0) + (explicit_pick == "explicit" ? 1 : 0) +
           (label == "ok" ? 1 : 0);
}
)NRQ",
        diag);
    if (diag.has_errors()) {
      for (const auto& d : diag.diagnostics())
        std::fprintf(stderr, "parse: %s\n", d.message.c_str());
    }
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    const bool ok = checker.check(*prog);
    if (!ok) {
      for (const auto& d : diag.diagnostics())
        std::fprintf(stderr, "sema: %s\n", d.message.c_str());
    }
    ASSERT_TRUE(ok);
    ASSERT_FALSE(diag.has_errors());
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "class Rec {\n"
        "  public int tag;\n"
        "  public function id<T, T>(T value) -> T { return value; }\n"
        "}\n"
        "int function main() {\n"
        "  var Rec r = Rec { tag: 1 };\n"
        "  print(r.id(2));\n"
        "  return 0;\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag, "generic method 'Rec.id' declares the type parameter 'T' more "
              "than once"));
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "class Box<T> {\n"
        "  public T value;\n"
        "  public function id<T>(T other) -> T { return other; }\n"
        "}\n"
        "int function main() {\n"
        "  var Box<int> b = Box<int> { value: 1 };\n"
        "  print(b.id(2));\n"
        "  return 0;\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag, "generic method 'Box.id' declares the type parameter 'T', which "
              "shadows a type parameter of 'Box'"));
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "interface Named { string function name(); }\n"
        "class Rec {\n"
        "  public int tag;\n"
        "  public function show<T>(T value) -> string where T: Named {\n"
        "    return value.name();\n"
        "  }\n"
        "}\n"
        "int function main() {\n"
        "  var Rec r = Rec { tag: 1 };\n"
        "  print(r.show(5));\n"
        "  return 0;\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag, "generic method 'show' requires the type argument for 'T' to "
              "implement 'Named'"));
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "class Rec {\n"
        "  public int tag;\n"
        "  public function echo<T>(T value) -> T { return value; }\n"
        "}\n"
        "int function main() {\n"
        "  var Rec r = Rec { tag: 1 };\n"
        "  print(r.echo<int, string>(5));\n"
        "  return 0;\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag, "generic method 'echo' expects 1 type argument, found 2"));
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "class Rec {\n"
        "  public int tag;\n"
        "  public function same<T>(T first, T second) -> T { return first; }\n"
        "}\n"
        "int function main() {\n"
        "  var Rec r = Rec { tag: 1 };\n"
        "  print(r.same(1, 2.5));\n"
        "  return 0;\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag, "cannot infer type argument for 'T' in call to 'same': it would "
              "have to be both 'int' and 'double'"));
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "class Rec {\n"
        "  public int tag;\n"
        "  public function make<T>() -> T { return 0; }\n"
        "}\n"
        "int function main() {\n"
        "  var Rec r = Rec { tag: 1 };\n"
        "  print(r.make());\n"
        "  return 0;\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag, "cannot infer type argument 'T' for 'make': it does not appear in "
              "the argument types; name the types this call is written for: "
              "'make<T>(...)'"));
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "struct Box<T> { T value; }\n"
        "class Rec {\n"
        "  public int tag;\n"
        "  public function unwrap<T>(Box<T> box) -> T { return box.value; }\n"
        "}\n"
        "int function main() {\n"
        "  var Rec r = Rec { tag: 1 };\n"
        "  print(r.unwrap(4));\n"
        "  return 0;\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag, "cannot infer the type arguments of 'unwrap' from argument 1 of "
              "type 'int'"));
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "class Rec {\n"
        "  public int tag;\n"
        "  public async int function wait_it<T>() { return 1; }\n"
        "}\n"
        "int function main() { return 0; }",
        diag);
    ASSERT_TRUE(diag.has_errors());
    ASSERT_TRUE(sema_diagnostic_contains(
        diag, "a generic method cannot be 'async' yet: the coroutine frame is "
              "laid out before the type arguments of a call are known"));
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "struct Box<T> { T value; }\n"
        "class Rec {\n"
        "  public int tag;\n"
        "  public function grow<T>(T value) -> T {\n"
        "    let Box<T> b = Box<T> { value: value };\n"
        "    return self.grow<Box<T>>(b);\n"
        "  }\n"
        "}\n"
        "int function main() {\n"
        "  var Rec r = Rec { tag: 1 };\n"
        "  print(r.grow(3));\n"
        "  return 0;\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag, "the instantiation does not converge"));
  }
}

TEST(SemaTest, GenericValueParametersAndSymbolicArrayLengths) {
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "T function first<T, const N: int>(T[N] values) { return values[0]; }\n"
        "int function main() {\n"
        "  var int[3] xs = [1, 2, 3];\n"
        "  return first<int, 3>(xs);\n"
        "}\n",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_TRUE(checker.check(*prog));
    ASSERT_FALSE(diag.has_errors());
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "T function first<const N: int, T>(T[N] values) { return values[0]; }\n"
        "int function main() {\n"
        "  var int[2] xs = [4, 5];\n"
        "  return first<2, int>(xs);\n"
        "}\n",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_TRUE(checker.check(*prog));
    ASSERT_FALSE(diag.has_errors());
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "T function first<T, const N: int>(T[N] values) { return values[0]; }\n"
        "int function main() {\n"
        "  var int[3] xs = [1, 2, 3];\n"
        "  return first<int, 3, 4>(xs);\n"
        "}\n",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag,
        "generic function 'first' expects 2 generic arguments (1 type, 1 "
        "compile-time value), found 3"));
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "T function first<T, const N: int>(T[N] values) { return values[0]; }\n"
        "int function main() {\n"
        "  var int[3] xs = [1, 2, 3];\n"
        "  return first<3, 4>(xs);\n"
        "}\n",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag,
        "generic argument 1 of 'first' for parameter 'T' must be a type, but a "
        "compile-time value was given"));
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "T function first<T, const N: int>(T[N] values) { return values[0]; }\n"
        "int function main() {\n"
        "  var int[3] xs = [1, 2, 3];\n"
        "  return first<int, -1>(xs);\n"
        "}\n",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag,
        "compile-time value argument for 'N' of 'first' must be non-negative, "
        "found -1"));
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "T function first<T, const N: int>(T[N] values) { return values[0]; }\n"
        "int function main() {\n"
        "  var int[3] xs = [1, 2, 3];\n"
        "  var int k = 2;\n"
        "  return first<int, k + 1>(xs);\n"
        "}\n",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag,
        "compile-time value argument for 'N' of 'first' must be an integer "
        "constant"));
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "T function first<T, const N: int>(T[N] values) { return values[0]; }\n"
        "int function main() {\n"
        "  var int[4] xs = [1, 2, 3, 4];\n"
        "  return first<int, 3>(xs);\n"
        "}\n",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag, "argument 1 of 'first' must be of type 'int[3]', not 'int[4]'"));
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "T function first<T, const N: int>(T[N] values) { return values[0]; }\n"
        "int function main() {\n"
        "  var int[3] xs = [1, 2, 3];\n"
        "  return first(xs);\n"
        "}\n",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag,
        "generic function 'first' expects 2 generic arguments (1 type, 1 "
        "compile-time value), found 0"));
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "T function bad<T>(T[N] xs) { return xs[0]; }\n"
        "int function main() { return 0; }\n",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag,
        "array length 'N' does not name one of its compile-time value parameters "
        "in the signature of 'bad'"));
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "int function main() {\n"
        "  var int[N] xs = [1, 2];\n"
        "  return 0;\n"
        "}\n",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag,
        "array length 'N' in a local binding's type does not resolve to a "
        "compile-time value"));
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "T function bad<T, const T: int>(int x) { return x; }\n"
        "int function main() { return 0; }\n",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag, "generic function 'bad' declares the generic parameter 'T' more than once"));
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "T function bad<T, const N: int>(int N) { return N; }\n"
        "int function main() { return 0; }\n",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag, "parameter 'N' of generic function 'bad' shadows a generic parameter"));
  }
}

TEST(SemaTest, GenericFunctionOverloads) {
  // Overloads are distinguished by parameter shape, by arity, and finally by
  // how many `where` constraints a matching template carries.
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "interface Describable { int function describe(); }\n"
        "struct A { int x; }\n"
        "impl Describable for A { int function describe() { return 1; } }\n"
        "int function pick<T>(T value) { return 0; }\n"
        "int function pick<T>(T value, int extra) { return 1; }\n"
        "int function pick<T>(T value) where T: Describable { return 2; }\n"
        "int function sum<T, const N: int>(T[N] values) { return N; }\n"
        "int function sum<T>(T value) { return 7; }\n"
        "int function main() {\n"
        "  let A a = A { x: 1 };\n"
        "  var int[3] xs = [1, 2, 3];\n"
        "  return pick(a) + pick(a, 5) + pick(3) + sum<int>(4) + sum<int, 3>(xs);\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_TRUE(checker.check(*prog));
    ASSERT_FALSE(diag.has_errors());
  }
  // Two bounds of equal specificity cannot choose between overloads.
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "interface Named { int function name(); }\n"
        "interface Counted { int function count(); }\n"
        "struct Thing { int x; }\n"
        "impl Named for Thing { int function name() { return 1; } }\n"
        "impl Counted for Thing { int function count() { return 2; } }\n"
        "int function pick<T>(T value) where T: Named { return 1; }\n"
        "int function pick<T>(T value) where T: Counted { return 2; }\n"
        "int function main() {\n"
        "  let Thing t = Thing { x: 0 };\n"
        "  return pick(t);\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag,
        "call to generic function 'pick' is ambiguous: 2 overloads match these "
        "arguments equally well (1 'where' constraint)"));
  }
  // When every matching-shape overload fails on an argument type, the
  // diagnostic names the overload set rather than an arbitrary candidate.
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "int function choose<T>(T value, int flag) { return 1; }\n"
        "int function choose<T>(T value, string flag) { return 2; }\n"
        "int function main() { return choose<int>(1, true); }",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag,
        "no overload of generic function 'choose' matches these arguments: "
        "argument 2 must be of type 'int', not 'bool'"));
  }
  // A single overload whose `where` clause fails keeps its focused bound error.
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "interface Show { int function show(); }\n"
        "int function reveal<T>(T value) where T: Show { return 3; }\n"
        "int function main() { return reveal(5); }",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(diag, "no 'impl Show for int' exists"));
  }
  // Alpha-equivalent templates are duplicates, not overloads.
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "int function same<T>(T value) { return 1; }\n"
        "int function same<U>(U value) { return 2; }\n"
        "int function main() { return same<int>(1); }",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag, "generic function 'same' is already defined"));
  }
  // Comptime templates cannot form an overload set.
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "comptime int function calc<T>(T v) { return 1; }\n"
        "comptime int function calc<T>(T v, int extra) { return 2; }\n"
        "int function main() { return calc<int>(1); }",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag, "generic comptime function 'calc' cannot be overloaded"));
  }
  // A generic template may not share its name with an ordinary function.
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "int function mix(int value) { return 0; }\n"
        "int function mix<T>(T value) { return 1; }\n"
        "int function main() { return mix(1); }",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag,
        "generic function 'mix' conflicts with an existing function of the same "
        "name"));
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "int function mix<T>(T value) { return 1; }\n"
        "int function mix(int value) { return 0; }\n"
        "int function main() { return mix(1); }",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag,
        "function 'mix' conflicts with an existing generic function of the same "
        "name"));
  }
  // An expected destination type selects the impl method before the type's
  // plain method table, and two impls with the same return type are reported
  // as ambiguous in a deterministic order.
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "interface Into<T> { T function into(); }\n"
        "struct Meters { int amount; }\n"
        "impl Into<int> for Meters {\n"
        "  int function into() { return self.amount; }\n"
        "}\n"
        "impl Into<double> for Meters {\n"
        "  double function into() { return (self.amount as double) / 1000.0; }\n"
        "}\n"
        "int function main() {\n"
        "  let Meters m = Meters { amount: 2500 };\n"
        "  let int whole = m.into();\n"
        "  let double part = m.into();\n"
        "  return whole;\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_TRUE(checker.check(*prog));
    ASSERT_FALSE(diag.has_errors());
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "interface Left { int function value(); }\n"
        "interface Right { int function value(); }\n"
        "struct Thing { int x; }\n"
        "impl Left for Thing { int function value() { return 1; } }\n"
        "impl Right for Thing { int function value() { return 2; } }\n"
        "int function main() {\n"
        "  let Thing t = Thing { x: 0 };\n"
        "  let int x = t.value();\n"
        "  return x;\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(
        diag,
        "call to 'value' on 'Thing' is ambiguous: 2 impls ('Left', 'Right') "
        "provide it with return type 'int'; no rule chooses between them"));
  }
}

TEST(SemaTest, MatchStatementRequiresBlockArmsAndExhaustiveness) {
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "int function main() {\n"
        "  var int n = 2;\n"
        "  var int out = 0;\n"
        "  match n {\n"
        "    0 => { out = 1; }\n"
        "    1..=3 => { out = 2; }\n"
        "    _ => { out = 3; }\n"
        "  }\n"
        "  return out;\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_TRUE(checker.check(*prog));
    ASSERT_FALSE(diag.has_errors());
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "int function main() {\n"
        "  var int n = 2;\n"
        "  match n {\n"
        "    0 => { return 1; }\n"
        "  }\n"
        "  return 0;\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(diag, "'match' on 'int' needs a '_' arm"));
  }
}

TEST(SemaTest, RejectsUnreachableRangeArmByIntervalCoverage) {
  for (const char* body : {
           "    0..=10 => 1,\n    5..=7 => 2,\n    _ => 3\n",
           "    0..=10 => 1,\n    5 => 2,\n    _ => 3\n"}) {
    DiagnosticEngine diag;
    auto prog = parse_string(
        std::string("int function main() {\n  var int n = 2;\n  return match n {\n") +
            body + "  };\n}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(diag, "unreachable"));
  }
  {
    DiagnosticEngine diag;
    auto prog = parse_string(
        "int function main() {\n"
        "  var char c = 'm';\n"
        "  return match c {\n"
        "    'a'..='z' => 1,\n"
        "    'm' => 2,\n"
        "    _ => 3\n"
        "  };\n"
        "}",
        diag);
    ASSERT_FALSE(diag.has_errors());
    TypeChecker checker(diag);
    ASSERT_FALSE(checker.check(*prog));
    ASSERT_TRUE(sema_diagnostic_contains(diag, "unreachable"));
  }
}

TEST(SemaTest, ReadonlyReferencePatternBorrowsTrackableSubject) {
  DiagnosticEngine diag;
  auto prog = parse_string(
      "struct Point { int x; int y; }\n"
      "enum Option<T> { Some(T), None }\n"
      "int function sum(readonly Point& view) {\n"
      "  return match view { Point { x, y } => x + y };\n"
      "}\n"
      "int function read(readonly Option<int>& value) {\n"
      "  return match value { Option.Some(v) => v, Option.None => 0 };\n"
      "}\n"
      "int function main() {\n"
      "  var Point p = Point { x: 1, y: 2 };\n"
      "  var Option<int> o = Option.Some(3);\n"
      "  return sum(&p) + read(&o);\n"
      "}",
      diag);
  ASSERT_FALSE(diag.has_errors());
  TypeChecker checker(diag);
  ASSERT_TRUE(checker.check(*prog));
  ASSERT_FALSE(diag.has_errors());
}