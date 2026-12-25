// Portable integer domain for the NVE static verifier.
//
// Values are carried as raw two's-complement bit patterns normalized to the
// declared width. Every operation is implemented with 64-bit unsigned helpers
// (no host signed overflow and no compiler-specific 128-bit type), matching
// Nirqoba's wrapping integer semantics on MSVC and GCC/Clang alike.
#pragma once

#include <cstdint>
#include <string>

namespace nirq {

namespace nve {

struct IntType {
  bool is_signed = true;
  unsigned bits = 64;

  bool operator==(const IntType& other) const {
    return is_signed == other.is_signed && bits == other.bits;
  }
  bool operator!=(const IntType& other) const { return !(*this == other); }
};

// A closed interval of values of one integer type. `Top` means no information
// (the value may be any value of its type); `Bottom` means no value (an
// unreachable path). Endpoints are raw bit patterns in [lo, hi] under the
// type's signedness.
struct IntRange {
  enum class Kind { Bottom, Range, Top };
  Kind kind = Kind::Top;
  IntType type;
  std::uint64_t lo = 0;
  std::uint64_t hi = 0;

  static IntRange top(IntType type);
  static IntRange bottom(IntType type);
  // `[0, max]` / `[min, 0]` style full domain as an explicit Range. Used by
  // comparisons so an unknown value still satisfies its type's own bounds.
  static IntRange full(IntType type);
  static IntRange constant(IntType type, std::uint64_t raw_bits);
  // Caller must pass endpoints ordered under the type's signedness.
  static IntRange range(IntType type, std::uint64_t lo_bits,
                        std::uint64_t hi_bits);

  bool is_top() const { return kind == Kind::Top; }
  bool is_bottom() const { return kind == Kind::Bottom; }
  bool is_singleton() const { return kind == Kind::Range && lo == hi; }
  std::uint64_t singleton_bits() const { return lo; }
  bool contains(std::uint64_t bits) const;
  bool is_full_domain() const;
};

std::uint64_t mask_for_bits(unsigned bits);
std::uint64_t wrap_bits(std::uint64_t value, unsigned bits);
std::int64_t signed_bits(std::uint64_t raw, unsigned bits);
std::uint64_t min_bits(IntType type);
std::uint64_t max_bits(IntType type);
// -1, 0, 1 under the type's signedness.
int compare_int(std::uint64_t a, std::uint64_t b, IntType type);

IntRange intersect_ranges(const IntRange& a, const IntRange& b);
IntRange join_ranges(const IntRange& a, const IntRange& b);
IntRange widen_range(const IntRange& old_range, const IntRange& new_range);

struct ArithResult {
  IntRange range;
  // The operation may wrap (overflow/underflow) for some value in its inputs,
  // so the result is Top unless the range calculation was exact.
  bool wrapped = false;
  // The operation may divide/remainder by zero for some input value.
  bool div_by_zero = false;
  // The operation is outside the implemented analysis (invalid shift, ...).
  bool unsupported = false;
  std::string reason;
};

ArithResult add_ranges(const IntRange& a, const IntRange& b);
ArithResult sub_ranges(const IntRange& a, const IntRange& b);
ArithResult mul_ranges(const IntRange& a, const IntRange& b);
ArithResult div_ranges(const IntRange& a, const IntRange& b);
ArithResult rem_ranges(const IntRange& a, const IntRange& b);
ArithResult negate_range(const IntRange& a);
ArithResult bitwise_not_range(const IntRange& a);
ArithResult bitwise_binary_ranges(const IntRange& a, const IntRange& b,
                                  int op /*0=and, 1=or, 2=xor*/);
ArithResult shift_ranges(const IntRange& value, const IntRange& amount,
                         bool left, bool arithmetic_right);

// Integer conversion following TIR's CastKind rules: narrowing truncates;
// widening sign-extends a signed source and zero-extends an unsigned source.
IntRange cast_range(const IntRange& source, IntType destination,
                    bool& truncated);

enum class Truth { False, True, Unknown };

Truth compare_ranges(int comparison /*0=eq,1=ne,2=lt,3=le,4=gt,5=ge*/,
                     const IntRange& a, const IntRange& b, IntType type);
Truth truth_not(Truth value);
Truth truth_and(Truth a, Truth b);
Truth truth_or(Truth a, Truth b);

}  // namespace nve

}  // namespace nirq
