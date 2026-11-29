#include "test_harness.h"

#include "nirqoba/Frontend/Lexer.h"
#include "nirqoba/Frontend/Parser.h"
#include "nirqoba/Frontend/SourceFile.h"
#include "nirqoba/Diagnostics/DiagnosticEngine.h"

using namespace nirq;
using namespace std;

TEST(ParserTest, FirstProgramAccepts) {
  DiagnosticEngine diag;
  SourceFile src("first.nrqba",
                 "int function main() {\n"
                 "  print(\"Hello, Nirqoba!\");\n"
                 "  return 0;\n"
                 "}");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();
  Parser parser(std::move(tokens), diag);
  auto program = parser.parse_program();

  ASSERT_FALSE(diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  ASSERT_EQ(program->functions().size(), 1u);
  ASSERT_EQ(program->functions()[0]->name(), "main");
  ASSERT_TRUE(program->functions()[0]->return_type().is_int());
}

TEST(ParserTest, RejectMissingReturnType) {
  DiagnosticEngine diag;
  SourceFile src("no_ret.nrqba", "function main() { return 0; }");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();
  Parser parser(std::move(tokens), diag);
  auto program = parser.parse_program();

  ASSERT_TRUE(diag.has_errors());
}

TEST(ParserTest, RejectPhase2Constructs) {
  DiagnosticEngine diag;
  // `fn` is still a spelling reserved for a later phase; `async` used to be the
  // example here and is now part of the grammar.
  SourceFile src("phase2.nrqba",
                 "int function main() {\n"
                 "  fn;\n"
                 "}");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();
  Parser parser(std::move(tokens), diag);
  auto program = parser.parse_program();

  ASSERT_TRUE(diag.has_errors());
  ASSERT_EQ(diag.diagnostics()[0].code, diag::kNotImplementedInPhase1);
}

TEST(ParserTest, RejectUnclosedBlock) {
  DiagnosticEngine diag;
  SourceFile src("unclosed.nrqba", "int function main() { return 0;");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();
  Parser parser(std::move(tokens), diag);
  auto program = parser.parse_program();

  ASSERT_TRUE(diag.has_errors());
  ASSERT_EQ(diag.diagnostics()[0].code, diag::kExpectedToken);
}

// A closure is an expression: the parser keeps the written parameter list, the
// return type and the body, and leaves the implicit function and its captured
// environment to semantic analysis.
TEST(ParserTest, ClosureExpressionCarriesParametersReturnTypeAndBody) {
  DiagnosticEngine diag;
  SourceFile src("closure.nrqba",
                 "int function main() {\n"
                 "  var add = fn (a: int, b: int) -> int { return a + b; };\n"
                 "  return 0;\n"
                 "}");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();
  Parser parser(std::move(tokens), diag);
  auto program = parser.parse_program();

  ASSERT_FALSE(diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  ASSERT_EQ(program->functions().size(), 1u);
  const BlockStmt& body = program->functions()[0]->body();
  ASSERT_EQ(body.statements().size(), 2u);
  ASSERT_EQ(body.statements()[0]->kind(), Stmt::Kind::VariableDeclaration);
  const auto& declaration =
      static_cast<const VariableDeclarationStmt&>(*body.statements()[0]);
  const Expr& initializer = declaration.initializer();
  ASSERT_EQ(initializer.kind(), Expr::Kind::Closure);
  const auto& closure = static_cast<const ClosureExpr&>(initializer);
  ASSERT_EQ(closure.parameters().size(), 2u);
  ASSERT_EQ(closure.parameters()[0].name, "a");
  ASSERT_TRUE(closure.parameters()[0].type.is_int());
  ASSERT_EQ(closure.parameters()[1].name, "b");
  ASSERT_TRUE(closure.has_return_annotation());
  ASSERT_TRUE(closure.return_type().is_int());
  ASSERT_EQ(closure.body().statements().size(), 1u);
}

TEST(ParserTest, ClosureWithoutABlockIsRejected) {
  DiagnosticEngine diag;
  SourceFile src("closure_nobody.nrqba",
                 "int function main() {\n"
                 "  var f = fn (a: int) -> int;\n"
                 "  return 0;\n"
                 "}");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();
  Parser parser(std::move(tokens), diag);
  auto program = parser.parse_program();

  ASSERT_TRUE(diag.has_errors());
}
