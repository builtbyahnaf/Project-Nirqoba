import io

def edit(path, pairs):
    raw = io.open(path, encoding='utf-8', newline='').read()
    crlf = '\r\n' in raw
    s = raw.replace('\r\n', '\n')
    for old, new in pairs:
        if old not in s:
            raise SystemExit('MISSING in ' + path + ':\n' + old[:300])
        if s.count(old) != 1:
            raise SystemExit('AMBIGUOUS in ' + path + ':\n' + old[:200])
        s = s.replace(old, new, 1)
    io.open(path, 'w', encoding='utf-8', newline='').write(
        s.replace('\n', '\r\n') if crlf else s)
    print('patched', path)

edit('compiler/include/nirqoba/Common/Type.h', [
("""  static Type owned_pointer_type(Type element_type);
""",
"""  static Type owned_pointer_type(Type element_type);
  static Type owned_pointer_type(Type element_type, std::string resource_domain);
"""),
("""  bool is_managed_pointer() const { return kind_ == TypeKind::ManagedPointer; }
""",
"""  bool is_managed_pointer() const { return kind_ == TypeKind::ManagedPointer; }
  // An owned pointer that names the runtime resource domain responsible for
  // releasing it (file, socket, mutex, mapping or secure). The domain travels
  // with the type so construction, moves and destruction all see it.
  bool is_resource_pointer() const;
  const std::string& resource_domain() const;
"""),
("""  std::vector<std::pair<std::string, Type>> struct_fields;
};
""",
"""  std::vector<std::pair<std::string, Type>> struct_fields;
  std::string resource_domain;
};
"""),
])

edit('compiler/lib/Common/Type.cpp', [
("""Type Type::owned_pointer_type(Type element_type) {
  Type t(TypeKind::OwnedPointer);
  t.data_ = make_shared<TypeData>();
  t.data_->element_type = element_type;
  return t;
}
""",
"""Type Type::owned_pointer_type(Type element_type) {
  Type t(TypeKind::OwnedPointer);
  t.data_ = make_shared<TypeData>();
  t.data_->element_type = element_type;
  return t;
}

Type Type::owned_pointer_type(Type element_type, std::string resource_domain) {
  Type t = owned_pointer_type(element_type);
  t.data_->resource_domain = std::move(resource_domain);
  return t;
}

bool Type::is_resource_pointer() const {
  return kind_ == TypeKind::OwnedPointer && data_ && !data_->resource_domain.empty();
}

const std::string& Type::resource_domain() const {
  static const std::string empty;
  return data_ ? data_->resource_domain : empty;
}
"""),
("""    case TypeKind::OwnedPointer:
      return "owned_ptr<" + element_type().to_string() + ">";
""",
"""    case TypeKind::OwnedPointer:
      if (!resource_domain().empty())
        return "owned " + resource_domain() + " ptr " +
               element_type().to_string();
      return "owned_ptr<" + element_type().to_string() + ">";
"""),
("""    case TypeKind::OwnedPointer:
      return "OP_" + element_type().mangle();
""",
"""    case TypeKind::OwnedPointer:
      if (!resource_domain().empty())
        return "OPD" + resource_domain() + "_" + element_type().mangle();
      return "OP_" + element_type().mangle();
"""),
("""    case TypeKind::DynamicArray:
    case TypeKind::OwnedArray:
    case TypeKind::OwnedPointer:
    case TypeKind::SharedPointer:
    case TypeKind::ArrayView:
      return lhs.element_type() == rhs.element_type();
""",
"""    case TypeKind::DynamicArray:
    case TypeKind::OwnedArray:
    case TypeKind::SharedPointer:
    case TypeKind::ArrayView:
      return lhs.element_type() == rhs.element_type();
    case TypeKind::OwnedPointer:
      return lhs.element_type() == rhs.element_type() &&
             lhs.resource_domain() == rhs.resource_domain();
"""),
])

edit('compiler/lib/Frontend/Parser.cpp', [
("""    if (owned_field && field_type.is_pointer() && !field_type.is_owned_pointer())
      field_type = Type::owned_pointer_type(field_type.element_type());
""",
"""    if (owned_field && field_type.is_pointer() && !field_type.is_owned_pointer()) {
      field_type = resource_domain.empty()
          ? Type::owned_pointer_type(field_type.element_type())
          : Type::owned_pointer_type(field_type.element_type(), resource_domain);
    }
"""),
])

edit('compiler/lib/Sema/TypeChecker.cpp', [
# Field contracts: resource-owned fields are now supported and must be owned pointers.
("""    if (field.type.is_owned_pointer() && !field.resource_domain.empty()) {
      diagnostics.error(diag::kTypeMismatch, field.location,
                        "owned resource-domain fields need per-domain field "
                        "destruction, which structs do not support yet");
    }
    if (!field.resource_domain.empty() &&
        (!field.type.is_pointer() || field.borrowed))
      diagnostics.error(diag::kTypeMismatch, field.location,
                        "resource domain '" + field.resource_domain +
                            "' requires an owned pointer field");
""",
"""    if (!field.resource_domain.empty() &&
        (!field.type.is_pointer() || field.borrowed ||
         !field.type.is_owned_pointer())) {
      diagnostics.error(diag::kTypeMismatch, field.location,
                        "resource domain '" + field.resource_domain +
                            "' requires an owned pointer field");
    } else if (field.type.is_resource_pointer() &&
               field.type.resource_domain() != field.resource_domain) {
      diagnostics.error(diag::kTypeMismatch, field.location,
                        "field '" + field.name + "' carries a '" +
                            field.type.resource_domain() +
                            "' resource, but is declared with domain '" +
                            field.resource_domain + "'");
    }
"""),
# Helpers after the domain->cleanup mapping.
("""static std::string cleanup_for_return_domain(const std::string& domain) {
  return cleanup_for_borrow_domain(domain);
}
""",
"""static std::string cleanup_for_return_domain(const std::string& domain) {
  return cleanup_for_borrow_domain(domain);
}

static bool is_resource_cleanup(const std::string& cleanup) {
  return cleanup == "file.close" || cleanup == "socket.close" ||
         cleanup == "mutex.destroy" || cleanup == "memory.unmap_file" ||
         cleanup == "memory.secure_release";
}

static std::string resource_domain_of_cleanup(const std::string& cleanup) {
  if (cleanup == "file.close") return "file";
  if (cleanup == "socket.close") return "socket";
  if (cleanup == "mutex.destroy") return "mutex";
  if (cleanup == "memory.unmap_file") return "mapping";
  if (cleanup == "memory.secure_release") return "secure";
  return {};
}

// A resource-domain field accepts only a value that owns that exact domain,
// while a plain owned pointer field must not swallow a domain resource (its
// generated destructor would free a file/socket token with memory.deallocate).
static bool resource_field_value_matches(const Type& field_type,
                                         const Expr& value,
                                         const SymbolTable& symbols) {
  if (!field_type.is_owned_pointer()) return true;
  if (value.type().is_owned_pointer())
    return value.type().resource_domain() == field_type.resource_domain();
  const std::string actual = cleanup_for_owned_expression(value, symbols);
  if (field_type.resource_domain().empty()) return !is_resource_cleanup(actual);
  return actual == cleanup_for_return_domain(field_type.resource_domain());
}

static void check_resource_field_value(const Parameter& field,
                                       const Type& field_type,
                                       const Expr& value,
                                       const SymbolTable& symbols,
                                       DiagnosticEngine& diagnostics) {
  if (!field_type.is_owned_pointer()) return;
  if (resource_field_value_matches(field_type, value, symbols)) return;
  const std::string actual = cleanup_for_owned_expression(value, symbols);
  const std::string actual_domain = resource_domain_of_cleanup(actual);
  if (field_type.resource_domain().empty()) {
    diagnostics.error(
        diag::kTypeMismatch, value.location(),
        "field '" + field.name + "' has no resource domain; it cannot own a " +
            (actual_domain.empty() ? std::string("raw") : actual_domain) +
            " resource");
  } else {
    diagnostics.error(
        diag::kTypeMismatch, value.location(),
        "field '" + field.name + "' requires an owned " +
            field_type.resource_domain() + " resource, but the value owns " +
            (actual_domain.empty() ? std::string("memory")
                                   : "a " + actual_domain + " resource"));
  }
}
"""),
# Positional construction check.
("""      } else if (!fields[i].borrowed &&
                 has_untracked_pointer_ownership(fields[i].type, positional_ownership)) {
        diagnostics_.error(diag::kTypeMismatch,
                           expr.positional_inits()[i]->location(),
                           "owned, shared, and borrowed pointers cannot be stored in aggregate fields");
      }
""",
"""      } else if (!fields[i].borrowed &&
                 has_untracked_pointer_ownership(fields[i].type, positional_ownership)) {
        diagnostics_.error(diag::kTypeMismatch,
                           expr.positional_inits()[i]->location(),
                           "owned, shared, and borrowed pointers cannot be stored in aggregate fields");
      }
      if (!fields[i].borrowed)
        check_resource_field_value(fields[i], field_type,
                                   *expr.positional_inits()[i], symbols_,
                                   diagnostics_);
"""),
# Named construction check.
("""      } else if (field_def &&
                 !field_def->borrowed &&
                 has_untracked_pointer_ownership(field_def->type,
                                                 kv.second->ownership())) {
        diagnostics_.error(diag::kTypeMismatch, kv.second->location(),
                           "owned, shared, and borrowed pointers cannot be stored in aggregate fields");
      }
""",
"""      } else if (field_def &&
                 !field_def->borrowed &&
                 has_untracked_pointer_ownership(field_def->type,
                                                 kv.second->ownership())) {
        diagnostics_.error(diag::kTypeMismatch, kv.second->location(),
                           "owned, shared, and borrowed pointers cannot be stored in aggregate fields");
      }
      if (field_def && !field_def->borrowed)
        check_resource_field_value(*field_def,
                                   resolve_aggregate_type(field_def->type),
                                   *kv.second, symbols_, diagnostics_);
"""),
# Reinitialization: the replaced value must own the field's exact domain.
("""    consume_field_move(const_cast<Expr&>(assignment.value()), target_type);
    if (assignment.value().kind() == Expr::Kind::Name && source &&
""",
"""    if (!resource_field_value_matches(target_type, assignment.value(), symbols_)) {
      const std::string actual =
          cleanup_for_owned_expression(assignment.value(), symbols_);
      const std::string actual_domain = resource_domain_of_cleanup(actual);
      if (target_type.resource_domain().empty()) {
        diagnostics_.error(
            diag::kTypeMismatch, assignment.value().location(),
            "cannot reinitialize a field with no resource domain from " +
                std::string(actual_domain.empty()
                                ? "an unowned value"
                                : "a " + actual_domain + " resource"));
      } else {
        diagnostics_.error(
            diag::kTypeMismatch, assignment.value().location(),
            "owned " + target_type.resource_domain() +
                " resource field requires a value that owns a " +
                target_type.resource_domain() + " resource" +
                (actual_domain.empty()
                     ? std::string()
                     : "; the value owns a " + actual_domain + " resource"));
      }
      return;
    }
    consume_field_move(const_cast<Expr&>(assignment.value()), target_type);
    if (assignment.value().kind() == Expr::Kind::Name && source &&
"""),
# Whole-value cleanup for a resource-owning binding.
("""  if (type.is_owned_pointer()) return "memory.deallocate";
""",
"""  if (type.is_owned_pointer()) {
    const std::string& domain = type.resource_domain();
    if (domain == "file") return "file.close";
    if (domain == "socket") return "socket.close";
    if (domain == "mutex") return "mutex.destroy";
    if (domain == "mapping") return "memory.unmap_file";
    if (domain == "secure") return "memory.secure_release";
    return "memory.deallocate";
  }
"""),
# Preserve the domain while resolving struct element types.
("""  if (type.is_owned_pointer())
    return Type::owned_pointer_type(resolve_aggregate_type(type.element_type(), active));
""",
"""  if (type.is_owned_pointer())
    return Type::owned_pointer_type(
        resolve_aggregate_type(type.element_type(), active),
        type.resource_domain());
"""),
])

edit('compiler/lib/Lowering/TirToMlir.cpp', [
("""            if (type.is_owned_pointer()) {
              mlir::Value data = builder_.create<mlir::LLVM::ExtractValueOp>(
                  loc, aggregate, builder_.getDenseI64ArrayAttr(path)).getResult();
              auto unregister = ensure_runtime_fn(
                  module_, builder_, "nrq_gc_root_unregister",
                  mlir::LLVM::LLVMVoidType::get(ctx_), {llvm_ptr_type(ctx_)});
              builder_.create<mlir::LLVM::CallOp>(loc, unregister,
                                                   mlir::ValueRange{data});
""",
"""            if (type.is_owned_pointer()) {
              mlir::Value data = builder_.create<mlir::LLVM::ExtractValueOp>(
                  loc, aggregate, builder_.getDenseI64ArrayAttr(path)).getResult();
              if (type.is_resource_pointer()) {
                // A domain handle is not collector storage: release it with its
                // runtime destructor. Every one of these accepts null, which is
                // what an uninitialized or moved-out field holds.
                const std::string& domain = type.resource_domain();
                std::string symbol;
                mlir::Type result = mlir::LLVM::LLVMVoidType::get(ctx_);
                if (domain == "file") {
                  symbol = "nrq_file_close_handle";
                  result = builder_.getI32Type();
                } else if (domain == "socket") {
                  symbol = "nrq_socket_close_handle";
                  result = builder_.getI32Type();
                } else if (domain == "mutex") {
                  symbol = "nrq_mutex_destroy";
                } else if (domain == "mapping") {
                  symbol = "nrq_memory_unmap_file";
                  result = builder_.getI32Type();
                } else if (domain == "secure") {
                  symbol = "nrq_memory_secure_release";
                }
                if (!symbol.empty()) {
                  auto release = ensure_runtime_fn(
                      module_, builder_, symbol, result, {llvm_ptr_type(ctx_)});
                  builder_.create<mlir::LLVM::CallOp>(
                      loc, release, mlir::ValueRange{data});
                  return;
                }
              }
              auto unregister = ensure_runtime_fn(
                  module_, builder_, "nrq_gc_root_unregister",
                  mlir::LLVM::LLVMVoidType::get(ctx_), {llvm_ptr_type(ctx_)});
              builder_.create<mlir::LLVM::CallOp>(loc, unregister,
                                                   mlir::ValueRange{data});
"""),
])

print('all patches applied')
