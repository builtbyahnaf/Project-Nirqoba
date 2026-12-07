import pathlib


def load(path):
    p = pathlib.Path(path)
    raw = p.read_bytes().decode("utf-8")
    return p, raw.replace("\r\n", "\n"), ("\r\n" in raw)


def save(p, t, crlf):
    p.write_bytes(t.replace("\n", "\r\n" if crlf else "\n").encode("utf-8"))


def sub(t, old, new):
    assert t.count(old) == 1, (t.count(old), old[:90])
    return t.replace(old, new)


# ---------------- Ast.h ----------------
p, t, crlf = load("compiler/include/nirqoba/Frontend/Ast.h")
t = sub(t, "    Return,\n    Fallback,", "    Return,\n    Fallback,\n    Resolve,")

old_class_start = "// `attempt <expr> fetch_error { ... }`: resolves a `Result<T, E>` where it is"
old_class_end = "// `fallback <expr>;`: the value the enclosing `attempt` produces when its arm is"
start = t.index(old_class_start)
end = t.index(old_class_end)
new_class = """// Which shape an `attempt` expression takes. The inline form resolves one Result
// where it is written; the grouped form is a scope whose `attempt <expr>`
// statements bubble to its handler; the bubble form is one of those statements,
// legal only inside a group.
enum class AttemptForm { Inline, Grouped, Bubble };

// `attempt <expr> fetch_error { ... }`, `attempt { ... } fetch_error { ... }`, or a
// bare `attempt <expr>` inside a group. Every form produces a value or bubbles an
// error to the nearest handler.
class AttemptExpr : public Expr {
 public:
  // `attempt <expr> fetch_error { ... }`: the inline form.
  AttemptExpr(SourceLocation location, ExprPtr subject, std::vector<AttemptArm> arms)
      : Expr(Kind::Attempt, std::move(location)),
        form_(AttemptForm::Inline),
        subject_(std::move(subject)),
        arms_(std::move(arms)) {}

  // `attempt { ... } fetch_error { ... }`: the grouped form.
  AttemptExpr(SourceLocation location, std::unique_ptr<BlockStmt> body,
              std::vector<AttemptArm> arms)
      : Expr(Kind::Attempt, std::move(location)),
        form_(AttemptForm::Grouped),
        body_(std::move(body)),
        arms_(std::move(arms)) {}

  // `attempt <expr>` with no handler: unwraps on success, bubbles on failure.
  AttemptExpr(SourceLocation location, ExprPtr subject)
      : Expr(Kind::Attempt, std::move(location)),
        form_(AttemptForm::Bubble),
        subject_(std::move(subject)) {}

  AttemptForm form() const { return form_; }
  const Expr& subject() const { return *subject_; }
  ExprPtr& subject_ref() { return subject_; }
  const BlockStmt& body() const { return *body_; }
  BlockStmt& body_ref() { return *body_; }
  const std::vector<AttemptArm>& arms() const { return arms_; }
  std::vector<AttemptArm>& arms_mut() { return arms_; }
  // Type of the implicit `error` binding inside every arm.
  Type error_type() const { return error_type_; }
  void set_error_type(Type type) { error_type_ = type; }
  int ok_tag() const { return ok_tag_; }
  void set_ok_tag(int tag) { ok_tag_ = tag; }

 private:
  AttemptForm form_;
  ExprPtr subject_;
  std::unique_ptr<BlockStmt> body_;
  std::vector<AttemptArm> arms_;
  Type error_type_;
  int ok_tag_ = -1;
};

// `resolve <expr>;`: yields the value of an enclosing grouped `attempt`. It ends the
// path it is on, the way `return` ends a function, so it is the last statement of a
// `fetch_error` arm that recovers and the ordinary way a group produces a value.
class ResolveStmt : public Stmt {
 public:
  ResolveStmt(SourceLocation location, ExprPtr value)
      : Stmt(Kind::Resolve, std::move(location)), value_(std::move(value)) {}
  const Expr& value() const { return *value_; }
  ExprPtr& value_ref() { return value_; }

 private:
  ExprPtr value_;
};

"""
t = t[:start] + new_class + t[end:]
save(p, t, crlf)
print("Ast.h")

# ---------------- Parser.h ----------------
p, t, crlf = load("compiler/include/nirqoba/Frontend/Parser.h")
t = sub(
    t,
    "  // `fallback <expr>;`, legal only inside a `fetch_error` arm.\n  StmtPtr parse_fallback();",
    "  // `fallback <expr>;`, legal only inside a `fetch_error` arm.\n"
    "  StmtPtr parse_fallback();\n"
    "  // `resolve <expr>;`, legal only inside a grouped attempt body or its arms.\n"
    "  StmtPtr parse_resolve();\n"
    "  // The `{ error_type ... }` arm list both attempt forms share.\n"
    "  std::vector<AttemptArm> parse_fetch_error_arms();",
)
save(p, t, crlf)
print("Parser.h")

# ---------------- Parser.cpp ----------------
p, t, crlf = load("compiler/lib/Frontend/Parser.cpp")
t = sub(
    t,
    "  if (check(TokenKind::Identifier) && peek().text == \"fallback\")\n"
    "    return parse_fallback();",
    "  if (check(TokenKind::Identifier) && peek().text == \"fallback\")\n"
    "    return parse_fallback();\n"
    "  // `resolve` yields to the enclosing grouped attempt. A call to a function with\n"
    "  // that name stays a call, so the statement form is only the bare keyword.\n"
    "  if (check(TokenKind::Identifier) && peek().text == \"resolve\" &&\n"
    "      peek(1).kind != TokenKind::LParen)\n"
    "    return parse_resolve();",
)

start = t.index("// `attempt <expr> fetch_error { ... }`. The subject ends where `fetch_error`")
end = t.index("// `fallback <expr>;`: the value this arm contributes to the enclosing attempt.")
new_attempt = """// `attempt <expr> fetch_error { ... }`, `attempt { ... } fetch_error { ... }`, or a
// bare `attempt <expr>` that bubbles to the enclosing group. The subject ends where
// `fetch_error` starts: it is a contextual keyword, so it never continues an
// expression.
ExprPtr Parser::parse_attempt(const Token& attempt_token) {
  if (check(TokenKind::LBrace)) {
    auto body = parse_block();
    if (!(check(TokenKind::Identifier) && peek().text == "fetch_error")) {
      error_at(peek(), diag::kExpectedToken,
               "expected 'fetch_error' after a grouped 'attempt' block");
      return make_unique<AttemptExpr>(attempt_token.location, move(body),
                                      vector<AttemptArm>{});
    }
    advance();  // 'fetch_error'
    return make_unique<AttemptExpr>(attempt_token.location, move(body),
                                    parse_fetch_error_arms());
  }
  ExprPtr subject = parse_expression();
  if (!(check(TokenKind::Identifier) && peek().text == "fetch_error")) {
    // No handler here: the error bubbles to the enclosing grouped attempt.
    return make_unique<AttemptExpr>(attempt_token.location, move(subject));
  }
  advance();  // 'fetch_error'
  return make_unique<AttemptExpr>(attempt_token.location, move(subject),
                                  parse_fetch_error_arms());
}

// `{ error_type A OR B: ... }` - the handler list both attempt forms share.
vector<AttemptArm> Parser::parse_fetch_error_arms() {
  expect(TokenKind::LBrace, "to open the 'fetch_error' arms");
  vector<AttemptArm> arms;
  while (!check(TokenKind::RBrace) && !check(TokenKind::EndOfFile)) {
    if (!(check(TokenKind::Identifier) && peek().text == "error_type")) {
      error_at(peek(), diag::kExpectedToken,
               "expected 'error_type' in the 'fetch_error' block");
      break;
    }
    const Token arm_token = advance();  // 'error_type'
    AttemptArm arm;
    arm.location = arm_token.location;
    if (check(TokenKind::KwDefault)) {
      advance();
      arm.is_default = true;
    } else {
      while (true) {
        const Token variant =
            expect(TokenKind::Identifier, "an error variant after 'error_type'");
        arm.variants.push_back(variant.text);
        if (check(TokenKind::Identifier) && peek().text == "OR") {
          advance();
          continue;
        }
        break;
      }
    }
    if (check(TokenKind::LBrace)) {
      arm.body = parse_block();
    } else {
      expect(TokenKind::Colon, "after the error_type arm");
      arm.body = parse_statement();
    }
    arms.push_back(move(arm));
  }
  expect(TokenKind::RBrace, "to close the 'fetch_error' block");
  return arms;
}

// `resolve <expr>;`: the value a grouped attempt produces on this path.
StmtPtr Parser::parse_resolve() {
  const Token token = advance();  // 'resolve'
  ExprPtr value = parse_expression();
  expect(TokenKind::Semicolon, "after the 'resolve' value");
  return make_unique<ResolveStmt>(token.location, move(value));
}

"""
t = t[:start] + new_attempt + t[end:]
save(p, t, crlf)
print("Parser.cpp")

# ---------------- AstPrinter.cpp ----------------
p, t, crlf = load("compiler/lib/Frontend/AstPrinter.cpp")
t = sub(
    t,
    "      case Expr::Kind::Attempt: {\n"
    "        const auto& attempt = static_cast<const AttemptExpr&>(expr);\n"
    "        return \"attempt \" + expression(attempt.subject()) + \" fetch_error { ... }\";\n"
    "      }",
    "      case Expr::Kind::Attempt: {\n"
    "        const auto& attempt = static_cast<const AttemptExpr&>(expr);\n"
    "        if (attempt.form() == AttemptForm::Grouped)\n"
    "          return std::string(\"attempt { ... } fetch_error { ... }\");\n"
    "        if (attempt.form() == AttemptForm::Bubble)\n"
    "          return \"attempt \" + expression(attempt.subject());\n"
    "        return \"attempt \" + expression(attempt.subject()) + \" fetch_error { ... }\";\n"
    "      }",
)
save(p, t, crlf)
print("AstPrinter.cpp")
