import io, os, sys

def edit(path, subs):
    raw = io.open(path, encoding='utf-8', newline='').read()
    crlf = '\r\n' in raw
    s = raw.replace('\r\n', '\n')
    for old, new in subs:
        if old not in s:
            sys.exit('anchor missing in %s: %r' % (path, old[:70]))
        s = s.replace(old, new, 1)
    if crlf:
        s = s.replace('\n', '\r\n')
    io.open(path, 'w', encoding='utf-8', newline='').write(s)
    print('edited', path)

edit('compiler/include/nirqoba/Frontend/Token.h', [
    ("  EndOfFile,\n  Invalid,", "  EndOfFile,\n  Invalid,\n  At,")])

edit('compiler/lib/Frontend/Token.cpp', [
    ('    case TokenKind::Arrow: return "->";',
     '    case TokenKind::Arrow: return "->";\n    case TokenKind::At: return "@";')])

edit('compiler/lib/Frontend/Lexer.cpp', [
    ("    case '&':",
     "    case '@':\n      return make_token(TokenKind::At, start);\n    case '&':")])

edit('compiler/include/nirqoba/Frontend/Ast.h', [(
"""  VariableDeclarationStmt(SourceLocation location, BindingKind binding, std::string name,
                          bool has_annotation, Type annotation, ExprPtr initializer)
      : Stmt(Kind::VariableDeclaration, std::move(location)), binding_(binding),
        name_(std::move(name)), has_annotation_(has_annotation), annotation_(annotation),
        initializer_(std::move(initializer)) {}""",
"""  VariableDeclarationStmt(SourceLocation location, BindingKind binding, std::string name,
                          bool has_annotation, Type annotation, ExprPtr initializer,
                          bool nullable = false)
      : Stmt(Kind::VariableDeclaration, std::move(location)), binding_(binding),
        name_(std::move(name)), has_annotation_(has_annotation), annotation_(annotation),
        initializer_(std::move(initializer)), nullable_(nullable) {}
  bool is_nullable() const { return nullable_; }"""), (
"""  std::string cleanup_callee_;
};""",
"""  std::string cleanup_callee_;
  bool nullable_ = false;
};""")])

edit('compiler/include/nirqoba/Frontend/Parser.h', [
    ("  StmtPtr parse_variable_declaration();",
     "  StmtPtr parse_variable_declaration(bool nullable = false);")])

edit('compiler/lib/Frontend/Parser.cpp', [(
"""  if (check(TokenKind::KwLet) || check(TokenKind::KwVar) || check(TokenKind::KwConst)) {
    return parse_variable_declaration();
  }""",
"""  if (check(TokenKind::At)) {
    advance();  // '@'
    if (!(check(TokenKind::Identifier) && peek().text == "Nullable")) {
      error_at(peek(), diag::kExpectedToken, "expected 'Nullable' after '@'");
      synchronize();
      return nullptr;
    }
    advance();
    if (!(check(TokenKind::KwLet) || check(TokenKind::KwVar) || check(TokenKind::KwConst))) {
      error_at(peek(), diag::kExpectedToken,
               "expected a variable declaration after '@Nullable'");
      synchronize();
      return nullptr;
    }
    return parse_variable_declaration(true);
  }
  if (check(TokenKind::KwLet) || check(TokenKind::KwVar) || check(TokenKind::KwConst)) {
    return parse_variable_declaration();
  }"""), (
"StmtPtr Parser::parse_variable_declaration() {",
"StmtPtr Parser::parse_variable_declaration(bool nullable) {"), (
"""  return make_unique<VariableDeclarationStmt>(keyword.location, binding, name.text,
                                              has_annotation, annotation,
                                              move(initializer));""",
"""  return make_unique<VariableDeclarationStmt>(keyword.location, binding, name.text,
                                              has_annotation, annotation,
                                              move(initializer), nullable);""")])

edit('compiler/include/nirqoba/Sema/SymbolTable.h', [(
"""  bool borrowed = false;
  bool mutable_borrow = false;""",
"""  bool borrowed = false;
  bool mutable_borrow = false;
  // Set for '@Nullable' pointer bindings: the value may be nullptr, so dereference
  // requires a non-null proof in the current branch.
  bool nullable = false;""")])

edit('compiler/include/nirqoba/Sema/TypeChecker.h', [(
"  bool checking_soa_column_base_ = false;",
"""  bool checking_soa_column_base_ = false;
  // Names proven non-null in the current branch; branch-scoped, cleared on assignment.
  std::unordered_set<std::string> nonnull_proven_;""")])

edit('compiler/lib/Sema/TypeChecker.cpp', [(
"""  Symbol symbol{declaration.name(), binding_type, declaration.binding(),
                declaration.location()};""",
"""  Symbol symbol{declaration.name(), binding_type, declaration.binding(),
                declaration.location()};
  symbol.nullable = declaration.is_nullable();"""), (
"""    if (is_null_pointer_literal(declaration.initializer()) && annotation.is_pointer()) {
      // `var p: ptr T = nullptr;` - the annotation is the literal's type.
      const_cast<Expr&>(declaration.initializer()).set_type(annotation);""",
"""    if (is_null_pointer_literal(declaration.initializer()) && annotation.is_pointer()) {
      // Pointers are non-nullable by default, so holding nullptr requires '@Nullable'.
      if (!declaration.is_nullable()) {
        diagnostics_.error(diag::kTypeMismatch, declaration.initializer().location(),
                           "a non-nullable pointer cannot be initialized with nullptr; "
                           "declare it '@Nullable'");
      }
      const_cast<Expr&>(declaration.initializer()).set_type(annotation);"""), (
"""  if (is_null_pointer_literal(assignment.value()) && target_type.is_pointer()) {
    // `p = nullptr;` retypes the literal to the destination pointer type.
    const_cast<Expr&>(assignment.value()).set_type(target_type);""",
"""  // Any assignment can change what a name refers to, so no earlier non-null proof
  // survives it.
  nonnull_proven_.clear();
  if (is_null_pointer_literal(assignment.value()) && target_type.is_pointer()) {
    // `p = nullptr;` retypes the literal to the destination pointer type.
    const_cast<Expr&>(assignment.value()).set_type(target_type);"""), (
"""        case UnaryOp::Dereference:
          if (!operand_type.is_pointer() || operand_type.is_managed_pointer()) {
            diagnostics_.error(diag::kTypeMismatch, unary.location(),
                               "operator '*' requires a raw pointer operand, not '" +
                                   operand_type.to_string() + "'");
            type = Type::error();
          } else {
            type = operand_type.element_type();
          }
          break;""",
"""        case UnaryOp::Dereference: {
          if (!operand_type.is_pointer() || operand_type.is_managed_pointer()) {
            diagnostics_.error(diag::kTypeMismatch, unary.location(),
                               "operator '*' requires a raw pointer operand, not '" +
                                   operand_type.to_string() + "'");
            type = Type::error();
            break;
          }
          const Symbol* pointer_symbol = nullptr;
          if (unary.operand().kind() == Expr::Kind::Name)
            pointer_symbol = symbols_.lookup(
                static_cast<const NameExpr&>(unary.operand()).name());
          if (pointer_symbol && pointer_symbol->nullable &&
              nonnull_proven_.count(pointer_symbol->name) == 0) {
            diagnostics_.error(diag::kTypeMismatch, unary.location(),
                               "'*' requires a non-null pointer; check '" +
                                   pointer_symbol->name + "' with 'is nullptr' first");
            type = Type::error();
          } else {
            type = operand_type.element_type();
          }
          break;
        }"""), (
"""void TypeChecker::check_if(IfStmt& statement) {
  const Type cond_type = check_expression(const_cast<Expr&>(statement.condition()));
  if (cond_type.is_valid() && !cond_type.is_bool()) {
    diagnostics_.error(diag::kTypeMismatch, statement.condition().location(),
                       "'if' condition must be 'bool', not '" + cond_type.to_string() + "'");
  }
  const SymbolTable incoming = symbols_;
  check_block(const_cast<BlockStmt&>(statement.then_branch()));
  const SymbolTable then_state = symbols_;
  symbols_ = incoming;
  if (statement.has_else()) {
    check_statement(const_cast<Stmt&>(*statement.else_branch()));
  }
  const SymbolTable else_state = symbols_;""",
"""void TypeChecker::check_if(IfStmt& statement) {
  const Type cond_type = check_expression(const_cast<Expr&>(statement.condition()));
  if (cond_type.is_valid() && !cond_type.is_bool()) {
    diagnostics_.error(diag::kTypeMismatch, statement.condition().location(),
                       "'if' condition must be 'bool', not '" + cond_type.to_string() + "'");
  }
  // Flow-sensitive narrowing: `p is not nullptr` proves non-null in the
  // then-branch; `p is nullptr` proves it in the else-branch and, when the
  // then-branch cannot fall through, after the statement.
  std::string narrowed_name;
  bool then_nonnull = false;
  bool else_nonnull = false;
  {
    const Expr& condition = statement.condition();
    if (condition.kind() == Expr::Kind::Binary) {
      const auto& binary = static_cast<const BinaryExpr&>(condition);
      if (binary.op() == BinaryOp::Equal || binary.op() == BinaryOp::NotEqual) {
        const Expr* other = nullptr;
        const Expr* named = nullptr;
        if (binary.lhs().kind() == Expr::Kind::Name) {
          named = &binary.lhs();
          other = &binary.rhs();
        } else if (binary.rhs().kind() == Expr::Kind::Name) {
          named = &binary.rhs();
          other = &binary.lhs();
        }
        if (named && other && is_null_pointer_literal(*other)) {
          narrowed_name = static_cast<const NameExpr&>(*named).name();
          if (binary.op() == BinaryOp::NotEqual) then_nonnull = true;
          else else_nonnull = true;
        }
      }
    }
  }
  const std::unordered_set<std::string> incoming_proven = nonnull_proven_;
  const SymbolTable incoming = symbols_;
  if (then_nonnull) nonnull_proven_.insert(narrowed_name);
  check_block(const_cast<BlockStmt&>(statement.then_branch()));
  const std::unordered_set<std::string> then_proven = nonnull_proven_;
  const SymbolTable then_state = symbols_;
  symbols_ = incoming;
  nonnull_proven_ = incoming_proven;
  if (else_nonnull) nonnull_proven_.insert(narrowed_name);
  if (statement.has_else()) {
    check_statement(const_cast<Stmt&>(*statement.else_branch()));
  }
  const std::unordered_set<std::string> else_proven = nonnull_proven_;
  const SymbolTable else_state = symbols_;"""), (
"""  } else {
    symbols_ = incoming;
  }
}

void TypeChecker::check_while""",
"""  } else {
    symbols_ = incoming;
  }
  nonnull_proven_ = incoming_proven;
  if (!(then_falls_through && else_falls_through)) {
    if (then_falls_through) nonnull_proven_ = then_proven;
    else if (else_falls_through) nonnull_proven_ = else_proven;
  }
}

void TypeChecker::check_while""")])

edit('CMakeLists.txt', [
    ("project(nirqoba VERSION 0.378.0 LANGUAGES C CXX)",
     "project(nirqoba VERSION 0.379.0 LANGUAGES C CXX)"),
    ('set(NIRQOBA_VERSION_LABEL "0.378-beta")',
     'set(NIRQOBA_VERSION_LABEL "0.379-beta")')])

fixes = {
    'tests/integration/positive/pointer_print_null/main.nrqba':
        ('    var q: ptr int = nullptr;', '    @Nullable var q: ptr int = nullptr;'),
    'tests/integration/positive/pointer_null_checks/main.nrqba':
        ('    var p: ptr int = &s;', '    @Nullable var p: ptr int = &s;'),
}
for path, (old, new) in fixes.items():
    s = io.open(path, encoding='utf-8', newline='').read()
    if old not in s:
        sys.exit('anchor missing in ' + path)
    io.open(path, 'w', encoding='utf-8', newline='').write(s.replace(old, new, 1))
    print('updated', path)

files = {
'tests/integration/positive/nullable_narrowing/main.nrqba':
"""// A nullable pointer is dereferenced only inside a branch that proves it non-null.
int function main() {
    var s: int = 11;
    @Nullable var p: ptr int = &s;
    if (p is not nullptr) {
        print(*p);
    } else {
        print(-1);
    }
    @Nullable var q: ptr int = nullptr;
    if (q is nullptr) {
        print(0);
    } else {
        print(*q);
    }
    if (q is nullptr) {
        print(2);
    }
    return 0;
}
""",
'tests/integration/positive/nullable_narrowing/expect.json':
"""{
  "mode": "build_and_run",
  "expect_exit": 0,
  "expect_stdout_contains": ["11", "0", "2"]
}
""",
'tests/integration/negative/nullable_deref_without_check/main.nrqba':
"""// Dereferencing a nullable pointer without a non-null check is rejected.
int function main() {
    @Nullable var p: ptr int = nullptr;
    print(*p);
    return 0;
}
""",
'tests/integration/negative/nullable_deref_without_check/expect.json':
"""{
  "mode": "check",
  "expect_exit": 1,
  "expect_stderr_contains": "'*' requires a non-null pointer; check 'p' with 'is nullptr' first"
}
""",
'tests/integration/negative/nullable_required/main.nrqba':
"""// Pointers are non-nullable by default, so nullptr requires '@Nullable'.
int function main() {
    var p: ptr int = nullptr;
    return 0;
}
""",
'tests/integration/negative/nullable_required/expect.json':
"""{
  "mode": "check",
  "expect_exit": 1,
  "expect_stderr_contains": "a non-nullable pointer cannot be initialized with nullptr"
}
""",
}
for path, text in files.items():
    os.makedirs(os.path.dirname(path), exist_ok=True)
    io.open(path, 'w', encoding='utf-8', newline='').write(text)
    print('wrote', path)
