#!/usr/bin/env python3
"""Micro-Phase 10b part 2: AST, parser, Sema, TIR."""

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
        """  const std::string& name() const { return name_; }
  const std::vector<Parameter>& fields() const { return fields_; }
  const std::vector<std::unique_ptr<FunctionDecl>>& methods() const { return methods_; }""",
        """  const std::string& name() const { return name_; }
  const std::vector<Parameter>& fields() const { return fields_; }
  const std::vector<std::unique_ptr<FunctionDecl>>& methods() const { return methods_; }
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
    (
        """  bool is_external_call() const { return external_call_; }""",
        """  // Set when the call names a class method: the receiver is the instance and
  // becomes the first argument of the flattened function.
  void set_method_call(bool method = true) { method_call_ = method; }
  bool is_method_call() const { return method_call_; }
  bool is_external_call() const { return external_call_; }""",
    ),
    (
        """  bool external_call_ = false;""",
        """  bool method_call_ = false;
  bool external_call_ = false;""",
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
