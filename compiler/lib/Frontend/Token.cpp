#include "nirqoba/Frontend/Token.h"

namespace nirq {
using namespace std;

string_view token_kind_name(TokenKind kind) {
  switch (kind) {
    case TokenKind::EndOfFile: return "end of file";
    case TokenKind::Invalid: return "invalid token";
    case TokenKind::IntegerLiteral: return "integer literal";
    case TokenKind::FloatLiteral: return "float literal";
    case TokenKind::CharLiteral: return "character literal";
    case TokenKind::StringLiteral: return "string literal";
    case TokenKind::Identifier: return "identifier";
    case TokenKind::KwFunction: return "function";
    case TokenKind::KwExtern: return "extern";
    case TokenKind::KwLet: return "let";
    case TokenKind::KwVar: return "var";
    case TokenKind::KwConst: return "const";
    case TokenKind::KwReturn: return "return";
    case TokenKind::KwPrint: return "print";
    case TokenKind::KwInt: return "int";
    case TokenKind::KwI8: return "i8";
    case TokenKind::KwI16: return "i16";
    case TokenKind::KwI32: return "i32";
    case TokenKind::KwI64: return "i64";
    case TokenKind::KwU8: return "u8";
    case TokenKind::KwU16: return "u16";
    case TokenKind::KwU32: return "u32";
    case TokenKind::KwU64: return "u64";
    case TokenKind::KwByte: return "byte";
    case TokenKind::KwChar: return "char";
    case TokenKind::KwF32: return "f32";
    case TokenKind::KwF64: return "f64";
    case TokenKind::KwAs: return "as";
    case TokenKind::KwInt8: return "int8";
    case TokenKind::KwInt16: return "int16";
    case TokenKind::KwInt32: return "int32";
    case TokenKind::KwInt64: return "int64";
    case TokenKind::KwUInt: return "uint";
    case TokenKind::KwUInt8: return "uint8";
    case TokenKind::KwUInt16: return "uint16";
    case TokenKind::KwUInt32: return "uint32";
    case TokenKind::KwUInt64: return "uint64";
    case TokenKind::KwIsize: return "isize";
    case TokenKind::KwUsize: return "usize";
    case TokenKind::KwInt4: return "int4";
    case TokenKind::KwUInt4: return "uint4";
    case TokenKind::KwInt12: return "int12";
    case TokenKind::KwUInt12: return "uint12";
    case TokenKind::KwInt24: return "int24";
    case TokenKind::KwUInt24: return "uint24";
    case TokenKind::KwTernary: return "t1";
    case TokenKind::KwFloat: return "float";
    case TokenKind::KwDouble: return "double";
    case TokenKind::KwFloat16: return "float16";
    case TokenKind::KwFloat4: return "float4";
    case TokenKind::KwFloat8: return "float8";
    case TokenKind::KwFloat12: return "float12";
    case TokenKind::KwFloat24: return "float24";
    case TokenKind::KwUFloat4: return "ufloat4";
    case TokenKind::KwUFloat8: return "ufloat8";
    case TokenKind::KwUFloat12: return "ufloat12";
    case TokenKind::KwUFloat16: return "ufloat16";
    case TokenKind::KwUFloat24: return "ufloat24";
    case TokenKind::KwRegister: return "register";
    case TokenKind::KwString: return "string";
    case TokenKind::KwStringOwned: return "string_owned";
    case TokenKind::KwBool: return "bool";
    case TokenKind::KwVoid: return "void";
    case TokenKind::KwTrue: return "true";
    case TokenKind::KwFalse: return "false";
    case TokenKind::KwIf: return "if";
    case TokenKind::KwElse: return "else";
    case TokenKind::KwWhile: return "while";
    case TokenKind::KwFor: return "for";
    case TokenKind::KwBreak: return "break";
    case TokenKind::KwContinue: return "continue";
    case TokenKind::KwSwitch: return "switch";
    case TokenKind::KwMatch: return "match";
    case TokenKind::KwCase: return "case";
    case TokenKind::KwDefault: return "default";
    case TokenKind::KwStruct: return "struct";
    case TokenKind::KwType: return "type";
    case TokenKind::KwEnum: return "enum";
    case TokenKind::KwClass: return "class";
    case TokenKind::KwTrait: return "trait";
    case TokenKind::KwInterface: return "interface";
    case TokenKind::KwDo: return "do";
    case TokenKind::KwGoto: return "goto";
    case TokenKind::KwWhere: return "where";
    case TokenKind::KwStatic: return "static";
    case TokenKind::KwModule: return "module";
    case TokenKind::KwImport: return "import";
    case TokenKind::KwPublic: return "public";
    case TokenKind::KwPrivate: return "private";
    case TokenKind::KwProtected: return "protected";
    case TokenKind::KwAsync: return "async";
    case TokenKind::KwAwait: return "await";
    case TokenKind::KwPropagate: return "propagate";
    case TokenKind::KwFn: return "fn";
    case TokenKind::KwDefer: return "defer";
    case TokenKind::LParen: return "(";
    case TokenKind::RParen: return ")";
    case TokenKind::LBrace: return "{";
    case TokenKind::RBrace: return "}";
    case TokenKind::LBracket: return "[";
    case TokenKind::RBracket: return "]";
    case TokenKind::Comma: return ",";
    case TokenKind::Semicolon: return ";";
    case TokenKind::Colon: return ":";
    case TokenKind::ColonColon: return "::";
    case TokenKind::Question: return "?";
    case TokenKind::Dot: return ".";
    case TokenKind::DotDot: return "..";
    case TokenKind::DotDotEqual: return "..=";
    case TokenKind::DotDotDot: return "...";
    case TokenKind::Arrow: return "->";
    case TokenKind::FatArrow: return "=>";
    case TokenKind::At: return "@";
    case TokenKind::Plus: return "+";
    case TokenKind::PlusPlus: return "++";
    case TokenKind::Minus: return "-";
    case TokenKind::MinusMinus: return "--";
    case TokenKind::Star: return "*";
    case TokenKind::StarStar: return "**";
    case TokenKind::Slash: return "/";
    case TokenKind::Percent: return "%";
    case TokenKind::Equal: return "=";
    case TokenKind::PlusEqual: return "+=";
    case TokenKind::MinusEqual: return "-=";
    case TokenKind::StarEqual: return "*=";
    case TokenKind::SlashEqual: return "/=";
    case TokenKind::PercentEqual: return "%=";
    case TokenKind::PipeEqual: return "|=";
    case TokenKind::AmpEqual: return "&=";
    case TokenKind::CaretEqual: return "^=";
    case TokenKind::LessLessEqual: return "<<=";
    case TokenKind::GreaterGreaterEqual: return ">>=";
    case TokenKind::EqualEqual: return "==";
    case TokenKind::BangEqual: return "!=";
    case TokenKind::Less: return "<";
    case TokenKind::LessEqual: return "<=";
    case TokenKind::Greater: return ">";
    case TokenKind::GreaterEqual: return ">=";
    case TokenKind::LessLess: return "<<";
    case TokenKind::GreaterGreater: return ">>";
    case TokenKind::AmpAmp: return "&&";
    case TokenKind::PipePipe: return "||";
    case TokenKind::Bang: return "!";
    case TokenKind::Amp: return "&";
    case TokenKind::Pipe: return "|";
    case TokenKind::Caret: return "^";
    case TokenKind::Tilde: return "~";
  }
  return "unknown token";
}

TokenKind keyword_kind(string_view text) {
  struct Entry { string_view spelling; TokenKind kind; };
  static constexpr Entry kKeywords[] = {
      {"function", TokenKind::KwFunction}, {"let", TokenKind::KwLet},
      {"var", TokenKind::KwVar},           {"const", TokenKind::KwConst},
      {"return", TokenKind::KwReturn},     {"print", TokenKind::KwPrint},
      {"int", TokenKind::KwInt},           {"string", TokenKind::KwString},
      {"string_owned", TokenKind::KwStringOwned},
      {"bool", TokenKind::KwBool},         {"void", TokenKind::KwVoid},
      {"true", TokenKind::KwTrue},         {"false", TokenKind::KwFalse},
      {"i8", TokenKind::KwI8},             {"i16", TokenKind::KwI16},
      {"i32", TokenKind::KwI32},           {"i64", TokenKind::KwI64},
      {"u8", TokenKind::KwU8},             {"u16", TokenKind::KwU16},
      {"u32", TokenKind::KwU32},           {"u64", TokenKind::KwU64},
      {"byte", TokenKind::KwByte},         {"char", TokenKind::KwChar},
      {"f32", TokenKind::KwF32},           {"f64", TokenKind::KwF64},
      {"as", TokenKind::KwAs},
      {"int8", TokenKind::KwInt8},         {"int16", TokenKind::KwInt16},
      {"int32", TokenKind::KwInt32},       {"int64", TokenKind::KwInt64},
      {"uint", TokenKind::KwUInt},         {"uint8", TokenKind::KwUInt8},
      {"uint16", TokenKind::KwUInt16},     {"uint32", TokenKind::KwUInt32},
      {"uint64", TokenKind::KwUInt64},     {"isize", TokenKind::KwIsize},
      {"usize", TokenKind::KwUsize},       {"int4", TokenKind::KwInt4},
      {"uint4", TokenKind::KwUInt4},       {"int12", TokenKind::KwInt12},
      {"uint12", TokenKind::KwUInt12},     {"int24", TokenKind::KwInt24},
      {"uint24", TokenKind::KwUInt24},     {"t1", TokenKind::KwTernary},
      {"float", TokenKind::KwFloat},       {"double", TokenKind::KwDouble},
      {"float16", TokenKind::KwFloat16},   {"float4", TokenKind::KwFloat4},
      {"float8", TokenKind::KwFloat8},     {"float12", TokenKind::KwFloat12},
      {"float24", TokenKind::KwFloat24},   {"ufloat4", TokenKind::KwUFloat4},
      {"ufloat8", TokenKind::KwUFloat8},   {"ufloat12", TokenKind::KwUFloat12},
      {"ufloat16", TokenKind::KwUFloat16},
      {"ufloat24", TokenKind::KwUFloat24},
      {"register", TokenKind::KwRegister},
      {"if", TokenKind::KwIf},             {"else", TokenKind::KwElse},
      {"while", TokenKind::KwWhile},       {"for", TokenKind::KwFor},
      {"break", TokenKind::KwBreak},       {"continue", TokenKind::KwContinue},
      {"switch", TokenKind::KwSwitch},     {"case", TokenKind::KwCase},
      {"match", TokenKind::KwMatch},
      {"default", TokenKind::KwDefault},
      {"static", TokenKind::KwStatic},
      {"struct", TokenKind::KwStruct},     {"module", TokenKind::KwModule},
      {"import", TokenKind::KwImport},     {"public", TokenKind::KwPublic},
      {"extern", TokenKind::KwExtern},
      {"private", TokenKind::KwPrivate},   {"protected", TokenKind::KwProtected},
      {"async", TokenKind::KwAsync},       {"await", TokenKind::KwAwait},
      {"propagate", TokenKind::KwPropagate},
      {"fn", TokenKind::KwFn},
      {"defer", TokenKind::KwDefer},
      {"enum", TokenKind::KwEnum},         {"class", TokenKind::KwClass},
      {"trait", TokenKind::KwTrait},       {"interface", TokenKind::KwInterface},
      {"type", TokenKind::KwType},
      {"do", TokenKind::KwDo},             {"goto", TokenKind::KwGoto},
      {"where", TokenKind::KwWhere},
  };
  for (const Entry& entry : kKeywords) {
    if (entry.spelling == text) return entry.kind;
  }
  return TokenKind::Identifier;
}

bool is_reserved_future_keyword(TokenKind kind) {
  switch (kind) {
    case TokenKind::KwIf:
    case TokenKind::KwElse:
    case TokenKind::KwWhile:
    case TokenKind::KwFor:
    case TokenKind::KwBreak:
    case TokenKind::KwContinue:
    case TokenKind::KwStruct:
    case TokenKind::KwModule:
    case TokenKind::KwImport:
    case TokenKind::KwPublic:
    case TokenKind::KwPrivate:
    case TokenKind::KwProtected:
    case TokenKind::KwFn:
      return true;
    default:
      return false;
  }
}

string describe_token(const Token& token) {
  if (token.kind == TokenKind::IntegerLiteral) return "integer literal '" + token.text + "'";
  if (token.kind == TokenKind::FloatLiteral) return "float literal '" + token.text + "'";
  if (token.kind == TokenKind::CharLiteral) return "character literal '" + token.text + "'";
  if (token.kind == TokenKind::StringLiteral) return "string literal";
  if (token.kind == TokenKind::Identifier) return "identifier '" + token.text + "'";
  return "'" + string(token_kind_name(token.kind)) + "'";
}

}  // namespace nirq
