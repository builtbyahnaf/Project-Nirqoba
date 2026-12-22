#include "nirqoba/Frontend/Lexer.h"

#include <cctype>
#include <charconv>
#include <cmath>
#include <limits>
#include <string>

namespace nirq {
using namespace std;

namespace {

bool is_identifier_start(char c) {
  return isalpha(static_cast<unsigned char>(c)) != 0 || c == '_';
}

bool is_identifier_continue(char c) {
  return isalnum(static_cast<unsigned char>(c)) != 0 || c == '_';
}

bool is_digit(char c) { return c >= '0' && c <= '9'; }

bool is_hex_digit(char c) {
  return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

unsigned hex_value(char c) {
  if (c >= '0' && c <= '9') return static_cast<unsigned>(c - '0');
  if (c >= 'a' && c <= 'f') return static_cast<unsigned>(10 + (c - 'a'));
  return static_cast<unsigned>(10 + (c - 'A'));
}

bool is_binary_digit(char c) { return c == '0' || c == '1'; }

}  // namespace

vector<Token> Lexer::tokenize() {
  // A UTF-8 byte-order mark is an encoding signature, not source text. Without
  // this it lexes as three unexpected characters before the first token.
  if (source_text_.size() >= 3 &&
      static_cast<unsigned char>(source_text_[0]) == 0xEF &&
      static_cast<unsigned char>(source_text_[1]) == 0xBB &&
      static_cast<unsigned char>(source_text_[2]) == 0xBF)
    offset_ = 3;
  vector<Token> tokens;
  while (true) {
    skip_trivia();
    Token token = scan_token();
    const bool at_end = token.kind == TokenKind::EndOfFile;
    tokens.push_back(move(token));
    if (at_end) break;
  }
  if (tokens.size() == 1) {
    diagnostics_.error(diag::kEmptySource, source_.location(0, 0),
                       "source file contains no tokens");
  }
  return tokens;
}

void Lexer::skip_trivia() {
  while (!at_end()) {
    const char c = peek();
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
      ++offset_;
      continue;
    }
    if (c == '/' && peek(1) == '/') {
      while (!at_end() && peek() != '\n') ++offset_;
      continue;
    }
    if (c == '/' && peek(1) == '*') {
      const size_t start = offset_;
      offset_ += 2;
      bool closed = false;
      while (!at_end()) {
        if (peek() == '*' && peek(1) == '/') {
          offset_ += 2;
          closed = true;
          break;
        }
        ++offset_;
      }
      if (!closed) {
        // Point at the opening `/*` rather than the rest of the file: the old
        // span drew a caret line thousands of characters long on one row.
        diagnostics_.error(diag::kUnterminatedComment,
                           source_.location(start, 2),
                           "unterminated block comment");
      }
      continue;
    }
    break;
  }
}

bool Lexer::match(char expected) {
  if (peek() != expected) return false;
  ++offset_;
  return true;
}

Token Lexer::make_token(TokenKind kind, size_t start_offset) {
  Token token;
  token.kind = kind;
  token.text = string(source_text_.substr(start_offset, offset_ - start_offset));
  token.location = source_.location(start_offset, offset_ - start_offset);
  return token;
}

Token Lexer::scan_token() {
  if (at_end()) {
    Token token;
    token.kind = TokenKind::EndOfFile;
    token.location = source_.location(offset_, 0);
    return token;
  }

  const size_t start = offset_;
  const char c = source_text_[offset_++];

  if (is_digit(c)) {
    Token token = make_token(TokenKind::IntegerLiteral, start);
    --offset_;
    scan_number(token, start);
    return token;
  }
  if (is_identifier_start(c)) {
    Token token = make_token(TokenKind::Identifier, start);
    --offset_;
    scan_identifier(token, start);
    return token;
  }
  if (c == '"') {
    Token token = make_token(TokenKind::StringLiteral, start);
    --offset_;
    scan_string(token, start);
    return token;
  }
  if (c == '\'') {
    Token token = make_token(TokenKind::CharLiteral, start);
    --offset_;
    scan_char(token, start);
    return token;
  }

  switch (c) {
    case '(': return make_token(TokenKind::LParen, start);
    case ')': return make_token(TokenKind::RParen, start);
    case '{': return make_token(TokenKind::LBrace, start);
    case '}': return make_token(TokenKind::RBrace, start);
    case '[': return make_token(TokenKind::LBracket, start);
    case ']': return make_token(TokenKind::RBracket, start);
    case ',': return make_token(TokenKind::Comma, start);
    case ';': return make_token(TokenKind::Semicolon, start);
    case ':':
      // `Class::method` is the namespace spelling of the same static method a
      // dot names, so both become one postfix access.
      if (match(':')) return make_token(TokenKind::ColonColon, start);
      return make_token(TokenKind::Colon, start);
    // Postfix propagation: `lookup()?` returns the payload or returns the error.
    case '?': return make_token(TokenKind::Question, start);
    case '.':
      // `...` is one token: an extern declaration's variadic tail. `..` and
      // `..=` are pattern range/rest tokens; a lone dot stays member access.
      if (peek() == '.' && peek(1) == '.') {
        offset_ += 2;
        return make_token(TokenKind::DotDotDot, start);
      }
      if (peek() == '.') {
        ++offset_;
        if (match('=')) return make_token(TokenKind::DotDotEqual, start);
        return make_token(TokenKind::DotDot, start);
      }
      return make_token(TokenKind::Dot, start);
    case '+':
      if (match('=')) return make_token(TokenKind::PlusEqual, start);
      // `++` is one operator, not two unary pluses: the lexer decides it before
      // the parser can fold `+(+x)` into something that discards the update.
      if (match('+')) return make_token(TokenKind::PlusPlus, start);
      return make_token(TokenKind::Plus, start);
    case '-':
      if (match('=')) return make_token(TokenKind::MinusEqual, start);
      if (match('>')) return make_token(TokenKind::Arrow, start);
      if (match('-')) return make_token(TokenKind::MinusMinus, start);
      return make_token(TokenKind::Minus, start);
    case '*':
      if (match('*')) return make_token(TokenKind::StarStar, start);
      if (match('=')) return make_token(TokenKind::StarEqual, start);
      return make_token(TokenKind::Star, start);
    case '/':
      if (match('=')) return make_token(TokenKind::SlashEqual, start);
      return make_token(TokenKind::Slash, start);
    case '%':
      if (match('=')) return make_token(TokenKind::PercentEqual, start);
      return make_token(TokenKind::Percent, start);
    case '=':
      // `=>` is one token: a `match` arm's arrow is never an assignment followed
      // by a greater-than.
      if (match('>')) return make_token(TokenKind::FatArrow, start);
      if (match('=')) return make_token(TokenKind::EqualEqual, start);
      return make_token(TokenKind::Equal, start);
    case '!':
      if (match('=')) return make_token(TokenKind::BangEqual, start);
      return make_token(TokenKind::Bang, start);
    case '<':
      if (match('<')) {
        if (match('=')) return make_token(TokenKind::LessLessEqual, start);
        return make_token(TokenKind::LessLess, start);
      }
      if (match('=')) return make_token(TokenKind::LessEqual, start);
      return make_token(TokenKind::Less, start);
    case '>':
      if (match('>')) {
        if (match('=')) return make_token(TokenKind::GreaterGreaterEqual, start);
        return make_token(TokenKind::GreaterGreater, start);
      }
      if (match('=')) return make_token(TokenKind::GreaterEqual, start);
      return make_token(TokenKind::Greater, start);
    case '@':
      return make_token(TokenKind::At, start);
    case '&':
      if (match('&')) return make_token(TokenKind::AmpAmp, start);
      if (match('=')) return make_token(TokenKind::AmpEqual, start);
      return make_token(TokenKind::Amp, start);
    case '|':
      if (match('|')) return make_token(TokenKind::PipePipe, start);
      if (match('=')) return make_token(TokenKind::PipeEqual, start);
      return make_token(TokenKind::Pipe, start);
    case '^':
      if (match('=')) return make_token(TokenKind::CaretEqual, start);
      return make_token(TokenKind::Caret, start);
    case '~': return make_token(TokenKind::Tilde, start);
    default:
      break;
  }

  Token token;
  token.kind = TokenKind::Invalid;
  token.text = string(1, c);
  token.location = source_.location(start, 1);
  diagnostics_.error(diag::kUnexpectedCharacter, token.location,
                     "unexpected character '" + string(1, c) + "' in source file");
  return token;
}

void Lexer::scan_number(Token& token, size_t start_offset) {
  bool is_hex = false;
  bool is_binary = false;
  bool is_float = false;

  // Check prefix 0x / 0b
  if (peek() == '0' && (peek(1) == 'x' || peek(1) == 'X')) {
    is_hex = true;
    offset_ += 2;
    while (!at_end() && (is_hex_digit(peek()) || peek() == '_')) ++offset_;
  } else if (peek() == '0' && (peek(1) == 'b' || peek(1) == 'B')) {
    is_binary = true;
    offset_ += 2;
    while (!at_end() && (is_binary_digit(peek()) || peek() == '_')) ++offset_;
  } else {
    // Decimal or floating point
    while (!at_end() && (is_digit(peek()) || peek() == '_')) ++offset_;

    if (!at_end() && peek() == '.' && is_digit(peek(1))) {
      is_float = true;
      ++offset_;  // consume '.'
      while (!at_end() && (is_digit(peek()) || peek() == '_')) ++offset_;
    }

    if (!at_end() && (peek() == 'e' || peek() == 'E')) {
      is_float = true;
      ++offset_;  // consume 'e'
      if (!at_end() && (peek() == '+' || peek() == '-')) ++offset_;
      while (!at_end() && (is_digit(peek()) || peek() == '_')) ++offset_;
    }
  }

  // Type suffixes: the canonical 0.963-beta spellings and the deprecated
  // `i8`..`f64` aliases, longest first so `int12` is not read as `int`.
  size_t suffix_start = offset_;
  {
    static constexpr string_view kSuffixes[] = {
        "ufloat16", "ufloat24", "ufloat12", "ufloat4", "ufloat8",
        "float12",  "float16",  "float24",  "uint16",  "uint32",
        "uint64",   "float4",   "float8",   "int16",   "int32",
        "int64",    "uint12",   "uint24",   "uint4",   "uint8",
        "int12",    "int24",    "int4",     "int8",    "double",
        "float",    "uint",      "t1",       "i16",     "i32",
        "i64",      "u16",      "u32",      "u64",     "f32",
        "f64",      "i8",       "u8"};
    if (!at_end()) {
      for (const string_view suffix : kSuffixes) {
        if (source_text_.size() - offset_ < suffix.size() ||
            source_text_.substr(offset_, suffix.size()) != suffix)
          continue;
        // A suffix is a type name, so it must end at a token boundary:
        // `123i32abc` is not `123i32` followed by `abc`, and swallowing `i32`
        // there would hide the malformed identifier.
        const size_t after = offset_ + suffix.size();
        if (after < source_text_.size() &&
            is_identifier_continue(source_text_[after]))
          continue;
        offset_ = after;
        break;
      }
    }
  }

  const string_view full_text = source_text_.substr(start_offset, offset_ - start_offset);
  string_view num_part = full_text.substr(0, suffix_start - start_offset);
  string suffix(full_text.substr(suffix_start - start_offset));

  // Numeric separators are only valid between digits of the active component.
  // Validate before removing them so malformed spelling cannot become valid.
  bool bad_separator = false;
  for (size_t i = 0; i < num_part.size(); ++i) {
    if (num_part[i] != '_') continue;
    const bool left = i > 0 && (is_hex ? is_hex_digit(num_part[i - 1]) :
                              is_binary ? is_binary_digit(num_part[i - 1]) : is_digit(num_part[i - 1]));
    const bool right = i + 1 < num_part.size() && (is_hex ? is_hex_digit(num_part[i + 1]) :
                               is_binary ? is_binary_digit(num_part[i + 1]) : is_digit(num_part[i + 1]));
    if (!left || !right) bad_separator = true;
  }
  if (bad_separator) {
    diagnostics_.error(diag::kInvalidNumericSeparator,
                       source_.location(start_offset, full_text.size()),
                       "numeric separators must appear between digits");
  }

  if (suffix == "f32" || suffix == "f64" || suffix == "float" ||
      suffix == "double" || suffix == "float16" || suffix == "float4" ||
      suffix == "float8" || suffix == "float12" || suffix == "float24" ||
      suffix == "ufloat4" || suffix == "ufloat8" || suffix == "ufloat12" ||
      suffix == "ufloat16" || suffix == "ufloat24") {
    is_float = true;
  }

  token.text = string(full_text);
  token.suffix = move(suffix);
  token.location = source_.location(start_offset, full_text.size());

  // Clean underscores for parsing
  string clean_digits;
  for (char ch : num_part) {
    if (ch != '_') clean_digits.push_back(ch);
  }

  if (is_float) {
    token.kind = TokenKind::FloatLiteral;
    // `from_chars` is locale-independent and reports how much it consumed, so
    // `1e+`, `0b101f32` and other truncated spellings are rejected instead of
    // silently becoming 1.0 or 0.0 through `stod`'s prefix parse.
    double value = 0.0;
    const auto [end, error] =
        from_chars(clean_digits.data(),
                   clean_digits.data() + clean_digits.size(), value);
    const bool whole = error == errc() &&
                       end == clean_digits.data() + clean_digits.size();
    if (!whole) {
      diagnostics_.error("NRQ1010", token.location,
                         "invalid floating-point literal '" + token.text + "'");
      token.float_value = 0.0;
      return;
    }
    token.float_value = value;
    return;
  }

  token.kind = TokenKind::IntegerLiteral;
  int base = 10;
  string_view parse_digits = clean_digits;
  if (is_hex) {
    base = 16;
    parse_digits = parse_digits.substr(2);
  } else if (is_binary) {
    base = 2;
    parse_digits = parse_digits.substr(2);
  }

  unsigned long long raw_val = 0;
  if ((is_hex || is_binary) && parse_digits.empty()) {
    // `0x` or `0b` with no digits is its own mistake; reporting it as an
    // overflow sends the reader looking for a value that was never written.
    diagnostics_.error(
        "NRQ1009", token.location,
        "expected at least one digit after the '" +
            string(token.text.substr(0, 2)) + "' prefix");
    token.integer_value = 0;
    return;
  }
  auto [ptr, ec] = from_chars(parse_digits.data(), parse_digits.data() + parse_digits.size(), raw_val, base);
  if (ec != errc()) {
    diagnostics_.error("NRQ1009", token.location,
                       "integer literal '" + token.text + "' is too large for 64-bit integer");
    token.integer_value = 0;
    return;
  }
  token.integer_value = static_cast<long long>(raw_val);
  token.exceeds_signed_range =
      raw_val > static_cast<unsigned long long>(numeric_limits<long long>::max());
}

void Lexer::scan_char(Token& token, size_t start_offset) {
  ++offset_;  // consume opening single quote
  if (at_end() || peek() == '\n') {
    diagnostics_.error("NRQ1011", source_.location(start_offset, offset_ - start_offset),
                       "unterminated character literal");
    token.kind = TokenKind::CharLiteral;
    return;
  }

  uint32_t val = 0;
  if (peek() == '\\') {
    ++offset_;
    if (at_end()) {
      // A backslash at end of file has no escape to name: report the literal
      // instead of returning an unset token with no diagnostic.
      diagnostics_.error(
          "NRQ1011",
          source_.location(start_offset, offset_ - start_offset),
          "unterminated character literal");
      token.kind = TokenKind::CharLiteral;
      token.text =
          string(source_text_.substr(start_offset, offset_ - start_offset));
      token.location =
          source_.location(start_offset, offset_ - start_offset);
      return;
    }
    char escaped = peek();
    ++offset_;
    switch (escaped) {
      case 'n': val = '\n'; break;
      case 't': val = '\t'; break;
      case 'r': val = '\r'; break;
      case 'e': val = 0x1B; break;
      case '\\': val = '\\'; break;
      case '\'': val = '\''; break;
      case '0': val = '\0'; break;
      case 'x': {
        if (offset_ + 1 < source_text_.size() &&
            is_hex_digit(peek()) && is_hex_digit(peek(1))) {
          const unsigned hi = hex_value(peek());
          const unsigned lo = hex_value(peek(1));
          offset_ += 2;
          val = (hi << 4) | lo;
        } else {
          diagnostics_.error(diag::kUnknownEscape, source_.location(start_offset, 2),
                             "invalid hex escape sequence in character literal; expected two hex digits after \\x");
          val = 0;
        }
        break;
      }
      default:
        diagnostics_.error(diag::kUnknownEscape, source_.location(start_offset, 2),
                           string("unknown escape sequence in character literal '\\") + escaped + "'");
        // `escaped` is a signed char: widening it directly sign-extends bytes
        // above 0x7F to 0xFFFFFFxx instead of the byte a user wrote.
        val = static_cast<unsigned char>(escaped);
        break;
    }
  } else {
    // A source character may be a multi-byte UTF-8 scalar: `'é'` is one
    // character, not its first byte followed by stray continuation bytes.
    const auto lead = static_cast<unsigned char>(peek());
    size_t width = 1;
    uint32_t scalar = lead;
    if ((lead & 0xE0) == 0xC0) {
      width = 2;
      scalar = lead & 0x1Fu;
    } else if ((lead & 0xF0) == 0xE0) {
      width = 3;
      scalar = lead & 0x0Fu;
    } else if ((lead & 0xF8) == 0xF0) {
      width = 4;
      scalar = lead & 0x07u;
    }
    bool complete = width > 1 && offset_ + width <= source_text_.size();
    if (complete) {
      for (size_t index = 1; index < width; ++index) {
        const auto continuation = static_cast<unsigned char>(peek(index));
        if ((continuation & 0xC0) != 0x80) {
          complete = false;
          break;
        }
        scalar = (scalar << 6) | (continuation & 0x3Fu);
      }
    }
    if (!complete) {
      // A truncated or invalid sequence stays a single byte so the closing
      // quote check below reports the mistake at the right place.
      width = 1;
      scalar = lead;
    }
    offset_ += width;
    val = scalar;
  }

  if (at_end() || peek() != '\'') {
    diagnostics_.error("NRQ1011", source_.location(start_offset, offset_ - start_offset),
                       "character literal must be terminated with a single quote");
  } else {
    ++offset_;  // consume closing single quote
  }

  token.kind = TokenKind::CharLiteral;
  token.text = string(source_text_.substr(start_offset, offset_ - start_offset));
  token.char_value = val;
  token.location = source_.location(start_offset, offset_ - start_offset);
}

void Lexer::scan_identifier(Token& token, size_t start_offset) {
  while (!at_end() && is_identifier_continue(peek())) ++offset_;
  const string_view spelling = source_text_.substr(start_offset, offset_ - start_offset);
  token.kind = keyword_kind(spelling);
  token.text = string(spelling);
  token.location = source_.location(start_offset, spelling.size());
}

void Lexer::scan_string(Token& token, size_t start_offset) {
  ++offset_;
  string value;
  bool terminated = false;
  while (!at_end()) {
    const char c = peek();
    if (c == '"') {
      ++offset_;
      terminated = true;
      break;
    }
    if (c == '\n') {
      break;
    }
    if (c != '\\') {
      if (c == '\0') {
        diagnostics_.error(diag::kEmbeddedNul, source_.location(offset_, 1),
                           "string literals cannot contain an embedded NUL byte");
      }
      value.push_back(c);
      ++offset_;
      continue;
    }

    const size_t escape_offset = offset_;
    ++offset_;
    if (at_end()) break;
    const char escaped = peek();
    ++offset_;
    switch (escaped) {
      case 'n': value.push_back('\n'); break;
      case 't': value.push_back('\t'); break;
      case 'r': value.push_back('\r'); break;
      case 'e': value.push_back('\x1b'); break;
      case '\\': value.push_back('\\'); break;
      case '"': value.push_back('"'); break;
      case '0':
        diagnostics_.error(diag::kEmbeddedNul, source_.location(escape_offset, 2),
                           "string literals cannot contain an embedded NUL byte");
        value.push_back('\0');
        break;
      case 'x': {
        if (offset_ + 1 < source_text_.size() &&
            is_hex_digit(peek()) && is_hex_digit(peek(1))) {
          const unsigned hi = hex_value(peek());
          const unsigned lo = hex_value(peek(1));
          offset_ += 2;
          value.push_back(static_cast<char>((hi << 4) | lo));
          if (hi == 0 && lo == 0) {
            diagnostics_.error(diag::kEmbeddedNul, source_.location(escape_offset, 4),
                               "string literals cannot contain an embedded NUL byte");
          }
        } else {
          diagnostics_.error(diag::kUnknownEscape, source_.location(escape_offset, 2),
                             "invalid hex escape sequence '\\x'; expected two hex digits (\\xNN)");
          value.push_back('x');
        }
        break;
      }
      default:
        diagnostics_.error(diag::kUnknownEscape, source_.location(escape_offset, 2),
                           string("unknown escape sequence '\\") + escaped +
                               "'; supported escapes are \\n, \\t, \\r, \\e, \\xNN, \\\\, \\\" and \\0");
        value.push_back(escaped);
        break;
    }
  }

  if (!terminated) {
    diagnostics_.error(diag::kUnterminatedString, source_.location(start_offset, offset_ - start_offset),
                       "unterminated string literal");
  }
  token.kind = TokenKind::StringLiteral;
  token.text = string(source_text_.substr(start_offset, offset_ - start_offset));
  token.string_value = move(value);
  token.location = source_.location(start_offset, offset_ - start_offset);
}

}  // namespace nirq
