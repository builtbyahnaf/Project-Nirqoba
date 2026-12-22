// Token model for the Nirqoba lexer.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "nirqoba/Diagnostics/SourceLocation.h"

namespace nirq {

enum class TokenKind {
  // Trivia and end of input.
  EndOfFile,
  Invalid,
  At,

  // Literals.
  IntegerLiteral,
  FloatLiteral,
  CharLiteral,
  StringLiteral,
  Identifier,

  // Phase 1 keywords.
  KwFunction,
  KwLet,
  KwVar,
  KwConst,
  KwReturn,
  KwPrint,
  KwInt,
  KwString,
  // `string_owned`: text whose buffer the language owns and frees. A distinct
  // keyword rather than a library type, because ownership is part of the type.
  KwStringOwned,
  KwBool,
  KwVoid,
  KwTrue,
  KwFalse,

  // Phase 2 scalar type keywords & cast operator.
  KwI8,
  KwI16,
  KwI32,
  KwI64,
  KwU8,
  KwU16,
  KwU32,
  KwU64,
  KwByte,
  KwChar,
  KwF32,
  KwF64,
  KwAs,

  // 0.963-beta type spellings. The standard names are canonical; the
  // `i8`..`f64` tokens above stay as deprecated aliases so an older source
  // keeps compiling, and every diagnostic prints the canonical name.
  KwInt8,
  KwInt16,
  KwInt32,
  KwInt64,
  KwUInt,
  KwUInt8,
  KwUInt16,
  KwUInt32,
  KwUInt64,
  // The machine-word spellings: `isize` is `int` (the pointer-sized signed
  // integer) and `usize` is its unsigned sibling.
  KwIsize,
  KwUsize,
  // Sub-byte and non-power-of-two widths. They occupy whole bytes on their
  // own (`int4` one byte, `int12` two) and pack densely inside an array.
  KwInt4,
  KwUInt4,
  KwInt12,
  KwUInt12,
  KwInt24,
  KwUInt24,
  // `t1`: 1.58-bit ternary (-1, 0, 1), two bits of storage.
  KwTernary,
  // Floating point. `float` is 32-bit and `double` 64-bit; `float16` is IEEE
  // binary16. The narrower/wider spellings name quantized floats whose
  // representation is a bit pattern, not an IEEE value.
  KwFloat,
  KwDouble,
  KwFloat16,
  KwFloat4,
  KwFloat8,
  KwFloat12,
  KwFloat24,
  KwUFloat4,
  KwUFloat8,
  KwUFloat12,
  KwUFloat16,
  KwUFloat24,
  // `register`: a binding that forbids address-taking and escaping capture.
  KwRegister,

  // Reserved for later phases: recognized, never parsed in Phase 1 or 2.
  KwIf,
  KwElse,
  KwWhile,
  KwFor,
  KwBreak,
  KwContinue,
  // `switch`: multi-branch dispatch over a value. `case` labels one arm and
  // `default` is the arm nothing else matched; no arm falls into the next.
  KwSwitch,
  KwCase,
  KwDefault,
  // `match`: the expression form of dispatch. One arm is selected by a pattern,
  // its value is the value of the whole expression.
  KwMatch,
  KwStruct,
  // `type Name = Target;`: a second spelling for a type the module already has.
  KwType,
  KwModule,
  KwImport,
  // `extern`: declares a symbol whose body lives in the C object the program is
  // linked against. The declaration stops at the parameter list.
  KwExtern,
  // `static`: a class method that acts on the type instead of on an instance.
  // It takes no implicit `self` receiver, so a call names the class.
  KwStatic,
  KwPublic,
  KwPrivate,
  KwProtected,
  KwAsync,
  KwAwait,
  // `propagate`: explicit early return of a Result error or Option absence.
  KwPropagate,
  KwFn,
  KwDefer,
  // Phase 10 structural primitives. `switch` and `case` are parsed since
  // 0.690-beta; the rest are lexed here so the parser can build their nodes while
  // Sema and lowering arrive in Phase 10b.
  KwEnum,
  KwClass,
  KwTrait,
  KwInterface,
  KwDo,
  KwGoto,
  // `where`: introduces the bounds of a generic declaration, one per type
  // parameter (`where T: Comparable, U: Printable`). A bound is part of the
  // signature, not of the body: a call is only monomorphized for types that
  // satisfy it.
  KwWhere,

  // Delimiters.
  LParen,
  RParen,
  LBrace,
  RBrace,
  LBracket,
  RBracket,
  Comma,
  Semicolon,
  Colon,
  // `Class::method`: the namespace operator names a static method on a type.
  ColonColon,
  Question,
  Dot,
  // `..` is a rest marker in patterns and the half-open range operator;
  // `..=` is the inclusive pattern range operator.
  DotDot,
  DotDotEqual,
  // `...` in an `extern` parameter list: the rest of the call is C's variadic
  // tail, whose types only the call site knows.
  DotDotDot,
  Arrow,
  // `=>`, the arm arrow of a `match` expression.
  FatArrow,

  // Operators.
  Plus,
  PlusPlus,
  Minus,
  MinusMinus,
  Star,
  StarStar,
  Slash,
  Percent,
  Equal,
  PlusEqual,
  MinusEqual,
  StarEqual,
  SlashEqual,
  PercentEqual,
  PipeEqual,
  AmpEqual,
  CaretEqual,
  LessLessEqual,
  GreaterGreaterEqual,
  EqualEqual,
  BangEqual,
  Less,
  LessEqual,
  Greater,
  GreaterEqual,
  LessLess,
  GreaterGreater,
  AmpAmp,
  PipePipe,
  Bang,
  Amp,
  Pipe,
  Caret,
  Tilde,
};

struct Token {
  TokenKind kind = TokenKind::EndOfFile;
  std::string text;
  std::string string_value;
  long long integer_value = 0;
  // True when an unsigned 64-bit literal exceeds INT64_MAX; kept so Sema can
  // require an unsigned cast or negated INT64_MIN use instead of wrapping.
  bool exceeds_signed_range = false;
  double float_value = 0.0;
  uint32_t char_value = 0;
  std::string suffix;
  SourceLocation location;

  bool is(TokenKind expected) const { return kind == expected; }
};

std::string_view token_kind_name(TokenKind kind);
TokenKind keyword_kind(std::string_view text);
bool is_reserved_future_keyword(TokenKind kind);
std::string describe_token(const Token& token);

}  // namespace nirq
