// NVE 1.202-beta capability unit tests: parser metadata for @capability and
// @requires annotations, malformed annotation rejection, and the NRQ4111
// advisory catalog entry.

#include "test_harness.h"

#include <memory>
#include <string>
#include <vector>

#include "nirqoba/Diagnostics/Diagnostic.h"
#include "nirqoba/Diagnostics/DiagnosticEngine.h"
#include "nirqoba/Frontend/Ast.h"
#include "nirqoba/Frontend/Lexer.h"
#include "nirqoba/Frontend/Parser.h"
#include "nirqoba/Frontend/SourceFile.h"

using namespace nirq;

namespace {

std::unique_ptr<Program> parse_source(const std::string& code,
                                      DiagnosticEngine& diag) {
  SourceFile source("capability_unit.nrqba", code);
  Lexer lexer(source, diag);
  Parser parser(lexer.tokenize(), diag);
  return parser.parse_program();
}

bool message_contains(const DiagnosticEngine& diag, const std::string& needle) {
  for (const Diagnostic& diagnostic : diag.diagnostics()) {
    if (diagnostic.message.find(needle) != std::string::npos) return true;
  }
  return false;
}

const FunctionDecl* find_function(const Program& program,
                                  const std::string& name) {
  for (const auto& function : program.functions()) {
    if (function && function->name() == name) return function.get();
  }
  return nullptr;
}

}  // namespace

TEST(NveCapability, AdvisoryCatalogEntry) {
  ASSERT_EQ(std::string(diag::kCapabilityViolation), std::string("NRQ3063"));
  const WarningDescriptor* descriptor =
      find_warning_descriptor(diag::kSecurityAdvisoryCapability);
  ASSERT_TRUE(descriptor != nullptr);
  ASSERT_TRUE(descriptor->security);
  ASSERT_TRUE(descriptor->level == WarningLevel::High);
  ASSERT_TRUE(!descriptor->summary.empty());
}

TEST(NveCapability, ModuleCeilingDeduplicatesAndRecordsLocation) {
  DiagnosticEngine diag;
  auto program = parse_source(
      "@capability(\"db.access\", \"db.access\", \"net.connect\")\n"
      "module main;\n"
      "int function main() { return 0; }\n",
      diag);
  ASSERT_TRUE(!diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  ASSERT_TRUE(program->has_capability_annotation());
  ASSERT_EQ(program->module_name(), std::string("main"));
  ASSERT_EQ(program->capability_ceiling().size(), std::size_t{2});
  ASSERT_EQ(program->capability_ceiling()[0], std::string("db.access"));
  ASSERT_EQ(program->capability_ceiling()[1], std::string("net.connect"));
  ASSERT_TRUE(program->capability_location().is_valid());
  ASSERT_EQ(program->capability_location().line, 1u);
}

TEST(NveCapability, FunctionRequiresAnnotationAndDeduplication) {
  DiagnosticEngine diag;
  auto program = parse_source(
      "@capability(\"db.access\")\n"
      "module main;\n"
      "\n"
      "@requires(\"db.access\", \"db.access\")\n"
      "int function work() { return 0; }\n"
      "int function main() { return work(); }\n",
      diag);
  ASSERT_TRUE(!diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  const FunctionDecl* work = find_function(*program, "work");
  ASSERT_TRUE(work != nullptr);
  ASSERT_TRUE(work->has_requires_annotation());
  ASSERT_EQ(work->requires_capabilities().size(), std::size_t{1});
  ASSERT_EQ(work->requires_capabilities()[0], std::string("db.access"));
  ASSERT_TRUE(work->requires_location().is_valid());
  ASSERT_EQ(work->requires_location().line, 4u);
  const FunctionDecl* main_function = find_function(*program, "main");
  ASSERT_TRUE(main_function != nullptr);
  ASSERT_TRUE(!main_function->has_requires_annotation());
}

TEST(NveCapability, ClassMethodRequiresAnnotation) {
  DiagnosticEngine diag;
  auto program = parse_source(
      "@capability(\"db.access\")\n"
      "module main;\n"
      "class Counter {\n"
      "    @requires(\"db.access\")\n"
      "    int function value() { return 7; }\n"
      "}\n"
      "int function main() { return 0; }\n",
      diag);
  ASSERT_TRUE(!diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  ASSERT_EQ(program->classes().size(), std::size_t{1});
  ASSERT_TRUE(!program->methods().empty());
  const FunctionDecl* method = program->methods()[0].declaration;
  ASSERT_TRUE(method != nullptr);
  ASSERT_TRUE(method->has_requires_annotation());
  ASSERT_EQ(method->requires_capabilities().size(), std::size_t{1});
  ASSERT_EQ(method->requires_capabilities()[0], std::string("db.access"));
}

TEST(NveCapability, RuntimeSugarDefaultsTtlAndMarksSyntheticCallee) {
  DiagnosticEngine diag;
  auto program = parse_source(
      "@capability(\"fs.read\")\n"
      "module main;\n"
      "int function main() {\n"
      "    var Capability tok = acquire(\"fs.read\");\n"
      "    let RuntimeCapability auth = capability.use runtime(tok, \"fs.read_text\", \"target.txt\");\n"
      "    return 0;\n"
      "}\n",
      diag);
  ASSERT_TRUE(!diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  const FunctionDecl* main_function = find_function(*program, "main");
  ASSERT_TRUE(main_function != nullptr);
  const BlockStmt& body = main_function->body();
  ASSERT_EQ(body.statements().size(), std::size_t{3});
  const auto& declaration =
      static_cast<const VariableDeclarationStmt&>(*body.statements()[1]);
  ASSERT_EQ(declaration.initializer().kind(), Expr::Kind::Call);
  const auto& call = static_cast<const CallExpr&>(declaration.initializer());
  ASSERT_EQ(call.callee(), std::string("capability.use_runtime"));
  ASSERT_TRUE(call.is_synthesized());
  ASSERT_EQ(call.arguments().size(), std::size_t{4});
  ASSERT_EQ(call.arguments()[0]->kind(), Expr::Kind::Name);
  ASSERT_EQ(static_cast<const NameExpr&>(*call.arguments()[0]).name(), "tok");
  ASSERT_EQ(static_cast<const StringLiteralExpr&>(*call.arguments()[1]).value(),
            std::string("fs.read_text"));
  ASSERT_EQ(static_cast<const StringLiteralExpr&>(*call.arguments()[2]).value(),
            std::string("target.txt"));
  ASSERT_EQ(call.arguments()[3]->kind(), Expr::Kind::Unary);
  const auto& negate = static_cast<const UnaryExpr&>(*call.arguments()[3]);
  ASSERT_EQ(negate.op(), UnaryOp::Negate);
  ASSERT_EQ(negate.operand().kind(), Expr::Kind::IntegerLiteral);
  const auto& one = static_cast<const IntegerLiteralExpr&>(negate.operand());
  ASSERT_EQ(one.value(), 1LL);
  ASSERT_EQ(one.suffix(), std::string("int64"));
}

TEST(NveCapability, RuntimeSugarPreservesExplicitTtl) {
  DiagnosticEngine diag;
  auto program = parse_source(
      "@capability(\"fs.read\")\n"
      "module main;\n"
      "int function main() {\n"
      "    var Capability tok = acquire(\"fs.read\");\n"
      "    let RuntimeCapability auth = capability.use runtime(tok, \"fs.read_text\", \"target.txt\", 250 as int64);\n"
      "    return 0;\n"
      "}\n",
      diag);
  ASSERT_TRUE(!diag.has_errors());
  ASSERT_TRUE(program != nullptr);
  const FunctionDecl* main_function = find_function(*program, "main");
  ASSERT_TRUE(main_function != nullptr);
  const BlockStmt& body = main_function->body();
  ASSERT_EQ(body.statements().size(), std::size_t{3});
  const auto& declaration =
      static_cast<const VariableDeclarationStmt&>(*body.statements()[1]);
  ASSERT_EQ(declaration.initializer().kind(), Expr::Kind::Call);
  const auto& call = static_cast<const CallExpr&>(declaration.initializer());
  ASSERT_EQ(call.callee(), std::string("capability.use_runtime"));
  ASSERT_TRUE(call.is_synthesized());
  ASSERT_EQ(call.arguments().size(), std::size_t{4});
  ASSERT_EQ(call.arguments()[3]->kind(), Expr::Kind::Cast);
  const auto& cast = static_cast<const CastExpr&>(*call.arguments()[3]);
  ASSERT_TRUE(cast.target_type().is_signed_integer());
  ASSERT_EQ(cast.target_type().bit_width(), 64);
  ASSERT_EQ(cast.operand().kind(), Expr::Kind::IntegerLiteral);
  ASSERT_EQ(static_cast<const IntegerLiteralExpr&>(cast.operand()).value(), 250LL);
}

TEST(NveCapability, RejectsMalformedCapabilityAnnotations) {
  {
    DiagnosticEngine diag;
    parse_source("@capability()\nmodule main;\n"
                 "int function main() { return 0; }\n",
                 diag);
    ASSERT_TRUE(diag.has_errors());
    ASSERT_TRUE(message_contains(diag, "expected at least one capability name"));
  }
  {
    DiagnosticEngine diag;
    parse_source("@capability(42)\nmodule main;\n"
                 "int function main() { return 0; }\n",
                 diag);
    ASSERT_TRUE(diag.has_errors());
    ASSERT_TRUE(message_contains(diag, "expected a string literal capability name"));
  }
  {
    DiagnosticEngine diag;
    parse_source("@requires(\"\")\nmodule main;\n"
                 "int function main() { return 0; }\n",
                 diag);
    ASSERT_TRUE(diag.has_errors());
    ASSERT_TRUE(message_contains(diag, "must not be empty"));
  }
}

TEST(NveCapability, RejectsAnnotationsOutsideAllowedPositions) {
  {
    // '@requires(...)' must annotate a function, not a struct.
    DiagnosticEngine diag;
    parse_source("module main;\n"
                 "@requires(\"db.access\")\n"
                 "struct S { int x; }\n"
                 "int function main() { return 0; }\n",
                 diag);
    ASSERT_TRUE(diag.has_errors());
    ASSERT_TRUE(message_contains(
        diag, "expected a function declaration after '@requires(...)'"));
  }
  {
    // '@capability(...)' must precede the first declaration.
    DiagnosticEngine diag;
    parse_source("module main;\n"
                 "int function main() { return 0; }\n"
                 "@capability(\"db.access\")\n",
                 diag);
    ASSERT_TRUE(diag.has_errors());
    ASSERT_TRUE(message_contains(
        diag, "'@capability(...)' must appear before the first declaration"));
  }
}
