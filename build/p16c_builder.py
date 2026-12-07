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


# ---- Builder.h ----
p, t, crlf = load("compiler/include/nirqoba/TIR/Builder.h")
t = sub(
    t,
    "  // `attempt <expr> fetch_error { ... }`: branches on the Result tag, routes the\n"
    "  // error through the matching arm, and merges every `fallback` into one value.\n"
    "  tir::Value lower_attempt(const AttemptExpr& attempt, tir::Function& function);",
    "  // `attempt <expr> fetch_error { ... }`, `attempt { ... } fetch_error { ... }`,\n"
    "  // and the bare `attempt <expr>` that bubbles. Routes the error through the\n"
    "  // matching arm and merges every `resolve`/`fallback` into one value.\n"
    "  tir::Value lower_attempt(const AttemptExpr& attempt, tir::Function& function);\n"
    "  tir::Value lower_attempt_bubble(const AttemptExpr& attempt,\n"
    "                                  tir::Function& function);\n"
    "  tir::Value lower_attempt_grouped(const AttemptExpr& attempt,\n"
    "                                   tir::Function& function);\n"
    "  // The variant chain and arm bodies shared by every attempt form. The caller has\n"
    "  // stored the error in `error_slot` and branched to the dispatch point.\n"
    "  void lower_attempt_routing(const AttemptExpr& attempt, tir::Value error_slot,\n"
    "                             tir::Value result_slot, int merge_label,\n"
    "                             tir::Function& function);",
)
t = sub(
    t,
    "  struct AttemptContext {\n"
    "    tir::Value result_slot;\n"
    "    int merge_label = -1;\n"
    "  };\n"
    "  std::vector<AttemptContext> attempt_stack_;",
    "  struct AttemptContext {\n"
    "    tir::Value result_slot;\n"
    "    int merge_label = -1;\n"
    "  };\n"
    "  std::vector<AttemptContext> attempt_stack_;\n"
    "  // Where a bare `attempt <expr>` sends its error: the enclosing group's slot and\n"
    "  // the block label that dispatches it to that group's arms.\n"
    "  struct ErrorRoute {\n"
    "    tir::Value error_slot;\n"
    "    int dispatch_label = -1;\n"
    "  };\n"
    "  std::vector<ErrorRoute> error_routes_;",
)
save(p, t, crlf)
print("Builder.h")

# ---- Builder.cpp ----
p, t, crlf = load("compiler/lib/TIR/Builder.cpp")
start_marker = "// `attempt <expr> fetch_error { ... }`. The one slot the expression produces is"
end_marker = "// The discriminator check of `value is Type.Variant(...)`. The subject arrives"
start = t.index(start_marker)
end = t.index(end_marker)
body = pathlib.Path("build/p16c_lower_attempt.inc").read_text(encoding="utf-8")
assert body.startswith(start_marker)
t = t[:start] + body + t[end:]

# Resolve statement lowering.
t = sub(
    t,
    "    case Stmt::Kind::Fallback: {",
    "    case Stmt::Kind::Resolve: {\n"
    "      const auto& resolve = static_cast<const ResolveStmt&>(statement);\n"
    "      // Semantic analysis rejects a `resolve` with no enclosing group; an empty\n"
    "      // stack here means the pipeline skipped that diagnostic.\n"
    "      if (attempt_stack_.empty()) return;\n"
    "      const AttemptContext context = attempt_stack_.back();\n"
    "      tir::Value value = lower_expression(resolve.value(), function);\n"
    "      if (!context.result_slot.is_valid()) return;\n"
    "      tir::Op store;\n"
    "      store.kind = tir::OpKind::Store;\n"
    "      store.location = resolve.location();\n"
    "      store.lhs = context.result_slot;\n"
    "      store.operand = value;\n"
    "      store.result = context.result_slot;\n"
    "      function.add_operation(std::move(store));\n"
    "      tir::Op branch;\n"
    "      branch.kind = tir::OpKind::Branch;\n"
    "      branch.location = resolve.location();\n"
    "      branch.label_id = context.merge_label;\n"
    "      function.add_operation(std::move(branch));\n"
    "      return;\n"
    "    }\n"
    "    case Stmt::Kind::Fallback: {",
)
save(p, t, crlf)
print("Builder.cpp")
