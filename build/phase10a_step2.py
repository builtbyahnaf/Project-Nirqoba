#!/usr/bin/env python3
"""Phase 10a Step 2: lexer tokens, AST nodes and parser wiring for the Phase 10
foundational constructs (enum, class, trait, interface, do/while, goto).

`switch` and `case` were already lexed and parsed in 0.690-beta, so they are not
re-added here.
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def patch(relative_path, replacements, regexes=()):
    path = ROOT / relative_path
    text = path.read_text(encoding="utf-8")
    crlf = "\r\n" in text
    work = text.replace("\r\n", "\n")
    for old, new in replacements:
        count = work.count(old)
        if count != 1:
            sys.exit(f"{relative_path}: anchor found {count}x\n{old[:160]}")
        work = work.replace(old, new)
    for pattern, replacement in regexes:
        work, count = re.subn(pattern, replacement, work)
        if count != 1:
            sys.exit(f"{relative_path}: regex matched {count}x\n{pattern}")
    if crlf:
        work = work.replace("\n", "\r\n")
    path.write_text(work, encoding="utf-8", newline="")
    print(f"patched {relative_path}")


# ------------------------------------------------------------------ Diagnostics
patch("compiler/include/nirqoba/Diagnostics/Diagnostic.h", [(
    """inline constexpr const char* kUseAfterFree = "NRQ3033";""",
    """inline constexpr const char* kUseAfterFree = "NRQ3033";
// A construct the parser accepts but Sema and lowering do not implement yet. It
// is a gap with a phase attached, not a syntax error: the source is well formed.
inline constexpr const char* kNotImplementedYet = "NRQ3034";""",
)])

# ------------------------------------------------------------------ Token kinds
patch("compiler/include/nirqoba/Frontend/Token.h", [(
    """  KwDefer,
""",
    """  KwDefer,
  // Phase 10 structural primitives. `switch` and `case` are parsed since
  // 0.690-beta; the rest are lexed here so the parser can build their nodes while
  // Sema and lowering arrive in Phase 10b.
  KwEnum,
  KwClass,
  KwTrait,
  KwInterface,
  KwDo,
  KwGoto,
""",
)])

patch("compiler/lib/Frontend/Token.cpp", [
    (
        """    case TokenKind::KwStruct: return "struct";""",
        """    case TokenKind::KwStruct: return "struct";
    case TokenKind::KwEnum: return "enum";
    case TokenKind::KwClass: return "class";
    case TokenKind::KwTrait: return "trait";
    case TokenKind::KwInterface: return "interface";
    case TokenKind::KwDo: return "do";
    case TokenKind::KwGoto: return "goto";""",
    ),
    (
        """      {"defer", TokenKind::KwDefer},
  };""",
        """      {"defer", TokenKind::KwDefer},
      {"enum", TokenKind::KwEnum},         {"class", TokenKind::KwClass},
      {"trait", TokenKind::KwTrait},       {"interface", TokenKind::KwInterface},
      {"do", TokenKind::KwDo},             {"goto", TokenKind::KwGoto},
  };""",
    ),
])

# ------------------------------------------------------------------ AST nodes
patch("compiler/include/nirqoba/Frontend/Ast.h", [
    # Statement kinds.
    (
        """    Switch,
    Return,""",
        """    Switch,
    DoWhile,
    Goto,
    Return,""",
    ),
    # Statement classes, next to the other control-flow statements.
    (
        """class BreakStmt : public Stmt {""",
        """class DoWhileStmt : public Stmt {
 public:
  DoWhileStmt(SourceLocation location, std::unique_ptr<BlockStmt> body, ExprPtr condition)
      : Stmt(Kind::DoWhile, std::move(location)), body_(std::move(body)),
        condition_(std::move(condition)) {}
  const BlockStmt& body() const { return *body_; }
  const Expr& condition() const { return *condition_; }

 private:
  std::unique_ptr<BlockStmt> body_;
  ExprPtr condition_;
};

class GotoStmt : public Stmt {
 public:
  GotoStmt(SourceLocation location, std::string label)
      : Stmt(Kind::Goto, std::move(location)), label_(std::move(label)) {}
  const std::string& label() const { return label_; }

 private:
  std::string label_;
};

class BreakStmt : public Stmt {""",
    ),
    # Declaration classes, before Program (FunctionDecl is already declared).
    (
        """class Program {""",
        """// One enumerator of an `enum`: a name and, when the program wrote one, the
// explicit value it stands for. An implicit enumerator carries no expression; the
// numbering rule belongs to Sema with the rest of the enum work.
struct Enumerator {
  std::string name;
  ExprPtr value;
  SourceLocation location;
};

class EnumDecl {
 public:
  EnumDecl(std::string name, std::vector<Enumerator> enumerators, SourceLocation location,
           Visibility visibility = Visibility::Public)
      : name_(std::move(name)), enumerators_(std::move(enumerators)),
        location_(std::move(location)), visibility_(visibility) {}

  const std::string& name() const { return name_; }
  const std::vector<Enumerator>& enumerators() const { return enumerators_; }
  const SourceLocation& location() const { return location_; }
  Visibility visibility() const { return visibility_; }

 private:
  std::string name_;
  std::vector<Enumerator> enumerators_;
  SourceLocation location_;
  Visibility visibility_;
};

// A class body mixes fields, which are the same type-and-name pair a struct field
// is, with methods, which are ordinary function declarations.
class ClassDecl {
 public:
  ClassDecl(std::string name, std::vector<Parameter> fields,
            std::vector<std::unique_ptr<FunctionDecl>> methods, SourceLocation location,
            Visibility visibility = Visibility::Public)
      : name_(std::move(name)), fields_(std::move(fields)), methods_(std::move(methods)),
        location_(std::move(location)), visibility_(visibility) {}

  const std::string& name() const { return name_; }
  const std::vector<Parameter>& fields() const { return fields_; }
  const std::vector<std::unique_ptr<FunctionDecl>>& methods() const { return methods_; }
  const SourceLocation& location() const { return location_; }
  Visibility visibility() const { return visibility_; }

 private:
  std::string name_;
  std::vector<Parameter> fields_;
  std::vector<std::unique_ptr<FunctionDecl>> methods_;
  SourceLocation location_;
  Visibility visibility_;
};

// Traits and interfaces both declare method signatures and no state, so their
// members are function declarations with no body - the shape an `extern`
// declaration already has.
class TraitDecl {
 public:
  TraitDecl(std::string name, std::vector<std::unique_ptr<FunctionDecl>> methods,
            SourceLocation location, Visibility visibility = Visibility::Public)
      : name_(std::move(name)), methods_(std::move(methods)),
        location_(std::move(location)), visibility_(visibility) {}

  const std::string& name() const { return name_; }
  const std::vector<std::unique_ptr<FunctionDecl>>& methods() const { return methods_; }
  const SourceLocation& location() const { return location_; }
  Visibility visibility() const { return visibility_; }

 private:
  std::string name_;
  std::vector<std::unique_ptr<FunctionDecl>> methods_;
  SourceLocation location_;
  Visibility visibility_;
};

class InterfaceDecl {
 public:
  InterfaceDecl(std::string name, std::vector<std::unique_ptr<FunctionDecl>> methods,
                SourceLocation location, Visibility visibility = Visibility::Public)
      : name_(std::move(name)), methods_(std::move(methods)),
        location_(std::move(location)), visibility_(visibility) {}

  const std::string& name() const { return name_; }
  const std::vector<std::unique_ptr<FunctionDecl>>& methods() const { return methods_; }
  const SourceLocation& location() const { return location_; }
  Visibility visibility() const { return visibility_; }

 private:
  std::string name_;
  std::vector<std::unique_ptr<FunctionDecl>> methods_;
  SourceLocation location_;
  Visibility visibility_;
};

class Program {""",
    ),
    # Program storage.
    (
        """ private:
  std::unique_ptr<ModuleDecl> module_;
  std::vector<std::unique_ptr<ImportDecl>> imports_;
  std::vector<std::unique_ptr<StructDecl>> structs_;
  std::vector<std::unique_ptr<FunctionDecl>> functions_;""",
        """  std::vector<std::unique_ptr<EnumDecl>>& enums() { return enums_; }
  const std::vector<std::unique_ptr<EnumDecl>>& enums() const { return enums_; }

  std::vector<std::unique_ptr<ClassDecl>>& classes() { return classes_; }
  const std::vector<std::unique_ptr<ClassDecl>>& classes() const { return classes_; }

  std::vector<std::unique_ptr<TraitDecl>>& traits() { return traits_; }
  const std::vector<std::unique_ptr<TraitDecl>>& traits() const { return traits_; }

  std::vector<std::unique_ptr<InterfaceDecl>>& interfaces() { return interfaces_; }
  const std::vector<std::unique_ptr<InterfaceDecl>>& interfaces() const {
    return interfaces_;
  }

 private:
  std::unique_ptr<ModuleDecl> module_;
  std::vector<std::unique_ptr<ImportDecl>> imports_;
  std::vector<std::unique_ptr<StructDecl>> structs_;
  std::vector<std::unique_ptr<FunctionDecl>> functions_;
  std::vector<std::unique_ptr<EnumDecl>> enums_;
  std::vector<std::unique_ptr<ClassDecl>> classes_;
  std::vector<std::unique_ptr<TraitDecl>> traits_;
  std::vector<std::unique_ptr<InterfaceDecl>> interfaces_;""",
    ),
])

# ------------------------------------------------------------------ Parser.h
patch("compiler/include/nirqoba/Frontend/Parser.h", [
    (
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
    ),
], regexes=[
    (
        r"std::unique_ptr<FunctionDecl> parse_function\(Visibility visibility, bool external\);",
        "std::unique_ptr<FunctionDecl> parse_function(Visibility visibility, bool external,\n"
        "                                             bool prototype = false);",
    ),
])

# ------------------------------------------------------------------ Parser.cpp
patch("compiler/lib/Frontend/Parser.cpp", [
    # Top-level dispatch.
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
    # Statement dispatch.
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
    # Function definitions: a prototype stops at the parameter list like an extern.
    (
        """unique_ptr<FunctionDecl> Parser::parse_function(Visibility visibility, bool external) {
  if (external) advance();  // 'extern'""",
        """unique_ptr<FunctionDecl> Parser::parse_function(Visibility visibility, bool external,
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
                   (external ? "an extern declaration" : "a method signature") +
                   ", found " + describe_token(peek()));""",
    ),
    (
        """        return_borrow_parameter, returns_mutable_borrow, /*is_external=*/true);""",
        """        return_borrow_parameter, returns_mutable_borrow, /*is_external=*/external);""",
    ),
    # The new parse functions, placed after parse_struct.
    (
        """unique_ptr<FunctionDecl> Parser::parse_function(Visibility visibility, bool external,""",
        """// `enum Name { A, B = 3, }`: a named set of constants. An enumerator may carry
// its own value; the numbering rule for the ones that do not belongs to Sema.
unique_ptr<EnumDecl> Parser::parse_enum(Visibility visibility) {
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

// `class Name { int x; int function get() { ... } }`. Fields and methods differ
// only after the type, so the member is classified by whether the `function`
// keyword appears before the member's terminator.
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
      fields.push_back(
          Parameter{field_name.text, field_type, field_start.location, false, false, false});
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

unique_ptr<FunctionDecl> Parser::parse_function(Visibility visibility, bool external,""",
    ),
])

# ------------------------------------------------------------------ AstPrinter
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

# ------------------------------------------------------------------ Sema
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

# ------------------------------------------------------------------ TIR builder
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
