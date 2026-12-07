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


p, t, crlf = load("compiler/lib/Frontend/Parser.cpp")

# 1. Desugaring helper next to the class one.
t = sub(
    t,
    "}  // namespace\n\nnamespace {\n\n// ---------------------------------------------------------------- async/await",
    """// The methods an `impl` block provides become ordinary functions too, named for
// both the type and the interface so two interfaces can each contribute a method
// spelled the same way. The receiver is the implicit first parameter.
void desugar_impl_methods(ImplDecl& decl, Program& program) {
  const Type self_type = Type::pointer_type(Type::struct_type(decl.target_name()));
  for (std::unique_ptr<FunctionDecl>& method : decl.methods()) {
    if (!method) continue;
    const std::string method_name = method->name();
    method->set_name(decl.target_name() + "_" + decl.interface_name() + "_" + method_name);
    Parameter self;
    self.name = "self";
    self.type = self_type;
    self.location = method->location();
    self.borrowed = true;
    self.mutable_borrow = true;
    method->parameters().insert(method->parameters().begin(), self);
    FunctionDecl* flattened = method.get();
    program.functions().push_back(std::move(method));
    program.impl_methods().push_back(Program::ImplMethodLink{
        decl.interface_name(), decl.target_name(), method_name, flattened});
  }
}
}  // namespace

namespace {

// ---------------------------------------------------------------- async/await""",
)

# 2. Declaration dispatch: `impl Name for Type { ... }`. `impl` stays an ordinary
# identifier, so no lexer keyword is reserved for it.
t = sub(
    t,
    """    if (check(TokenKind::KwTrait)) {""",
    """    if (check(TokenKind::Identifier) && peek().text == "impl" &&
        peek(1).kind == TokenKind::Identifier) {
      seen_declaration = true;
      unique_ptr<ImplDecl> impl = parse_impl(vis);
      if (impl) {
        desugar_impl_methods(*impl, *program);
        program->impls().push_back(move(impl));
      }
      continue;
    }
    if (check(TokenKind::KwTrait)) {""",
)

# 3. The parser entry point, after parse_interface.
t = sub(
    t,
    "// `do { ... } while (cond);`: the body runs once before the condition is read.",
    """// `impl Shape for Circle { ... }`: one type's implementation of one interface.
// The body holds methods only; state belongs to the type, not to the impl.
unique_ptr<ImplDecl> Parser::parse_impl(Visibility visibility) {
  const Token impl_tok = advance();  // 'impl'
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), diag::kExpectedToken, "expected an interface name after 'impl'");
    synchronize();
    return nullptr;
  }
  const Token interface_name = advance();
  if (!match(TokenKind::KwFor)) {
    error_at(peek(), diag::kExpectedToken,
             "expected 'for' after 'impl " + interface_name.text + "'");
    synchronize();
    return nullptr;
  }
  const Type target = parse_type_annotation();
  if (!target.is_struct() || target.struct_name().empty()) {
    error_at(peek(), diag::kExpectedToken,
             "expected the implementing type name after 'impl ... for'");
    synchronize();
    return nullptr;
  }
  if (!check(TokenKind::LBrace)) {
    error_at(peek(), diag::kExpectedToken, "to open the impl body, found " +
                                               describe_token(peek()));
    synchronize();
    return nullptr;
  }
  advance();  // '{'
  vector<unique_ptr<FunctionDecl>> methods;
  while (!check(TokenKind::RBrace) && !check(TokenKind::EndOfFile)) {
    const size_t before = position_;
    unique_ptr<FunctionDecl> method =
        parse_function(Visibility::Public, /*external=*/false);
    if (method) {
      methods.push_back(move(method));
    } else {
      error_at(peek(), diag::kExpectedToken,
               "expected a method body in the impl block, found " +
                   describe_token(peek()));
      synchronize();
    }
    if (position_ == before) advance();
  }
  expect(TokenKind::RBrace, "to close the impl body");
  return make_unique<ImplDecl>(interface_name.text, target.struct_name(), move(methods),
                               impl_tok.location, visibility);
}

// `do { ... } while (cond);`: the body runs once before the condition is read.""",
)
save(p, t, crlf)
print("Parser.cpp")
