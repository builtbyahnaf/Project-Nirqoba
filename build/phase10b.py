#!/usr/bin/env python3
"""Micro-Phase 10b: control-flow semantics and lowering."""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def patch(relative_path, replacements):
    path = ROOT / relative_path
    text = path.read_text(encoding="utf-8")
    crlf = "\r\n" in text
    work = text.replace("\r\n", "\n")
    for old, new in replacements:
        count = work.count(old)
        if count != 1:
            sys.exit(f"{relative_path}: anchor found {count}x\n{old[:160]}")
        work = work.replace(old, new)
    if crlf:
        work = work.replace("\n", "\r\n")
    path.write_text(work, encoding="utf-8", newline="")
    print(f"patched {relative_path}")


# ------------------------------------------------------------------ diagnostic
patch("compiler/include/nirqoba/Diagnostics/Diagnostic.h", [(
    """inline constexpr const char* kNotImplementedYet = "NRQ3034";""",
    """inline constexpr const char* kNotImplementedYet = "NRQ3034";
// A `goto` whose target is not a label of the same function, or that would reach
// a label without initializing what the label's code requires.
inline constexpr const char* kInvalidGoto = "NRQ3035";""",
)])

# ------------------------------------------------------------------ AST
patch("compiler/include/nirqoba/Frontend/Ast.h", [
    (
        """    DoWhile,
    Goto,""",
        """    DoWhile,
    Goto,
    Label,""",
    ),
    (
        """class BreakStmt : public Stmt {""",
        """// `label:` names the statement that follows it. Labels are function-scoped and
// exist only as `goto` targets; the statement they wrap runs where it stands.
class LabelStmt : public Stmt {
 public:
  LabelStmt(SourceLocation location, std::string name, StmtPtr body)
      : Stmt(Kind::Label, std::move(location)), name_(std::move(name)),
        body_(std::move(body)) {}
  const std::string& name() const { return name_; }
  const Stmt* body() const { return body_.get(); }

 private:
  std::string name_;
  StmtPtr body_;
};

class BreakStmt : public Stmt {""",
    ),
])

# ------------------------------------------------------------------ parser
patch("compiler/include/nirqoba/Frontend/Parser.h", [(
    """  StmtPtr parse_goto();""",
    """  StmtPtr parse_goto();
  StmtPtr parse_label();""",
)])

patch("compiler/lib/Frontend/Parser.cpp", [
    (
        """  if (check(TokenKind::KwDo)) {
    return parse_do_while();
  }""",
        """  // `name:` at the start of a statement names the statement after it. A
  // declaration cannot start this way (`var name: T` was removed), so the shape
  // is unambiguous.
  if (check(TokenKind::Identifier) && peek(1).kind == TokenKind::Colon) {
    return parse_label();
  }
  if (check(TokenKind::KwDo)) {
    return parse_do_while();
  }""",
    ),
    (
        """unique_ptr<FunctionDecl> Parser::parse_function(Visibility visibility, bool external,""",
        """// `label: statement`: the label names the statement, which runs in place.
StmtPtr Parser::parse_label() {
  const Token label = advance();  // name
  advance();                      // ':'
  const Token& next = peek();
  if (next.kind == TokenKind::RBrace || next.kind == TokenKind::EndOfFile) {
    error_at(next, diag::kExpectedToken,
             "a label must be followed by the statement it names, found " +
                 describe_token(next));
    return nullptr;
  }
  StmtPtr body = parse_statement();
  if (!body) return nullptr;
  return make_unique<LabelStmt>(label.location, label.text, move(body));
}

unique_ptr<FunctionDecl> Parser::parse_function(Visibility visibility, bool external,""",
    ),
])

patch("compiler/lib/Frontend/AstPrinter.cpp", [(
    """      case Stmt::Kind::Break:""",
    """      case Stmt::Kind::Label: {
        const auto& labeled = static_cast<const LabelStmt&>(statement);
        indent();
        out_ << labeled.name() << ":\\n";
        if (labeled.body()) {
          ++depth_;
          print_statement(*labeled.body());
          --depth_;
        }
        return;
      }
      case Stmt::Kind::Break:""",
)])

# ------------------------------------------------------------------ Sema
patch("compiler/include/nirqoba/Sema/TypeChecker.h", [(
    """  void report_unimplemented_declarations(const Program& program);""",
    """  void report_unimplemented_declarations(const Program& program);
  void check_do_while(DoWhileStmt& statement);
  void check_label(LabelStmt& statement);
  void check_goto(GotoStmt& statement);
  // Every label in the function body, collected before the first statement is
  // checked, so a `goto` may branch forward to a label it has not reached yet.
  void collect_function_labels(const Stmt& statement);
  // Rejects a forward `goto` that would skip a declaration in its own block.
  void check_jump_initializations(const BlockStmt& block);""",
)])

patch("compiler/lib/Sema/TypeChecker.cpp", [
    # Statement dispatch: replace the Phase 10a gaps.
    (
        """    case Stmt::Kind::DoWhile:
      diagnostics_.error(diag::kNotImplementedYet, statement.location(),
                         "'do ... while' is parsed but not implemented yet (Phase 10b)");
      return;
    case Stmt::Kind::Goto:
      diagnostics_.error(diag::kNotImplementedYet, statement.location(),
                         "'goto' is parsed but not implemented yet (Phase 10b)");
      return;""",
        """    case Stmt::Kind::DoWhile:
      check_do_while(static_cast<DoWhileStmt&>(statement));
      return;
    case Stmt::Kind::Goto:
      check_goto(static_cast<GotoStmt&>(statement));
      return;
    case Stmt::Kind::Label:
      check_label(static_cast<LabelStmt&>(statement));
      return;""",
    ),
    # Block entry: the jump-over-initialization scan.
    (
        """void TypeChecker::check_block(BlockStmt& block) {
""",
        """void TypeChecker::check_block(BlockStmt& block) {
  check_jump_initializations(block);
""",
    ),
    # Label scope for the function being checked.
    (
        """void TypeChecker::check_function(FunctionDecl& function) {
  // A foreign declaration has no body. Its parameters are a C ABI, not a
  // Nirqoba scope, so there is no scope to open and no cleanup to prove.
  if (function.is_external()) return;""",
        """void TypeChecker::check_function(FunctionDecl& function) {
  // A foreign declaration has no body. Its parameters are a C ABI, not a
  // Nirqoba scope, so there is no scope to open and no cleanup to prove.
  if (function.is_external()) return;
  // Labels are function-scoped, so they are collected before the body is checked
  // rather than when their statement is reached.
  function_labels_.clear();
  collect_function_labels(function.body());""",
    ),
    # The new checks, next to check_while.
    (
        """void TypeChecker::check_for(ForStmt& statement) {""",
        """// `do { ... } while (cond);` runs its body before the condition is read, so the
// body is checked first and the condition is checked on the state the body and
// every `continue` leave behind.
void TypeChecker::check_do_while(DoWhileStmt& statement) {
  const SymbolTable before_body = symbols_;
  loop_break_states_.emplace_back();
  loop_continue_states_.emplace_back();
  loop_deferred_scope_depths_.push_back(deferred_calls_.size());
  ++loop_depth_;
  check_block(const_cast<BlockStmt&>(statement.body()));
  --loop_depth_;
  std::vector<SymbolTable> break_states = std::move(loop_break_states_.back());
  loop_break_states_.pop_back();
  std::vector<SymbolTable> continue_states = std::move(loop_continue_states_.back());
  loop_continue_states_.pop_back();
  loop_deferred_scope_depths_.pop_back();

  for (const SymbolTable& continue_state : continue_states) {
    const SymbolTable merged = symbols_;
    symbols_.merge_conditional_ownership(merged, continue_state);
  }
  const SymbolTable before_condition = symbols_;
  const Type cond_type = check_expression(const_cast<Expr&>(statement.condition()));
  if (cond_type.is_valid() && !cond_type.is_bool()) {
    diagnostics_.error(diag::kTypeMismatch, statement.condition().location(),
                       "'do ... while' condition must be 'bool', not '" +
                           cond_type.to_string() + "'");
  }
  const SymbolTable condition_state = symbols_;

  // The condition decides whether the body runs again, so an owner the body moved
  // and did not reinitialize cannot cross the back edge.
  for (const string& name : condition_state.owners_moved_since(before_body))
    diagnostics_.error(diag::kTypeMismatch, statement.body().location(),
                       "owner '" + name +
                           "' cannot remain moved at a loop back-edge; reinitialize it "
                           "before the next iteration");

  // On the way out the body has run at least once, so the state after the
  // condition is the state after the loop; a `break` leaves earlier and then
  // merges like any other exit.
  symbols_ = condition_state;
  for (const SymbolTable& break_state : break_states) {
    const SymbolTable merged = symbols_;
    symbols_.merge_conditional_ownership(merged, break_state);
  }
}

void TypeChecker::check_label(LabelStmt& statement) {
  if (statement.body()) check_statement(const_cast<Stmt&>(*statement.body()));
}

void TypeChecker::check_goto(GotoStmt& statement) {
  for (const std::string& label : function_labels_) {
    if (label == statement.label()) return;
  }
  diagnostics_.error(diag::kInvalidGoto, statement.location(),
                     "goto target '" + statement.label() +
                         "' is not a label in this function");
}

void TypeChecker::collect_function_labels(const Stmt& statement) {
  switch (statement.kind()) {
    case Stmt::Kind::Label: {
      const auto& label = static_cast<const LabelStmt&>(statement);
      for (const std::string& seen : function_labels_) {
        if (seen != label.name()) continue;
        diagnostics_.error(diag::kDuplicateName, label.location(),
                           "label '" + label.name() +
                               "' is already declared in this function");
        break;
      }
      function_labels_.push_back(label.name());
      if (label.body()) collect_function_labels(*label.body());
      return;
    }
    case Stmt::Kind::Block: {
      const auto& block = static_cast<const BlockStmt&>(statement);
      for (const StmtPtr& child : block.statements()) collect_function_labels(*child);
      return;
    }
    case Stmt::Kind::If: {
      const auto& branch = static_cast<const IfStmt&>(statement);
      collect_function_labels(branch.then_branch());
      if (branch.else_branch()) collect_function_labels(*branch.else_branch());
      return;
    }
    case Stmt::Kind::While:
      collect_function_labels(static_cast<const WhileStmt&>(statement).body());
      return;
    case Stmt::Kind::DoWhile:
      collect_function_labels(static_cast<const DoWhileStmt&>(statement).body());
      return;
    case Stmt::Kind::For: {
      const auto& loop = static_cast<const ForStmt&>(statement);
      if (loop.has_initializer()) collect_function_labels(*loop.initializer());
      if (loop.has_step()) collect_function_labels(*loop.step());
      collect_function_labels(loop.body());
      return;
    }
    case Stmt::Kind::Switch: {
      const auto& selector = static_cast<const SwitchStmt&>(statement);
      for (const SwitchCase& arm : selector.cases()) {
        if (arm.body) collect_function_labels(*arm.body);
      }
      return;
    }
    default:
      return;
  }
}

// A `goto` that jumps forward over a declaration would reach the label with a
// binding that was never initialized. The label is in the same block, so the
// statements between the jump and the label are exactly the ones it skips.
void TypeChecker::check_jump_initializations(const BlockStmt& block) {
  const std::vector<StmtPtr>& statements = block.statements();
  const auto unwrap = [](const Stmt* statement) {
    while (statement && statement->kind() == Stmt::Kind::Label)
      statement = static_cast<const LabelStmt&>(*statement).body();
    return statement;
  };
  const auto labels_at = [&](const Stmt& statement) {
    std::vector<std::string> names;
    const Stmt* current = &statement;
    while (current && current->kind() == Stmt::Kind::Label) {
      const auto& label = static_cast<const LabelStmt&>(*current);
      names.push_back(label.name());
      current = label.body();
    }
    return names;
  };

  for (std::size_t index = 0; index < statements.size(); ++index) {
    if (statements[index]->kind() != Stmt::Kind::Goto) continue;
    const auto& jump = static_cast<const GotoStmt&>(*statements[index]);
    for (std::size_t target = index + 1; target < statements.size(); ++target) {
      const std::vector<std::string> names = labels_at(*statements[target]);
      bool matches = false;
      for (const std::string& name : names) {
        if (name == jump.label()) matches = true;
      }
      if (!matches) continue;
      for (std::size_t skipped = index + 1; skipped < target; ++skipped) {
        const Stmt* inner = unwrap(statements[skipped].get());
        if (!inner) continue;
        std::string declared;
        if (inner->kind() == Stmt::Kind::VariableDeclaration) {
          declared = static_cast<const VariableDeclarationStmt&>(*inner).name();
        } else if (inner->kind() == Stmt::Kind::Destructuring) {
          declared = "a destructured binding";
        }
        if (declared.empty()) continue;
        diagnostics_.error(
            diag::kInvalidGoto, jump.location(),
            "goto '" + jump.label() + "' jumps over the initialization of '" +
                declared + "'");
      }
      break;
    }
  }
}

void TypeChecker::check_for(ForStmt& statement) {""",
    ),
    # Switch exhaustiveness over the finite subject.
    (
        """  symbols_ = incoming;
  for (const SymbolTable& state : completed) {
    const SymbolTable merged = symbols_;
    symbols_.merge_conditional_ownership(merged, state);
  }
}""",
        """  // A `bool` subject has exactly two values, so a switch that falls through to
  // the code after it must name both of them or say `default`. Integers, chars
  // and strings stay open: their value sets are not finite, so no set of labels
  // can be proven complete.
  if (subject_type.is_bool() && !has_default) {
    bool saw_true = false;
    bool saw_false = false;
    for (const std::string& key : seen_labels) {
      if (key == "b1") saw_true = true;
      if (key == "b0") saw_false = true;
    }
    if (!saw_true || !saw_false) {
      diagnostics_.error(
          diag::kTypeMismatch, statement.location(),
          "'switch' on a 'bool' must cover both 'true' and 'false', or have a "
          "'default' arm");
    }
  }

  symbols_ = incoming;
  for (const SymbolTable& state : completed) {
    const SymbolTable merged = symbols_;
    symbols_.merge_conditional_ownership(merged, state);
  }
}""",
    ),
])

# ------------------------------------------------------------------ TIR
patch("compiler/include/nirqoba/TIR/Builder.h", [(
    """  tir::Value resolve_lvalue_ptr(const Expr& target, tir::Function& function);""",
    """  tir::Value resolve_lvalue_ptr(const Expr& target, tir::Function& function);
  // Every label in the body gets its block id before the first statement is
  // lowered, so a `goto` may branch forward and every target already exists.
  void collect_function_labels(const Stmt& statement, tir::Function& function);""",
), (
    """  std::vector<LoopContext> loop_stack_;""",
    """  std::vector<LoopContext> loop_stack_;
  // `label:` name to TIR block id, for the function being lowered.
  std::unordered_map<std::string, int> function_labels_;""",
)])

patch("compiler/lib/TIR/Builder.cpp", [
    (
        """  lower_block(function.body(), *function_ir);""",
        """  function_labels_.clear();
  collect_function_labels(function.body(), *function_ir);
  lower_block(function.body(), *function_ir);""",
    ),
    (
        """    case Stmt::Kind::DoWhile:
    case Stmt::Kind::Goto:
      // Sema refuses both in Phase 10a, so reaching the builder means the
      // diagnostic pass was bypassed rather than that the construct is supported.
      diagnostics_.error(kUnresolvedSymbol, statement.location(),
                         "internal: control-flow construct reached TIR without Sema support");
      return;""",
        """    case Stmt::Kind::DoWhile: {
      const auto& loop = static_cast<const DoWhileStmt&>(statement);
      const int body_label = function.allocate_label();
      const int condition_label = function.allocate_label();
      const int exit_label = function.allocate_label();

      // The body is entered before the condition is read. `continue` belongs to
      // the condition, since that is where the next iteration is decided, and
      // `break` leaves through the exit block like any other loop.
      loop_stack_.push_back(
          LoopContext{exit_label, condition_label, deferred_expressions_.size()});

      tir::Op branch_to_body;
      branch_to_body.kind = tir::OpKind::Branch;
      branch_to_body.label_id = body_label;
      function.add_operation(std::move(branch_to_body));

      tir::Op body_block;
      body_block.kind = tir::OpKind::Label;
      body_block.label_id = body_label;
      function.add_operation(std::move(body_block));
      {
        ConditionalRegion body_region(conditional_depth_);
        lower_block(loop.body(), function);
      }
      if (!block_terminated(function)) {
        tir::Op branch_to_condition;
        branch_to_condition.kind = tir::OpKind::Branch;
        branch_to_condition.label_id = condition_label;
        function.add_operation(std::move(branch_to_condition));
      }

      tir::Op condition_block;
      condition_block.kind = tir::OpKind::Label;
      condition_block.label_id = condition_label;
      function.add_operation(std::move(condition_block));
      tir::Value condition;
      {
        ConditionalRegion condition_region(conditional_depth_);
        condition = lower_expression(loop.condition(), function);
      }
      tir::Op branch_on_condition;
      branch_on_condition.kind = tir::OpKind::BranchCond;
      branch_on_condition.location = loop.location();
      branch_on_condition.operand = condition;
      branch_on_condition.true_label = body_label;
      branch_on_condition.false_label = exit_label;
      function.add_operation(std::move(branch_on_condition));

      tir::Op exit_block;
      exit_block.kind = tir::OpKind::Label;
      exit_block.label_id = exit_label;
      function.add_operation(std::move(exit_block));

      loop_stack_.pop_back();
      return;
    }
    case Stmt::Kind::Label: {
      const auto& label = static_cast<const LabelStmt&>(statement);
      const auto found = function_labels_.find(label.name());
      if (found == function_labels_.end()) {
        diagnostics_.error(kUnresolvedSymbol, label.location(),
                           "internal: label '" + label.name() + "' has no TIR block");
        return;
      }
      tir::Op label_block;
      label_block.kind = tir::OpKind::Label;
      label_block.location = label.location();
      label_block.label_id = found->second;
      function.add_operation(std::move(label_block));
      if (label.body()) lower_statement(*label.body(), function);
      return;
    }
    case Stmt::Kind::Goto: {
      const auto& jump = static_cast<const GotoStmt&>(statement);
      const auto found = function_labels_.find(jump.label());
      if (found == function_labels_.end()) {
        diagnostics_.error(kUnresolvedSymbol, jump.location(),
                           "internal: goto target '" + jump.label() +
                               "' has no TIR block");
        return;
      }
      tir::Op branch;
      branch.kind = tir::OpKind::Branch;
      branch.location = jump.location();
      branch.label_id = found->second;
      function.add_operation(std::move(branch));
      return;
    }""",
    ),
    (
        """// Reads one of the four things a `Result` answers.""",
        """void TirBuilder::collect_function_labels(const Stmt& statement,
                                        tir::Function& function) {
  switch (statement.kind()) {
    case Stmt::Kind::Label: {
      const auto& label = static_cast<const LabelStmt&>(statement);
      function_labels_.emplace(label.name(), function.allocate_label());
      if (label.body()) collect_function_labels(*label.body(), function);
      return;
    }
    case Stmt::Kind::Block: {
      const auto& block = static_cast<const BlockStmt&>(statement);
      for (const StmtPtr& child : block.statements())
        collect_function_labels(*child, function);
      return;
    }
    case Stmt::Kind::If: {
      const auto& branch = static_cast<const IfStmt&>(statement);
      collect_function_labels(branch.then_branch(), function);
      if (branch.else_branch()) collect_function_labels(*branch.else_branch(), function);
      return;
    }
    case Stmt::Kind::While:
      collect_function_labels(static_cast<const WhileStmt&>(statement).body(),
                              function);
      return;
    case Stmt::Kind::DoWhile:
      collect_function_labels(static_cast<const DoWhileStmt&>(statement).body(),
                              function);
      return;
    case Stmt::Kind::For: {
      const auto& loop = static_cast<const ForStmt&>(statement);
      if (loop.has_initializer()) collect_function_labels(*loop.initializer(), function);
      if (loop.has_step()) collect_function_labels(*loop.step(), function);
      collect_function_labels(loop.body(), function);
      return;
    }
    case Stmt::Kind::Switch: {
      const auto& selector = static_cast<const SwitchStmt&>(statement);
      for (const SwitchCase& arm : selector.cases()) {
        if (arm.body) collect_function_labels(*arm.body, function);
      }
      return;
    }
    default:
      return;
  }
}

// Reads one of the four things a `Result` answers.""",
    ),
])
