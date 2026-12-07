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


# ------------------------------------------------- header: shared interface call check
p, t, crlf = load("compiler/include/nirqoba/Sema/TypeChecker.h")
t = sub(
    t,
    "  bool interface_accepts(const Type& expected, const Type& actual) const;",
    """  bool interface_accepts(const Type& expected, const Type& actual) const;
  // `s.area()` on an interface value: the signature comes from the interface, and
  // the call becomes a table lookup at run time.
  Type check_interface_call(CallExpr& call, const Type& receiver_type);""",
)
save(p, t, crlf)
print("TypeChecker.h")

p, t, crlf = load("compiler/lib/Sema/TypeChecker.cpp")

# ------------------------------------------------- the helper itself
old_inline_start = """    if (const InterfaceInfo* iface = interface_of(receiver_type)) {
      const auto method = iface->method_index.find(call.callee());"""
idx = t.index(old_inline_start)
end_marker = "    if (method_owner.is_struct()) {"
# Cut the inline block out of check_call and replace it with a call to the helper.
block_end = t.index(end_marker, idx)
t = t[:idx] + """    if (interface_of(receiver_type) != nullptr)
      return check_interface_call(call, receiver_type);
""" + t[block_end:]

# Define the helper before check_call.
helper = """Type TypeChecker::check_interface_call(CallExpr& call, const Type& receiver_type) {
  const InterfaceInfo* iface = interface_of(receiver_type);
  if (iface == nullptr) return Type::error();
  const auto method = iface->method_index.find(call.callee());
  if (method == iface->method_index.end()) {
    diagnostics_.error(diag::kUndefinedName, call.location(),
                       "interface '" + iface->name + "' has no method '" +
                           call.callee() + "'");
    for (const ExprPtr& argument : call.arguments())
      check_expression(const_cast<Expr&>(*argument));
    return Type::error();
  }
  const FunctionDecl& signature = *iface->methods[method->second];
  const std::vector<Parameter>& declared = signature.parameters();
  if (call.arguments().size() != declared.size()) {
    diagnostics_.error(
        diag::kPrintArity, call.location(),
        "method '" + call.callee() + "' expects " + std::to_string(declared.size()) +
            " argument" + (declared.size() == 1 ? "" : "s") + ", but " +
            std::to_string(call.arguments().size()) + " were given");
  }
  const size_t count = std::min(call.arguments().size(), declared.size());
  for (size_t i = 0; i < count; ++i) {
    const Type expected = resolve_aggregate_type(declared[i].type);
    const Type outer_expected = expected_value_type_;
    expected_value_type_ = expected;
    const Type actual = check_expression(const_cast<Expr&>(*call.arguments()[i]));
    expected_value_type_ = outer_expected;
    if (actual.is_valid() && actual != expected && !interface_accepts(expected, actual)) {
      diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                         "argument " + std::to_string(i + 1) + " of '" + call.callee() +
                             "' must be of type '" + expected.to_string() + "', not '" +
                             actual.to_string() + "'");
    }
  }
  for (size_t i = count; i < call.arguments().size(); ++i)
    check_expression(const_cast<Expr&>(*call.arguments()[i]));
  return resolve_aggregate_type(signature.return_type());
}

Type TypeChecker::check_call(CallExpr& call) {"""
t = sub(t, "Type TypeChecker::check_call(CallExpr& call) {", helper)

# ------------------------------------------------- dotted callee: an interface receiver
t = sub(
    t,
    """      if (owner.is_struct()) {
        if (const ClassInfo* info = find_class(owner.struct_name())) {""",
    """      if (owner.is_struct()) {
        if (interface_of(owner) != nullptr) {
          auto receiver_expr = make_unique<NameExpr>(call.location(), receiver);
          receiver_expr->set_type(symbol->type);
          call.set_receiver(std::move(receiver_expr));
          call.set_method_call(true);
          return check_interface_call(call, owner);
        }
        if (const ClassInfo* info = find_class(owner.struct_name())) {""",
)

# ------------------------------------------------- module driver registration
t = sub(
    t,
    """  for (const auto& unit : modules) {
    if (!unit || !unit->ast) continue;
    report_unimplemented_declarations(*unit->ast);
  }""",
    """  for (const auto& unit : modules) {
    if (!unit || !unit->ast) continue;
    report_unimplemented_declarations(*unit->ast);
  }

  // Interfaces are per module too: a name resolves in its own module and, when
  // that module is the entry one, under its bare name everywhere.
  for (const auto& unit : modules) {
    if (!unit || !unit->ast) continue;
    current_module_ = unit->name;
    register_interfaces(*unit->ast);
  }""",
)
t = sub(
    t,
    """  // Pass 1: register function signatures. Symbols are `module.name` except in
  // the root module, whose functions keep bare names so the entry point is
  // emitted as `main`.""",
    """  // Each `impl` is validated against the interface signatures and the struct
  // catalog, now that both exist.
  for (const auto& unit : modules) {
    if (!unit || !unit->ast) continue;
    current_module_ = unit->name;
    check_impls(*unit->ast);
  }

  // Pass 1: register function signatures. Symbols are `module.name` except in
  // the root module, whose functions keep bare names so the entry point is
  // emitted as `main`.""",
)
t = sub(
    t,
    """  register_classes(*unit->ast);
    register_async_links(*unit->ast, unit.get() == entry_unit);""",
    """  register_classes(*unit->ast);
    register_interfaces(*unit->ast);
    register_async_links(*unit->ast, unit.get() == entry_unit);""",
)
save(p, t, crlf)
print("TypeChecker.cpp")
