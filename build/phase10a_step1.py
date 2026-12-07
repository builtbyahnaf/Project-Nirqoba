#!/usr/bin/env python3
"""Phase 10a Step 1: make prefix typing the only explicit declaration grammar.

Two edits to the parser plus a mechanical port of the fixtures:

* `starts_type_first_declaration` gains a token-level scanner so every type shape
  the type grammar accepts (`dynamic_array<T>`, tuples, arrays of named types,
  qualified names) is recognised in prefix position.
* `parse_variable_declaration` no longer accepts `name: type`, and reports the
  prefix spelling when it sees the old one.
"""

import re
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
            sys.exit(f"{relative_path}: anchor found {count}x\n{old[:120]}")
        work = work.replace(old, new)
    if crlf:
        work = work.replace("\n", "\r\n")
    path.write_text(work, encoding="utf-8", newline="")
    print(f"patched {relative_path}")


# ---------------------------------------------------------------- Parser.h
patch("compiler/include/nirqoba/Frontend/Parser.h", [(
    """  bool starts_type_first_declaration() const;""",
    """  bool starts_type_first_declaration() const;
  // Token-level mirror of parse_type_annotation, used only to decide whether a
  // statement begins with a type. Answers the offset just past the type's tokens.
  std::size_t skip_type_tokens(std::size_t offset) const;""",
)])

# ---------------------------------------------------------------- Parser.cpp
old_starts = """bool Parser::starts_type_first_declaration() const {
  if (is_type_keyword(peek().kind)) return true;
  if (!check(TokenKind::Identifier)) return false;
  if (peek().text == "ptr" &&
      (is_type_keyword(peek(1).kind) || peek(1).kind == TokenKind::Identifier))
    return true;
  if (peek().text == "managed" && peek(1).kind == TokenKind::Less) return true;
  if ((peek().text == "owned_array" || peek().text == "array_view" ||
       peek().text == "soa" || peek().text == "Result") &&
      peek(1).kind == TokenKind::Less)
    return true;
  // A user-defined type starts a declaration only when the name after it opens an
  // initializer or is the malformed `Point p;` case; otherwise the statement stays an
  // expression.
  if (peek(1).kind == TokenKind::Identifier) {
    const TokenKind after_name = peek(2).kind;
    return after_name == TokenKind::Equal || after_name == TokenKind::Semicolon;
  }
  // Qualified type: `module.Point p`, `memory.owned_array<int> a`. Bounded by the
  // token count so lookahead never scans past EOF.
  std::size_t lookahead = 1;
  while (position_ + lookahead + 1 < tokens_.size() &&
         peek(lookahead).kind == TokenKind::Dot &&
         peek(lookahead + 1).kind == TokenKind::Identifier)
    lookahead += 2;
  if (lookahead > 1) {
    if (peek(lookahead).kind == TokenKind::Identifier) {
      const TokenKind after_name = peek(lookahead + 1).kind;
      return after_name == TokenKind::Equal || after_name == TokenKind::Semicolon;
    }
    // A qualified generic is a type only for the builtin containers; a call such as
    // `memory.allocate<byte>(1)` starts with the same shape but is an expression.
    if (peek(lookahead).kind == TokenKind::Less) {
      const std::string& bare = peek(lookahead - 1).text;
      return bare == "owned_array" || bare == "array_view" || bare == "soa" ||
             bare == "managed" || bare == "owned_ptr";
    }
  }
  return false;
}"""

new_starts = """bool Parser::starts_type_first_declaration() const {
  if (is_type_keyword(peek().kind)) return true;
  if (!check(TokenKind::Identifier) && peek().kind != TokenKind::LParen) return false;
  if (peek().text == "ptr" &&
      (is_type_keyword(peek(1).kind) || peek(1).kind == TokenKind::Identifier))
    return true;
  if (peek().text == "managed" && peek(1).kind == TokenKind::Less) return true;
  if ((peek().text == "owned_array" || peek().text == "array_view" ||
       peek().text == "soa" || peek().text == "Result") &&
      peek(1).kind == TokenKind::Less)
    return true;
  // Every other shape - a tuple, an array of a named type, `dynamic_array<T>`, a
  // qualified name - begins with a token an expression statement can also begin
  // with, so the declaration is confirmed by scanning the whole type and asking
  // whether a name and an initializer follow it. `values[0] = 5;` scans as a type
  // followed by `=`, which fails the name test and stays an expression.
  const std::size_t after_type = skip_type_tokens(0);
  if (after_type > 0 && peek(after_type).kind == TokenKind::Identifier) {
    const TokenKind after_name = peek(after_type + 1).kind;
    return after_name == TokenKind::Equal || after_name == TokenKind::Semicolon;
  }
  return false;
}

std::size_t Parser::skip_type_tokens(std::size_t offset) const {
  if (peek(offset).kind == TokenKind::EndOfFile) return offset;

  if (peek(offset).text == "ptr" &&
      (is_type_keyword(peek(offset + 1).kind) ||
       peek(offset + 1).kind == TokenKind::Identifier ||
       peek(offset + 1).kind == TokenKind::LParen)) {
    return skip_type_tokens(offset + 1);
  }

  if (peek(offset).kind == TokenKind::LParen) {
    // A tuple type: skip to the parenthesis that closes the one we are on.
    int depth = 0;
    while (true) {
      const TokenKind kind = peek(offset).kind;
      if (kind == TokenKind::EndOfFile) return offset;
      if (kind == TokenKind::LParen) ++depth;
      else if (kind == TokenKind::RParen) --depth;
      ++offset;
      if (depth == 0) break;
    }
  } else if (is_type_keyword(peek(offset).kind) ||
             peek(offset).kind == TokenKind::Identifier) {
    ++offset;
    // Generic arguments and qualified names may follow in either order.
    while (true) {
      if (peek(offset).kind == TokenKind::Less) {
        int depth = 0;
        while (true) {
          const TokenKind kind = peek(offset).kind;
          if (kind == TokenKind::EndOfFile) return offset;
          if (kind == TokenKind::Less) ++depth;
          else if (kind == TokenKind::Greater) --depth;
          ++offset;
          if (depth == 0) break;
        }
      } else if (peek(offset).kind == TokenKind::Dot &&
                 peek(offset + 1).kind == TokenKind::Identifier) {
        offset += 2;
      } else {
        break;
      }
    }
  } else {
    return offset;
  }

  // Array suffixes: `[N]`, `[]`, and several of them.
  while (peek(offset).kind == TokenKind::LBracket) {
    int depth = 0;
    while (true) {
      const TokenKind kind = peek(offset).kind;
      if (kind == TokenKind::EndOfFile) return offset;
      if (kind == TokenKind::LBracket) ++depth;
      else if (kind == TokenKind::RBracket) --depth;
      ++offset;
      if (depth == 0) break;
    }
  }
  return offset;
}"""

old_decl = """  // `var ptr int g = NULL;` is the readable type-first alternative to
  // `var g: ptr int = NULL;`; both remain valid.
  if (starts_type_first_declaration())
    return parse_type_first_declaration(nullable, binding);
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), diag::kExpectedToken,
             "expected a variable name after '" + keyword.text + "', found " +
                 describe_token(peek()));
    synchronize();
    return nullptr;
  }
  const Token name = advance();

  bool has_annotation = false;
  Type annotation;
  if (match(TokenKind::Colon)) {
    has_annotation = true;
    annotation = parse_type_annotation();
  }

  if (!check(TokenKind::Equal)) {
    error_at(peek(), kUnknownType,
             "'" + name.text + "' must be initialized: variables require an initializer");
    synchronize();
    return nullptr;
  }
  advance();  // '='
  ExprPtr initializer;
  if (check(TokenKind::Identifier) && peek().text == "uninit") {
    const Token uninit_token = advance();
    if (!has_annotation || !annotation.is_struct())
      error_at(uninit_token, diag::kTypeMismatch,
               "'uninit' requires an explicit struct type annotation");
    initializer = make_unique<StructInitExpr>(uninit_token.location,
                                              annotation.to_string());
  } else {
    initializer = parse_expression();
  }
  expect(TokenKind::Semicolon, "after the variable initializer");
  return make_unique<VariableDeclarationStmt>(keyword.location, binding, name.text,
                                              has_annotation, annotation,
                                              move(initializer), nullable);"""

new_decl = """  // The explicit type is written before the name, so a declaration that starts
  // with a type is the only form that carries one.
  if (starts_type_first_declaration())
    return parse_type_first_declaration(nullable, binding);
  if (!check(TokenKind::Identifier)) {
    error_at(peek(), diag::kExpectedToken,
             "expected a variable name or a type after '" + keyword.text + "', found " +
                 describe_token(peek()));
    synchronize();
    return nullptr;
  }
  const Token name = advance();

  // `var x: int = 5;` is the old name-first spelling. It is reported at the colon
  // rather than parsed, because the type belongs in front of the name.
  if (check(TokenKind::Colon)) {
    const Token colon = advance();
    error_at(colon, diag::kExpectedToken,
             "explicit types are written before the name: '" + keyword.text +
                 " <type> " + name.text + " = ...'");
    synchronize();
    return nullptr;
  }

  if (!check(TokenKind::Equal)) {
    error_at(peek(), kUnknownType,
             "'" + name.text + "' must be initialized: variables require an initializer");
    synchronize();
    return nullptr;
  }
  advance();  // '='
  ExprPtr initializer = parse_expression();
  expect(TokenKind::Semicolon, "after the variable initializer");
  return make_unique<VariableDeclarationStmt>(keyword.location, binding, name.text,
                                              false, Type::error(),
                                              move(initializer), nullable);"""

patch("compiler/lib/Frontend/Parser.cpp", [
    (old_starts, new_starts),
    (old_decl, new_decl),
])

# ---------------------------------------------------------------- fixtures
decl = re.compile(
    r"^(\s*)(@Nullable\s+(?:let|var|const)|let|var|const)\s+([A-Za-z_]\w*)\s*:\s*(.+?)\s*=\s*(.*)$"
)
ported = 0
touched = set()
for path in sorted((ROOT / "tests").rglob("*.nrqba")):
    text = path.read_text(encoding="utf-8")
    changed = False
    out = []
    for line in text.splitlines(keepends=True):
        body = line.rstrip("\r\n")
        ending = line[len(body):]
        match = decl.match(body)
        if match:
            indent, keyword, name, type_text, initializer = match.groups()
            out.append(f"{indent}{keyword} {type_text} {name} = {initializer}{ending}")
            ported += 1
            changed = True
        else:
            out.append(line)
    if changed:
        path.write_text("".join(out), encoding="utf-8", newline="")
        touched.add(str(path.relative_to(ROOT)))

print(f"ported {ported} declarations in {len(touched)} fixtures")
