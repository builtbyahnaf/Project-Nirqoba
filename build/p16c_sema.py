import pathlib


def load(path):
    p = pathlib.Path(path)
    raw = p.read_bytes().decode("utf-8")
    return p, raw.replace("\r\n", "\n"), ("\r\n" in raw)


def save(p, t, crlf):
    p.write_bytes(t.replace("\n", "\r\n" if crlf else "\n").encode("utf-8"))


def sub(t, old, new):
    assert t.count(old) == 1, (t.count(old), old[:90])
    return t.replace(old, new)


# ---------------- TypeChecker.h ----------------
p, t, crlf = load("compiler/include/nirqoba/Sema/TypeChecker.h")
t = sub(
    t,
    "  // `attempt <expr> fetch_error { ... }`: checks the Result subject, the error\n"
    "  // variants each arm names, exhaustiveness, and that every arm leaves control.\n"
    "  Type check_attempt(AttemptExpr& attempt);",
    "  // `attempt <expr> fetch_error { ... }`, `attempt { ... } fetch_error { ... }`,\n"
    "  // and the bare `attempt <expr>` that bubbles. Checks the Result subject, the\n"
    "  // error variants each arm names, exhaustiveness, and that every arm leaves\n"
    "  // control.\n"
    "  Type check_attempt(AttemptExpr& attempt);\n"
    "  Type check_grouped_attempt(AttemptExpr& attempt);\n"
    "  // The arm list every attempt form shares: variant resolution, exhaustiveness,\n"
    "  // the implicit `error` binding, and terminality.\n"
    "  void check_attempt_arms(std::vector<AttemptArm>& arms, const Type& error_type,\n"
    "                          const Type& value_type, const SourceLocation& location);",
)
t = sub(
    t,
    "  // Result types of the `attempt` expressions whose arms are being checked; a\n"
    "  // `fallback` yields to the innermost one.\n"
    "  std::vector<Type> attempt_result_types_;",
    "  // Result types of the `attempt` expressions whose arms are being checked; a\n"
    "  // `fallback` yields to the innermost one.\n"
    "  std::vector<Type> attempt_result_types_;\n"
    "  // The grouped attempt currently being checked: the error type its bubbles agree\n"
    "  // on, and the value type its `resolve` statements produce.\n"
    "  struct AttemptGroup {\n"
    "    Type error_type;\n"
    "    Type value_type;\n"
    "  };\n"
    "  std::vector<AttemptGroup> attempt_group_stack_;\n"
    "  // Labels declared inside each active group body (nested groups excluded), so a\n"
    "  // `goto` can be rejected for crossing an attempt boundary.\n"
    "  std::vector<std::unordered_set<std::string>> attempt_group_labels_;\n"
    "  // Every label that lives inside some group of the current function.\n"
    "  std::unordered_set<std::string> labels_inside_groups_;",
)
save(p, t, crlf)
print("TypeChecker.h")

# ---------------- TypeChecker.cpp ----------------
p, t, crlf = load("compiler/lib/Sema/TypeChecker.cpp")

# 1. Replace check_attempt wholesale.
start = t.index("// `attempt <expr> fetch_error { ... }`. The subject must be a `Result<T, E>`;")
end = t.index("Type TypeChecker::check_expression(Expr& expr) {")
new_impl = """// The success and error payloads of a `Result<T, E>` shape, or false when the type
// is not one. `Ok` and `Err` must both carry a payload, because an attempt always
// needs a value to produce and an error to route.
static bool result_payloads(const Type& subject_type, Type& value_type,
                            Type& error_type, int& ok_tag) {
  if (!subject_type.is_adt()) return false;
  const AdtVariant* ok_variant = nullptr;
  const AdtVariant* err_variant = nullptr;
  for (const AdtVariant& variant : subject_type.adt_variants()) {
    if (variant.name == "Ok") ok_variant = &variant;
    else if (variant.name == "Err") err_variant = &variant;
  }
  if (ok_variant == nullptr || err_variant == nullptr ||
      !ok_variant->has_payload() || !err_variant->has_payload())
    return false;
  value_type = ok_variant->payload_type();
  error_type = err_variant->payload_type();
  ok_tag = ok_variant->tag;
  return true;
}

// The arm list every attempt form shares. `value_type` is invalid for a statement
// group, where `fallback` is still legal but `resolve` is what carries a value out.
void TypeChecker::check_attempt_arms(std::vector<AttemptArm>& arms,
                                     const Type& error_type,
                                     const Type& value_type,
                                     const SourceLocation& location) {
  // A payload-carrying error is an ADT; a payload-free one is the ordinary enum
  // catalog, and its variants are the integer constants the arms name.
  std::vector<std::pair<std::string, long long>> error_variants;
  if (error_type.is_adt()) {
    for (const AdtVariant& variant : error_type.adt_variants())
      error_variants.emplace_back(variant.name, variant.tag);
  } else if (error_type.is_enum()) {
    if (const EnumInfo* info = find_enum(error_type.enum_name()))
      error_variants = info->variants;
  }

  bool has_default = false;
  std::unordered_set<long long> covered;
  for (AttemptArm& arm : arms) {
    if (arm.is_default) {
      if (has_default) {
        diagnostics_.error(diag::kTypeMismatch, arm.location,
                           "this 'fetch_error' already routes the remaining "
                           "errors through 'error_type default'");
      }
      has_default = true;
      continue;
    }
    if (error_variants.empty()) {
      diagnostics_.error(diag::kTypeMismatch, arm.location,
                         "'" + error_type.to_string() +
                             "' has no variants to match; route it with "
                             "'error_type default'");
      continue;
    }
    for (const std::string& name : arm.variants) {
      long long matched_tag = -1;
      bool matched = false;
      for (const auto& variant : error_variants) {
        if (variant.first == name) {
          matched_tag = variant.second;
          matched = true;
          break;
        }
      }
      if (!matched) {
        diagnostics_.error(diag::kTypeMismatch, arm.location,
                           "'" + name + "' is not a variant of the error type '" +
                               error_type.to_string() + "'");
        continue;
      }
      if (!covered.insert(matched_tag).second) {
        diagnostics_.error(diag::kTypeMismatch, arm.location,
                           "'error_type " + name +
                               "' is handled by an earlier arm of this "
                               "'fetch_error'");
        continue;
      }
      arm.resolved_tags.push_back(static_cast<int>(matched_tag));
    }
  }
  if (!has_default) {
    for (const auto& variant : error_variants) {
      if (covered.count(variant.second) == 0) {
        diagnostics_.error(diag::kTypeMismatch, location,
                           "this 'fetch_error' does not handle 'error_type " +
                               variant.first + "'; add the arm or an "
                               "'error_type default'");
      }
    }
  }

  attempt_result_types_.push_back(value_type);
  for (AttemptArm& arm : arms) {
    if (!arm.body) continue;
    symbols_.push_scope();
    Symbol error_symbol{"error", error_type, BindingKind::Let, arm.location};
    symbols_.declare(std::move(error_symbol));
    check_statement(*arm.body);
    symbols_.pop_scope();
    if (statement_can_fall_through(*arm.body)) {
      diagnostics_.error(diag::kTypeMismatch, arm.location,
                         "every 'fetch_error' arm must leave control: 'resolve "
                         "<value>;', 'fallback <value>;', 'return', or 'panic(...)'");
    }
  }
  attempt_result_types_.pop_back();
}

// `attempt { ... } fetch_error { ... }`. The body decides the error type: every
// `attempt <expr>` inside it must produce the same `E`. `resolve` decides the value
// type; a block with no `resolve` is a statement group and produces nothing.
Type TypeChecker::check_grouped_attempt(AttemptExpr& attempt) {
  attempt_group_stack_.push_back(AttemptGroup{});
  attempt_group_labels_.emplace_back();
  collect_group_labels(*attempt.body(), attempt_group_labels_.back());
  for (const std::string& label : attempt_group_labels_.back())
    labels_inside_groups_.insert(label);

  check_block(*attempt.body_ref());
  const AttemptGroup group = attempt_group_stack_.back();

  if (!group.error_type.is_valid()) {
    diagnostics_.error(
        diag::kTypeMismatch, attempt.location(),
        "a grouped 'attempt' needs at least one 'attempt <expr>' inside it to say "
        "which error type its 'fetch_error' handles");
  } else {
    attempt.set_error_type(group.error_type);
    attempt.set_ok_tag(-1);
    check_attempt_arms(attempt.arms_mut(), group.error_type, group.value_type,
                       attempt.location());
  }

  attempt_group_labels_.pop_back();
  attempt_group_stack_.pop_back();
  if (group.value_type.is_valid()) return group.value_type;
  return Type::void_type();
}

// `attempt <expr> fetch_error { ... }`, and the bare `attempt <expr>` that bubbles to
// the enclosing group.
Type TypeChecker::check_attempt(AttemptExpr& attempt) {
  if (attempt.form() == AttemptForm::Grouped) return check_grouped_attempt(attempt);

  const Type subject_type = check_expression(*attempt.subject_ref());
  if (!subject_type.is_valid()) return Type::error();
  Type value_type;
  Type error_type;
  int ok_tag = -1;
  if (!result_payloads(subject_type, value_type, error_type, ok_tag)) {
    diagnostics_.error(diag::kTypeMismatch, attempt.location(),
                       "'attempt' needs a 'Result<T, E>' value, not '" +
                           subject_type.to_string() + "'");
    return Type::error();
  }
  value_type = resolve_aggregate_type(value_type);
  error_type = resolve_aggregate_type(error_type);
  attempt.set_ok_tag(ok_tag);
  attempt.set_error_type(error_type);

  if (attempt.form() == AttemptForm::Bubble) {
    if (attempt_group_stack_.empty()) {
      diagnostics_.error(diag::kTypeMismatch, attempt.location(),
                         "'attempt <expr>' needs a 'fetch_error' block, or an "
                         "enclosing grouped 'attempt' to bubble to");
      return Type::error();
    }
    AttemptGroup& group = attempt_group_stack_.back();
    if (group.error_type.is_valid() && group.error_type != error_type) {
      diagnostics_.error(diag::kTypeMismatch, attempt.location(),
                         "this 'attempt' produces error '" + error_type.to_string() +
                             "', but the enclosing block handles '" +
                             group.error_type.to_string() + "'");
    } else {
      group.error_type = error_type;
    }
    return value_type;
  }

  check_attempt_arms(attempt.arms_mut(), error_type, value_type, attempt.location());
  return value_type;
}

"""
t = t[:start] + new_impl + t[end:]

# 2. Resolve statement.
t = sub(
    t,
    "    case Stmt::Kind::Fallback: {",
    "    case Stmt::Kind::Resolve: {\n"
    "      auto& resolve = static_cast<ResolveStmt&>(statement);\n"
    "      if (attempt_group_stack_.empty()) {\n"
    "        diagnostics_.error(diag::kTypeMismatch, resolve.location(),\n"
    "                           \"'resolve' is only valid inside a grouped attempt \"\n"
    "                           \"block; it yields that block's value\");\n"
    "        return;\n"
    "      }\n"
    "      const Type actual = check_expression(*resolve.value_ref());\n"
    "      AttemptGroup& group = attempt_group_stack_.back();\n"
    "      if (!actual.is_valid()) return;\n"
    "      if (group.value_type.is_valid()) {\n"
    "        if (actual != group.value_type) {\n"
    "          diagnostics_.error(diag::kTypeMismatch, resolve.location(),\n"
    "                             \"'resolve' yields '\" + actual.to_string() +\n"
    "                                 \"', but this attempt already yields '\" +\n"
    "                                 group.value_type.to_string() + \"'\");\n"
    "        }\n"
    "        return;\n"
    "      }\n"
    "      group.value_type = actual;\n"
    "      return;\n"
    "    }\n"
    "    case Stmt::Kind::Fallback: {",
)

# 3. Fallthrough: resolve leaves the construct it belongs to.
t = sub(
    t,
    "    case Stmt::Kind::Fallback:\n      return false;",
    "    case Stmt::Kind::Fallback:\n    case Stmt::Kind::Resolve:\n      return false;",
)

# 4. goto boundary guardrails.
t = sub(
    t,
    "void TypeChecker::check_goto(GotoStmt& statement) {\n"
    "  for (const std::string& label : function_labels_) {\n"
    "    if (label == statement.label()) return;\n"
    "  }",
    "void TypeChecker::check_goto(GotoStmt& statement) {\n"
    "  // A jump may not enter or leave an attempt: the block's routing state and its\n"
    "  // initialized locals are only valid along the paths the block itself builds.\n"
    "  if (!attempt_group_labels_.empty() &&\n"
    "      attempt_group_labels_.back().count(statement.label()) == 0) {\n"
    "    diagnostics_.error(diag::kInvalidGoto, statement.location(),\n"
    "                       \"'goto \" + statement.label() +\n"
    "                           \"' cannot leave an attempt block\");\n"
    "    return;\n"
    "  }\n"
    "  if (attempt_group_labels_.empty() &&\n"
    "      labels_inside_groups_.count(statement.label()) != 0) {\n"
    "    diagnostics_.error(diag::kInvalidGoto, statement.location(),\n"
    "                       \"'goto \" + statement.label() +\n"
    "                           \"' cannot enter an attempt block\");\n"
    "    return;\n"
    "  }\n"
    "  for (const std::string& label : function_labels_) {\n"
    "    if (label == statement.label()) return;\n"
    "  }",
)
save(p, t, crlf)
print("TypeChecker.cpp")
