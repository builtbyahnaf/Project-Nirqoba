import pathlib


def sub(t, old, new):
    assert t.count(old) == 1, (t.count(old), old[:90])
    return t.replace(old, new)


p = pathlib.Path("compiler/lib/TIR/Builder.cpp")
raw = p.read_bytes().decode("utf-8")
crlf = "\r\n" in raw
t = raw.replace("\r\n", "\n")

start_marker = "// `attempt <expr> fetch_error { ... }`. The one slot the expression produces is"
end_marker = "// The discriminator check of `value is Type.Variant(...)`. The subject arrives"
start = t.index(start_marker)
end = t.index(end_marker)
body = pathlib.Path("build/p16c_lower_attempt.inc").read_text(encoding="utf-8")
t = t[:start] + body + t[end:]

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
p.write_bytes(t.replace("\n", "\r\n" if crlf else "\n").encode("utf-8"))
print("Builder.cpp")
