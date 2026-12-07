"""Add `await for` over streams and `with_timeout` regions (Phase 13).

Run from the repository root. Every anchor is exact and must match once.
"""
from __future__ import annotations

import pathlib
import sys

ROOT = pathlib.Path(".")


def patch(path: str, pairs: list[tuple[str, str]]) -> None:
    file = ROOT / path
    raw = file.read_bytes().decode("utf-8")
    crlf = "\r\n" in raw
    text = raw.replace("\r\n", "\n")
    for old, new in pairs:
        count = text.count(old)
        if count != 1:
            sys.exit(f"{path}: anchor matched {count} times:\n{old[:200]}")
        text = text.replace(old, new)
    if crlf:
        text = text.replace("\n", "\r\n")
    file.write_bytes(text.encode("utf-8"))
    print(f"patched {path}")


# ---------------------------------------------------------------- AST shapes
patch("compiler/include/nirqoba/Frontend/Ast.h", [
    ("    TaskScope,\n    Expression\n",
     "    TaskScope,\n    StreamFor,\n    Timeout,\n    Expression\n"),
    ("class ExprStmt : public Stmt {",
     """// `await for item in stream { ... }`. The stream operand is a name so the
// expansion can mention it twice without evaluating it twice.
class StreamForStmt : public Stmt {
 public:
  StreamForStmt(SourceLocation location, std::string item_name,
                SourceLocation item_location, std::string stream_name,
                std::unique_ptr<BlockStmt> body)
      : Stmt(Kind::StreamFor, std::move(location)),
        item_name_(std::move(item_name)),
        item_location_(std::move(item_location)),
        stream_name_(std::move(stream_name)),
        body_(std::move(body)) {}

  const std::string& item_name() const { return item_name_; }
  const SourceLocation& item_location() const { return item_location_; }
  const std::string& stream_name() const { return stream_name_; }
  const BlockStmt& body() const { return *body_; }
  std::unique_ptr<BlockStmt>& body_ref() { return body_; }

 private:
  std::string item_name_;
  SourceLocation item_location_;
  std::string stream_name_;
  std::unique_ptr<BlockStmt> body_;
};

// `with_timeout(milliseconds) { ... }`. Expiry cancels the enclosing task
// scope, so the region unwinds exactly like a cancelled coroutine.
class TimeoutStmt : public Stmt {
 public:
  TimeoutStmt(SourceLocation location, ExprPtr duration,
              std::unique_ptr<BlockStmt> body)
      : Stmt(Kind::Timeout, std::move(location)),
        duration_(std::move(duration)),
        body_(std::move(body)) {}

  const Expr& duration() const { return *duration_; }
  ExprPtr& duration_ref() { return duration_; }
  const BlockStmt& body() const { return *body_; }
  std::unique_ptr<BlockStmt>& body_ref() { return body_; }

 private:
  ExprPtr duration_;
  std::unique_ptr<BlockStmt> body_;
};

class ExprStmt : public Stmt {"""),
])

# -------------------------------------------------------------- parser shape
patch("compiler/lib/Frontend/Parser.cpp", [
    # Statement dispatch.
    ("  if (check(TokenKind::KwDo)) {\n    return parse_do_while();\n  }",
     """  if (check(TokenKind::KwAwait) && peek(1).kind == TokenKind::KwFor) {
    return parse_stream_for();
  }
  if (check(TokenKind::Identifier) && peek().text == "with_timeout" &&
      peek(1).kind == TokenKind::LParen) {
    return parse_with_timeout();
  }
  if (check(TokenKind::KwDo)) {
    return parse_do_while();
  }"""),
    # Parse functions, placed beside the other loop forms.
    ("StmtPtr Parser::parse_do_while() {",
     """StmtPtr Parser::parse_stream_for() {
  const Token await_token = advance();
  advance();  // `for`
  const bool parenthesised = match(TokenKind::LParen);
  Token item;
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), "'await for' expects the name of the element binding");
    item = peek();
  } else {
    item = advance();
  }
  if (!(check(TokenKind::Identifier) && peek().text == "in")) {
    error_at(peek(), "'await for' expects 'in' after the element binding");
  } else {
    advance();
  }
  // The operand must be a name: the expansion reads it more than once.
  Token stream;
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), "'await for' expects a stream variable after 'in'");
    stream = peek();
  } else {
    stream = advance();
    if (check(TokenKind::Dot)) {
      error_at(
          peek(),
          "'await for' iterates a stream variable; bind the stream to a local "
          "first");
    }
  }
  if (parenthesised) expect(TokenKind::RParen, "')' after the stream name");
  auto body = parse_block();
  return make_unique<StreamForStmt>(await_token.location, item.text,
                                    item.location, stream.text, move(body));
}

StmtPtr Parser::parse_with_timeout() {
  const Token keyword = advance();  // `with_timeout`
  expect(TokenKind::LParen, "'(' after 'with_timeout'");
  ExprPtr duration = parse_expression();
  expect(TokenKind::RParen, "')' after the timeout");
  auto body = parse_block();
  auto statement =
      make_unique<TimeoutStmt>(keyword.location, move(duration), move(body));
  return statement;
}

StmtPtr Parser::parse_do_while() {"""),
    # Binding rewriter: walk both new shapes.
    ("      case Stmt::Kind::TaskScope:\n        rewrite_block(*static_cast<TaskScopeStmt&>(*statement).body_ref());\n        return;",
     """      case Stmt::Kind::TaskScope:
        rewrite_block(*static_cast<TaskScopeStmt&>(*statement).body_ref());
        return;
      case Stmt::Kind::StreamFor:
        rewrite_block(*static_cast<StreamForStmt&>(*statement).body_ref());
        return;
      case Stmt::Kind::Timeout: {
        auto& region = static_cast<TimeoutStmt&>(*statement);
        rewrite_expression(region.duration_ref());
        rewrite_block(*region.body_ref());
        return;
      }"""),
    # Suspension rewriting: expand `await for`, descend into `with_timeout`.
    ("      if (statement->kind() == Stmt::Kind::For) {",
     """      if (statement->kind() == Stmt::Kind::StreamFor) {
        auto& loop = static_cast<StreamForStmt&>(*statement);
        const std::string state_field =
            "__stream_more_" + std::to_string(++stream_for_states);
        extra_fields.push_back(AsyncMachineField{
            state_field, Type::bool_type(),
            std::make_unique<BoolLiteralExpr>(where_of(loop), true)});
        // `self.__stream_more_N = true;`
        out.push_back(std::make_unique<AssignmentStmt>(
            loop.location(), async_field(loop.location(), state_field),
            std::make_unique<BoolLiteralExpr>(loop.location(), true)));
        // `while (self.__stream_more_N) { more = await stream.ready(s); ... }`
        auto body = std::make_unique<BlockStmt>(loop.location());
        std::vector<ExprPtr> ready_args;
        ready_args.push_back(std::make_unique<NameExpr>(
            loop.location(), loop.stream_name()));
        emit_await_suspension(
            body->statements(), loop.location(),
            std::make_unique<CallExpr>(loop.location(), "stream.ready",
                                       std::move(ready_args)),
            async_field(loop.location(), state_field), Type::bool_type());
        auto guarded = std::make_unique<BlockStmt>(loop.location());
        std::vector<ExprPtr> take_args;
        take_args.push_back(std::make_unique<NameExpr>(
            loop.location(), loop.stream_name()));
        guarded->statements().push_back(std::make_unique<VariableDeclarationStmt>(
            loop.item_location(), BindingKind::Let, loop.item_name(),
            /*has_annotation=*/false, Type::error(),
            std::make_unique<CallExpr>(loop.location(), "stream.take_value",
                                       std::move(take_args)),
            false));
        for (StmtPtr& child : loop.body_ref()->statements())
          guarded->statements().push_back(std::move(child));
        body->statements().push_back(std::make_unique<IfStmt>(
            loop.location(), async_field(loop.location(), state_field),
            std::move(guarded), nullptr));
        out.push_back(std::make_unique<WhileStmt>(
            loop.location(), async_field(loop.location(), state_field),
            std::move(body)));
        continue;
      }
      if (statement->kind() == Stmt::Kind::Timeout) {
        auto& region = static_cast<TimeoutStmt&>(*statement);
        auto new_body = std::make_unique<BlockStmt>(region.body().location());
        rewrite_statements(region.body_ref()->statements(),
                           new_body->statements(), /*top_level=*/false,
                           allow_suspend);
        region.body_ref() = std::move(new_body);
        out.push_back(std::move(statement));
        continue;
      }
      if (statement->kind() == Stmt::Kind::For) {"""),
    # Counter for the loop flags, beside the other expansion state.
    ("  long long suspension = 0;\n  std::vector<AsyncMachineField> extra_fields;",
     """  long long suspension = 0;
  long long stream_for_states = 0;
  const auto where_of = [](const Stmt& statement) { return statement.location(); };
  std::vector<AsyncMachineField> extra_fields;"""),
])

# Parser header.
patch("compiler/include/nirqoba/Frontend/Parser.h", [
    ("  std::unique_ptr<Stmt> parse_do_while();",
     "  std::unique_ptr<Stmt> parse_stream_for();\n  std::unique_ptr<Stmt> parse_with_timeout();\n  std::unique_ptr<Stmt> parse_do_while();"),
])

# ------------------------------------------------------------------ printing
patch("compiler/lib/Frontend/AstPrinter.cpp", [
    ("      case Stmt::Kind::While: {",
     """      case Stmt::Kind::StreamFor: {
        const auto& loop = static_cast<const StreamForStmt&>(statement);
        indent();
        out_ << "await for " << loop.item_name() << " in " << loop.stream_name()
             << "\\n";
        print_block(loop.body());
        return;
      }
      case Stmt::Kind::Timeout: {
        const auto& region = static_cast<const TimeoutStmt&>(statement);
        indent();
        out_ << "with_timeout(" << expression(region.duration()) << ")\\n";
        print_block(region.body());
        return;
      }
      case Stmt::Kind::While: {"""),
])

# ---------------------------------------------------------------------- Sema
patch("compiler/lib/Sema/TypeChecker.cpp", [
    ("    case Stmt::Kind::TaskScope:\n      return block_falls_through(static_cast<const TaskScopeStmt&>(stmt).body());",
     "    case Stmt::Kind::TaskScope:\n      return block_falls_through(static_cast<const TaskScopeStmt&>(stmt).body());\n    case Stmt::Kind::Timeout:\n      return block_falls_through(static_cast<const TimeoutStmt&>(stmt).body());"),
    ("    case Stmt::Kind::TaskScope:\n      check_task_scope(static_cast<TaskScopeStmt&>(statement));\n      return;",
     """    case Stmt::Kind::TaskScope:
      check_task_scope(static_cast<TaskScopeStmt&>(statement));
      return;
    case Stmt::Kind::StreamFor:
      check_stream_for(static_cast<StreamForStmt&>(statement));
      return;
    case Stmt::Kind::Timeout:
      check_timeout(static_cast<TimeoutStmt&>(statement));
      return;"""),
    ("    case Stmt::Kind::TaskScope:\n      collect_function_labels(static_cast<const TaskScopeStmt&>(statement).body());\n      return;",
     """    case Stmt::Kind::TaskScope:
      collect_function_labels(static_cast<const TaskScopeStmt&>(statement).body());
      return;
    case Stmt::Kind::StreamFor:
      collect_function_labels(static_cast<const StreamForStmt&>(statement).body());
      return;
    case Stmt::Kind::Timeout:
      collect_function_labels(static_cast<const TimeoutStmt&>(statement).body());
      return;"""),
    ("void TypeChecker::check_task_scope(TaskScopeStmt& statement) {\n  check_block(*statement.body_ref());\n}",
     """void TypeChecker::check_task_scope(TaskScopeStmt& statement) {
  check_block(*statement.body_ref());
}

void TypeChecker::check_stream_for(StreamForStmt& statement) {
  // The asynchronous desugaring replaces every `await for` of an async
  // function, so a surviving node is outside one.
  diagnostics_.error(diag::kInvalidAwait, statement.location(),
                     "'await for' is only available inside an async function");
  check_block(*statement.body_ref());
}

void TypeChecker::check_timeout(TimeoutStmt& statement) {
  const Type duration = check_expression(*statement.duration_ref());
  if (duration.is_valid() && !duration.is_integer()) {
    diagnostics_.error(
        diag::kTypeMismatch, statement.duration().location(),
        "'with_timeout' expects an integer number of milliseconds, found '" +
            duration.to_string() + "'");
  }
  check_block(*statement.body_ref());
}"""),
    # `stream.take_value` completes the iteration protocol.
    ('  if (call.callee() == "channel.try_send") {',
     '''  if (call.callee() == "stream.take_value") {
    if (call.arguments().size() != 1) {
      diagnostics_.error(diag::kPrintArity, call.location(),
                         "'stream.take_value' takes one stream handle");
      for (const ExprPtr& argument : call.arguments())
        check_expression(const_cast<Expr&>(*argument));
      return Type::error();
    }
    const Type handle = check_handle_argument(0, false, true, false, false);
    if (handle.is_error()) return Type::error();
    return handle.message_type();
  }
  if (call.callee() == "channel.try_send") {'''),
])

patch("compiler/include/nirqoba/Sema/TypeChecker.h", [
    ("  void check_task_scope(TaskScopeStmt& statement);",
     "  void check_task_scope(TaskScopeStmt& statement);\n  void check_stream_for(StreamForStmt& statement);\n  void check_timeout(TimeoutStmt& statement);"),
])

# ----------------------------------------------------------------------- TIR
patch("compiler/lib/TIR/Builder.cpp", [
    ("    case Stmt::Kind::TaskScope: {\n      const auto& scope = static_cast<const TaskScopeStmt&>(statement);",
     """    case Stmt::Kind::Timeout: {
      const auto& region = static_cast<const TimeoutStmt&>(statement);
      tir::Op enter;
      enter.kind = tir::OpKind::Call;
      enter.callee = "task.__timeout_enter";
      enter.location = region.location();
      enter.arguments.push_back(lower_expression(*region.duration_ref(), function));
      enter.result = function.allocate_value(Type::pointer_type(Type::void_type()));
      function.add_operation(std::move(enter));

      push_scope();
      borrow_scopes_.emplace_back();
      deferred_expressions_.emplace_back();

      DeferredCall exit_call;
      exit_call.callee = "task.__timeout_exit";
      exit_call.location = region.location();
      exit_call.result_type = Type::void_type();
      exit_call.arguments.push_back(enter.result);
      deferred_expressions_.back().push_back(std::move(exit_call));

      for (const StmtPtr& child : region.body().statements()) {
        if (block_terminated(function) && child->kind() != Stmt::Kind::Label) continue;
        lower_statement(*child, function);
      }
      if (!block_terminated(function)) {
        emit_end_borrows(function);
        emit_deferred_from(deferred_expressions_.size() - 1, function);
      }
      deferred_expressions_.pop_back();
      borrow_scopes_.pop_back();
      pop_scope();
      return;
    }
    case Stmt::Kind::TaskScope: {
      const auto& scope = static_cast<const TaskScopeStmt&>(statement);"""),
    ("    case Stmt::Kind::TaskScope:\n      collect_function_labels(static_cast<const TaskScopeStmt&>(statement).body(), function);",
     """    case Stmt::Kind::TaskScope:
      collect_function_labels(static_cast<const TaskScopeStmt&>(statement).body(), function);
      return;
    case Stmt::Kind::Timeout:
      collect_function_labels(static_cast<const TimeoutStmt&>(statement).body(), function);
      return;"""),
])

# ---------------------------------------------------------------------- MLIR
patch("compiler/lib/Lowering/TirToMlir.cpp", [
    ('        if (op.callee == "stream.ready") {',
     '''        if (op.callee == "stream.take_value") {
          // The value crosses the runtime as raw bytes, so it goes through a
          // typed slot and is read back as the element type.
          mlir::Type element_ty = tir_type_to_mlir(op.result.type, ctx_, builder_);
          mlir::Value slot = alloca_at_entry(element_ty, loc);
          auto size_op = builder_.create<mlir::LLVM::ConstantOp>(
              loc, builder_.getI64Type(),
              builder_.getI64IntegerAttr(
                  static_cast<int64_t>(op.result.type.byte_size())));
          auto take_fn = ensure_runtime_fn(
              module_, builder_, "nrq_stream_take",
              mlir::IntegerType::get(ctx_, 32),
              {llvm_ptr_type(ctx_), llvm_ptr_type(ctx_), builder_.getI64Type()});
          builder_.create<mlir::LLVM::CallOp>(
              loc, take_fn,
              mlir::ValueRange{args[0], slot, size_op.getResult()});
          if (op.result.is_valid()) {
            mlir::Value loaded =
                builder_.create<mlir::LLVM::LoadOp>(loc, element_ty, slot)
                    .getResult();
            set(op.result, loaded);
          }
          return true;
        }
        if (op.callee == "stream.ready") {'''),
    ('''        } else if (callee == "task.__scope_exit") {
          runtime_sym = "nrq_scope_exit";
          runtime_ret_ty = mlir::LLVM::LLVMVoidType::get(ctx_);
          runtime_arg_tys = {llvm_ptr_type(ctx_)};''',
     '''        } else if (callee == "task.__scope_exit") {
          runtime_sym = "nrq_scope_exit";
          runtime_ret_ty = mlir::LLVM::LLVMVoidType::get(ctx_);
          runtime_arg_tys = {llvm_ptr_type(ctx_)};
        } else if (callee == "task.__timeout_enter") {
          runtime_sym = "nrq_timeout_enter";
          runtime_ret_ty = llvm_ptr_type(ctx_);
          runtime_arg_tys = {builder_.getI64Type()};
        } else if (callee == "task.__timeout_exit") {
          runtime_sym = "nrq_timeout_exit";
          runtime_ret_ty = mlir::IntegerType::get(ctx_, 32);
          runtime_arg_tys = {llvm_ptr_type(ctx_)};'''),
])
print("all patches applied")
