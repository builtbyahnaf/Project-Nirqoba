#!/usr/bin/env python3
"""Phase 10a Step 2, remainder: parser wiring, printer, and gap diagnostics.

The token and AST edits are already applied by phase10a_step2.py, which stopped at
the Parser.h anchor before touching any other file.
"""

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
            sys.exit(f"{relative_path}: anchor found {count}x\n{old[:160]}")
        work = work.replace(old, new)
    if crlf:
        work = work.replace("\n", "\r\n")
    path.write_text(work, encoding="utf-8", newline="")
    print(f"patched {relative_path}")


patch("compiler/include/nirqoba/Frontend/Parser.h", [(
    """  std::unique_ptr<FunctionDecl> parse_function(Visibility visibility = Visibility::Public,
                                               bool external = false);""",
    """  std::unique_ptr<FunctionDecl> parse_function(Visibility visibility = Visibility::Public,
                                               bool external = false,
                                               bool prototype = false);""",
), (
    """  std::size_t skip_type_tokens(std::size_t offset) const;""",
    """  std::size_t skip_type_tokens(std::size_t offset) const;
  // Phase 10 structural primitives. Each builds its node and leaves typing and
  // lowering to Sema, which reports the gap in the meantime.
  std::unique_ptr<EnumDecl> parse_enum(Visibility visibility);
  std::unique_ptr<ClassDecl> parse_class(Visibility visibility);
  std::unique_ptr<TraitDecl> parse_trait(Visibility visibility);
  std::unique_ptr<InterfaceDecl> parse_interface(Visibility visibility);
  // The member list a trait or interface body holds: method signatures only.
  std::vector<std::unique_ptr<FunctionDecl>> parse_prototype_members(const char* owner);
  StmtPtr parse_do_while();
  StmtPtr parse_goto();""",
)])

patch("compiler/lib/Frontend/Parser.cpp", [
    (
        """    if (check(TokenKind::KwStruct)) {
      seen_declaration = true;
      unique_ptr<StructDecl> s = parse_struct(vis);
      if (s) program->structs().push_back(move(s));
      continue;
    }""",
        """    if (check(TokenKind::KwStruct)) {
      seen_declaration = true;
      unique_ptr<StructDecl> s = parse_struct(vis);
      if (s) program->structs().push_back(move(s));
      continue;
    }
    if (check(TokenKind::KwEnum)) {
      seen_declaration = true;
      unique_ptr<EnumDecl> e = parse_enum(vis);
      if (e) program->enums().push_back(move(e));
      continue;
    }
    if (check(TokenKind::KwClass)) {
      seen_declaration = true;
      unique_ptr<ClassDecl> c = parse_class(vis);
      if (c) program->classes().push_back(move(c));
      continue;
    }
    if (check(TokenKind::KwTrait)) {
      seen_declaration = true;
      unique_ptr<TraitDecl> t = parse_trait(vis);
      if (t) program->traits().push_back(move(t));
      continue;
    }
    if (check(TokenKind::KwInterface)) {
      seen_declaration = true;
      unique_ptr<InterfaceDecl> i = parse_interface(vis);
      if (i) program->interfaces().push_back(move(i));
      continue;
    }""",
    ),
    (
        """  if (check(TokenKind::KwIf)) {
    return parse_if();
  }""",
        """  if (check(TokenKind::KwDo)) {
    return parse_do_while();
  }
  if (check(TokenKind::KwGoto)) {
    return parse_goto();
  }
  if (check(TokenKind::KwIf)) {
    return parse_if();
  }""",
    ),
    (
        """unique_ptr<FunctionDecl> Parser::parse_function(Visibility visibility, bool external) {
  if (external) advance();  // 'extern'""",
        """unique_ptr<EnumDecl> Parser::parse_enum(Visibility visibility) {
  const Token enum_tok = advance();  // 'enum'
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), diag::kExpectedToken, "expected an enum name after 'enum'");
    synchronize();
    return nullptr;
  }
  const Token name = advance();
  expect(TokenKind::LBrace, "to open the enum body");

  vector<Enumerator> enumerators;
  while (!check(TokenKind::RBrace) && !check(TokenKind::EndOfFile)) {
    if (!check(TokenKind::Identifier)) {
      error_at(peek(), diag::kExpectedToken,
               "expected an enumerator name, found " + describe_token(peek()));
      synchronize();
      break;
    }
    const Token label = advance();
    ExprPtr value = nullptr;
    if (match(TokenKind::Equal)) value = parse_expression();
    enumerators.push_back(Enumerator{label.text, move(value), label.location});
    if (!match(TokenKind::Comma)) break;
  }
  expect(TokenKind::RBrace, "to close the enum body");
  return make_unique<EnumDecl>(name.text, move(enumerators), enum_tok.location, visibility);
}

// Fields and methods differ only after the type, so a member is classified by
// whether the `function` keyword appears before its terminator.
unique_ptr<ClassDecl> Parser::parse_class(Visibility visibility) {
  const Token class_tok = advance();  // 'class'
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), diag::kExpectedToken, "expected a class name after 'class'");
    synchronize();
    return nullptr;
  }
  const Token name = advance();
  expect(TokenKind::LBrace, "to open the class body");

  vector<Parameter> fields;
  vector<unique_ptr<FunctionDecl>> methods;
  while (!check(TokenKind::RBrace) && !check(TokenKind::EndOfFile)) {
    const size_t before = position_;
    bool is_method = false;
    {
      int depth = 0;
      for (size_t look = 0; look < 256; ++look) {
        const TokenKind kind = peek(look).kind;
        if (kind == TokenKind::EndOfFile) break;
        if (kind == TokenKind::LParen || kind == TokenKind::LBracket) ++depth;
        else if (kind == TokenKind::RParen || kind == TokenKind::RBracket) --depth;
        if (depth > 0) continue;
        if (kind == TokenKind::KwFunction) {
          is_method = true;
          break;
        }
        if (kind == TokenKind::Semicolon || kind == TokenKind::LBrace) break;
      }
    }
    if (is_method) {
      unique_ptr<FunctionDecl> method = parse_function(Visibility::Public, /*external=*/false);
      if (method) methods.push_back(move(method));
    } else {
      const Token field_start = peek();
      const Type field_type = parse_type_annotation();
      if (!check(TokenKind::Identifier)) {
        error_at(peek(), diag::kExpectedToken,
                 "expected a field name, found " + describe_token(peek()));
        synchronize();
        break;
      }
      const Token field_name = advance();
      fields.push_back(Parameter{field_name.text, field_type, field_start.location});
      expect(TokenKind::Semicolon, "after the field declaration");
    }
    if (position_ == before) advance();
  }
  expect(TokenKind::RBrace, "to close the class body");
  return make_unique<ClassDecl>(name.text, move(fields), move(methods), class_tok.location,
                                visibility);
}

vector<unique_ptr<FunctionDecl>> Parser::parse_prototype_members(const char* owner) {
  vector<unique_ptr<FunctionDecl>> members;
  while (!check(TokenKind::RBrace) && !check(TokenKind::EndOfFile)) {
    const size_t before = position_;
    unique_ptr<FunctionDecl> signature =
        parse_function(Visibility::Public, /*external=*/false, /*prototype=*/true);
    if (signature) {
      members.push_back(move(signature));
    } else {
      error_at(peek(), diag::kExpectedToken,
               std::string("expected a method signature in the ") + owner + " body, found " +
                   describe_token(peek()));
      synchronize();
    }
    if (position_ == before) advance();
  }
  expect(TokenKind::RBrace, std::string("to close the ") + owner + " body");
  return members;
}

unique_ptr<TraitDecl> Parser::parse_trait(Visibility visibility) {
  const Token trait_tok = advance();  // 'trait'
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), diag::kExpectedToken, "expected a trait name after 'trait'");
    synchronize();
    return nullptr;
  }
  const Token name = advance();
  expect(TokenKind::LBrace, "to open the trait body");
  vector<unique_ptr<FunctionDecl>> methods = parse_prototype_members("trait");
  return make_unique<TraitDecl>(name.text, move(methods), trait_tok.location, visibility);
}

unique_ptr<InterfaceDecl> Parser::parse_interface(Visibility visibility) {
  const Token interface_tok = advance();  // 'interface'
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), diag::kExpectedToken, "expected an interface name after 'interface'");
    synchronize();
    return nullptr;
  }
  const Token name = advance();
  expect(TokenKind::LBrace, "to open the interface body");
  vector<unique_ptr<FunctionDecl>> methods = parse_prototype_members("interface");
  return make_unique<InterfaceDecl>(name.text, move(methods), interface_tok.location,
                                    visibility);
}

// `do { ... } while (cond);`: the body runs once before the condition is read.
StmtPtr Parser::parse_do_while() {
  const Token do_tok = advance();  // 'do'
  if (!check(TokenKind::LBrace)) {
    error_at(peek(), diag::kExpectedToken, "expected '{' to start the 'do' body");
    synchronize();
    return nullptr;
  }
  auto body = parse_block();
  if (!check(TokenKind::KwWhile)) {
    error_at(peek(), diag::kExpectedToken, "expected 'while' after the 'do' body");
    synchronize();
    return nullptr;
  }
  advance();  // 'while'
  expect(TokenKind::LParen, "after 'while'");
  ExprPtr condition = parse_expression();
  expect(TokenKind::RParen, "after the 'do/while' condition");
  expect(TokenKind::Semicolon, "after the 'do/while' statement");
  return make_unique<DoWhileStmt>(do_tok.location, move(body), move(condition));
}

StmtPtr Parser::parse_goto() {
  const Token goto_tok = advance();  // 'goto'
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), diag::kExpectedToken,
             "expected a label name after 'goto', found " + describe_token(peek()));
    synchronize();
    return nullptr;
  }
  const Token label = advance();
  expect(TokenKind::Semicolon, "after the goto label");
  return make_unique<GotoStmt>(goto_tok.location, label.text);
}

unique_ptr<FunctionDecl> Parser::parse_function(Visibility visibility, bool external,
                                               bool prototype) {
  if (external) advance();  // 'extern'""",
    ),
    (
        """  // A foreign declaration describes a C ABI and has no body: the symbol is
  // resolved at link time, so the declaration ends at the parameter list.
  if (external) {
    if (!check(TokenKind::Semicolon)) {
      error_at(peek(), diag::kExpectedToken,
               "expected ';' after an extern declaration, found " +
                   describe_token(peek()));""",
        """  // A foreign declaration describes a C ABI and has no body: the symbol is
  // resolved at link time, so the declaration ends at the parameter list. A trait
  // or interface member is a signature for the same reason and stops in the same
  // place; only `extern` marks the declaration as a foreign symbol.
  if (external || prototype) {
    if (!check(TokenKind::Semicolon)) {
      error_at(peek(), diag::kExpectedToken,
               std::string("expected ';' after ") +
                   (external ? "an extern declaration" : "a method signature") + ", found " +
                   describe_token(peek()));""",
    ),
    (
        """        return_borrow_parameter, returns_mutable_borrow, /*is_external=*/true);""",
        """        return_borrow_parameter, returns_mutable_borrow, /*is_external=*/external);""",
    ),
])

patch("compiler/lib/Frontend/AstPrinter.cpp", [(
    """      case Stmt::Kind::Break:""",
    """      case Stmt::Kind::DoWhile: {
        const auto& loop = static_cast<const DoWhileStmt&>(statement);
        indent();
        out_ << "do\\n";
        print_block(loop.body());
        indent();
        out_ << "while (" << expression(loop.condition()) << ")\\n";
        return;
      }
      case Stmt::Kind::Goto: {
        const auto& jump = static_cast<const GotoStmt&>(statement);
        indent();
        out_ << "goto " << jump.label() << "\\n";
        return;
      }
      case Stmt::Kind::Break:""",
)])

patch("compiler/lib/Sema/TypeChecker.cpp", [
    (
        """  // Pass 1: Collect function signatures for forward references & mutual recursion.""",
        """  // Phase 10a parses the structural primitives and refuses them here until
  // Phase 10b gives them types and lowering. Reporting at the declaration means a
  // program that uses one is told it is a gap, instead of the declaration being
  // silently ignored and the program typed as if it had never been written.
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

  // Pass 1: Collect function signatures for forward references & mutual recursion.""",
    ),
    (
        """    case Stmt::Kind::Expression:
      check_expression(const_cast<Expr&>(static_cast<ExprStmt&>(statement).expr()));
      return;""",
        """    case Stmt::Kind::DoWhile:
      diagnostics_.error(diag::kNotImplementedYet, statement.location(),
                         "'do ... while' is parsed but not implemented yet (Phase 10b)");
      return;
    case Stmt::Kind::Goto:
      diagnostics_.error(diag::kNotImplementedYet, statement.location(),
                         "'goto' is parsed but not implemented yet (Phase 10b)");
      return;
    case Stmt::Kind::Expression:
      check_expression(const_cast<Expr&>(static_cast<ExprStmt&>(statement).expr()));
      return;""",
    ),
])

patch("compiler/lib/TIR/Builder.cpp", [(
    """    case Stmt::Kind::Expression: {
      const auto& expression_statement = static_cast<const ExprStmt&>(statement);
      lower_expression(expression_statement.expr(), function);
      return;
    }""",
    """    case Stmt::Kind::DoWhile:
    case Stmt::Kind::Goto:
      // Sema refuses both in Phase 10a, so reaching the builder means the
      // diagnostic pass was bypassed rather than that the construct is supported.
      diagnostics_.error(kUnresolvedSymbol, statement.location(),
                         "internal: control-flow construct reached TIR without Sema support");
      return;
    case Stmt::Kind::Expression: {
      const auto& expression_statement = static_cast<const ExprStmt&>(statement);
      lower_expression(expression_statement.expr(), function);
      return;
    }""",
)])
