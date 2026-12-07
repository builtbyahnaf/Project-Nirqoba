import pathlib


def load(path):
    p = pathlib.Path(path)
    raw = p.read_bytes().decode("utf-8")
    return p, raw.replace("\r\n", "\n"), ("\r\n" in raw)


def save(p, t, crlf):
    p.write_bytes(t.replace("\n", "\r\n" if crlf else "\n").encode("utf-8"))


def sub(t, old, new):
    assert t.count(old) == 1, (t.count(old), old[:140])
    return t.replace(old, new)


# ------------------------------------------------------------------ header
p, t, crlf = load("compiler/include/nirqoba/Sema/TypeChecker.h")
t = sub(
    t,
    "  std::unordered_set<std::string> labels_inside_groups_;",
    """  std::unordered_set<std::string> labels_inside_groups_;
  // How many grouped attempt bodies enclose the statement being checked. Inside
  // one, a fallible call is only ever reached through `attempt <expr>`.
  int attempt_group_depth_ = 0;""",
)
save(p, t, crlf)
print("TypeChecker.h")

# ------------------------------------------------------------------ sema
p, t, crlf = load("compiler/lib/Sema/TypeChecker.cpp")

# 1. `fallback` has no value to yield in a statement block.
t = sub(
    t,
    """      const Type expected = attempt_result_types_.back();
      const Type actual = check_expression(const_cast<Expr&>(fallback.value()));""",
    """      const Type expected = attempt_result_types_.back();
      if (!expected.is_valid()) {
        // A statement block produces nothing: its handler either leaves control
        // itself or falls through to the statement after the block.
        diagnostics_.error(diag::kTypeMismatch, fallback.location(),
                           "'fallback' needs an 'attempt' that produces a value; a "
                           "statement 'attempt' block falls through to the code after "
                           "it");
        check_expression(const_cast<Expr&>(fallback.value()));
        return;
      }
      const Type actual = check_expression(const_cast<Expr&>(fallback.value()));""",
)

# 2. An expression-form block's arms must decide the value; a statement block's need not.
t = sub(
    t,
    """    check_attempt_arms(attempt.arms_mut(), group.error_type, group.value_type,
                       attempt.location(), /*require_termination=*/false);""",
    """    // An expression block has a value for every arm to produce, so an arm that
    // falls out of the handler leaves the block's slot unset. A statement block has
    // no such obligation: falling through is how it finishes.
    check_attempt_arms(attempt.arms_mut(), group.error_type, group.value_type,
                       attempt.location(),
                       /*require_termination=*/group.value_type.is_valid());""",
)

# 3. Track the block while its body is checked.
t = sub(
    t,
    """  check_block(attempt.body_ref());
  const AttemptGroup group = attempt_group_stack_.back();""",
    """  ++attempt_group_depth_;
  check_block(attempt.body_ref());
  --attempt_group_depth_;
  const AttemptGroup group = attempt_group_stack_.back();""",
)
t = sub(
    t,
    "  labels_inside_groups_.clear();\n",
    "  labels_inside_groups_.clear();\n  attempt_group_depth_ = 0;\n",
)

# 4. A bare fallible call inside the block is a failure point without a route.
t = sub(
    t,
    """  const Type initializer_type =
      check_expression(const_cast<Expr&>(declaration.initializer()));""",
    """  const Type initializer_type =
      check_expression(const_cast<Expr&>(declaration.initializer()));
  // Inside a grouped attempt, a call that can fail must say where its failure goes.
  // Leaving it unbundled would either unwrap silently or lose the error entirely.
  if (attempt_group_depth_ > 0 && initializer_type.is_valid() &&
      initializer_type.is_result() &&
      declaration.initializer().kind() == Expr::Kind::Call) {
    const auto& call = static_cast<const CallExpr&>(declaration.initializer());
    diagnostics_.error(
        diag::kTypeMismatch, declaration.initializer().location(),
        "'" + call.callee() + "' returns '" + initializer_type.to_string() +
            "'; inside an attempt block write 'attempt " + call.callee() +
            "(...)' so its failure reaches the 'fetch_error' block");
  }""",
)
t = sub(
    t,
    """    case Stmt::Kind::Expression:
      check_expression(const_cast<Expr&>(static_cast<ExprStmt&>(statement).expr()));
      return;""",
    """    case Stmt::Kind::Expression: {
      Expr& expr = const_cast<Expr&>(static_cast<ExprStmt&>(statement).expr());
      const Type statement_type = check_expression(expr);
      if (attempt_group_depth_ > 0 && statement_type.is_valid() &&
          statement_type.is_result() && expr.kind() == Expr::Kind::Call) {
        const auto& call = static_cast<const CallExpr&>(expr);
        diagnostics_.error(
            diag::kTypeMismatch, expr.location(),
            "'" + call.callee() + "' returns '" + statement_type.to_string() +
                "'; inside an attempt block write 'attempt " + call.callee() +
                "(...);' so its failure reaches the 'fetch_error' block");
      }
      return;
    }""",
)
save(p, t, crlf)
print("TypeChecker.cpp")

# ------------------------------------------------------------------ builder
p, t, crlf = load("compiler/include/nirqoba/TIR/Builder.h")
t = sub(
    t,
    """  struct ErrorRoute {
    tir::Value error_slot;
    int dispatch_label = -1;
  };""",
    """  struct ErrorRoute {
    tir::Value error_slot;
    int dispatch_label = -1;
    // Deferred-cleanup depth when the block was entered. A failing `attempt` inside
    // the block releases everything the block owns up to that point before jumping,
    // which is the static replacement for stack unwinding.
    std::size_t deferred_depth = 0;
  };""",
)
save(p, t, crlf)
print("Builder.h")

p, t, crlf = load("compiler/lib/TIR/Builder.cpp")
t = sub(
    t,
    "    error_routes_.push_back(ErrorRoute{error_slot, dispatch_label});",
    "    error_routes_.push_back(\n"
    "        ErrorRoute{error_slot, dispatch_label, deferred_expressions_.size()});",
)
t = sub(
    t,
    """      tir::Op error_store;
      error_store.kind = tir::OpKind::Store;
      error_store.location = attempt.location();
      error_store.lhs = route.error_slot;
      error_store.operand = error_value;
      error_store.result = route.error_slot;
      function.add_operation(std::move(error_store));
    }
    tir::Op bubble;""",
    """      tir::Op error_store;
      error_store.kind = tir::OpKind::Store;
      error_store.location = attempt.location();
      error_store.lhs = route.error_slot;
      error_store.operand = error_value;
      error_store.result = route.error_slot;
      function.add_operation(std::move(error_store));
    }
    // The drop walk: everything this block owns and has initialized so far is
    // released here, before control leaves for the handler. Nirqoba has no stack
    // unwinding, so this is what makes an early failure cost exactly the locals it
    // abandoned and nothing else. The error slot is already stored, so releasing the
    // block's own values cannot disturb the error being carried out.
    emit_deferred_from(route.deferred_depth, function);
    tir::Op bubble;""",
)
save(p, t, crlf)
print("Builder.cpp")
