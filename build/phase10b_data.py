#!/usr/bin/env python3
"""Micro-Phase 10b: enums, class methods, MVP guardrails."""

import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def patch(relative_path, replacements):
    path = ROOT / relative_path
    text = path.read_text(encoding="utf-8")
    crlf = "\r\n" in text
    work = text.replace("\r\n", "\n")
    for old, new in replacements:
        count = work.count(old)
        if count != 1:
            sys.exit(f"{relative_path}: anchor found {count}x\n{old[:200]}")
        work = work.replace(old, new)
    if crlf:
        work = work.replace("\n", "\r\n")
    path.write_text(work, encoding="utf-8", newline="")
    print(f"patched {relative_path}")


# ------------------------------------------------------------------ diagnostics
patch("compiler/include/nirqoba/Diagnostics/Diagnostic.h", [(
    """// A `goto` whose target is not a label of the same function, or that would reach
// a label without initializing what the label's code requires.
inline constexpr const char* kInvalidGoto = "NRQ3035";""",
    """// A `goto` whose target is not a label of the same function, or that would reach
// a label without initializing what the label's code requires.
inline constexpr const char* kInvalidGoto = "NRQ3035";
// A trait or an interface: accepted by the grammar and reserved for the release
// after 1.0, so the source is well formed and the feature is simply not here yet.
inline constexpr const char* kReservedAfterMvp = "NRQ3036";
// A `switch` over a closed value set - a `bool` or an enum - that leaves part of
// that set unhandled and has no `default` arm.
inline constexpr const char* kNonExhaustiveSwitch = "NRQ3037";""",
)])

# ------------------------------------------------------------------ Type
patch("compiler/include/nirqoba/Common/Type.h", [
    (
        """  Tuple,
  Struct,""",
        """  Tuple,
  Struct,
  // A C-style enum: an integer-backed value whose identity is its declaration and
  // whose value set is closed. The kind exists so a `switch` can ask which
  // variants exist; everywhere a value is read it is the integer it is backed by.
  Enum,""",
    ),
    (
        """  bool is_struct() const { return kind_ == TypeKind::Struct; }""",
        """  bool is_struct() const { return kind_ == TypeKind::Struct; }
  bool is_enum() const { return kind_ == TypeKind::Enum; }
  // The declared name of an enum type, stored where a struct keeps its own.
  const std::string& enum_name() const;""",
    ),
    (
        """  static Type struct_type(std::string name, std::vector<std::pair<std::string, Type>> fields = {});""",
        """  static Type struct_type(std::string name, std::vector<std::pair<std::string, Type>> fields = {});
  // An enum type is named after its declaration. Its variants are not part of the
  // type: the checker's enum catalog owns them, because exhaustiveness is a
  // question about the declaration rather than about a value.
  static Type enum_type(std::string name);""",
    ),
    (
        """      case TypeKind::Int:
      case TypeKind::I64:
      case TypeKind::U64:
      case TypeKind::F64:
      case TypeKind::String:""",
        """      case TypeKind::Int:
      case TypeKind::I64:
      case TypeKind::Enum:
      case TypeKind::U64:
      case TypeKind::F64:
      case TypeKind::String:""",
    ),
    (
        """      case TypeKind::Int:
      case TypeKind::I64:
      case TypeKind::U64:
      case TypeKind::F64: return 64;""",
        """      case TypeKind::Int:
      case TypeKind::I64:
      case TypeKind::Enum:
      case TypeKind::U64:
      case TypeKind::F64: return 64;""",
    ),
    (
        """  bool is_integer() const {
    return is_signed_integer() || is_unsigned_integer();
  }""",
        """  // An enum is integer-backed: it compares, switches and prints as its value.
  // The enum kind is kept for diagnostics and exhaustiveness, not to make the
  // value unreadable as the integer it is.
  bool is_integer() const {
    return is_signed_integer() || is_unsigned_integer() || is_enum();
  }""",
    ),
])

patch("compiler/lib/Common/Type.cpp", [
    (
        """Type Type::element_type() const {""",
        """Type Type::enum_type(string name) {
  Type t(TypeKind::Enum);
  t.data_ = make_shared<TypeData>();
  t.data_->struct_name = move(name);
  return t;
}

const string& Type::enum_name() const { return struct_name(); }

Type Type::element_type() const {""",
    ),
    (
        """    case TypeKind::Struct:
      return struct_name();""",
        """    case TypeKind::Struct:
    case TypeKind::Enum:
      return struct_name();""",
    ),
    (
        """    case TypeKind::Struct:
      return "S" + std::to_string(struct_name().size()) + struct_name();""",
        """    case TypeKind::Struct:
      return "S" + std::to_string(struct_name().size()) + struct_name();
    case TypeKind::Enum:
      return "E" + std::to_string(enum_name().size()) + enum_name();""",
    ),
    (
        """    case TypeKind::Struct:
      return lhs.struct_name() == rhs.struct_name();""",
        """    case TypeKind::Struct:
      return lhs.struct_name() == rhs.struct_name();
    case TypeKind::Enum:
      return lhs.enum_name() == rhs.enum_name();""",
    ),
])

# ------------------------------------------------------------------ AST
patch("compiler/include/nirqoba/Frontend/Ast.h", [
    (
        """  bool is_tuple_access() const { return tuple_index_ >= 0; }
  int tuple_index() const { return tuple_index_; }

 private:
  ExprPtr base_;
  std::string member_;
  int tuple_index_;
};""",
        """  bool is_tuple_access() const { return tuple_index_ >= 0; }
  int tuple_index() const { return tuple_index_; }

  // `Color.Red` names an enumerator. The base is a type name rather than a value,
  // so the checker resolves the variant to its integer here and lowering emits a
  // constant instead of looking for a field on a type.
  bool is_enum_variant() const { return enum_variant_; }
  void set_enum_variant(std::string enum_name, std::string variant, long long value) {
    enum_variant_ = true;
    enum_type_name_ = std::move(enum_name);
    enum_variant_name_ = std::move(variant);
    enum_value_ = value;
  }
  const std::string& enum_type_name() const { return enum_type_name_; }
  const std::string& enum_variant_name() const { return enum_variant_name_; }
  long long enum_value() const { return enum_value_; }

  // Set when the access was written on a pointer to an aggregate, so the lowering
  // emits the one dereference the source did not spell.
  bool is_deref_access() const { return deref_access_; }
  void set_deref_access(bool deref = true) { deref_access_ = deref; }

 private:
  ExprPtr base_;
  std::string member_;
  int tuple_index_;
  bool enum_variant_ = false;
  std::string enum_type_name_;
  std::string enum_variant_name_;
  long long enum_value_ = 0;
  bool deref_access_ = false;
};""",
    ),
    (
        """  std::vector<Parameter>& parameters() { return parameters_; }""",
        """  std::vector<Parameter>& parameters() { return parameters_; }
  // A method is flattened into an ordinary function, so both its symbol and its
  // first parameter are set once, when the class body is parsed.
  void set_name(std::string name) { name_ = std::move(name); }""",
    ),
    (
        """  const std::vector<std::unique_ptr<FunctionDecl>>& methods() const { return methods_; }""",
        """  const std::vector<std::unique_ptr<FunctionDecl>>& methods() const { return methods_; }
  // Methods leave the class body when it is parsed: each becomes an ordinary
  // function, and the class keeps only the data its instances carry.
  std::vector<std::unique_ptr<FunctionDecl>> take_methods() {
    return std::move(methods_);
  }""",
    ),
    (
        """  std::vector<std::unique_ptr<InterfaceDecl>>& interfaces() { return interfaces_; }""",
        """  // The method each class declared, as the ordinary function it became. Sema
  // answers `instance.method(...)` from this instead of scanning symbol names.
  struct MethodLink {
    std::string class_name;
    std::string method_name;
    FunctionDecl* declaration = nullptr;
  };
  std::vector<MethodLink>& methods() { return methods_; }
  const std::vector<MethodLink>& methods() const { return methods_; }

  std::vector<std::unique_ptr<InterfaceDecl>>& interfaces() { return interfaces_; }""",
    ),
    (
        """  std::vector<std::unique_ptr<InterfaceDecl>> interfaces_;
};""",
        """  std::vector<std::unique_ptr<InterfaceDecl>> interfaces_;
  std::vector<MethodLink> methods_;
};""",
    ),
])

# ------------------------------------------------------------------ parser
patch("compiler/lib/Frontend/Parser.cpp", [
    (
        """unique_ptr<Program> Parser::parse_program() {""",
        """namespace {
// A method is a function whose first parameter is the instance it acts on. Moving
// it out of the class body here means Sema, lowering and the ABI see one ordinary
// function called `Class_method`, which is the symbol it is emitted under.
void desugar_class_methods(ClassDecl& decl, Program& program) {
  const Type self_type = Type::pointer_type(Type::struct_type(decl.name()));
  for (std::unique_ptr<FunctionDecl>& method : decl.take_methods()) {
    if (!method) continue;
    const std::string method_name = method->name();
    method->set_name(decl.name() + "_" + method_name);
    Parameter self;
    self.name = "self";
    self.type = self_type;
    self.location = method->location();
    // The instance belongs to the caller, so the method reads and writes through
    // it rather than owning a copy of it.
    self.borrowed = true;
    self.mutable_borrow = true;
    method->parameters().insert(method->parameters().begin(), self);
    FunctionDecl* flattened = method.get();
    program.functions().push_back(std::move(method));
    program.methods().push_back(Program::MethodLink{decl.name(), method_name, flattened});
  }
}
}  // namespace

unique_ptr<Program> Parser::parse_program() {""",
    ),
    (
        """      unique_ptr<ClassDecl> c = parse_class(vis);
      if (c) program->classes().push_back(move(c));""",
        """      unique_ptr<ClassDecl> c = parse_class(vis);
      if (c) {
        desugar_class_methods(*c, *program);
        program->classes().push_back(move(c));
      }""",
    ),
])

# ------------------------------------------------------------------ Sema header
patch("compiler/include/nirqoba/Sema/TypeChecker.h", [
    (
        """class TypeChecker {
 public:""",
        """// A C-style enum: variants numbered from zero, each one an integer constant.
struct EnumInfo {
  std::string name;
  std::vector<std::pair<std::string, long long>> variants;
  SourceLocation location;
  std::string module_name;
};

// The methods a class declared, keyed by the name written at the call site. Each
// entry points at the flattened function the method became.
struct ClassInfo {
  std::string name;
  std::unordered_map<std::string, const FunctionDecl*> methods;
};

class TypeChecker {
 public:""",
    ),
    (
        """  void check_jump_initializations(const BlockStmt& block);""",
        """  void check_jump_initializations(const BlockStmt& block);
  // Numbers an enum's variants and catalogs the type, so a declared `Color` is an
  // enum wherever a type is resolved and `Color.Red` is its value.
  void register_enums(Program& program, bool register_bare);
  // Registers a class's fields as its instances' shape and links its methods to
  // the ordinary functions they were flattened into.
  void register_classes(Program& program);
  const EnumInfo* find_enum(const std::string& name) const;
  const ClassInfo* find_class(const std::string& name) const;
  // `instance.method(args)` is `Class_method(&instance, args)`: the receiver is
  // the implicit `self` argument, so the written arguments line up after it.
  Type check_method_call(CallExpr& call, const Type& receiver_type,
                         const FunctionDecl& method);""",
    ),
])

# ------------------------------------------------------------------ Sema impl
patch("compiler/lib/Sema/TypeChecker.cpp", [
    # Guardrails: enums and classes are supported now; traits and interfaces are
    # reserved and say so.
    (
        """void TypeChecker::report_unimplemented_declarations(const Program& program) {
  for (const auto& decl : program.enums())
    diagnostics_.error(diag::kNotImplementedYet, decl->location(),
                       "enum '" + decl->name() +
                           "' is parsed but not implemented yet (Phase 10b)");
  for (const auto& decl : program.classes())
    diagnostics_.error(diag::kNotImplementedYet, decl->location(),
                       "class '" + decl->name() +
                           "' is parsed but not implemented yet (Phase 10b)");
  for (const auto& decl : program.traits())
    diagnostics_.error(diag::kNotImplementedYet, decl->location(),
                       "trait '" + decl->name() +
                           "' is parsed but not implemented yet (Phase 10b)");
  for (const auto& decl : program.interfaces())
    diagnostics_.error(diag::kNotImplementedYet, decl->location(),
                       "interface '" + decl->name() +
                           "' is parsed but not implemented yet (Phase 10b)");
}""",
        """// A trait or an interface is a promise about dispatch that this release does not
// keep, and the failure it would cause is at every call through it rather than at
// the declaration. Naming the reservation here is what keeps the construct from
// being half-lowered.
void TypeChecker::report_unimplemented_declarations(const Program& program) {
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
}

// A C-style enum numbers its variants from zero; an explicit `= value` sets the
// number at that variant and the next one continues from it.
void TypeChecker::register_enums(Program& program, bool register_bare) {
  for (const auto& decl : program.enums()) {
    EnumInfo info;
    info.name = decl->name();
    info.location = decl->location();
    info.module_name = current_module_;
    unordered_set<string> seen;
    long long next = 0;
    for (const Enumerator& enumerator : decl->enumerators()) {
      if (!seen.insert(enumerator.name).second) {
        diagnostics_.error(diag::kDuplicateName, enumerator.location,
                           "enum '" + decl->name() + "' has duplicate enumerator '" +
                               enumerator.name + "'");
      }
      if (enumerator.value) {
        const Expr& value = *enumerator.value;
        if (value.kind() == Expr::Kind::IntegerLiteral) {
          next = static_cast<const IntegerLiteralExpr&>(value).value();
        } else if (value.kind() == Expr::Kind::Unary &&
                   static_cast<const UnaryExpr&>(value).op() == UnaryOp::Negate &&
                   static_cast<const UnaryExpr&>(value).operand().kind() ==
                       Expr::Kind::IntegerLiteral) {
          next = -static_cast<const IntegerLiteralExpr&>(
                     static_cast<const UnaryExpr&>(value).operand()).value();
        } else {
          diagnostics_.error(
              diag::kTypeMismatch, value.location(),
              "an enumerator value must be an integer literal; expressions and "
              "references to other enumerators are not implemented yet");
        }
      }
      info.variants.emplace_back(enumerator.name, next);
      ++next;
    }
    if (!current_module_.empty()) {
      const std::string qualified = current_module_ + "." + decl->name();
      if (!enums_.emplace(qualified, info).second) {
        diagnostics_.error(diag::kDuplicateName, decl->location(),
                           "enum '" + decl->name() + "' is already defined in module '" +
                               current_module_ + "'");
      }
    }
    if (register_bare && !enums_.emplace(decl->name(), info).second) {
      diagnostics_.error(diag::kDuplicateName, decl->location(),
                         "enum '" + decl->name() + "' is already defined");
    }
  }
}

// A class's fields are the shape of its instances, so they register as a struct
// type; its methods were flattened into program functions when the body was
// parsed, and this is where they are linked back to the class they belong to.
void TypeChecker::register_classes(Program& program) {
  for (const auto& decl : program.classes()) {
    unordered_set<string> seen_fields;
    for (const Parameter& field : decl->fields()) {
      if (!seen_fields.insert(field.name).second) {
        diagnostics_.error(diag::kDuplicateName, field.location,
                           "class '" + decl->name() + "' has duplicate field '" +
                               field.name + "'");
      }
    }
    StructInfo info;
    info.name = decl->name();
    info.fields = decl->fields();
    info.location = decl->location();
    info.module_name = current_module_;
    info.visibility = decl->visibility();
    if (!current_module_.empty()) structs_.emplace(current_module_ + "." + decl->name(), info);
    structs_.emplace(decl->name(), info);
    classes_[decl->name()].name = decl->name();
  }
  for (const Program::MethodLink& link : program.methods()) {
    if (link.declaration == nullptr) continue;
    ClassInfo& info = classes_[link.class_name];
    info.name = link.class_name;
    info.methods[link.method_name] = link.declaration;
  }
}

const EnumInfo* TypeChecker::find_enum(const std::string& name) const {
  auto it = enums_.find(name);
  if (it != enums_.end()) return &it->second;
  if (name.find('.') == std::string::npos && !current_module_.empty()) {
    auto local = enums_.find(current_module_ + "." + name);
    if (local != enums_.end()) return &local->second;
  }
  return nullptr;
}

const ClassInfo* TypeChecker::find_class(const std::string& name) const {
  auto it = classes_.find(name);
  return it == classes_.end() ? nullptr : &it->second;
}

// The receiver becomes the implicit `self` argument, so the written arguments are
// checked against the parameters after it and the call keeps the symbol the
// flattened method is emitted under.
Type TypeChecker::check_method_call(CallExpr& call, const Type& receiver_type,
                                    const FunctionDecl& method) {
  const Expr* receiver = call.receiver();
  const bool receiver_is_addressable =
      receiver != nullptr &&
      (receiver->kind() == Expr::Kind::Name ||
       receiver->kind() == Expr::Kind::MemberAccess ||
       receiver->kind() == Expr::Kind::Index ||
       (receiver->kind() == Expr::Kind::Unary &&
        static_cast<const UnaryExpr&>(*receiver).op() == UnaryOp::Dereference));
  if (!receiver_is_addressable) {
    diagnostics_.error(diag::kTypeMismatch, call.location(),
                       "'" + call.callee() +
                           "' is called on the instance it acts on, so the value "
                           "before the dot must be a variable, a field or an "
                           "element rather than a temporary");
  }
  const vector<Parameter>& parameters = method.parameters();
  const size_t expected = parameters.empty() ? 0 : parameters.size() - 1;
  const size_t actual = call.arguments().size();
  if (actual != expected) {
    diagnostics_.error(diag::kPrintArity, call.location(),
                       "method '" + call.callee() + "' of '" +
                           receiver_type.struct_name() + "' takes " +
                           std::to_string(expected) + " argument" +
                           (expected == 1 ? "" : "s") + ", found " +
                           std::to_string(actual));
  }
  for (size_t index = 0; index < actual; ++index) {
    Expr& argument = const_cast<Expr&>(*call.arguments()[index]);
    const Type argument_type = check_expression(argument);
    if (index + 1 >= parameters.size()) continue;
    const Type& parameter_type = parameters[index + 1].type;
    if (!argument_type.is_valid() || !parameter_type.is_valid()) continue;
    if (argument_type != parameter_type) {
      diagnostics_.error(diag::kTypeMismatch, argument.location(),
                         "argument " + std::to_string(index + 1) + " of method '" +
                             call.callee() + "' is a '" +
                             argument_type.to_string() + "', but the method "
                             "expects '" + parameter_type.to_string() + "'");
    }
  }
  call.set_resolved_symbol(method.name());
  call.set_method_call();
  return method.return_type();
}""",
    ),
    # check(): register enums and classes alongside structs.
    (
        """  current_module_ = program.module_name();
  const FunctionDecl* main_function = nullptr;
  int main_count = 0;

  // Pass 0: Register struct declarations.""",
        """  current_module_ = program.module_name();
  enums_.clear();
  classes_.clear();
  const FunctionDecl* main_function = nullptr;
  int main_count = 0;

  // Enums first: a struct field or a parameter may name one, and the type it
  // resolves to has to be the enum rather than an undefined struct.
  register_enums(program, /*register_bare=*/true);
  register_classes(program);

  // Pass 0: Register struct declarations.""",
    ),
    # check_modules(): same registration per unit.
    (
        """  functions_.clear();
  structs_.clear();
  current_module_.clear();
  const FunctionDecl* main_function = nullptr;""",
        """  functions_.clear();
  structs_.clear();
  enums_.clear();
  classes_.clear();
  current_module_.clear();
  const FunctionDecl* main_function = nullptr;""",
    ),
    (
        """  for (const auto& unit : modules) {
    if (!unit || !unit->ast) continue;
    current_module_ = unit->name;
    for (const auto& decl : unit->ast->structs()) {
      validate_struct_field_contracts(decl->fields(), diagnostics_);""",
        """  // Enums and classes are per module like structs: the entry module owns the
  // bare names, every module is reachable by its qualified name.
  for (const auto& unit : modules) {
    if (!unit || !unit->ast) continue;
    current_module_ = unit->name;
    register_enums(*unit->ast, unit.get() == entry_unit);
    register_classes(*unit->ast);
  }

  for (const auto& unit : modules) {
    if (!unit || !unit->ast) continue;
    current_module_ = unit->name;
    for (const auto& decl : unit->ast->structs()) {
      validate_struct_field_contracts(decl->fields(), diagnostics_);""",
    ),
    # A declared type name resolves to the enum when the catalog has one.
    (
        """  if (!type.is_struct() || !type.struct_fields().empty()) return type;

  const string& name = type.struct_name();""",
        """  if (!type.is_struct() || !type.struct_fields().empty()) return type;

  const string& name = type.struct_name();
  // An enum is spelled as a type name the way a struct is, so the catalog decides
  // which of the two the program means.
  if (find_enum(name) != nullptr) return Type::enum_type(name);""",
    ),
    # `Color.Red` resolves before the base is checked, because the base is a type.
    (
        """Type TypeChecker::check_member_access(MemberAccessExpr& expr) {""",
        """Type TypeChecker::check_member_access(MemberAccessExpr& expr) {
  // `Color.Red` names an enumerator: the base is a type name rather than a value,
  // so the variant is resolved here instead of being reported as an undefined
  // name by the expression check below.
  if (!expr.is_tuple_access() && expr.base().kind() == Expr::Kind::Name) {
    const auto& base_name = static_cast<const NameExpr&>(expr.base()).name();
    if (symbols_.lookup(base_name) == nullptr) {
      if (const EnumInfo* info = find_enum(base_name)) {
        for (const auto& variant : info->variants) {
          if (variant.first != expr.member()) continue;
          expr.set_enum_variant(info->name, variant.first, variant.second);
          return Type::enum_type(info->name);
        }
        diagnostics_.error(diag::kUnknownField, expr.location(),
                           "enum '" + info->name + "' has no enumerator '" +
                               expr.member() + "'");
        return Type::error();
      }
    }
  }""",
    ),
    # Field access through a pointer (`self.x`).
    (
        """  const Type base_type = check_expression(const_cast<Expr&>(expr.base()));
  checking_aggregate_base_ = enclosing_aggregate_base;
  checking_soa_column_base_ = enclosing_soa_column;
  if (!base_type.is_valid()) return Type::error();""",
        """  Type base_type = check_expression(const_cast<Expr&>(expr.base()));
  checking_aggregate_base_ = enclosing_aggregate_base;
  checking_soa_column_base_ = enclosing_soa_column;
  if (!base_type.is_valid()) return Type::error();
  // A pointer to an aggregate answers field access through its pointee: `self.x`
  // inside a method is the field of the instance the method was handed, so the
  // one dereference the pointer implies is part of the access.
  if (base_type.is_pointer() && base_type.element_type().is_struct()) {
    base_type = base_type.element_type();
    expr.set_deref_access();
  }""",
    ),
    # A class method call.
    (
        """    if (!receiver_type.is_valid()) return Type::error();
    if (receiver_type.is_result()) {""",
        """    if (!receiver_type.is_valid()) return Type::error();
    // A class method: the receiver is the instance the method acts on.
    if (receiver_type.is_struct()) {
      const ClassInfo* owner = find_class(receiver_type.struct_name());
      if (owner != nullptr) {
        const auto method = owner->methods.find(call.callee());
        if (method != owner->methods.end())
          return check_method_call(call, receiver_type, *method->second);
      }
    }
    if (receiver_type.is_result()) {""",
    ),
    # switch: an enumerator label is a constant case key.
    (
        """      bool literal = false;
      std::string key;
      switch (label.kind()) {""",
        """      bool literal = false;
      std::string key;
      // `case Color.Red:` names an enumerator; the variant is the key, because
      // exhaustiveness is asked about variants rather than about numbers.
      bool enum_label = false;
      bool enum_matches = false;
      if (label.kind() == Expr::Kind::MemberAccess &&
          static_cast<const MemberAccessExpr&>(label).is_enum_variant()) {
        const auto& variant = static_cast<const MemberAccessExpr&>(label);
        enum_label = true;
        literal = true;
        key = "e" + variant.enum_type_name() + "." + variant.enum_variant_name();
        enum_matches = subject_type.is_enum() &&
                       subject_type.enum_name() == variant.enum_type_name();
      } else switch (label.kind()) {""",
    ),
    (
        """          case Expr::Kind::BoolLiteral:
            matches = subject_type.is_bool();
            break;
          default:""",
        """          case Expr::Kind::BoolLiteral:
            matches = subject_type.is_bool();
            break;
          case Expr::Kind::MemberAccess:
            // An enumerator selects on its own enum and on nothing else.
            matches = enum_matches;
            break;
          default:""",
    ),
    # switch: enum exhaustiveness.
    (
        """  symbols_ = incoming;
  for (const SymbolTable& state : completed) {""",
        """  // An enum's variants are its whole value set, so a switch that falls through
  // has to name all of them or say `default`.
  if (subject_type.is_enum() && !has_default) {
    if (const EnumInfo* info = find_enum(subject_type.enum_name())) {
      std::string missing;
      for (const auto& variant : info->variants) {
        const std::string key = "e" + info->name + "." + variant.first;
        bool covered = false;
        for (const std::string& seen : seen_labels) covered = covered || seen == key;
        if (covered) continue;
        if (!missing.empty()) missing += ", ";
        missing += variant.first;
      }
      if (!missing.empty()) {
        diagnostics_.error(
            diag::kNonExhaustiveSwitch, statement.location(),
            "'switch' on enum '" + info->name + "' does not cover " + missing +
                "; name every enumerator or add a 'default' arm");
      }
    }
  }

  symbols_ = incoming;
  for (const SymbolTable& state : completed) {""",
    ),
])

# ------------------------------------------------------------------ TIR
patch("compiler/lib/TIR/Builder.cpp", [
    (
        """    case Expr::Kind::MemberAccess: {
      const auto& mem = static_cast<const MemberAccessExpr&>(expr);
      // `ps[i].field` addresses one column element""",
        """    case Expr::Kind::MemberAccess: {
      const auto& mem = static_cast<const MemberAccessExpr&>(expr);
      // `Color.Red` is a constant: the checker resolved the variant, so no base is
      // evaluated and no field is addressed.
      if (mem.is_enum_variant()) {
        tir::Value constant = function.allocate_value(expr.type());
        tir::Op op;
        op.kind = tir::OpKind::ConstantInt;
        op.location = mem.location();
        op.integer_value = mem.enum_value();
        op.result = constant;
        function.add_operation(std::move(op));
        return constant;
      }
      // `ps[i].field` addresses one column element""",
    ),
    (
        """      const tir::Value base_val = lower_expression(mem.base(), function);
      const Type result_type = expr.type().is_valid() ? expr.type() : Type::error();""",
        """      tir::Value base_val = lower_expression(mem.base(), function);
      // A field read through a pointer - `self.x` inside a method - extracts from
      // the pointee, so the load is the one dereference the source did not spell.
      if (base_val.is_valid() && base_val.type.is_pointer() &&
          base_val.type.element_type().is_struct()) {
        tir::Value pointee = function.allocate_value(base_val.type.element_type());
        tir::Op load;
        load.kind = tir::OpKind::Load;
        load.location = mem.location();
        load.lhs = base_val;
        load.result = pointee;
        function.add_operation(std::move(load));
        base_val = pointee;
      }
      const Type result_type = expr.type().is_valid() ? expr.type() : Type::error();""",
    ),
    (
        """    tir::Value base_ptr = resolve_lvalue_ptr(mem_expr.base(), function);
    if (!base_ptr.is_valid()) return tir::Value{};
    Type field_type = mem_expr.type().is_valid() ? mem_expr.type() : Type::error();""",
        """    // A pointer base names the instance itself, so it is already the address to
    // reach through; a value base is addressed by the slot that holds it.
    tir::Value base_ptr =
        mem_expr.base().type().is_pointer()
            ? lower_expression(mem_expr.base(), function)
            : resolve_lvalue_ptr(mem_expr.base(), function);
    if (!base_ptr.is_valid()) return tir::Value{};
    Type field_type = mem_expr.type().is_valid() ? mem_expr.type() : Type::error();""",
    ),
    (
        """    if (!mem_expr.is_tuple_access() && base_ptr.type.is_struct()) {
      const auto& fields = base_ptr.type.struct_fields();""",
        """    const Type addressed =
        base_ptr.type.is_pointer() ? base_ptr.type.element_type() : base_ptr.type;
    if (!mem_expr.is_tuple_access() && addressed.is_struct()) {
      const auto& fields = addressed.struct_fields();""",
    ),
    (
        """      std::vector<tir::Value> arg_vals;""",
        """      std::vector<tir::Value> arg_vals;
      // `instance.method(...)` is `Class_method(&instance, ...)`: the instance is
      // the implicit first argument, addressed rather than copied so the method
      // acts on the object the caller owns.
      if (call.is_method_call() && call.receiver() != nullptr) {
        const tir::Value self_ptr = resolve_lvalue_ptr(*call.receiver(), function);
        if (!self_ptr.is_valid()) return tir::Value{};
        arg_vals.push_back(self_ptr);
      }""",
    ),
])

patch("compiler/include/nirqoba/Frontend/Ast.h", [(
    """  bool is_external_call() const { return external_call_; }""",
    """  // Set when the call names a class method: the receiver is the instance and
  // becomes the first argument of the flattened function.
  void set_method_call(bool method = true) { method_call_ = method; }
  bool is_method_call() const { return method_call_; }
  bool is_external_call() const { return external_call_; }""",
), (
    """  bool external_call_ = false;""",
    """  bool method_call_ = false;
  bool external_call_ = false;""",
)])
