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


# ---------------------------------------------------------------- Builder.h
p, t, crlf = load("compiler/include/nirqoba/TIR/Builder.h")
t = sub(
    t,
    "  tir::Value resolve_lvalue_ptr(const Expr& target, tir::Function& function);",
    """  tir::Value resolve_lvalue_ptr(const Expr& target, tir::Function& function);
  // Interfaces, vtable construction, and dynamic dispatch.
  static bool is_interface_object(const Type& type);
  void register_interface_catalog(const Program& program);
  // The interface a lowered interface value names, from its `__iface_` type name.
  static std::string interface_name_of(const Type& type);
  // Lowers `expression` and, when `target` is an interface the value does not yet
  // have, builds the `{ data_ptr, vtable_ptr }` object it stands for.
  tir::Value lower_coerced(const Expr& expression, const Type& target,
                           tir::Function& function);
  // The `{ data_ptr, vtable_ptr }` value for one concrete value.
  tir::Value lower_interface_value(const tir::Value& concrete,
                                   const Type& concrete_type,
                                   const Type& interface_type,
                                   tir::Function& function,
                                   const SourceLocation& location);
  // `s.area()` on an interface value: load the table entry and call through it.
  tir::Value lower_interface_method_call(const CallExpr& call,
                                         tir::Function& function);
  // The declared type of one argument, so arguments can be coerced at the call.
  Type call_argument_type(const CallExpr& call, std::size_t index) const;""",
)
t = sub(
    t,
    "  tir::Function* current_function_ = nullptr;",
    """  tir::Function* current_function_ = nullptr;
  // Interface method names in declaration order (the vtable's order), and each
  // implementation's symbols in that same order.
  std::unordered_map<std::string, std::vector<std::string>> interface_methods_;
  std::unordered_map<std::string, std::vector<std::string>> impl_vtables_;
  // Declared functions by name, for argument target types.
  std::unordered_map<std::string, const FunctionDecl*> functions_by_name_;
  // Symbol prefix of the module being lowered (empty for the root module).
  std::string symbol_prefix_;""",
)
save(p, t, crlf)
print("Builder.h")

# ---------------------------------------------------------------- Builder.cpp
p, t, crlf = load("compiler/lib/TIR/Builder.cpp")

# Catalog in both entry points.
t = sub(
    t,
    """void TirBuilder::lower_module(const string& symbol_prefix, const Program& program,
                              tir::Module& module) {
  for (const auto& function : program.functions()) {""",
    """void TirBuilder::lower_module(const string& symbol_prefix, const Program& program,
                              tir::Module& module) {
  symbol_prefix_ = symbol_prefix;
  register_interface_catalog(program);
  for (const auto& function : program.functions()) {""",
)

# Binding coercion.
t = sub(
    t,
    """      const auto& declaration = static_cast<const VariableDeclarationStmt&>(statement);
      tir::Value initial = lower_expression(declaration.initializer(), function);
      const Type slot_type = declaration.has_annotation() ? declaration.annotation() : initial.type;""",
    """      const auto& declaration = static_cast<const VariableDeclarationStmt&>(statement);
      const Type declared_type = declaration.has_annotation()
                                     ? declaration.annotation()
                                     : Type{};
      tir::Value initial = lower_coerced(declaration.initializer(), declared_type, function);
      const Type slot_type = declaration.has_annotation() ? declaration.annotation() : initial.type;""",
)

# Argument coercion: index the loop so each argument knows its declared type.
t = sub(
    t,
    """      for (const auto& argument : call.arguments()) {
        TransferContextGuard guard(transfer_context_, tir::TransferKind::Argument);
        const tir::Value value = lower_expression(*argument, function);""",
    """      for (std::size_t argument_index = 0; argument_index < call.arguments().size();
           ++argument_index) {
        const ExprPtr& argument = call.arguments()[argument_index];
        TransferContextGuard guard(transfer_context_, tir::TransferKind::Argument);
        const tir::Value value = lower_coerced(
            *argument, call_argument_type(call, argument_index), function);""",
)

# Dynamic dispatch takes precedence over the static `Class_method(&instance, ...)`.
t = sub(
    t,
    """      if (call.is_method_call() && call.receiver() != nullptr) {
        // A pointer receiver already is the instance's address; a value receiver is
        // addressed by the slot that holds it.""",
    """      if (call.is_method_call() && call.receiver() != nullptr &&
          is_interface_object(call.receiver()->type())) {
        return lower_interface_method_call(call, function);
      }
      if (call.is_method_call() && call.receiver() != nullptr) {
        // A pointer receiver already is the instance's address; a value receiver is
        // addressed by the slot that holds it.""",
)

# Returning a concrete value where an interface is declared.
t = sub(
    t,
    """        TransferContextGuard guard(transfer_context_, tir::TransferKind::Return);
        op.operand = lower_expression(*return_statement.value(), function);""",
    """        TransferContextGuard guard(transfer_context_, tir::TransferKind::Return);
        op.operand = lower_coerced(*return_statement.value(),
                                   function.return_type(), function);""",
)
save(p, t, crlf)
print("Builder.cpp (patched)")
