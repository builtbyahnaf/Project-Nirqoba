import pathlib


def load(path):
    p = pathlib.Path(path)
    raw = p.read_bytes().decode("utf-8")
    return p, raw.replace("\r\n", "\n"), ("\r\n" in raw)


def save(p, t, crlf):
    p.write_bytes(t.replace("\n", "\r\n" if crlf else "\n").encode("utf-8"))


def sub(t, old, new):
    assert t.count(old) == 1, (t.count(old), old[:120])
    return t.replace(old, new)


# ------------------------------------------------------------------ header
p, t, crlf = load("compiler/include/nirqoba/Sema/TypeChecker.h")
t = sub(
    t,
    "  const AsyncInfo* find_async_function(const std::string& name) const;",
    """  const AsyncInfo* find_async_function(const std::string& name) const;
  // An `interface` (or `trait`) declaration: a set of method signatures a type
  // may promise to provide. The order is the vtable's order.
  struct InterfaceInfo {
    std::string name;
    std::vector<const FunctionDecl*> methods;
    std::unordered_map<std::string, size_t> method_index;
    SourceLocation location;
  };
  // One type's implementation of one interface.
  struct ImplInfo {
    std::string interface_name;
    std::string target_name;
    std::unordered_map<std::string, const FunctionDecl*> methods;
  };
  const InterfaceInfo* find_interface(const std::string& name) const;
  // The value an interface is at run time: `{ data_ptr, vtable_ptr }`.
  static Type interface_object_type(const std::string& name);
  const InterfaceInfo* interface_of(const Type& type) const;
  // True when a value of `actual` may stand where `expected` is wanted, either
  // because both are the same interface or because `actual` implements it.
  bool interface_accepts(const Type& expected, const Type& actual) const;""",
)
t = sub(
    t,
    "  void register_async_links(Program& program, bool register_bare);",
    """  void register_async_links(Program& program, bool register_bare);
  // Catalogs every interface (and trait) signature set, then validates each
  // `impl` against it: every method present, matching, and nothing extra.
  void register_interfaces(Program& program);
  void check_impls(Program& program);""",
)
t = sub(
    t,
    "  std::unordered_map<std::string, AsyncInfo> async_functions_;",
    """  std::unordered_map<std::string, AsyncInfo> async_functions_;
  std::unordered_map<std::string, InterfaceInfo> interfaces_;
  std::unordered_map<std::string, ImplInfo> impls_;""",
)
save(p, t, crlf)
print("TypeChecker.h")

# ------------------------------------------------------------------ source
p, t, crlf = load("compiler/lib/Sema/TypeChecker.cpp")

# 1. The guardrail is gone: both declaration kinds are catalogs now.
t = sub(
    t,
    """void TypeChecker::report_unimplemented_declarations(const Program& program) {
  for (const auto& decl : program.traits())
    diagnostics_.error(diag::kReservedAfterMvp, decl->location(),
                       "trait '" + decl->name() +
                           "' is reserved for post-1.0: traits are not part of "
                           "this release's dispatch model");
  for (const auto& decl : program.interfaces())
    diagnostics_.error(diag::kReservedAfterMvp, decl->location(),
                       "interface '" + decl->name() +
                           "' is reserved for post-1.0: interfaces are not part "
                           "of this release's dispatch model");
}""",
    """void TypeChecker::report_unimplemented_declarations(const Program& program) {
  // Interfaces and traits are implemented: `register_interfaces` catalogs their
  // signatures and `check_impls` validates the blocks that satisfy them, so there
  // is no reservation left to report. The entry point stays because both module
  // checkers call it, and a later structural primitive can report here again.
  (void)program;
}

namespace {
// Every interface value is this struct: the address of the concrete value and
// the address of the table of the methods that act on it. The name carries the
// prefix so a value of the interface type is distinguishable from the concrete
// struct it was made from.
constexpr const char* kInterfaceObjectPrefix = "__iface_";
}  // namespace

Type TypeChecker::interface_object_type(const std::string& name) {
  return Type::struct_type(
      std::string(kInterfaceObjectPrefix) + name,
      {{"data", Type::pointer_type(Type::void_type())},
       {"vtable", Type::pointer_type(Type::void_type())}});
}

const TypeChecker::InterfaceInfo* TypeChecker::find_interface(
    const std::string& name) const {
  if (name.find('.') != std::string::npos) {
    auto it = interfaces_.find(name);
    return it != interfaces_.end() ? &it->second : nullptr;
  }
  if (!current_module_.empty()) {
    auto local = interfaces_.find(current_module_ + "." + name);
    if (local != interfaces_.end()) return &local->second;
  }
  auto it = interfaces_.find(name);
  return it != interfaces_.end() ? &it->second : nullptr;
}

const TypeChecker::InterfaceInfo* TypeChecker::interface_of(const Type& type) const {
  if (!type.is_struct()) return nullptr;
  const std::string& name = type.struct_name();
  const std::string prefix(kInterfaceObjectPrefix);
  if (name.rfind(prefix, 0) != 0) return nullptr;
  return find_interface(name.substr(prefix.size()));
}

bool TypeChecker::interface_accepts(const Type& expected, const Type& actual) const {
  const InterfaceInfo* wanted = interface_of(expected);
  if (wanted == nullptr) return false;
  if (actual == expected) return true;
  const InterfaceInfo* provided = interface_of(actual);
  if (provided != nullptr) return provided->name == wanted->name;
  // A concrete value stands for its interface when an `impl` exists. The value is
  // addressed, not copied: the interface keeps the object it was made from.
  if (!actual.is_struct()) return false;
  return impls_.count(wanted->name + " for " + actual.struct_name()) != 0;
}

void TypeChecker::register_interfaces(Program& program) {
  auto add = [&](const std::string& name,
                 const std::vector<std::unique_ptr<FunctionDecl>>& methods,
                 const SourceLocation& location) {
    InterfaceInfo info;
    info.name = name;
    info.location = location;
    for (const auto& method : methods) {
      if (!method) continue;
      if (info.method_index.count(method->name()) != 0) {
        diagnostics_.error(diag::kDuplicateName, method->location(),
                           "'" + name + "' declares method '" + method->name() +
                               "' more than once");
        continue;
      }
      info.method_index[method->name()] = info.methods.size();
      info.methods.push_back(method.get());
    }
    if (!current_module_.empty())
      interfaces_.emplace(current_module_ + "." + name, info);
    interfaces_.emplace(name, move(info));
  };
  for (const auto& decl : program.interfaces())
    add(decl->name(), decl->methods(), decl->location());
  for (const auto& decl : program.traits())
    add(decl->name(), decl->methods(), decl->location());
}

void TypeChecker::check_impls(Program& program) {
  for (const auto& impl : program.impls()) {
    const InterfaceInfo* iface = find_interface(impl->interface_name());
    if (iface == nullptr) {
      if (find_struct(impl->interface_name()) != nullptr) {
        diagnostics_.error(diag::kTypeMismatch, impl->location(),
                           "'" + impl->interface_name() +
                               "' is a struct, not an interface; 'impl' names the "
                               "interface first: 'impl <interface> for <type>'");
      } else {
        diagnostics_.error(diag::kUndefinedName, impl->location(),
                           "unknown interface '" + impl->interface_name() + "'");
      }
      continue;
    }
    if (find_struct(impl->target_name()) == nullptr) {
      diagnostics_.error(diag::kUndefinedName, impl->location(),
                         "unknown type '" + impl->target_name() +
                             "' in 'impl " + iface->name + " for " +
                             impl->target_name() + "'");
      continue;
    }
    const std::string key = iface->name + " for " + impl->target_name();
    if (impls_.count(key) != 0) {
      diagnostics_.error(diag::kDuplicateName, impl->location(),
                         "'" + impl->target_name() + "' already implements '" +
                             iface->name + "'");
      continue;
    }

    ImplInfo info;
    info.interface_name = iface->name;
    info.target_name = impl->target_name();
    for (const Program::ImplMethodLink& link : program.impl_methods()) {
      if (link.interface_name != impl->interface_name() ||
          link.target_name != impl->target_name() || link.declaration == nullptr)
        continue;
      if (!info.methods.emplace(link.method_name, link.declaration).second) {
        diagnostics_.error(diag::kDuplicateName, link.declaration->location(),
                           "'" + link.method_name + "' is implemented more than once "
                           "for '" + impl->target_name() + "'");
      }
    }

    for (const FunctionDecl* signature : iface->methods) {
      const auto implemented = info.methods.find(signature->name());
      if (implemented == info.methods.end()) {
        std::string expected_list;
        for (const FunctionDecl* method : iface->methods) {
          if (!expected_list.empty()) expected_list += ", ";
          expected_list += method->name();
        }
        diagnostics_.error(diag::kTypeMismatch, impl->location(),
                           "'impl " + iface->name + " for " + impl->target_name() +
                               "' is incomplete: it does not implement '" +
                               signature->name() + "'. The interface declares: " +
                               expected_list);
        continue;
      }
      const FunctionDecl& body = *implemented->second;
      const Type want_return = resolve_aggregate_type(signature->return_type());
      const Type got_return = resolve_aggregate_type(body.return_type());
      if (want_return != got_return) {
        diagnostics_.error(diag::kTypeMismatch, body.location(),
                           "'" + body.name() + "' implements '" + signature->name() +
                               "' as returning '" + got_return.to_string() +
                               "', but the interface declares '" +
                               want_return.to_string() + "'");
      }
      const std::vector<Parameter>& want = signature->parameters();
      const std::vector<Parameter>& got = body.parameters();
      if (want.size() != got.size()) {
        diagnostics_.error(diag::kPrintArity, body.location(),
                           "'" + body.name() + "' takes " +
                               std::to_string(got.empty() ? 0 : got.size() - 1) +
                               " argument" +
                               ((got.size() - 1) == 1 ? "" : "s") +
                               ", but '" + signature->name() + "' declares " +
                               std::to_string(want.size()));
        continue;
      }
      for (std::size_t i = 0; i < want.size(); ++i) {
        const Type want_type = resolve_aggregate_type(want[i].type);
        const Type got_type = resolve_aggregate_type(got[i + 1].type);
        if (want_type != got_type) {
          diagnostics_.error(diag::kTypeMismatch, got[i + 1].location,
                             "parameter " + std::to_string(i + 1) + " of '" +
                                 body.name() + "' is '" + got_type.to_string() +
                                 "', but the interface declares '" +
                                 want_type.to_string() + "'");
        }
      }
    }
    for (const auto& entry : info.methods) {
      if (iface->method_index.count(entry.first) == 0) {
        diagnostics_.error(diag::kUndefinedName, entry.second->location(),
                           "'" + entry.first + "' is not a method of interface '" +
                               iface->name + "'");
      }
    }

    impls_[key] = info;
    // The methods are also the type's own: `circle.area()` resolves statically to
    // the same body the vtable entry points at.
    ClassInfo& owner = classes_[impl->target_name()];
    owner.name = impl->target_name();
    for (const auto& entry : impls_[key].methods)
      owner.methods[entry.first] = entry.second;
  }
}""",
)

# 2. A name that is an interface resolves to the two-word object it is at run time.
t = sub(
    t,
    "  if (!type.is_valid()) return type;\n  if (type.is_array()) {",
    """  if (!type.is_valid()) return type;
  // `Shape` as an annotation is the interface's object, not a struct with fields
  // that no declaration introduced.
  if (type.is_struct() && type.struct_fields().empty()) {
    if (const InterfaceInfo* iface = find_interface(type.struct_name()))
      return interface_object_type(iface->name);
  }
  if (type.is_array()) {""",
)

# 3. Catalogs are populated before any type resolves, and impls are validated once
#    the struct catalog exists.
t = sub(
    t,
    """  register_classes(program);
  register_async_links(program, /*register_bare=*/true);""",
    """  register_classes(program);
  register_interfaces(program);
  register_async_links(program, /*register_bare=*/true);""",
)
t = sub(
    t,
    "  report_unimplemented_declarations(program);\n",
    "  check_impls(program);\n  report_unimplemented_declarations(program);\n",
)
t = sub(
    t,
    """  consts_.clear();
  classes_.clear();
  async_functions_.clear();
  const FunctionDecl* main_function = nullptr;""",
    """  consts_.clear();
  classes_.clear();
  async_functions_.clear();
  interfaces_.clear();
  impls_.clear();
  const FunctionDecl* main_function = nullptr;""",
)

# 4. A concrete value stands for an interface it implements wherever a value is
#    wanted: bindings, arguments, returns and assignments.
t = sub(
    t,
    """  const Type actual = expr.type();
  if (!actual.is_valid() || !expected.is_valid()) return;
  if (actual != expected) {""",
    """  const Type actual = expr.type();
  if (!actual.is_valid() || !expected.is_valid()) return;
  if (actual != expected && !interface_accepts(expected, actual)) {""",
)
t = sub(
    t,
    """    if (arg_type.is_valid() && arg_type != sig.parameter_types[i]) {""",
    """    if (arg_type.is_valid() && arg_type != sig.parameter_types[i] &&
        !interface_accepts(sig.parameter_types[i], arg_type)) {""",
)
t = sub(
    t,
    """    } else if (annotation.is_valid() && initializer_type.is_valid() &&
        annotation != initializer_type) {""",
    """    } else if (annotation.is_valid() && initializer_type.is_valid() &&
        annotation != initializer_type &&
        !interface_accepts(annotation, initializer_type)) {""",
)

# 5. `s.area()` on an interface value dispatches through the vtable.
t = sub(
    t,
    """    if (method_owner.is_struct()) {
      const ClassInfo* owner = find_class(method_owner.struct_name());""",
    """    if (const InterfaceInfo* iface = interface_of(receiver_type)) {
      const auto method = iface->method_index.find(call.callee());
      if (method == iface->method_index.end()) {
        diagnostics_.error(diag::kUndefinedName, call.location(),
                           "interface '" + iface->name + "' has no method '" +
                               call.callee() + "'");
        return Type::error();
      }
      const FunctionDecl& signature = *iface->methods[method->second];
      const std::vector<Parameter>& declared = signature.parameters();
      if (call.arguments().size() != declared.size()) {
        diagnostics_.error(
            diag::kPrintArity, call.location(),
            "method '" + call.callee() + "' expects " +
                std::to_string(declared.size()) + " argument" +
                (declared.size() == 1 ? "" : "s") + ", but " +
                std::to_string(call.arguments().size()) + " were given");
      }
      const size_t count = std::min(call.arguments().size(), declared.size());
      for (size_t i = 0; i < count; ++i) {
        const Type expected = resolve_aggregate_type(declared[i].type);
        const Type outer_expected = expected_value_type_;
        expected_value_type_ = expected;
        const Type actual = check_expression(const_cast<Expr&>(*call.arguments()[i]));
        expected_value_type_ = outer_expected;
        if (actual.is_valid() && actual != expected &&
            !interface_accepts(expected, actual)) {
          diagnostics_.error(diag::kTypeMismatch, call.arguments()[i]->location(),
                             "argument " + std::to_string(i + 1) + " of '" +
                                 call.callee() + "' must be of type '" +
                                 expected.to_string() + "', not '" +
                                 actual.to_string() + "'");
        }
      }
      for (size_t i = count; i < call.arguments().size(); ++i)
        check_expression(const_cast<Expr&>(*call.arguments()[i]));
      return resolve_aggregate_type(signature.return_type());
    }
    if (method_owner.is_struct()) {
      const ClassInfo* owner = find_class(method_owner.struct_name());""",
)
save(p, t, crlf)
print("TypeChecker.cpp")
