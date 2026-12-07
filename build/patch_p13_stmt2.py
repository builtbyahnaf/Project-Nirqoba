"""Resume the Phase 13 statement patch after the header anchor mismatch."""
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


patch("compiler/include/nirqoba/Frontend/Parser.h", [
    ("  StmtPtr parse_do_while();",
     "  StmtPtr parse_stream_for();\n  StmtPtr parse_with_timeout();\n  StmtPtr parse_do_while();"),
])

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
