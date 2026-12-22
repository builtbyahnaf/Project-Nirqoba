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

TEST(ParserTest, FunctionTypeAnnotationsAndPipeClosuresParse) {
  DiagnosticEngine diag;
  SourceFile src("fn_types.nrqba",
                 "extern void function qsort(ptr void base, u64 n, u64 sz, ptr function cmp);\n"
                 "fn(int) -> int function make_adder(int n) {\n"
                 "  let fn(int) -> int cb = |x: int| -> int { return x + n; };\n"
                 "  return cb;\n"
                 "}\n"
                 "int function main() {\n"
                 "  var v = make_adder(5)(10);\n"
                 "  return v;\n"
                 "}");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();
  Parser parser(std::move(tokens), diag);
  auto program = parser.parse_program();

  ASSERT_FALSE(diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  ASSERT_EQ(program->functions().size(), 3u);
  // extern qsort has ptr function as 4th parameter
  ASSERT_TRUE(program->functions()[0]->parameters()[3].type.is_c_function_pointer());
  ASSERT_TRUE(program->functions()[0]->parameters()[3].type.element_type().is_any_function());
  // make_adder returns fn(int) -> int
  ASSERT_TRUE(program->functions()[1]->return_type().is_function());
  ASSERT_EQ(program->functions()[1]->return_type().function_parameters().size(), 1u);
  ASSERT_TRUE(program->functions()[1]->return_type().function_return_type().is_int());
  // main calls make_adder(5)(10) as an indirect call
  const auto& main_decl =
      static_cast<const VariableDeclarationStmt&>(*program->functions()[2]->body().statements()[0]);
  ASSERT_EQ(main_decl.initializer().kind(), Expr::Kind::Call);
  const auto& outer_call = static_cast<const CallExpr&>(main_decl.initializer());
  ASSERT_TRUE(outer_call.is_indirect_call());
  ASSERT_TRUE(outer_call.callee_expr() != nullptr);
}

TEST(ParserTest, GenericStructsAndPayloadEnumsParseCleanly) {
  DiagnosticEngine diag;
  SourceFile src("generics_adt.nrqba",
                 "struct Box<T> { T value; }\n"
                 "enum Option<T> { Some(T), None }\n"
                 "Option<Box<int>> function wrap(int x) {\n"
                 "  let Box<int> b = Box<int> { value: x };\n"
                 "  return Option<Box<int>>.Some(b);\n"
                 "}\n"
                 "int function main() {\n"
                 "  let o = wrap(42);\n"
                 "  switch (o) {\n"
                 "    case Option.Some(Box<int> inner): { return inner.value; }\n"
                 "    case Option.None: { return 0; }\n"
                 "  }\n"
                 "}");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();
  Parser parser(std::move(tokens), diag);
  auto program = parser.parse_program();

  ASSERT_FALSE(diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  ASSERT_EQ(program->structs().size(), 1u);
  ASSERT_EQ(program->structs()[0]->type_parameters().size(), 1u);
  ASSERT_EQ(program->structs()[0]->type_parameters()[0], "T");
  ASSERT_EQ(program->enums().size(), 1u);
  ASSERT_EQ(program->enums()[0]->type_parameters().size(), 1u);
  ASSERT_TRUE(program->enums()[0]->has_payload_variants());
  ASSERT_TRUE(program->enums()[0]->enumerators()[0].has_payload);
  ASSERT_FALSE(program->enums()[0]->enumerators()[1].has_payload);

  const auto& wrap_fn = *program->functions()[0];
  ASSERT_TRUE(wrap_fn.return_type().has_type_arguments());
  ASSERT_EQ(wrap_fn.return_type().generic_base_name(), "Option");
  ASSERT_TRUE(wrap_fn.return_type().type_arguments()[0].has_type_arguments());
  ASSERT_EQ(wrap_fn.return_type().type_arguments()[0].generic_base_name(), "Box");

  const auto& sw = static_cast<const SwitchStmt&>(*program->functions()[1]->body().statements()[1]);
  ASSERT_EQ(sw.cases().size(), 2u);
  ASSERT_TRUE(sw.cases()[0].pattern != nullptr);
  ASSERT_EQ(sw.cases()[0].pattern->kind, PatternKind::Variant);
  ASSERT_EQ(sw.cases()[0].pattern->pattern_enum_name, "Option");
  ASSERT_EQ(sw.cases()[0].pattern->pattern_variant_name, "Some");
  ASSERT_EQ(sw.cases()[0].pattern->elements.size(), 1u);
  ASSERT_EQ(sw.cases()[0].pattern->elements[0]->kind, PatternKind::Binding);
  ASSERT_TRUE(sw.cases()[0].pattern->elements[0]->binding.has_explicit_type);
  ASSERT_EQ(sw.cases()[0].pattern->elements[0]->binding.name, "inner");
  // A unit variant without parentheses parses as a label and is resolved to a
  // variant pattern by Sema against the subject type.
  ASSERT_TRUE(sw.cases()[1].pattern != nullptr);
  ASSERT_EQ(sw.cases()[1].pattern->kind, PatternKind::Literal);
  ASSERT_TRUE(sw.cases()[1].pattern->literal_expr != nullptr);
  ASSERT_EQ(sw.cases()[1].pattern->literal_expr->kind(),
            Expr::Kind::MemberAccess);
  const auto& none = static_cast<const MemberAccessExpr&>(
      *sw.cases()[1].pattern->literal_expr);
  ASSERT_EQ(none.base().kind(), Expr::Kind::Name);
  ASSERT_EQ(static_cast<const NameExpr&>(none.base()).name(), "Option");
  ASSERT_EQ(none.member(), "None");
}

// Nested generics close with the lexer's single `>>` token. Splitting it in the
// parser must not reallocate the token vector: parse_function() holds references
// into that vector across the return type and the body, so insertion would leave
// them dangling. The closers here appear in a return type, a parameter and an
// initializer, and the resulting types must still be read back correctly.
TEST(ParserTest, NestedGenericClosersDoNotInvalidateParserReferences) {
  DiagnosticEngine diag;
  SourceFile src(
      "nested_generics.nrqba",
      "struct Box<T> { T value; }\n"
      "struct Pair<A, B> { A first; B second; }\n"
      "Box<Pair<int, Box<int>>> function wrap(Box<Pair<int, Box<int>>> x) {\n"
      "  var nested = Box<Pair<int, Box<int>>> { value: x.value };\n"
      "  return nested;\n"
      "}\n"
      "int function main() {\n"
      "  return 0;\n"
      "}");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();
  Parser parser(std::move(tokens), diag);
  auto program = parser.parse_program();

  ASSERT_FALSE(diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  ASSERT_EQ(program->functions().size(), 2u);

  const auto& wrap_fn = *program->functions()[0];
  ASSERT_EQ(wrap_fn.name(), "wrap");
  const Type& return_type = wrap_fn.return_type();
  ASSERT_TRUE(return_type.has_type_arguments());
  ASSERT_EQ(return_type.generic_base_name(), "Box");
  ASSERT_EQ(return_type.type_arguments().size(), 1u);
  const Type& pair_type = return_type.type_arguments()[0];
  ASSERT_TRUE(pair_type.has_type_arguments());
  ASSERT_EQ(pair_type.generic_base_name(), "Pair");
  ASSERT_EQ(pair_type.type_arguments().size(), 2u);
  ASSERT_TRUE(pair_type.type_arguments()[0].is_int());
  ASSERT_TRUE(pair_type.type_arguments()[1].has_type_arguments());
  ASSERT_EQ(pair_type.type_arguments()[1].generic_base_name(), "Box");

  const auto& parameter = wrap_fn.parameters()[0];
  ASSERT_EQ(parameter.name, "x");
  ASSERT_TRUE(parameter.type.has_type_arguments());
  ASSERT_EQ(parameter.type.generic_base_name(), "Box");
  ASSERT_EQ(parameter.type.type_arguments()[0].generic_base_name(), "Pair");

  const auto& declaration =
      static_cast<const VariableDeclarationStmt&>(*wrap_fn.body().statements()[0]);
  ASSERT_EQ(declaration.initializer().kind(), Expr::Kind::StructInit);
  const auto& init = static_cast<const StructInitExpr&>(declaration.initializer());
  ASSERT_EQ(init.struct_name(), "Box");
  ASSERT_EQ(init.type_arguments().size(), 1u);
  ASSERT_EQ(init.type_arguments()[0].generic_base_name(), "Pair");
}

TEST(ParserTest, CastStarIsMultiplicationAndExponentiationBindsToTheCast) {
  DiagnosticEngine diag;
  SourceFile src("cast_star.nrqba",
                 "int function main() {\n"
                 "  var x = 3;\n"
                 "  var multiplied = x as int * 2;\n"
                 "  var squared = x as int ** 2;\n"
                 "  var pointer = x as int*;\n"
                 "  return 0;\n"
                 "}");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();
  Parser parser(std::move(tokens), diag);
  auto program = parser.parse_program();

  ASSERT_FALSE(diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  const BlockStmt& body = program->functions()[0]->body();

  const auto& multiplied =
      static_cast<const VariableDeclarationStmt&>(*body.statements()[1]);
  ASSERT_EQ(multiplied.initializer().kind(), Expr::Kind::Binary);
  const auto& product = static_cast<const BinaryExpr&>(multiplied.initializer());
  ASSERT_EQ(product.op(), BinaryOp::Multiply);
  ASSERT_EQ(product.lhs().kind(), Expr::Kind::Cast);
  ASSERT_TRUE(static_cast<const CastExpr&>(product.lhs()).target_type().is_int());
  ASSERT_EQ(product.rhs().kind(), Expr::Kind::IntegerLiteral);

  const auto& squared =
      static_cast<const VariableDeclarationStmt&>(*body.statements()[2]);
  ASSERT_EQ(squared.initializer().kind(), Expr::Kind::Binary);
  const auto& power = static_cast<const BinaryExpr&>(squared.initializer());
  ASSERT_EQ(power.op(), BinaryOp::Exponentiate);
  ASSERT_EQ(power.lhs().kind(), Expr::Kind::Cast);
  ASSERT_TRUE(static_cast<const CastExpr&>(power.lhs()).target_type().is_int());

  // With no operand after the star, the legacy `T*` suffix still names a
  // pointer cast.
  const auto& pointer =
      static_cast<const VariableDeclarationStmt&>(*body.statements()[3]);
  ASSERT_EQ(pointer.initializer().kind(), Expr::Kind::Cast);
  ASSERT_TRUE(
      static_cast<const CastExpr&>(pointer.initializer()).target_type().is_pointer());
}

TEST(ParserTest, QuestionDisambiguatesPropagationFromNestedConditionals) {
  DiagnosticEngine diag;
  SourceFile src("question.nrqba",
                 "int function main() {\n"
                 "  var flag = true;\n"
                 "  var a = 1;\n"
                 "  var b = 2;\n"
                 "  var c = 3;\n"
                 "  var branch = flag ? step()? + 1 : 2;\n"
                 "  var nested = a? ? b : c;\n"
                 "  switch (a) {\n"
                 "    case step()? + 1: { return 1; }\n"
                 "    default: { return 0; }\n"
                 "  }\n"
                 "}");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();
  Parser parser(std::move(tokens), diag);
  auto program = parser.parse_program();

  ASSERT_FALSE(diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  const BlockStmt& body = program->functions()[0]->body();

  // `flag ? step()? + 1 : 2`: the inner `?` propagates and `+ 1` applies to its
  // result, so the true branch is an addition whose left side is the
  // propagation call.
  const auto& branch =
      static_cast<const VariableDeclarationStmt&>(*body.statements()[4]);
  ASSERT_EQ(branch.initializer().kind(), Expr::Kind::Conditional);
  const auto& conditional = static_cast<const ConditionalExpr&>(branch.initializer());
  ASSERT_EQ(conditional.then_value().kind(), Expr::Kind::Binary);
  const auto& sum = static_cast<const BinaryExpr&>(conditional.then_value());
  ASSERT_EQ(sum.op(), BinaryOp::Add);
  ASSERT_EQ(sum.lhs().kind(), Expr::Kind::Call);
  ASSERT_EQ(static_cast<const CallExpr&>(sum.lhs()).callee(), "result.propagate");
  ASSERT_EQ(conditional.else_value().kind(), Expr::Kind::IntegerLiteral);

  // `a? ? b : c`: the first `?` propagates, the second opens the conditional.
  const auto& nested =
      static_cast<const VariableDeclarationStmt&>(*body.statements()[5]);
  ASSERT_EQ(nested.initializer().kind(), Expr::Kind::Conditional);
  const auto& inner = static_cast<const ConditionalExpr&>(nested.initializer());
  ASSERT_EQ(inner.condition().kind(), Expr::Kind::Call);
  ASSERT_EQ(static_cast<const CallExpr&>(inner.condition()).callee(),
            "result.propagate");
  ASSERT_EQ(inner.else_value().kind(), Expr::Kind::Name);

  // `case step()? + 1:` keeps the case's own colon for the arm; the `?` still
  // propagates instead of claiming it.
  const auto& switch_stmt = static_cast<const SwitchStmt&>(*body.statements()[6]);
  ASSERT_EQ(switch_stmt.cases().size(), 2u);
  ASSERT_TRUE(switch_stmt.cases()[0].pattern != nullptr);
  ASSERT_EQ(switch_stmt.cases()[0].pattern->kind, PatternKind::Literal);
  ASSERT_TRUE(switch_stmt.cases()[0].pattern->literal_expr != nullptr);
  ASSERT_EQ(switch_stmt.cases()[0].pattern->literal_expr->kind(), Expr::Kind::Binary);
  const auto& label = static_cast<const BinaryExpr&>(*switch_stmt.cases()[0].pattern->literal_expr);
  ASSERT_EQ(label.op(), BinaryOp::Add);
  ASSERT_EQ(label.lhs().kind(), Expr::Kind::Call);
  ASSERT_EQ(static_cast<const CallExpr&>(label.lhs()).callee(), "result.propagate");
}

TEST(ParserTest, PropagateParsesAsPrefixUnaryAndKeepsPostfixQuestion) {
  DiagnosticEngine diag;
  SourceFile src("propagate.nrqba",
                 "int function main() {\n"
                 "  let int added = propagate load() + 1;\n"
                 "  var bound = propagate pending;\n"
                 "  let int maybe = propagate find();\n"
                 "  let int old = load()?;\n"
                 "  return added;\n"
                 "}\n");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();
  Parser parser(std::move(tokens), diag);
  auto program = parser.parse_program();

  ASSERT_FALSE(diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  const BlockStmt& body = program->functions()[0]->body();

  // `propagate load() + 1` binds like a prefix operator: the addition's left
  // operand is the propagation, not the whole sum.
  const auto& added =
      static_cast<const VariableDeclarationStmt&>(*body.statements()[0]);
  ASSERT_EQ(added.initializer().kind(), Expr::Kind::Binary);
  const auto& sum = static_cast<const BinaryExpr&>(added.initializer());
  ASSERT_EQ(sum.op(), BinaryOp::Add);
  ASSERT_EQ(sum.lhs().kind(), Expr::Kind::Propagate);
  const auto& propagated = static_cast<const PropagateExpr&>(sum.lhs());
  ASSERT_EQ(propagated.operand().kind(), Expr::Kind::Call);
  ASSERT_EQ(static_cast<const CallExpr&>(propagated.operand()).callee(), "load");
  ASSERT_EQ(sum.rhs().kind(), Expr::Kind::IntegerLiteral);

  const auto& bound =
      static_cast<const VariableDeclarationStmt&>(*body.statements()[1]);
  ASSERT_EQ(bound.initializer().kind(), Expr::Kind::Propagate);
  ASSERT_EQ(static_cast<const PropagateExpr&>(bound.initializer()).operand().kind(),
            Expr::Kind::Name);

  const auto& maybe =
      static_cast<const VariableDeclarationStmt&>(*body.statements()[2]);
  ASSERT_EQ(maybe.initializer().kind(), Expr::Kind::Propagate);
  ASSERT_EQ(static_cast<const PropagateExpr&>(maybe.initializer()).operand().kind(),
            Expr::Kind::Call);

  // Existing postfix `?` retains its internal result.propagate call shape.
  const auto& old =
      static_cast<const VariableDeclarationStmt&>(*body.statements()[3]);
  ASSERT_EQ(old.initializer().kind(), Expr::Kind::Call);
  ASSERT_EQ(static_cast<const CallExpr&>(old.initializer()).callee(),
            "result.propagate");
}

TEST(ParserTest, PropagateIsAReservedKeyword) {
  DiagnosticEngine diag;
  SourceFile src("propagate_identifier.nrqba",
                 "int function main() {\n"
                 "  var propagate = 1;\n"
                 "  return propagate;\n"
                 "}\n");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();
  Parser parser(std::move(tokens), diag);
  parser.parse_program();
  ASSERT_TRUE(diag.has_errors());
}

TEST(ParserTest, ComparisonArgumentsAreNotReadAsGenericCallTypeArguments) {
  DiagnosticEngine diag;
  SourceFile src("generic_lookahead.nrqba",
                 "int function main() {\n"
                 "  var a = 1;\n"
                 "  var b = 2;\n"
                 "  var c = 3;\n"
                 "  var d = 4;\n"
                 "  var compared = compare(a < b, c > (d));\n"
                 "  var generic = identity<int>(a);\n"
                 "  return 0;\n"
                 "}");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();
  Parser parser(std::move(tokens), diag);
  auto program = parser.parse_program();

  ASSERT_FALSE(diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  const BlockStmt& body = program->functions()[0]->body();

  const auto& compared =
      static_cast<const VariableDeclarationStmt&>(*body.statements()[4]);
  ASSERT_EQ(compared.initializer().kind(), Expr::Kind::Call);
  const auto& call = static_cast<const CallExpr&>(compared.initializer());
  ASSERT_EQ(call.callee(), "compare");
  ASSERT_EQ(call.arguments().size(), 2u);
  ASSERT_EQ(call.arguments()[0]->kind(), Expr::Kind::Binary);
  ASSERT_EQ(static_cast<const BinaryExpr&>(*call.arguments()[0]).op(),
            BinaryOp::Less);
  ASSERT_EQ(call.arguments()[1]->kind(), Expr::Kind::Binary);
  ASSERT_EQ(static_cast<const BinaryExpr&>(*call.arguments()[1]).op(),
            BinaryOp::Greater);
  ASSERT_TRUE(call.type_arguments().empty());

  // A name with no space keeps the type-argument reading.
  const auto& generic =
      static_cast<const VariableDeclarationStmt&>(*body.statements()[5]);
  ASSERT_EQ(generic.initializer().kind(), Expr::Kind::Call);
  const auto& generic_call = static_cast<const CallExpr&>(generic.initializer());
  ASSERT_EQ(generic_call.callee(), "identity");
  ASSERT_EQ(generic_call.type_arguments().size(), 1u);
}

TEST(ParserTest, TypeFirstForLoopAndPointerDeclarationsParse) {
  DiagnosticEngine diag;
  SourceFile src("type_first.nrqba",
                 "int function main() {\n"
                 "  var x = 2;\n"
                 "  var y = 3;\n"
                 "  x * y;\n"
                 "  Node* p = null;\n"
                 "  for (int i = 0; i < 3; i += 1) { }\n"
                 "  return 0;\n"
                 "}");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();
  Parser parser(std::move(tokens), diag);
  auto program = parser.parse_program();

  ASSERT_FALSE(diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  const BlockStmt& body = program->functions()[0]->body();

  // A multiplication expression statement stays an expression; only a
  // following initializer makes the star part of a declared pointer type.
  const auto& product = static_cast<const ExprStmt&>(*body.statements()[2]);
  ASSERT_EQ(product.expr().kind(), Expr::Kind::Binary);
  ASSERT_EQ(static_cast<const BinaryExpr&>(product.expr()).op(),
            BinaryOp::Multiply);

  const auto& pointer =
      static_cast<const VariableDeclarationStmt&>(*body.statements()[3]);
  ASSERT_EQ(pointer.name(), "p");
  ASSERT_TRUE(pointer.has_annotation());
  ASSERT_TRUE(pointer.annotation().is_pointer());

  // `for (int i = 0; ...)` is the same type-first declaration a statement
  // allows, so the loop initializer is a variable declaration rather than an
  // expression starting with the type name.
  const auto& loop = static_cast<const ForStmt&>(*body.statements()[4]);
  ASSERT_TRUE(loop.has_initializer());
  ASSERT_EQ(loop.initializer()->kind(), Stmt::Kind::VariableDeclaration);
  const auto& counter =
      static_cast<const VariableDeclarationStmt&>(*loop.initializer());
  ASSERT_EQ(counter.name(), "i");
  ASSERT_TRUE(counter.annotation().is_int());
  ASSERT_TRUE(loop.has_condition());
  ASSERT_TRUE(loop.has_step());
}

TEST(ParserTest, OwnedPointerWithoutResourceDomainParsesInSignatures) {
  DiagnosticEngine diag;
  SourceFile src("owned_ptr.nrqba",
                 "owned ptr int function make() {\n"
                 "  return null;\n"
                 "}\n"
                 "int function consume(owned ptr int value) {\n"
                 "  return 0;\n"
                 "}\n"
                 "int function main() {\n"
                 "  return 0;\n"
                 "}");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();
  Parser parser(std::move(tokens), diag);
  auto program = parser.parse_program();

  ASSERT_FALSE(diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  ASSERT_EQ(program->functions().size(), 3u);

  // The return type keeps the owned pointer instead of degrading to a bare
  // pointer with an empty resource domain qualifier.
  const auto& make = *program->functions()[0];
  ASSERT_TRUE(make.return_type().is_owned_pointer());
  ASSERT_TRUE(make.return_resource_domain().empty());

  const auto& consume = *program->functions()[1];
  ASSERT_EQ(consume.parameters().size(), 1u);
  ASSERT_TRUE(consume.parameters()[0].type.is_owned_pointer());
  ASSERT_TRUE(consume.parameters()[0].resource_domain.empty());
}

TEST(ParserTest, DeeplyNestedExpressionsStopAtTheRecursionBound) {
  string source = "int function main() {\n  return ";
  const int depth = 2000;
  source.append(static_cast<size_t>(depth), '(');
  source += "1";
  source.append(static_cast<size_t>(depth), ')');
  source += ";\n}";

  DiagnosticEngine diag;
  SourceFile src("deep.nrqba", source);
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();
  Parser parser(std::move(tokens), diag);
  auto program = parser.parse_program();

  // The bound turns what used to be a stack overflow into a diagnostic.
  ASSERT_TRUE(diag.has_errors());
  bool saw_limit = false;
  for (const auto& diagnostic : diag.diagnostics()) {
    if (diagnostic.code == diag::kParseNestingLimit) saw_limit = true;
  }
  ASSERT_TRUE(saw_limit);
}

TEST(ParserTest, ExternCallingConventionsParse) {
  DiagnosticEngine diag;
  SourceFile src(
      "extern_cc.nrqba",
      "extern \"C\" __stdcall ptr byte function GetStdHandle(int32 h);\n"
      "extern \"C\" __cdecl int32 function printf(ptr byte fmt, ...);\n"
      "extern \"C\" int32 __stdcall function CloseHandle(ptr byte h);\n"
      "extern \"C\" void function __fastcall FastHook(int32 x);\n"
      "extern \"stdcall\" void function Sleep(uint32 ms);\n"
      "extern \"cdecl\" int32 function puts(ptr byte s);\n"
      "extern \"system\" uint32 function GetLastError();\n"
      "extern \"win64\" int64 function Win64Op(int64 a);\n"
      "int function main() { return 0; }");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();
  Parser parser(std::move(tokens), diag);
  auto program = parser.parse_program();

  ASSERT_FALSE(diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  ASSERT_EQ(program->functions().size(), 9u);
  ASSERT_EQ(program->functions()[0]->calling_convention(), CallingConvention::StdCall);
  ASSERT_EQ(program->functions()[1]->calling_convention(), CallingConvention::Cdecl);
  ASSERT_TRUE(program->functions()[1]->is_variadic());
  ASSERT_EQ(program->functions()[2]->calling_convention(), CallingConvention::StdCall);
  ASSERT_EQ(program->functions()[3]->calling_convention(), CallingConvention::FastCall);
  ASSERT_EQ(program->functions()[4]->calling_convention(), CallingConvention::StdCall);
  ASSERT_EQ(program->functions()[5]->calling_convention(), CallingConvention::Cdecl);
  ASSERT_EQ(program->functions()[6]->calling_convention(), CallingConvention::StdCall);
  ASSERT_EQ(program->functions()[7]->calling_convention(), CallingConvention::Win64);
}

TEST(ParserTest, ExternRejectsConflictingAndVariadicStdcall) {
  {
    DiagnosticEngine diag;
    SourceFile src("bad_var_stdcall.nrqba",
                   "extern \"C\" __stdcall int32 function bad(ptr byte fmt, ...);\n"
                   "int function main() { return 0; }");
    Lexer lexer(src, diag);
    auto tokens = lexer.tokenize();
    Parser parser(std::move(tokens), diag);
    parser.parse_program();
    ASSERT_TRUE(diag.has_errors());
  }
  {
    DiagnosticEngine diag;
    SourceFile src("dup_cc.nrqba",
                   "extern \"stdcall\" __cdecl void function dup();\n"
                   "int function main() { return 0; }");
    Lexer lexer(src, diag);
    auto tokens = lexer.tokenize();
    Parser parser(std::move(tokens), diag);
    parser.parse_program();
    ASSERT_TRUE(diag.has_errors());
  }
}

TEST(ParserTest, DeeplyNestedBlocksStopAtTheRecursionBound) {
  string source = "int function main() {\n";
  for (int i = 0; i < 400; ++i) source += "{\n";
  source += "return 0;\n";
  for (int i = 0; i < 400; ++i) source += "}\n";
  source += "}\n";

  DiagnosticEngine diag;
  SourceFile src("deep_blocks.nrqba", source);
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();
  Parser parser(std::move(tokens), diag);
  auto program = parser.parse_program();

  // At the recursion bound parse_unary returns a placeholder without
  // consuming a token, so block loops must advance on their own or they spin
  // forever on the same token.
  ASSERT_TRUE(program != nullptr);
  ASSERT_TRUE(diag.has_errors());
  bool saw_limit = false;
  for (const auto& diagnostic : diag.diagnostics()) {
    if (diagnostic.code == diag::kParseNestingLimit) saw_limit = true;
  }
  ASSERT_TRUE(saw_limit);
}
