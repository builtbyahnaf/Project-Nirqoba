"""Phase 10d patch 1: AST nodes for `async`/`await` plus the consumers that have
to learn about the new expression kind. Sources are CRLF on disk; every patch is
applied to an LF copy and written back with the original line endings."""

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


AST = "compiler/include/nirqoba/Frontend/Ast.h"
ast_edits = []

# 1. The new expression kind.
ast_edits.append((
    """    Cast,
    Conditional
  };""",
    """    Cast,
    Conditional,
    Await
  };""",
))

# 2. `AwaitExpr`, and the mutable accessors the coroutine transform needs to
#    reach the children of a conditional.
ast_edits.append((
    """  const Expr& condition() const { return *condition_; }
  const Expr& then_value() const { return *then_value_; }
  const Expr& else_value() const { return *else_value_; }

 private:
  ExprPtr condition_;
  ExprPtr then_value_;
  ExprPtr else_value_;
};
""",
    """  const Expr& condition() const { return *condition_; }
  const Expr& then_value() const { return *then_value_; }
  const Expr& else_value() const { return *else_value_; }
  ExprPtr& condition_ref() { return condition_; }
  ExprPtr& then_ref() { return then_value_; }
  ExprPtr& else_ref() { return else_value_; }

 private:
  ExprPtr condition_;
  ExprPtr then_value_;
  ExprPtr else_value_;
};

// `await <expr>` suspends the `async` function it appears in. The parser keeps it
// as a node: the coroutine transform turns each one into a state store, a return
// and the label control resumes at. An `await` that survives the transform is one
// no suspension point could be built for, which Sema reports.
class AwaitExpr : public Expr {
 public:
  AwaitExpr(SourceLocation location, ExprPtr operand)
      : Expr(Kind::Await, std::move(location)), operand_(std::move(operand)) {}
  const Expr& operand() const { return *operand_; }
  ExprPtr& operand_ref() { return operand_; }

 private:
  ExprPtr operand_;
};
""",
))

# 3. Mutable accessors. The coroutine transform rewrites a hoisted binding into the
#    state machine field it became, and it has to be able to replace a child node
#    in place to do it.
ast_edits.append((
    """  bool is_deref_access() const { return deref_access_; }
  void set_deref_access(bool deref = true) { deref_access_ = deref; }

 private:""",
    """  bool is_deref_access() const { return deref_access_; }
  void set_deref_access(bool deref = true) { deref_access_ = deref; }

  ExprPtr& base_ref() { return base_; }

 private:""",
))

ast_edits.append((
    """  const Expr& base() const { return *base_; }
  const Expr& index() const { return *index_; }

 private:""",
    """  const Expr& base() const { return *base_; }
  const Expr& index() const { return *index_; }
  ExprPtr& base_ref() { return base_; }
  ExprPtr& index_ref() { return index_; }

 private:""",
))

ast_edits.append((
    """      : Expr(Kind::ArrayLiteral, std::move(location)), elements_(std::move(elements)) {}
  const std::vector<ExprPtr>& elements() const { return elements_; }""",
    """      : Expr(Kind::ArrayLiteral, std::move(location)), elements_(std::move(elements)) {}
  const std::vector<ExprPtr>& elements() const { return elements_; }
  std::vector<ExprPtr>& elements_mut() { return elements_; }""",
))

ast_edits.append((
    """      : Expr(Kind::TupleLiteral, std::move(location)), elements_(std::move(elements)) {}
  const std::vector<ExprPtr>& elements() const { return elements_; }""",
    """      : Expr(Kind::TupleLiteral, std::move(location)), elements_(std::move(elements)) {}
  const std::vector<ExprPtr>& elements() const { return elements_; }
  std::vector<ExprPtr>& elements_mut() { return elements_; }""",
))

ast_edits.append((
    """  const std::vector<std::pair<std::string, ExprPtr>>& field_inits() const { return field_inits_; }
  const std::vector<ExprPtr>& positional_inits() const { return positional_inits_; }""",
    """  const std::vector<std::pair<std::string, ExprPtr>>& field_inits() const { return field_inits_; }
  const std::vector<ExprPtr>& positional_inits() const { return positional_inits_; }
  std::vector<std::pair<std::string, ExprPtr>>& field_inits_mut() { return field_inits_; }
  std::vector<ExprPtr>& positional_inits_mut() { return positional_inits_; }""",
))

ast_edits.append((
    """  const Expr* receiver() const { return receiver_.get(); }
  const std::string& callee() const { return callee_; }
  const std::vector<ExprPtr>& arguments() const { return arguments_; }""",
    """  const Expr* receiver() const { return receiver_.get(); }
  ExprPtr& receiver_ref() { return receiver_; }
  const std::string& callee() const { return callee_; }
  const std::vector<ExprPtr>& arguments() const { return arguments_; }
  std::vector<ExprPtr>& arguments_mut() { return arguments_; }""",
))

ast_edits.append((
    """  UnaryOp op() const { return op_; }
  const Expr& operand() const { return *operand_; }""",
    """  UnaryOp op() const { return op_; }
  const Expr& operand() const { return *operand_; }
  ExprPtr& operand_ref() { return operand_; }""",
))

ast_edits.append((
    """  BinaryOp op() const { return op_; }
  const Expr& lhs() const { return *lhs_; }
  const Expr& rhs() const { return *rhs_; }""",
    """  BinaryOp op() const { return op_; }
  const Expr& lhs() const { return *lhs_; }
  const Expr& rhs() const { return *rhs_; }
  ExprPtr& lhs_ref() { return lhs_; }
  ExprPtr& rhs_ref() { return rhs_; }""",
))

ast_edits.append((
    """  const Expr& operand() const { return *operand_; }
  Type target_type() const { return target_type_; }""",
    """  const Expr& operand() const { return *operand_; }
  ExprPtr& operand_ref() { return operand_; }
  Type target_type() const { return target_type_; }""",
))

ast_edits.append((
    """  const Expr& initializer() const { return *initializer_; }
  const std::string& cleanup_callee() const { return cleanup_callee_; }""",
    """  const Expr& initializer() const { return *initializer_; }
  ExprPtr& initializer_ref() { return initializer_; }
  const std::string& cleanup_callee() const { return cleanup_callee_; }""",
))

ast_edits.append((
    """  const std::vector<std::string>& names() const { return names_; }
  const Expr& value() const { return *value_; }""",
    """  const std::vector<std::string>& names() const { return names_; }
  const Expr& value() const { return *value_; }
  ExprPtr& value_ref() { return value_; }""",
))

ast_edits.append((
    """  const Expr& value() const { return *value_; }
  Expr& value() { return *value_; }
  const std::string& cleanup_callee() const { return cleanup_callee_; }""",
    """  const Expr& value() const { return *value_; }
  Expr& value() { return *value_; }
  ExprPtr& target_ref() { return target_; }
  ExprPtr& value_ref() { return value_; }
  const std::string& cleanup_callee() const { return cleanup_callee_; }""",
))

ast_edits.append((
    """  BinaryOp op() const { return op_; }
  const Expr& target() const { return *target_; }
  Expr& target() { return *target_; }
  const Expr& value() const { return *value_; }
  Expr& value() { return *value_; }

  bool is_simple_name() const""",
    """  BinaryOp op() const { return op_; }
  const Expr& target() const { return *target_; }
  Expr& target() { return *target_; }
  const Expr& value() const { return *value_; }
  Expr& value() { return *value_; }
  ExprPtr& target_ref() { return target_; }
  ExprPtr& value_ref() { return value_; }

  bool is_simple_name() const""",
))

ast_edits.append((
    """  const Expr& condition() const { return *condition_; }
  const BlockStmt& then_branch() const { return *then_branch_; }
  bool has_else() const { return else_branch_ != nullptr; }
  const Stmt* else_branch() const { return else_branch_.get(); }""",
    """  const Expr& condition() const { return *condition_; }
  const BlockStmt& then_branch() const { return *then_branch_; }
  bool has_else() const { return else_branch_ != nullptr; }
  const Stmt* else_branch() const { return else_branch_.get(); }
  ExprPtr& condition_ref() { return condition_; }
  std::unique_ptr<BlockStmt>& then_branch_ref() { return then_branch_; }
  StmtPtr& else_branch_ref() { return else_branch_; }""",
))

ast_edits.append((
    """      : Stmt(Kind::While, std::move(location)), condition_(std::move(condition)), body_(std::move(body)) {}
  const Expr& condition() const { return *condition_; }
  const BlockStmt& body() const { return *body_; }""",
    """      : Stmt(Kind::While, std::move(location)), condition_(std::move(condition)), body_(std::move(body)) {}
  const Expr& condition() const { return *condition_; }
  const BlockStmt& body() const { return *body_; }
  ExprPtr& condition_ref() { return condition_; }
  std::unique_ptr<BlockStmt>& body_ref() { return body_; }""",
))

ast_edits.append((
    """  bool has_step() const { return step_ != nullptr; }
  const Stmt* step() const { return step_.get(); }
  const BlockStmt& body() const { return *body_; }""",
    """  bool has_step() const { return step_ != nullptr; }
  const Stmt* step() const { return step_.get(); }
  const BlockStmt& body() const { return *body_; }
  StmtPtr& initializer_ref() { return initializer_; }
  ExprPtr& condition_ref() { return condition_; }
  StmtPtr& step_ref() { return step_; }
  std::unique_ptr<BlockStmt>& body_ref() { return body_; }""",
))

ast_edits.append((
    """  const BlockStmt& body() const { return *body_; }
  const Expr& condition() const { return *condition_; }

 private:
  std::unique_ptr<BlockStmt> body_;
  ExprPtr condition_;""",
    """  const BlockStmt& body() const { return *body_; }
  const Expr& condition() const { return *condition_; }
  std::unique_ptr<BlockStmt>& body_ref() { return body_; }
  ExprPtr& condition_ref() { return condition_; }

 private:
  std::unique_ptr<BlockStmt> body_;
  ExprPtr condition_;""",
))

ast_edits.append((
    """  const Expr& subject() const { return *subject_; }
  Expr& subject() { return *subject_; }""",
    """  const Expr& subject() const { return *subject_; }
  Expr& subject() { return *subject_; }
  ExprPtr& subject_ref() { return subject_; }""",
))

ast_edits.append((
    """  bool has_value() const { return value_ != nullptr; }
  const Expr* value() const { return value_.get(); }""",
    """  bool has_value() const { return value_ != nullptr; }
  const Expr* value() const { return value_.get(); }
  ExprPtr& value_ref() { return value_; }""",
))

ast_edits.append((
    """  const Expr& expression() const { return *expression_; }

 private:""",
    """  const Expr& expression() const { return *expression_; }
  ExprPtr& expression_ref() { return expression_; }

 private:""",
))

ast_edits.append((
    """      : Stmt(Kind::Expression, std::move(location)), expr_(std::move(expr)) {}
  const Expr& expr() const { return *expr_; }""",
    """      : Stmt(Kind::Expression, std::move(location)), expr_(std::move(expr)) {}
  const Expr& expr() const { return *expr_; }
  ExprPtr& expr_ref() { return expr_; }""",
))

ast_edits.append((
    """  const std::string& name() const { return name_; }
  const Stmt* body() const { return body_.get(); }""",
    """  const std::string& name() const { return name_; }
  const Stmt* body() const { return body_.get(); }
  StmtPtr& body_ref() { return body_; }""",
))

# 4. `async` is a property of the declaration, recorded when it is parsed.
ast_edits.append((
    """  bool is_external() const { return is_external_; }
  bool has_body() const { return body_ != nullptr; }""",
    """  bool is_external() const { return is_external_; }
  bool has_body() const { return body_ != nullptr; }
  // An `async` function is lowered into a state machine: the declaration records
  // the keyword, and the parser's coroutine transform rewrites the body.
  bool is_async() const { return is_async_; }
  void set_async(bool async = true) { is_async_ = async; }""",
))

ast_edits.append((
    """  bool returns_mutable_borrow_ = false;
  bool is_external_ = false;
};""",
    """  bool returns_mutable_borrow_ = false;
  bool is_external_ = false;
  bool is_async_ = false;
};""",
))

patch(AST, ast_edits)

patch("compiler/include/nirqoba/Diagnostics/Diagnostic.h", [(
    """// A `switch` over a closed value set - a `bool` or an enum - that leaves part of
// that set unhandled and has no `default` arm.
inline constexpr const char* kNonExhaustiveSwitch = "NRQ3037";""",
    """// A `switch` over a closed value set - a `bool` or an enum - that leaves part of
// that set unhandled and has no `default` arm.
inline constexpr const char* kNonExhaustiveSwitch = "NRQ3037";
// An `await` the coroutine transform could not turn into a suspension point: it is
// outside an `async` function, or nested where the state machine cannot resume.
inline constexpr const char* kInvalidAwait = "NRQ3038";
// An `async` body the MVP lowering does not support: a binding whose lifetime has
// to cross a suspension point but whose type cannot be stored in the machine, or
// an `async` declaration on a shape the transform does not cover.
inline constexpr const char* kAsyncUnsupported = "NRQ3039";""",
)])

# `async` and `await` are no longer reserved: the parser implements them.
patch("compiler/lib/Frontend/Token.cpp", [(
    """    case TokenKind::KwProtected:
    case TokenKind::KwAsync:
    case TokenKind::KwAwait:
    case TokenKind::KwFn:""",
    """    case TokenKind::KwProtected:
    case TokenKind::KwFn:""",
)])

patch("compiler/lib/Frontend/AstPrinter.cpp", [(
    """      case Expr::Kind::Cast: {
        const auto& cast = static_cast<const CastExpr&>(expr);""",
    """      case Expr::Kind::Await: {
        const auto& awaited = static_cast<const AwaitExpr&>(expr);
        return "await " + expression(awaited.operand());
      }
      case Expr::Kind::Cast: {
        const auto& cast = static_cast<const CastExpr&>(expr);""",
)])

patch("compiler/lib/Sema/TypeChecker.cpp", [(
    """    case Expr::Kind::Cast: {
      auto& cast = static_cast<CastExpr&>(expr);""",
    """    case Expr::Kind::Await: {
      // The parser's coroutine transform replaces every `await` it can lower with
      // a state store, a return and a resumption label. One that reaches the
      // checker is outside an `async` body or sits where no label can be reached.
      const auto& awaited = static_cast<const AwaitExpr&>(expr);
      diagnostics_.error(diag::kInvalidAwait, awaited.location(),
                         "'await' must be a standalone statement in the body of an "
                         "'async' function");
      check_expression(const_cast<Expr&>(awaited.operand()));
      type = Type::error();
      break;
    }
    case Expr::Kind::Cast: {
      auto& cast = static_cast<CastExpr&>(expr);""",
)])

patch("compiler/lib/TIR/Builder.cpp", [(
    """    case Expr::Kind::Cast: {
      const auto& cast = static_cast<const CastExpr&>(expr);""",
    """    case Expr::Kind::Await: {
      diagnostics_.error(kUnsupportedExpression, expr.location(),
                         "internal: 'await' reached lowering outside an async "
                         "state machine");
      return {};
    }
    case Expr::Kind::Cast: {
      const auto& cast = static_cast<const CastExpr&>(expr);""",
)])
