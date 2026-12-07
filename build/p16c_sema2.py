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


p, t, crlf = load("compiler/lib/Sema/TypeChecker.cpp")

helper = """// Labels declared inside a group body. A nested attempt's own body is reached only
// through an expression, so it is not walked: its labels belong to that group.
static void collect_group_labels(const Stmt& statement,
                                 std::unordered_set<std::string>& labels) {
  switch (statement.kind()) {
    case Stmt::Kind::Label: {
      const auto& label = static_cast<const LabelStmt&>(statement);
      labels.insert(label.name());
      if (label.body()) collect_group_labels(*label.body(), labels);
      return;
    }
    case Stmt::Kind::Block: {
      for (const StmtPtr& child : static_cast<const BlockStmt&>(statement).statements())
        collect_group_labels(*child, labels);
      return;
    }
    case Stmt::Kind::If: {
      const auto& branch = static_cast<const IfStmt&>(statement);
      collect_group_labels(branch.then_branch(), labels);
      if (branch.else_branch()) collect_group_labels(*branch.else_branch(), labels);
      return;
    }
    case Stmt::Kind::While:
      collect_group_labels(static_cast<const WhileStmt&>(statement).body(), labels);
      return;
    case Stmt::Kind::Switch: {
      for (const SwitchCase& arm : static_cast<const SwitchStmt&>(statement).cases())
        if (arm.body) collect_group_labels(*arm.body, labels);
      return;
    }
    default:
      return;
  }
}

"""
t = sub(t, "// The success and error payloads of a `Result<T, E>` shape, or false when the type",
        helper + "// The success and error payloads of a `Result<T, E>` shape, or false when the type")

t = sub(t, "void TypeChecker::check_function(FunctionDecl& function) {",
        "void TypeChecker::check_function(FunctionDecl& function) {\n"
        "  labels_inside_groups_.clear();")
save(p, t, crlf)
print("TypeChecker.cpp helpers")
