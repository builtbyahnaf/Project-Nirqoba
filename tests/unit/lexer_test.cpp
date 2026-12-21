#include "test_harness.h"

#include "nirqoba/Frontend/Lexer.h"
#include "nirqoba/Frontend/SourceFile.h"
#include "nirqoba/Diagnostics/DiagnosticEngine.h"

using namespace nirq;

TEST(LexerTest, TokenMatrix) {
  DiagnosticEngine diag;
  SourceFile src("test.nrqba", "int function main() { let x = 42; return 0; }");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();

  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(tokens[0].kind, TokenKind::KwInt);
  ASSERT_EQ(tokens[1].kind, TokenKind::KwFunction);
  ASSERT_EQ(tokens[2].kind, TokenKind::Identifier);
  ASSERT_EQ(tokens[2].text, "main");
  ASSERT_EQ(tokens[3].kind, TokenKind::LParen);
  ASSERT_EQ(tokens[4].kind, TokenKind::RParen);
  ASSERT_EQ(tokens[5].kind, TokenKind::LBrace);
  ASSERT_EQ(tokens[6].kind, TokenKind::KwLet);
  ASSERT_EQ(tokens[7].kind, TokenKind::Identifier);
  ASSERT_EQ(tokens[7].text, "x");
  ASSERT_EQ(tokens[8].kind, TokenKind::Equal);
  ASSERT_EQ(tokens[9].kind, TokenKind::IntegerLiteral);
  ASSERT_EQ(tokens[9].integer_value, 42);
  ASSERT_EQ(tokens[10].kind, TokenKind::Semicolon);
  ASSERT_EQ(tokens[11].kind, TokenKind::KwReturn);
  ASSERT_EQ(tokens[12].kind, TokenKind::IntegerLiteral);
  ASSERT_EQ(tokens[12].integer_value, 0);
  ASSERT_EQ(tokens[13].kind, TokenKind::Semicolon);
  ASSERT_EQ(tokens[14].kind, TokenKind::RBrace);
  ASSERT_EQ(tokens[15].kind, TokenKind::EndOfFile);
}

TEST(LexerTest, LineColumnTracking) {
  DiagnosticEngine diag;
  SourceFile src("coords.nrqba", "int\n  function\n    main");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();

  ASSERT_EQ(tokens[0].location.line, 1u);
  ASSERT_EQ(tokens[0].location.column, 1u);

  ASSERT_EQ(tokens[1].location.line, 2u);
  ASSERT_EQ(tokens[1].location.column, 3u);

  ASSERT_EQ(tokens[2].location.line, 3u);
  ASSERT_EQ(tokens[2].location.column, 5u);
}

TEST(LexerTest, AU8BomIsNotSourceText) {
  DiagnosticEngine diag;
  const std::string text = "\xEF\xBB\xBFint function main() { return 0; }";
  SourceFile src("bom.nrqba", text);
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();

  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(tokens[0].kind, TokenKind::KwInt);
  ASSERT_EQ(tokens[0].location.offset, 3u);
  ASSERT_EQ(tokens[0].location.column, 4u);
}

TEST(LexerTest, EscapeHandling) {
  DiagnosticEngine diag;
  SourceFile src("escapes.nrqba", "\"Hello\\n\\t\\r\\\\\\\"World\"");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();

  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(tokens[0].kind, TokenKind::StringLiteral);
  ASSERT_EQ(tokens[0].string_value, "Hello\n\t\r\\\"World");
}

TEST(LexerTest, UnterminatedString) {
  DiagnosticEngine diag;
  SourceFile src("unterminated.nrqba", "\"unterminated string");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();

  ASSERT_TRUE(diag.has_errors());
  ASSERT_EQ(diag.diagnostics()[0].code, diag::kUnterminatedString);
}

TEST(LexerTest, UnexpectedCharacter) {
  DiagnosticEngine diag;
  SourceFile src("illegal.nrqba", "int main $");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();

  ASSERT_TRUE(diag.has_errors());
  ASSERT_EQ(diag.diagnostics()[0].code, diag::kUnexpectedCharacter);
}

TEST(LexerTest, Comments) {
  DiagnosticEngine diag;
  SourceFile src("comments.nrqba", "// single line comment\n/* multi\nline\ncomment */ 123");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();

  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(tokens[0].kind, TokenKind::IntegerLiteral);
  ASSERT_EQ(tokens[0].integer_value, 123);
}

TEST(LexerTest, Phase2KeywordsAndOperatorsRecognized) {
  DiagnosticEngine diag;
  SourceFile src("future.nrqba", "if else while for struct module + - * / == !=");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();

  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(tokens[0].kind, TokenKind::KwIf);
  ASSERT_EQ(tokens[1].kind, TokenKind::KwElse);
  ASSERT_EQ(tokens[2].kind, TokenKind::KwWhile);
  ASSERT_EQ(tokens[3].kind, TokenKind::KwFor);
  ASSERT_EQ(tokens[4].kind, TokenKind::KwStruct);
  ASSERT_EQ(tokens[5].kind, TokenKind::KwModule);
  ASSERT_EQ(tokens[6].kind, TokenKind::Plus);
  ASSERT_EQ(tokens[7].kind, TokenKind::Minus);
  ASSERT_EQ(tokens[8].kind, TokenKind::Star);
  ASSERT_EQ(tokens[9].kind, TokenKind::Slash);
  ASSERT_EQ(tokens[10].kind, TokenKind::EqualEqual);
  ASSERT_EQ(tokens[11].kind, TokenKind::BangEqual);
}

TEST(LexerTest, HexAndEscapeSequencesInStringsAndChars) {
  DiagnosticEngine diag;
  SourceFile src("ansi.nrqba", R"("\e[32mOK\x1b[0m\x41" '\e' '\x1b' '\x7A')");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();

  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(tokens[0].kind, TokenKind::StringLiteral);
  ASSERT_EQ(tokens[0].string_value, std::string("\x1b[32mOK\x1b[0mA"));
  ASSERT_EQ(tokens[1].kind, TokenKind::CharLiteral);
  ASSERT_EQ(tokens[1].char_value, 0x1Bu);
  ASSERT_EQ(tokens[2].kind, TokenKind::CharLiteral);
  ASSERT_EQ(tokens[2].char_value, 0x1Bu);
  ASSERT_EQ(tokens[3].kind, TokenKind::CharLiteral);
  ASSERT_EQ(tokens[3].char_value, 0x7Au);
}

TEST(LexerTest, RejectsInvalidHexEscapeSequence) {
  DiagnosticEngine diag;
  SourceFile src("bad_hex.nrqba", R"("\x1G")");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();

  ASSERT_TRUE(diag.has_errors());
  ASSERT_EQ(diag.diagnostics()[0].code, diag::kUnknownEscape);
}

TEST(LexerTest, TwoDotsLexAsRangeTokens) {
  DiagnosticEngine diag;
  SourceFile src("range.nrqba", "a..b..=c");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();

  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(tokens.size(), 6u);
  ASSERT_EQ(tokens[0].kind, TokenKind::Identifier);
  ASSERT_EQ(tokens[1].kind, TokenKind::DotDot);
  ASSERT_EQ(tokens[2].kind, TokenKind::Identifier);
  ASSERT_EQ(tokens[3].kind, TokenKind::DotDotEqual);
  ASSERT_EQ(tokens[4].kind, TokenKind::Identifier);
  ASSERT_EQ(tokens[5].kind, TokenKind::EndOfFile);
}

TEST(LexerTest, ATypeSuffixMustEndAtATokenBoundary) {
  DiagnosticEngine diag;
  SourceFile src("suffix.nrqba", "123i32abc 456i32");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();

  ASSERT_FALSE(diag.has_errors());
  // `123i32abc` is a plain 123 followed by an identifier, not a typed literal.
  ASSERT_EQ(tokens[0].kind, TokenKind::IntegerLiteral);
  ASSERT_EQ(tokens[0].integer_value, 123);
  ASSERT_EQ(tokens[0].suffix, std::string());
  ASSERT_EQ(tokens[1].kind, TokenKind::Identifier);
  ASSERT_EQ(tokens[1].text, "i32abc");
  // A real suffix still attaches.
  ASSERT_EQ(tokens[2].kind, TokenKind::IntegerLiteral);
  ASSERT_EQ(tokens[2].integer_value, 456);
  ASSERT_EQ(tokens[2].suffix, std::string("i32"));
}

TEST(LexerTest, APrefixWithoutDigitsIsItsOwnError) {
  DiagnosticEngine diag;
  SourceFile src("prefix.nrqba", "let a = 0x; let b = 0b;");
  Lexer lexer(src, diag);
  lexer.tokenize();

  ASSERT_TRUE(diag.has_errors());
  ASSERT_EQ(diag.diagnostics().size(), 2u);
  ASSERT_NE(diag.diagnostics()[0].message.find("at least one digit"),
            std::string::npos);
}

TEST(LexerTest, AFloatLiteralMustBeConsumedEntirely) {
  DiagnosticEngine diag;
  SourceFile src("float.nrqba", "let a = 1e+; let b = 0b101f32;");
  Lexer lexer(src, diag);
  lexer.tokenize();

  ASSERT_TRUE(diag.has_errors());
  ASSERT_EQ(diag.diagnostics().size(), 2u);
  for (const auto& diagnostic : diag.diagnostics()) {
    ASSERT_EQ(diagnostic.code, diag::kInvalidFloatLiteral);
  }
}

TEST(LexerTest, ABackslashAtEndOfFileIsAnUnterminatedCharacter) {
  DiagnosticEngine diag;
  SourceFile src("eof_char.nrqba", "'\\");
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();

  ASSERT_TRUE(diag.has_errors());
  ASSERT_NE(diag.diagnostics()[0].message.find("unterminated"),
            std::string::npos);
  ASSERT_EQ(tokens[0].kind, TokenKind::CharLiteral);
}

TEST(LexerTest, AnUnknownEscapeKeepsTheByteUnsigned) {
  DiagnosticEngine diag;
  const std::string text = "'\\" "\xFF" "'";
  SourceFile src("escaped_byte.nrqba", text);
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();

  ASSERT_TRUE(diag.has_errors());
  ASSERT_EQ(tokens[0].kind, TokenKind::CharLiteral);
  ASSERT_EQ(tokens[0].char_value, 0xFFu);
}

TEST(LexerTest, ACharacterLiteralCanHoldAMultiByteScalar) {
  DiagnosticEngine diag;
  // U+00E9, U+20AC and U+1F600 as their UTF-8 byte sequences.
  const std::string text = "'\xC3\xA9' '\xE2\x82\xAC' '\xF0\x9F\x98\x80'";
  SourceFile src("utf8_char.nrqba", text);
  Lexer lexer(src, diag);
  auto tokens = lexer.tokenize();

  ASSERT_FALSE(diag.has_errors());
  ASSERT_EQ(tokens[0].kind, TokenKind::CharLiteral);
  ASSERT_EQ(tokens[0].char_value, 0xE9u);
  ASSERT_EQ(tokens[1].kind, TokenKind::CharLiteral);
  ASSERT_EQ(tokens[1].char_value, 0x20ACu);
  ASSERT_EQ(tokens[2].kind, TokenKind::CharLiteral);
  ASSERT_EQ(tokens[2].char_value, 0x1F600u);
}

TEST(LexerTest, AnUnterminatedBlockCommentPointsAtItsOpening) {
  DiagnosticEngine diag;
  SourceFile src("comment.nrqba", "let x = 1; /* never closed\nmore text here");
  Lexer lexer(src, diag);
  lexer.tokenize();

  ASSERT_TRUE(diag.has_errors());
  ASSERT_EQ(diag.diagnostics()[0].code, diag::kUnterminatedComment);
  ASSERT_EQ(diag.diagnostics()[0].location.length, 2u);
}

