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
p, t, crlf = load("compiler/include/nirqoba/TIR/Builder.h")
t = sub(
    t,
    "  // The declared type of one argument, so arguments can be coerced at the call.\n  Type call_argument_type(const CallExpr& call, std::size_t index) const;",
    """  // The declared type of one argument, so arguments can be coerced at the call.
  Type call_argument_type(const CallExpr& call, std::size_t index) const;
  // The interface's drop entry for a concrete type: the standard teardown that
  // takes the object pointer. Created once per type and module, and referenced by
  // slot 0 of every table the type appears in.
  std::string ensure_drop_function(const Type& concrete_type);
  // `__iface_drop`: release the object an interface owns by calling its table's
  // slot 0 with the object pointer.
  void emit_interface_drop(const DeferredCall& deferred, tir::Function& function);
  // Symbol of `name` as the module being lowered emits it.
  std::string qualified_symbol(const std::string& name) const;
  tir::Module* current_module_ = nullptr;
  std::unordered_set<std::string> drop_functions_;""",
)
save(p, t, crlf)
print("Builder.h")

# ------------------------------------------------------------------ source
p, t, crlf = load("compiler/lib/TIR/Builder.cpp")
t = sub(
    t,
    "  symbol_prefix_ = symbol_prefix;\n  register_interface_catalog(program);",
    "  symbol_prefix_ = symbol_prefix;\n  current_module_ = &module;\n"
    "  register_interface_catalog(program);",
)

# Replace the runtime table construction with one reference to the static table.
old_start = "  // The table: one function pointer per interface method, in declaration order."
idx = t.index(old_start)
end_marker = "  tir::Value object = function.allocate_value(interface_type);"
end = t.index(end_marker, idx)
t = t[:idx] + """  // The table is a compile-time global: slot 0 is the concrete type's drop entry
  // and the remaining slots are the interface's methods in declaration order. The
  // coercion takes its address, so nothing is built while the program runs.
  std::vector<std::string> entries;
  entries.push_back(ensure_drop_function(concrete_type));
  for (const std::string& method : table->second) {
    entries.push_back(method.empty() ? entries.front() : qualified_symbol(method));
  }
  tir::Value table_pointer = function.allocate_value(object_pointer);
  {
    tir::Op reference;
    reference.kind = tir::OpKind::VtableRef;
    reference.location = location;
    reference.callee =
        qualified_symbol("__nrq_vtable_" + interface_name + "_" + target_name);
    reference.release_callees = std::move(entries);
    reference.result = table_pointer;
    function.add_operation(std::move(reference));
  }

""" + t[end:]

# Slot 0 is the drop entry, so method i lives at i + 1.
t = sub(
    t,
    """    constant.result = index_value;
    constant.integer_value = static_cast<long long>(index);""",
    """    constant.result = index_value;
    // Slot 0 is the drop entry; the interface's methods follow it in order.
    constant.integer_value = static_cast<long long>(index + 1);""",
)

# A binding that owns a heap object owns it through the interface.
t = sub(
    t,
    """      scopes_.back().emplace(declaration.name(), slot);
      // The binding owns the aggregate, and the aggregate owns its managed""",
    """      scopes_.back().emplace(declaration.name(), slot);
      // An interface made from an allocated object owns that object: the object has
      // no other binding to release it, so the interface's own table carries the
      // teardown that scope exit invokes.
      if (is_interface_object(slot_type) &&
          declaration.initializer().type().is_pointer() &&
          !declaration.initializer().transfers_ownership()) {
        DeferredCall cleanup;
        cleanup.callee = "__iface_drop";
        cleanup.location = declaration.location();
        cleanup.automatic = true;
        cleanup.owner_slot = slot;
        deferred_expressions_.back().push_back(std::move(cleanup));
      }
      // The binding owns the aggregate, and the aggregate owns its managed""",
)

# Drop hook.
t = sub(
    t,
    """      if (deferred->callee == "print" && deferred->arguments.size() == 1) {""",
    """      if (deferred->callee == "__iface_drop") {
        emit_interface_drop(*deferred, function);
        continue;
      }
      if (deferred->callee == "print" && deferred->arguments.size() == 1) {""",
)

impl = r'''
std::string TirBuilder::qualified_symbol(const std::string& name) const {
  return symbol_prefix_.empty() ? name : symbol_prefix_ + "." + name;
}

std::string TirBuilder::ensure_drop_function(const Type& concrete_type) {
  const std::string target =
      concrete_type.is_struct() ? concrete_type.struct_name() : concrete_type.to_string();
  const std::string symbol = qualified_symbol("__nrq_drop_" + target);
  if (current_module_ == nullptr || !drop_functions_.insert(symbol).second)
    return symbol;
  // The concrete type's teardown: one call with the object pointer. It is a real
  // function in the module so the table can hold its address, and every table the
  // type appears in shares it.
  auto body = std::make_unique<tir::Function>(symbol, Type::void_type());
  const Type object_pointer = Type::pointer_type(Type::void_type());
  tir::Value self = body->allocate_value(object_pointer);
  body->add_parameter("self", object_pointer, self);
  tir::Op release;
  release.kind = tir::OpKind::Call;
  release.callee = "memory.deallocate";
  release.arguments.push_back(self);
  body->add_operation(std::move(release));
  tir::Op finish;
  finish.kind = tir::OpKind::Return;
  body->add_operation(std::move(finish));
  current_module_->add_function(std::move(body));
  return symbol;
}

void TirBuilder::emit_interface_drop(const DeferredCall& deferred,
                                     tir::Function& function) {
  if (!deferred.owner_slot.is_valid()) return;
  const Type object_pointer = Type::pointer_type(Type::void_type());
  tir::Value object = load_value(function, deferred.location, deferred.owner_slot);
  if (!object.is_valid()) return;

  tir::Value table = function.allocate_value(object_pointer);
  {
    tir::Op extract;
    extract.kind = tir::OpKind::AggregateExtract;
    extract.location = deferred.location;
    extract.operand = object;
    extract.field_index = 1;
    extract.result = table;
    function.add_operation(std::move(extract));
  }
  tir::Value data = function.allocate_value(object_pointer);
  {
    tir::Op extract;
    extract.kind = tir::OpKind::AggregateExtract;
    extract.location = deferred.location;
    extract.operand = object;
    extract.field_index = 0;
    extract.result = data;
    function.add_operation(std::move(extract));
  }
  tir::Value index = function.allocate_value(Type::int_type());
  {
    tir::Op constant;
    constant.kind = tir::OpKind::ConstantInt;
    constant.location = deferred.location;
    constant.result = index;
    constant.integer_value = 0;
    function.add_operation(std::move(constant));
  }
  const Type callable = Type::pointer_type(Type::any_function_type());
  tir::Value entry = function.allocate_value(callable);
  {
    tir::Op gep;
    gep.kind = tir::OpKind::GetElementPtr;
    gep.location = deferred.location;
    gep.lhs = table;
    gep.operand = index;
    gep.field_index = -1;
    gep.result = entry;
    function.add_operation(std::move(gep));
  }
  tir::Value teardown = function.allocate_value(callable);
  {
    tir::Op load;
    load.kind = tir::OpKind::Load;
    load.location = deferred.location;
    load.lhs = entry;
    load.result = teardown;
    function.add_operation(std::move(load));
  }
  tir::Op invoke;
  invoke.kind = tir::OpKind::CallIndirect;
  invoke.location = deferred.location;
  invoke.operand = teardown;
  invoke.arguments.push_back(data);
  function.add_operation(std::move(invoke));
}
'''
marker = "}  // namespace nirq"
idx = t.rindex(marker)
t = t[:idx] + impl.lstrip("\n") + "\n" + t[idx:]
save(p, t, crlf)
print("Builder.cpp")
