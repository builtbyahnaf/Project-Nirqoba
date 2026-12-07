"""Phase 10d patch 2: the parser side of `async`/`await` - accepting the keyword
and the expression, then lowering each `async` body into a state machine class
plus the constructor the call site still calls."""

import sys


def patch(path, edits):
    with open(path, "r", encoding="utf-8", newline="") as handle:
        text = handle.read()
    crlf = "\r\n" in text
    text = text.replace("\r\n", "\n")
    for old, new in edits:
        count = text.count(old)
        if count != 1:
            sys.exit(f"{path}: anchor found {count} times:\n{old[:200]}")
        text = text.replace(old, new)
    if crlf:
        text = text.replace("\n", "\r\n")
    with open(path, "w", encoding="utf-8", newline="") as handle:
        handle.write(text)
    print(f"patched {path} ({len(edits)} edits)")


patch("compiler/include/nirqoba/Frontend/Ast.h", [(
    """  const BlockStmt& body() const { return *body_; }
  const SourceLocation& location() const { return location_; }""",
    """  const BlockStmt& body() const { return *body_; }
  // The coroutine transform rewrites an `async` body in place, so it needs the
  // block it is replacing rather than a view of it.
  BlockStmt& body_ref() { return *body_; }
  const SourceLocation& location() const { return location_; }""",
)])

DESUGAR = r'''
namespace {

// ---------------------------------------------------------------- async/await

// A suspended function keeps its locals in the fields of a generated class. The
// two hidden fields are part of the shape a caller drives: `async_state` says
// where to resume and `async_result` holds what a finished machine produced.
constexpr const char* kAsyncStateField = "async_state";
constexpr const char* kAsyncResultField = "async_result";
constexpr long long kAsyncFinished = -1;

std::string async_state_machine_name(const std::string& function) {
  return "AsyncState_" + function;
}

std::string async_resume_label(long long suspension) {
  return "__async_resume_" + std::to_string(suspension);
}

// `self.<field>`: the machine field a hoisted binding became.
ExprPtr async_field(const SourceLocation& location, const std::string& field) {
  return std::make_unique<MemberAccessExpr>(
      location, std::make_unique<NameExpr>(location, "self"), field);
}

// The value a machine field holds before the body writes it. Every field is
// written when the machine is built, because an aggregate handed back by value
// has to be complete, and because a resume that skips code reading it must still
// see a defined value.
ExprPtr async_zero_value(const Type& type, const SourceLocation& location) {
  if (!type.is_valid()) return nullptr;
  if (type.is_bool()) return std::make_unique<BoolLiteralExpr>(location, false);
  if (type.is_float()) return std::make_unique<FloatLiteralExpr>(location, 0.0);
  if (type.is_integer()) return std::make_unique<IntegerLiteralExpr>(location, 0);
  if (type.is_pointer()) {
    return std::make_unique<IntegerLiteralExpr>(location, 0, std::string(),
                                                /*null_pointer=*/true);
  }
  if (type.is_string()) return std::make_unique<StringLiteralExpr>(location, "");
  return nullptr;
}

// Rewrites every reference to a binding the machine now owns into the field it
// became, so the body keeps reading and writing the names it was written with.
class AsyncBindingRewriter {
 public:
  explicit AsyncBindingRewriter(std::unordered_set<std::string> hoisted)
      : hoisted_(std::move(hoisted)) {}

  void rewrite_block(BlockStmt& block) {
    for (StmtPtr& statement : block.statements()) rewrite_statement(statement);
  }

  void rewrite_statement(StmtPtr& statement) {
    if (!statement) return;
    switch (statement->kind()) {
      case Stmt::Kind::Block:
        rewrite_block(static_cast<BlockStmt&>(*statement));
        return;
      case Stmt::Kind::VariableDeclaration:
        rewrite_expression(
            static_cast<VariableDeclarationStmt&>(*statement).initializer_ref());
        return;
      case Stmt::Kind::Assignment: {
        auto& assignment = static_cast<AssignmentStmt&>(*statement);
        rewrite_expression(assignment.target_ref());
        rewrite_expression(assignment.value_ref());
        return;
      }
      case Stmt::Kind::CompoundAssignment: {
        auto& assignment = static_cast<CompoundAssignmentStmt&>(*statement);
        rewrite_expression(assignment.target_ref());
        rewrite_expression(assignment.value_ref());
        return;
      }
      case Stmt::Kind::Destructuring:
        rewrite_expression(static_cast<DestructuringStmt&>(*statement).value_ref());
        return;
      case Stmt::Kind::If: {
        auto& branch = static_cast<IfStmt&>(*statement);
        rewrite_expression(branch.condition_ref());
        rewrite_block(*branch.then_branch_ref());
        rewrite_statement(branch.else_branch_ref());
        return;
      }
      case Stmt::Kind::While: {
        auto& loop = static_cast<WhileStmt&>(*statement);
        rewrite_expression(loop.condition_ref());
        rewrite_block(*loop.body_ref());
        return;
      }
      case Stmt::Kind::For: {
        auto& loop = static_cast<ForStmt&>(*statement);
        rewrite_statement(loop.initializer_ref());
        rewrite_expression(loop.condition_ref());
        rewrite_statement(loop.step_ref());
        rewrite_block(*loop.body_ref());
        return;
      }
      case Stmt::Kind::DoWhile: {
        auto& loop = static_cast<DoWhileStmt&>(*statement);
        rewrite_block(*loop.body_ref());
        rewrite_expression(loop.condition_ref());
        return;
      }
      case Stmt::Kind::Switch: {
        auto& selector = static_cast<SwitchStmt&>(*statement);
        rewrite_expression(selector.subject_ref());
        for (SwitchCase& arm : selector.cases()) {
          if (arm.label) rewrite_expression(arm.label);
          if (arm.body) rewrite_block(*arm.body);
        }
        return;
      }
      case Stmt::Kind::Label:
        rewrite_statement(static_cast<LabelStmt&>(*statement).body_ref());
        return;
      case Stmt::Kind::Return:
        rewrite_expression(static_cast<ReturnStmt&>(*statement).value_ref());
        return;
      case Stmt::Kind::DeferredCleanup:
        rewrite_expression(
            static_cast<DeferredCleanupStmt&>(*statement).expression_ref());
        return;
      case Stmt::Kind::Expression:
        rewrite_expression(static_cast<ExprStmt&>(*statement).expr_ref());
        return;
      case Stmt::Kind::Break:
      case Stmt::Kind::Continue:
      case Stmt::Kind::Goto:
        return;
    }
  }

  void rewrite_expression(ExprPtr& expression) {
    if (!expression) return;
    switch (expression->kind()) {
      case Expr::Kind::Name: {
        auto& name = static_cast<NameExpr&>(*expression);
        if (hoisted_.find(name.name()) == hoisted_.end()) return;
        expression = async_field(name.location(), name.name());
        return;
      }
      case Expr::Kind::Await:
        rewrite_expression(static_cast<AwaitExpr&>(*expression).operand_ref());
        return;
      case Expr::Kind::Unary:
        rewrite_expression(static_cast<UnaryExpr&>(*expression).operand_ref());
        return;
      case Expr::Kind::Binary: {
        auto& binary = static_cast<BinaryExpr&>(*expression);
        rewrite_expression(binary.lhs_ref());
        rewrite_expression(binary.rhs_ref());
        return;
      }
      case Expr::Kind::Conditional: {
        auto& conditional = static_cast<ConditionalExpr&>(*expression);
        rewrite_expression(conditional.condition_ref());
        rewrite_expression(conditional.then_ref());
        rewrite_expression(conditional.else_ref());
        return;
      }
      case Expr::Kind::Cast:
        rewrite_expression(static_cast<CastExpr&>(*expression).operand_ref());
        return;
      case Expr::Kind::Index: {
        auto& index = static_cast<IndexExpr&>(*expression);
        rewrite_expression(index.base_ref());
        rewrite_expression(index.index_ref());
        return;
      }
      case Expr::Kind::MemberAccess:
        rewrite_expression(static_cast<MemberAccessExpr&>(*expression).base_ref());
        return;
      case Expr::Kind::Call: {
        auto& call = static_cast<CallExpr&>(*expression);
        rewrite_expression(call.receiver_ref());
        for (ExprPtr& argument : call.arguments_mut()) rewrite_expression(argument);
        return;
      }
      case Expr::Kind::StructInit: {
        auto& init = static_cast<StructInitExpr&>(*expression);
        for (auto& field : init.field_inits_mut()) rewrite_expression(field.second);
        for (ExprPtr& positional : init.positional_inits_mut())
          rewrite_expression(positional);
        return;
      }
      case Expr::Kind::ArrayLiteral:
        for (ExprPtr& element :
             static_cast<ArrayLiteralExpr&>(*expression).elements_mut()) {
          rewrite_expression(element);
        }
        return;
      case Expr::Kind::TupleLiteral:
        for (ExprPtr& element :
             static_cast<TupleLiteralExpr&>(*expression).elements_mut()) {
          rewrite_expression(element);
        }
        return;
      case Expr::Kind::IntegerLiteral:
      case Expr::Kind::FloatLiteral:
      case Expr::Kind::CharLiteral:
      case Expr::Kind::StringLiteral:
      case Expr::Kind::BoolLiteral:
        return;
    }
  }

 private:
  std::unordered_set<std::string> hoisted_;
};

struct AsyncMachineField {
  std::string name;
  Type type;
  // The value the field starts with: the argument the parameter was passed, or
  // the zero of a local's type.
  ExprPtr initial;
};

ExprPtr async_finish_machine(const SourceLocation& location) {
  return std::make_unique<AssignmentStmt>(
      location, async_field(location, kAsyncStateField),
      std::make_unique<IntegerLiteralExpr>(location, kAsyncFinished));
}

// Lowers one `async` function into two ordinary declarations. The generated class
// is the machine: the hidden state, the parameters and every binding the body
// declares at its own level become fields, so they survive the return an `await`
// performs. The body itself becomes the machine's `resume` method, which opens
// with a `switch` on the saved state and one `goto` per suspension point. The
// function the program declared stays a factory: it builds the machine, stores the
// arguments in it and returns it by value.
void desugar_async_function(FunctionDecl& function, Program& program,
                            DiagnosticEngine& diagnostics) {
  if (!function.has_body()) return;
  const SourceLocation location = function.location();

  if (!function.parameters().empty() && function.parameters().front().name == "self") {
    diagnostics.error(diag::kAsyncUnsupported, location,
                      "'async' is not supported on class methods yet");
    return;
  }

  const Type result_type = function.return_type();
  const bool has_result = !result_type.is_void();
  bool supported = true;

  std::vector<AsyncMachineField> fields;
  std::unordered_set<std::string> hoisted;
  for (const Parameter& parameter : function.parameters()) {
    if (!async_zero_value(parameter.type, parameter.location)) {
      diagnostics.error(diag::kAsyncUnsupported, parameter.location,
                        "'async' cannot keep parameter '" + parameter.name +
                            "' of type '" + parameter.type.to_string() +
                            "' across an 'await'");
      supported = false;
      continue;
    }
    fields.push_back(AsyncMachineField{
        parameter.name, parameter.type,
        std::make_unique<NameExpr>(parameter.location, parameter.name)});
    hoisted.insert(parameter.name);
  }
  for (const StmtPtr& statement : function.body_ref().statements()) {
    if (!statement || statement->kind() != Stmt::Kind::VariableDeclaration) continue;
    const auto& declaration = static_cast<const VariableDeclarationStmt&>(*statement);
    if (!declaration.has_annotation() ||
        !async_zero_value(declaration.annotation(), declaration.location())) {
      diagnostics.error(
          diag::kAsyncUnsupported, declaration.location(),
          "'async' cannot keep '" + declaration.name() +
              "' across an 'await'; give the binding a scalar type annotation");
      supported = false;
      continue;
    }
    fields.push_back(AsyncMachineField{declaration.name(), declaration.annotation(),
                                       async_zero_value(declaration.annotation(),
                                                        declaration.location())});
    hoisted.insert(declaration.name());
  }
  if (has_result && !async_zero_value(result_type, location)) {
    diagnostics.error(diag::kAsyncUnsupported, location,
                      "'async' cannot hold a return value of type '" +
                          result_type.to_string() + "' in its state machine");
    supported = false;
  }
  if (!supported) return;

  // The body is about to be taken apart, so every name it mentions is replaced by
  // the machine field that now holds the binding.
  AsyncBindingRewriter(hoisted).rewrite_block(function.body_ref());

  BlockStmt& body = function.body_ref();
  std::vector<StmtPtr>& statements = body.statements();
  long long suspension_count = 0;
  for (const StmtPtr& statement : statements) {
    if (statement && statement->kind() == Stmt::Kind::Expression &&
        static_cast<const ExprStmt&>(*statement).expr().kind() == Expr::Kind::Await) {
      ++suspension_count;
    }
  }
  const bool ends_with_return =
      !statements.empty() && statements.back()->kind() == Stmt::Kind::Return;

  auto resume_body = std::make_unique<BlockStmt>(location);

  // Resumption dispatch: the state the machine saved names the point to continue
  // at, and every arm is that jump. State zero means "not started yet", so it
  // falls through the switch into the body.
  if (suspension_count > 0) {
    std::vector<SwitchCase> arms;
    for (long long suspension = 1; suspension <= suspension_count; ++suspension) {
      SwitchCase arm;
      arm.label = std::make_unique<IntegerLiteralExpr>(location, suspension);
      arm.body = std::make_unique<BlockStmt>(location);
      arm.body->statements().push_back(std::make_unique<GotoStmt>(
          location, async_resume_label(suspension)));
      arms.push_back(std::move(arm));
    }
    SwitchCase fallthrough;
    fallthrough.body = std::make_unique<BlockStmt>(location);
    arms.push_back(std::move(fallthrough));
    resume_body->statements().push_back(std::make_unique<SwitchStmt>(
        location, async_field(location, kAsyncStateField), std::move(arms)));
  }

  long long suspension = 0;
  for (StmtPtr& statement : statements) {
    if (!statement) continue;
    if (statement->kind() == Stmt::Kind::VariableDeclaration) {
      auto& declaration = static_cast<VariableDeclarationStmt&>(*statement);
      // A hoisted binding is a field now: its declaration becomes the store of its
      // initial value, at the point in the body where it was written.
      resume_body->statements().push_back(std::make_unique<AssignmentStmt>(
          declaration.location(),
          async_field(declaration.location(), declaration.name()),
          std::move(declaration.initializer_ref())));
      continue;
    }
    if (statement->kind() == Stmt::Kind::Return) {
      auto& returned = static_cast<ReturnStmt&>(*statement);
      if (returned.has_value() && has_result) {
        resume_body->statements().push_back(std::make_unique<AssignmentStmt>(
            returned.location(), async_field(returned.location(), kAsyncResultField),
            std::move(returned.value_ref())));
      }
      resume_body->statements().push_back(async_finish_machine(returned.location()));
      resume_body->statements().push_back(
          std::make_unique<ReturnStmt>(returned.location(), nullptr));
      continue;
    }
    if (statement->kind() == Stmt::Kind::Expression &&
        static_cast<const ExprStmt&>(*statement).expr().kind() == Expr::Kind::Await) {
      auto& expression_statement = static_cast<ExprStmt&>(*statement);
      auto& awaited = static_cast<AwaitExpr&>(*expression_statement.expr_ref());
      const SourceLocation where = awaited.location();
      // 1. Evaluate what was awaited, in the body's own order.
      if (awaited.operand().kind() == Expr::Kind::Call) {
        resume_body->statements().push_back(
            std::make_unique<ExprStmt>(where, std::move(awaited.operand_ref())));
      }
      // 2. Name the suspension point and give control back to the caller.
      ++suspension;
      resume_body->statements().push_back(std::make_unique<AssignmentStmt>(
          where, async_field(where, kAsyncStateField),
          std::make_unique<IntegerLiteralExpr>(where, suspension)));
      resume_body->statements().push_back(std::make_unique<ReturnStmt>(where, nullptr));
      // 3. The dispatch reaches this label when the machine is resumed.
      resume_body->statements().push_back(std::make_unique<LabelStmt>(
          where, async_resume_label(suspension), nullptr));
      continue;
    }
    resume_body->statements().push_back(std::move(statement));
  }
  // A body that runs off its end finishes the machine like a `return;` would.
  if (!ends_with_return) resume_body->statements().push_back(async_finish_machine(location));
  statements.clear();

  const std::string machine_name = async_state_machine_name(function.name());

  std::vector<Parameter> machine_fields;
  machine_fields.push_back(Parameter{kAsyncStateField, Type::int_type(), location});
  std::vector<std::pair<std::string, ExprPtr>> construction;
  construction.emplace_back(kAsyncStateField,
                            std::make_unique<IntegerLiteralExpr>(location, 0));
  for (AsyncMachineField& field : fields) {
    machine_fields.push_back(Parameter{field.name, field.type, location});
    construction.emplace_back(field.name, std::move(field.initial));
  }
  if (has_result) {
    machine_fields.push_back(Parameter{kAsyncResultField, result_type, location});
    construction.emplace_back(kAsyncResultField,
                              async_zero_value(result_type, location));
  }

  std::vector<std::unique_ptr<FunctionDecl>> methods;
  methods.push_back(std::make_unique<FunctionDecl>(
      Type::void_type(), "resume", std::vector<Parameter>{}, std::move(resume_body),
      location));
  auto machine = std::make_unique<ClassDecl>(machine_name, std::move(machine_fields),
                                             std::move(methods), location);
  // The method is flattened exactly as a declared one is: `resume` becomes
  // `AsyncState_<function>_resume(&machine)`.
  desugar_class_methods(*machine, program);

  // The declared function becomes the machine's constructor. Returning the
  // aggregate by value is a move, so the caller owns the state it drives.
  body.statements().push_back(std::make_unique<VariableDeclarationStmt>(
      location, BindingKind::Var, "machine", /*has_annotation=*/true,
      Type::struct_type(machine_name),
      std::make_unique<StructInitExpr>(location, machine_name, std::move(construction)),
      false));
  body.statements().push_back(std::make_unique<ReturnStmt>(
      location, std::make_unique<NameExpr>(location, "machine")));
  function.set_return_type(Type::struct_type(machine_name));
  // What is left is an ordinary factory; nothing may lower it as a coroutine.
  function.set_async(false);

  program.classes().push_back(std::move(machine));
}

void desugar_async_functions(Program& program, DiagnosticEngine& diagnostics) {
  // The transform appends functions (the resumption methods) and classes (the
  // machines) as it goes, so the declared functions are visited by index over the
  // count taken here, and each pointee stays valid as the vector grows.
  const std::size_t declared = program.functions().size();
  for (std::size_t index = 0; index < declared; ++index) {
    FunctionDecl& function = *program.functions()[index];
    if (!function.is_async()) continue;
    desugar_async_function(function, program, diagnostics);
  }
}

}  // namespace
'''

PARSER = "compiler/lib/Frontend/Parser.cpp"
edits = []

edits.append((
    """#include <algorithm>
#include <cstddef>
#include <utility>""",
    """#include <algorithm>
#include <cstddef>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>""",
))

# `async` and `await` are implemented now, so they are no longer gap keywords.
edits.append((
    """    case TokenKind::KwAsync:
    case TokenKind::KwAwait:
      return "Phase 10";
""",
    "",
))

edits.append((
    """    program.methods().push_back(Program::MethodLink{decl.name(), method_name, flattened});
  }
}
}  // namespace
""",
    """    program.methods().push_back(Program::MethodLink{decl.name(), method_name, flattened});
  }
}
""" + DESUGAR,
))

# A declaration may open with `async`.
edits.append((
    """        is_type_keyword(peek().kind) ||
        (check(TokenKind::Identifier) &&
         (peek(1).kind == TokenKind::KwFunction || pointer_return_type_ahead() ||""",
    """        check(TokenKind::KwAsync) || is_type_keyword(peek().kind) ||
        (check(TokenKind::Identifier) &&
         (peek(1).kind == TokenKind::KwFunction || pointer_return_type_ahead() ||""",
))

# The transform needs the whole program: the machines it adds are ordinary
# classes, and their `resume` methods ordinary methods.
edits.append((
    """  return program;
}

unique_ptr<ModuleDecl> Parser::parse_module() {""",
    """  desugar_async_functions(*program, diagnostics_);

  return program;
}

unique_ptr<ModuleDecl> Parser::parse_module() {""",
))

edits.append((
    """unique_ptr<FunctionDecl> Parser::parse_function(Visibility visibility, bool external,
                                               bool prototype) {
  if (external) advance();  // 'extern'""",
    """unique_ptr<FunctionDecl> Parser::parse_function(Visibility visibility, bool external,
                                               bool prototype) {
  if (external) advance();  // 'extern'
  // `async int function name(...)`: the keyword qualifies the declaration, while
  // the return type stays the value the body produces.
  const bool is_async = match(TokenKind::KwAsync);""",
))

edits.append((
    """  return make_unique<FunctionDecl>(return_type, name_token.text, move(parameters),
                                   move(body),
                                   type_token.location.is_valid() ? type_token.location
                                                                  : name_token.location,
                                   visibility, returns_shared, return_resource_domain,
                                   return_borrow_parameter, returns_mutable_borrow);
}""",
    """  auto declaration = make_unique<FunctionDecl>(
      return_type, name_token.text, move(parameters), move(body),
      type_token.location.is_valid() ? type_token.location : name_token.location,
      visibility, returns_shared, return_resource_domain, return_borrow_parameter,
      returns_mutable_borrow);
  declaration->set_async(is_async);
  return declaration;
}""",
))

# `await <expr>` binds like any other prefix operator.
edits.append((
    """ExprPtr Parser::parse_unary() {
  // `&` and `*` are unary only in prefix position;""",
    """ExprPtr Parser::parse_unary() {
  // `await <expr>` suspends the enclosing `async` function after the expression
  // has been evaluated; it binds like the other prefix operators.
  if (check(TokenKind::KwAwait)) {
    const Token op_tok = advance();
    return make_unique<AwaitExpr>(op_tok.location, parse_unary());
  }
  // `&` and `*` are unary only in prefix position;""",
))

patch(PARSER, edits)
