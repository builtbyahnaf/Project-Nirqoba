// ---------------------------------------------------------------- interfaces
bool TirBuilder::is_interface_object(const Type& type) {
  return type.is_struct() && type.struct_name().rfind("__iface_", 0) == 0;
}

std::string TirBuilder::interface_name_of(const Type& type) {
  if (!is_interface_object(type)) return {};
  return type.struct_name().substr(std::string("__iface_").size());
}

void TirBuilder::register_interface_catalog(const Program& program) {
  interface_methods_.clear();
  impl_vtables_.clear();
  functions_by_name_.clear();
  for (const auto& function : program.functions()) {
    if (!function) continue;
    functions_by_name_.emplace(function->name(), function.get());
  }
  auto add = [&](const std::string& name,
                 const std::vector<std::unique_ptr<FunctionDecl>>& methods) {
    std::vector<std::string>& order = interface_methods_[name];
    for (const auto& method : methods)
      if (method) order.push_back(method->name());
  };
  for (const auto& decl : program.interfaces()) add(decl->name(), decl->methods());
  for (const auto& decl : program.traits()) add(decl->name(), decl->methods());
  // Each implementation's table lists the symbols in the interface's own order,
  // so the index a call uses is the index the interface declared.
  for (const auto& impl : program.impls()) {
    const auto order = interface_methods_.find(impl->interface_name());
    if (order == interface_methods_.end()) continue;
    std::vector<std::string> symbols;
    for (const std::string& method : order->second) {
      std::string symbol;
      for (const Program::ImplMethodLink& link : program.impl_methods()) {
        if (link.interface_name == impl->interface_name() &&
            link.target_name == impl->target_name() &&
            link.method_name == method && link.declaration != nullptr) {
          symbol = link.declaration->name();
          break;
        }
      }
      symbols.push_back(std::move(symbol));
    }
    impl_vtables_[impl->interface_name() + " for " + impl->target_name()] =
        std::move(symbols);
  }
}

Type TirBuilder::call_argument_type(const CallExpr& call, std::size_t index) const {
  std::string name = call.has_resolved_symbol() ? call.resolved_symbol() : call.callee();
  auto found = functions_by_name_.find(name);
  if (found == functions_by_name_.end() && !symbol_prefix_.empty()) {
    const std::string prefix = symbol_prefix_ + ".";
    if (name.rfind(prefix, 0) == 0)
      found = functions_by_name_.find(name.substr(prefix.size()));
  }
  if (found == functions_by_name_.end() || found->second == nullptr) return Type{};
  const auto& parameters = found->second->parameters();
  const std::size_t offset = (call.is_method_call() ? 1 : 0) + index;
  if (offset >= parameters.size()) return Type{};
  return parameters[offset].type;
}

tir::Value TirBuilder::lower_coerced(const Expr& expression, const Type& target,
                                     tir::Function& function) {
  const tir::Value value = lower_expression(expression, function);
  if (!value.is_valid() || !is_interface_object(target)) return value;
  if (is_interface_object(expression.type())) return value;
  return lower_interface_value(value, expression.type(), target, function,
                               expression.location());
}

tir::Value TirBuilder::lower_interface_value(const tir::Value& concrete,
                                             const Type& concrete_type,
                                             const Type& interface_type,
                                             tir::Function& function,
                                             const SourceLocation& location) {
  const std::string interface_name = interface_name_of(interface_type);
  const std::string target_name =
      concrete_type.is_struct() ? concrete_type.struct_name() : concrete_type.to_string();
  const auto table = impl_vtables_.find(interface_name + " for " + target_name);
  if (table == impl_vtables_.end()) {
    diagnostics_.error(diag::kTypeMismatch, location,
                       "'" + target_name + "' does not implement '" + interface_name + "'");
    return tir::Value{};
  }

  const Type object_pointer = Type::pointer_type(Type::void_type());

  // The object's address. A pointer already is that address; a value is stored in
  // a slot of its own so the interface can hold its address.
  tir::Value data_pointer;
  if (concrete_type.is_pointer()) {
    data_pointer = concrete;
  } else {
    tir::Value slot = function.allocate_value(concrete_type);
    tir::Op store;
    store.kind = tir::OpKind::Store;
    store.location = location;
    store.lhs = slot;
    store.operand = concrete;
    store.result = slot;
    function.add_operation(std::move(store));
    data_pointer = function.allocate_value(object_pointer);
    tir::Op address;
    address.kind = tir::OpKind::AddressOf;
    address.location = location;
    address.operand = slot;
    address.result = data_pointer;
    function.add_operation(std::move(address));
  }

  // The table: one function pointer per interface method, in declaration order.
  const Type table_type = Type::array_type(object_pointer, table->second.size());
  tir::Value table_slot = function.allocate_value(table_type);
  {
    tir::Op alloca;
    alloca.kind = tir::OpKind::ArrayAlloca;
    alloca.location = location;
    alloca.result = table_slot;
    alloca.slot_name = "$iface_vtable";
    alloca.integer_value = static_cast<long long>(table->second.size());
    function.add_operation(std::move(alloca));
  }
  for (std::size_t i = 0; i < table->second.size(); ++i) {
    const std::string& entry = table->second[i];
    if (entry.empty()) continue;
    tir::Value fn = function.allocate_value(object_pointer);
    {
      tir::Op reference;
      reference.kind = tir::OpKind::FunctionRef;
      reference.location = location;
      reference.callee = symbol_prefix_.empty() ? entry : symbol_prefix_ + "." + entry;
      reference.result = fn;
      function.add_operation(std::move(reference));
    }
    tir::Value index = function.allocate_value(Type::int_type());
    {
      tir::Op constant;
      constant.kind = tir::OpKind::ConstantInt;
      constant.location = location;
      constant.result = index;
      constant.integer_value = static_cast<long long>(i);
      function.add_operation(std::move(constant));
    }
    tir::Value element = function.allocate_value(object_pointer);
    {
      tir::Op gep;
      gep.kind = tir::OpKind::GetElementPtr;
      gep.location = location;
      gep.lhs = table_slot;
      gep.operand = index;
      gep.field_index = static_cast<int>(i);
      gep.result = element;
      function.add_operation(std::move(gep));
    }
    tir::Op store;
    store.kind = tir::OpKind::Store;
    store.location = location;
    store.lhs = element;
    store.operand = fn;
    store.result = element;
    function.add_operation(std::move(store));
  }

  tir::Value table_pointer = function.allocate_value(object_pointer);
  {
    tir::Value zero = function.allocate_value(Type::int_type());
    tir::Op constant;
    constant.kind = tir::OpKind::ConstantInt;
    constant.location = location;
    constant.result = zero;
    constant.integer_value = 0;
    function.add_operation(std::move(constant));
    tir::Op gep;
    gep.kind = tir::OpKind::GetElementPtr;
    gep.location = location;
    gep.lhs = table_slot;
    gep.operand = zero;
    gep.field_index = -1;
    gep.result = table_pointer;
    function.add_operation(std::move(gep));
  }

  tir::Value object = function.allocate_value(interface_type);
  tir::Op pack;
  pack.kind = tir::OpKind::AggregatePack;
  pack.location = location;
  pack.result = object;
  pack.aggregate_elements.push_back(data_pointer);
  pack.aggregate_elements.push_back(table_pointer);
  function.add_operation(std::move(pack));
  return object;
}

tir::Value TirBuilder::lower_interface_method_call(const CallExpr& call,
                                                   tir::Function& function) {
  const Type receiver_type = call.receiver()->type();
  const std::string interface_name = interface_name_of(receiver_type);
  const auto order = interface_methods_.find(interface_name);
  if (order == interface_methods_.end()) {
    diagnostics_.error(kUnresolvedSymbol, call.location(),
                       "internal: no interface named '" + interface_name + "'");
    return tir::Value{};
  }
  std::size_t index = order->second.size();
  for (std::size_t i = 0; i < order->second.size(); ++i) {
    if (order->second[i] == call.callee()) {
      index = i;
      break;
    }
  }
  if (index == order->second.size()) {
    diagnostics_.error(kUnresolvedSymbol, call.location(),
                       "interface '" + interface_name + "' has no method '" +
                           call.callee() + "'");
    return tir::Value{};
  }

  tir::Value object = lower_expression(*call.receiver(), function);
  if (!object.is_valid()) return tir::Value{};
  const Type object_pointer = Type::pointer_type(Type::void_type());

  tir::Value data_pointer = function.allocate_value(object_pointer);
  {
    tir::Op extract;
    extract.kind = tir::OpKind::AggregateExtract;
    extract.location = call.location();
    extract.operand = object;
    extract.field_index = 0;
    extract.result = data_pointer;
    function.add_operation(std::move(extract));
  }
  tir::Value table_pointer = function.allocate_value(object_pointer);
  {
    tir::Op extract;
    extract.kind = tir::OpKind::AggregateExtract;
    extract.location = call.location();
    extract.operand = object;
    extract.field_index = 1;
    extract.result = table_pointer;
    function.add_operation(std::move(extract));
  }
  tir::Value index_value = function.allocate_value(Type::int_type());
  {
    tir::Op constant;
    constant.kind = tir::OpKind::ConstantInt;
    constant.location = call.location();
    constant.result = index_value;
    constant.integer_value = static_cast<long long>(index);
    function.add_operation(std::move(constant));
  }
  tir::Value entry_pointer = function.allocate_value(object_pointer);
  {
    tir::Op gep;
    gep.kind = tir::OpKind::GetElementPtr;
    gep.location = call.location();
    gep.lhs = table_pointer;
    gep.operand = index_value;
    gep.field_index = -1;
    gep.result = entry_pointer;
    function.add_operation(std::move(gep));
  }
  tir::Value callee = function.allocate_value(
      Type::pointer_type(Type::any_function_type()));
  {
    tir::Op load;
    load.kind = tir::OpKind::Load;
    load.location = call.location();
    load.lhs = entry_pointer;
    load.result = callee;
    function.add_operation(std::move(load));
  }

  std::vector<tir::Value> arguments;
  arguments.push_back(data_pointer);
  for (const ExprPtr& argument : call.arguments()) {
    const tir::Value value = lower_expression(*argument, function);
    if (!value.is_valid()) return tir::Value{};
    arguments.push_back(value);
  }

  tir::Value result;
  const Type result_type = call.type();
  if (result_type.is_valid() && !result_type.is_void())
    result = function.allocate_value(result_type);
  tir::Op invoke;
  invoke.kind = tir::OpKind::CallIndirect;
  invoke.location = call.location();
  invoke.operand = callee;
  invoke.arguments = std::move(arguments);
  invoke.result = result;
  function.add_operation(std::move(invoke));
  return result;
}

