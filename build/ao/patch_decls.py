import io, os, re, sys

def edit(path, subs):
    raw = io.open(path, encoding='utf-8', newline='').read()
    crlf = '\r\n' in raw
    s = raw.replace('\r\n', '\n')
    for old, new in subs:
        if old not in s:
            sys.exit('anchor missing in %s: %r' % (path, old[:80]))
        s = s.replace(old, new, 1)
    if crlf:
        s = s.replace('\n', '\r\n')
    io.open(path, 'w', encoding='utf-8', newline='').write(s)
    print('edited', path)

edit('compiler/include/nirqoba/Frontend/Parser.h', [
    ("  StmtPtr parse_variable_declaration(bool nullable = false);",
     "  StmtPtr parse_variable_declaration(bool nullable = false);\n"
     "  // C-style declarations: `Point p = {1, 2};`, `ptr int g = NULL;`, and the\n"
     "  // `var <type> <name> = value;` alternative.\n"
     "  StmtPtr parse_type_first_declaration(bool nullable, BindingKind binding);\n"
     "  bool starts_type_first_declaration() const;")])

helpers = '''bool Parser::starts_type_first_declaration() const {
  if (is_type_keyword(peek().kind)) return true;
  if (!check(TokenKind::Identifier)) return false;
  if (peek().text == "ptr") return true;
  if (peek().text == "managed" && peek(1).kind == TokenKind::Less) return true;
  if ((peek().text == "owned_array" || peek().text == "array_view" ||
       peek().text == "soa") && peek(1).kind == TokenKind::Less)
    return true;
  // Two identifiers in a row cannot start an expression, so `Point p` is a
  // declaration while `p = ...` and `p.f = ...` are not.
  if (peek(1).kind == TokenKind::Identifier) return true;
  // Qualified type: `module.Point p`, `memory.owned_array<int> a`.
  std::size_t lookahead = 1;
  while (peek(lookahead).kind == TokenKind::Dot &&
         peek(lookahead + 1).kind == TokenKind::Identifier)
    lookahead += 2;
  if (lookahead > 1 &&
      (peek(lookahead).kind == TokenKind::Identifier ||
       peek(lookahead).kind == TokenKind::Less))
    return true;
  return false;
}

StmtPtr Parser::parse_type_first_declaration(bool nullable, BindingKind binding) {
  const Token start = peek();
  const Type annotation = parse_type_annotation();
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), diag::kExpectedToken,
             "expected a variable name after the type, found " + describe_token(peek()));
    synchronize();
    return nullptr;
  }
  const Token name = advance();
  if (!check(TokenKind::Equal)) {
    error_at(peek(), kUnknownType,
             "'" + name.text + "' must be initialized: variables require an initializer");
    synchronize();
    return nullptr;
  }
  advance();  // '='
  // A bare brace initializer takes its type from the declaration, so it is parsed
  // as the struct literal the annotation names: `Point p = {1, 2};`.
  ExprPtr initializer = check(TokenKind::LBrace)
      ? parse_struct_init(annotation.to_string(), peek().location)
      : parse_expression();
  expect(TokenKind::Semicolon, "after the variable initializer");
  return make_unique<VariableDeclarationStmt>(start.location, binding, name.text, true,
                                              annotation, move(initializer), nullable);
}

'''

edit('compiler/lib/Frontend/Parser.cpp', [(
"StmtPtr Parser::parse_variable_declaration(bool nullable) {",
helpers + "StmtPtr Parser::parse_variable_declaration(bool nullable) {"), (
"""  const BindingKind binding = keyword.kind == TokenKind::KwLet     ? BindingKind::Let
                              : keyword.kind == TokenKind::KwVar   ? BindingKind::Var
                                                                   : BindingKind::Const;""",
"""  const BindingKind binding = keyword.kind == TokenKind::KwLet     ? BindingKind::Let
                              : keyword.kind == TokenKind::KwVar   ? BindingKind::Var
                                                                   : BindingKind::Const;
  // `var ptr int g = NULL;` is the readable type-first alternative to
  // `var g: ptr int = NULL;`; both remain valid.
  if (starts_type_first_declaration())
    return parse_type_first_declaration(nullable, binding);"""), (
"""    if (!(check(TokenKind::KwLet) || check(TokenKind::KwVar) || check(TokenKind::KwConst))) {
      error_at(peek(), diag::kExpectedToken,
               "expected a variable declaration after '@Nullable'");
      synchronize();
      return nullptr;
    }
    return parse_variable_declaration(true);""",
"""    if (check(TokenKind::KwLet) || check(TokenKind::KwVar) || check(TokenKind::KwConst))
      return parse_variable_declaration(true);
    if (starts_type_first_declaration())
      return parse_type_first_declaration(true, BindingKind::Var);
    error_at(peek(), diag::kExpectedToken,
             "expected a variable declaration after '@Nullable'");
    synchronize();
    return nullptr;"""), (
"""  if (check(TokenKind::KwLet) || check(TokenKind::KwVar) || check(TokenKind::KwConst)) {
    return parse_variable_declaration();
  }""",
"""  if (check(TokenKind::KwLet) || check(TokenKind::KwVar) || check(TokenKind::KwConst)) {
    return parse_variable_declaration();
  }
  if (starts_type_first_declaration()) {
    return parse_type_first_declaration(false, BindingKind::Var);
  }""")])

# The readable form the user asked for replaces the colon form in existing tests.
repl = {
'tests/integration/positive/pointer_print_null/main.nrqba': [
    ('@Nullable var q: ptr int = nullptr;', '@Nullable var ptr int q = nullptr;')],
'tests/integration/positive/pointer_null_checks/main.nrqba': [
    ('@Nullable var p: ptr int = &s;', '@Nullable var ptr int p = &s;')],
'tests/integration/positive/null_literal_alias/main.nrqba': [
    ('@Nullable var g: ptr int = NULL;', '@Nullable var ptr int g = NULL;'),
    ('@Nullable var p: ptr int = &s;', '@Nullable var ptr int p = &s;')],
'tests/integration/positive/nullable_narrowing/main.nrqba': [
    ('@Nullable var p: ptr int = &s;', '@Nullable var ptr int p = &s;'),
    ('@Nullable var q: ptr int = nullptr;', '@Nullable var ptr int q = nullptr;')],
'tests/integration/negative/nullable_deref_without_check/main.nrqba': [
    ('@Nullable var p: ptr int = nullptr;', '@Nullable var ptr int p = nullptr;')],
'tests/integration/negative/nullable_required/main.nrqba': [
    ('var p: ptr int = nullptr;', 'ptr int p = nullptr;')],
}
for path, subs in repl.items():
    edit(path, subs)

files = {
'tests/integration/positive/c_style_declarations/main.nrqba':
"""// C-style declarations and brace initializers, with var/<type>/name as the
// alternative form. Braces may be positional or named.
struct Point {
    int x;
    int y;
}

int function main() {
    Point p = {1, 2};
    Point q = { x: 3, y: 4 };
    Point r = Point { x: 5, y: 6 };
    @Nullable ptr int g = NULL;
    var ptr int s = &p.y;
    print(p.x + p.y + q.x + q.y + r.x + r.y);
    if (g is NULL) {
        print(9);
    }
    print(*s);
    return 0;
}
""",
'tests/integration/positive/c_style_declarations/expect.json':
"""{
  "mode": "build_and_run",
  "expect_exit": 0,
  "expect_stdout_contains": ["21", "9", "2"]
}
""",
'tests/integration/negative/c_style_uninitialized/main.nrqba':
"""// A declaration still requires an initializer.
int function main() {
    int x;
    return 0;
}
""",
'tests/integration/negative/c_style_uninitialized/expect.json':
"""{
  "mode": "check",
  "expect_exit": 1,
  "expect_stderr_contains": "must be initialized"
}
""",
}
for path, text in files.items():
    os.makedirs(os.path.dirname(path), exist_ok=True)
    io.open(path, 'w', encoding='utf-8', newline='').write(text)
    print('wrote', path)

edit('CMakeLists.txt', [
    ("project(nirqoba VERSION 0.379.0 LANGUAGES C CXX)",
     "project(nirqoba VERSION 0.380.0 LANGUAGES C CXX)"),
    ('set(NIRQOBA_VERSION_LABEL "0.379-beta")',
     'set(NIRQOBA_VERSION_LABEL "0.380-beta")')])

sec = """## 0.380-beta - C-style declarations and brace initializers

Two upgrades since 0.379: `NULL` as an alias of `nullptr`, and the declaration forms
from sections 16-17.

A statement may now declare with the type first: `Point p = {1, 2};`,
`ptr int g = NULL;`, `@Nullable ptr int h = NULL;`. Braces are positional or named
(`{ x: 1, y: 2 }`), and the declared type supplies the struct they initialize.
`var`/`let` keep their existing form and gain the readable type-first alternative
`var ptr int g = nullptr;`. Detection is by shape: a statement starting with a type
keyword, `ptr`, a generic builtin, or two identifiers in a row is a declaration;
anything else stays an expression statement, so no backtracking is needed.

Still unsupported: call-style construction `Point(1, 2)`, `Point p = {};` with no
initializer list, and uninitialized declarations (`int x;` is an error).

"""
p = 'docs/VERSION_LOG.md'
s = io.open(p, encoding='utf-8', newline='').read()
crlf = '\r\n' in s
s = s.replace('\r\n', '\n').split('\n')
for idx, line in enumerate(s):
    if line.startswith('# '):
        s.insert(idx + 1, '\n' + sec + '\n')
        break
s = '\n'.join(s)
io.open(p, 'w', encoding='utf-8', newline='').write(s.replace('\n', '\r\n') if crlf else s)
print('version log updated')

p = 'docs/memory/management.md'
s = io.open(p, encoding='utf-8', newline='').read()
crlf = '\r\n' in s
s = s.replace('\r\n', '\n')
s = s.replace(
"""- **Declarations.** C-style is the convention: `Type name = value;` and brace
  initializers such as `Point p = {1.0, 2.0, 3.0};`. `var`/`let` stay as alternative
  forms and bind from an expression: `var point = Point { ... };`. The current parser
  still requires `var name: Type = value`; it does not yet accept a statement-level
  type-first declaration, a bare brace initializer, or call-style `Point(...)`.""",
"""- **Declarations.** C-style is the implemented convention: `Type name = value;` and
  brace initializers such as `Point p = {1, 2};` (positional or named). `var`/`let`
  remain alternatives and also accept the type-first spelling
  `var ptr int g = nullptr;`. Call-style `Point(1, 2)` is still unsupported.""")
s = s.replace(
"""- **Nullable placement.** For C-style declarations the annotation qualifies the type:
  `@Nullable ptr int p = NULL;`. The implemented form is `@Nullable var p: ptr int`.""",
"""- **Nullable placement.** The annotation qualifies the type:
  `@Nullable ptr int p = NULL;` or `@Nullable var ptr int p = NULL;`. The older
  `@Nullable var p: ptr int = NULL;` still parses for compatibility.""")
io.open(p, 'w', encoding='utf-8', newline='').write(s.replace('\n', '\r\n') if crlf else s)
print('memory doc updated')
