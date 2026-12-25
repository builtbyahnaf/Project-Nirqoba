#include "nirqoba/NVE/IntegerDomain.h"

#include <algorithm>
#include <limits>

namespace nirq {

namespace nve {

namespace {

bool is_signed_type(IntType type) { return type.is_signed; }

std::uint64_t sign_bit(IntType type) {
  return 1ULL << (type.bits - 1);
}

// Exact 128-bit product split into high and low 64-bit halves. Portable
// schoolbook multiplication; no compiler-specific 128-bit integer needed.
void mul64(std::uint64_t a, std::uint64_t b, std::uint64_t& hi,
           std::uint64_t& lo) {
  const std::uint64_t a0 = a & 0xffffffffULL;
  const std::uint64_t a1 = a >> 32;
  const std::uint64_t b0 = b & 0xffffffffULL;
  const std::uint64_t b1 = b >> 32;
  const std::uint64_t p00 = a0 * b0;
  const std::uint64_t p01 = a0 * b1;
  const std::uint64_t p10 = a1 * b0;
  const std::uint64_t p11 = a1 * b1;
  const std::uint64_t mid =
      (p00 >> 32) + (p01 & 0xffffffffULL) + (p10 & 0xffffffffULL);
  lo = (p00 & 0xffffffffULL) | (mid << 32);
  hi = p11 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
}

bool add_overflows(std::uint64_t a, std::uint64_t b, IntType type) {
  if (type.is_signed) {
    const std::uint64_t sign = sign_bit(type);
    const std::uint64_t result = wrap_bits(a + b, type.bits);
    const bool a_neg = (a & sign) != 0;
    const bool b_neg = (b & sign) != 0;
    const bool r_neg = (result & sign) != 0;
    return a_neg == b_neg && r_neg != a_neg;
  }
  if (type.bits >= 64) return a + b < a;
  return a + b > mask_for_bits(type.bits);
}

bool sub_overflows(std::uint64_t a, std::uint64_t b, IntType type) {
  if (type.is_signed) {
    const std::uint64_t sign = sign_bit(type);
    const std::uint64_t result = wrap_bits(a - b, type.bits);
    const bool a_neg = (a & sign) != 0;
    const bool b_neg = (b & sign) != 0;
    const bool r_neg = (result & sign) != 0;
    return a_neg != b_neg && r_neg != a_neg;
  }
  return a < b;
}

bool mul_overflows(std::uint64_t a, std::uint64_t b, IntType type) {
  if (type.is_signed) {
    const std::uint64_t sign = sign_bit(type);
    const bool negative = ((a ^ b) & sign) != 0;
    const std::uint64_t mag_a = (a & sign) ? wrap_bits(0ULL - a, type.bits) : a;
    const std::uint64_t mag_b = (b & sign) ? wrap_bits(0ULL - b, type.bits) : b;
    std::uint64_t hi = 0;
    std::uint64_t lo = 0;
    mul64(mag_a, mag_b, hi, lo);
    if (hi != 0) return true;
    const std::uint64_t positive_limit =
        type.bits >= 64 ? 0x7fffffffffffffffULL
                        : ((1ULL << (type.bits - 1)) - 1ULL);
    const std::uint64_t negative_limit = sign;
    return lo > (negative ? negative_limit : positive_limit);
  }
  std::uint64_t hi = 0;
  std::uint64_t lo = 0;
  mul64(a, b, hi, lo);
  if (type.bits >= 64) return hi != 0;
  return hi != 0 || lo > mask_for_bits(type.bits);
}

bool range_contains_zero(const IntRange& range) {
  if (range.kind == IntRange::Kind::Bottom) return false;
  if (range.kind == IntRange::Kind::Top) return true;
  return range.contains(0);
}

ArithResult top_result(IntType type) {
  ArithResult result;
  result.range = IntRange::top(type);
  return result;
}

ArithResult overflow_result(IntType type, bool wrapped = true) {
  ArithResult result;
  result.range = IntRange::top(type);
  result.wrapped = wrapped;
  result.reason = "possible integer overflow or underflow";
  return result;
}

// Combines four corner results; if every corner is exact the hull of the
// corners bounds the whole rectangle for monotone (+, -, *) operations.
bool combine_corners(const std::uint64_t corners[4], IntType type,
                     IntRange& out) {
  std::uint64_t lo = corners[0];
  std::uint64_t hi = corners[0];
  for (int i = 1; i < 4; ++i) {
    if (compare_int(corners[i], lo, type) < 0) lo = corners[i];
    if (compare_int(corners[i], hi, type) > 0) hi = corners[i];
  }
  out = IntRange::range(type, lo, hi);
  return true;
}

std::uint64_t sign_extend_bits(std::uint64_t raw, unsigned bits) {
  return static_cast<std::uint64_t>(signed_bits(raw, bits));
}

}  // namespace

std::uint64_t mask_for_bits(unsigned bits) {
  if (bits >= 64) return ~0ULL;
  if (bits == 0) return 0;
  return (1ULL << bits) - 1ULL;
}

std::uint64_t wrap_bits(std::uint64_t value, unsigned bits) {
  return value & mask_for_bits(bits);
}

std::int64_t signed_bits(std::uint64_t raw, unsigned bits) {
  if (bits >= 64) return static_cast<std::int64_t>(raw);
  const std::uint64_t mask = mask_for_bits(bits);
  const std::uint64_t sign = 1ULL << (bits - 1);
  raw &= mask;
  if ((raw & sign) != 0) raw |= ~mask;
  return static_cast<std::int64_t>(raw);
}

std::uint64_t min_bits(IntType type) {
  if (type.is_signed) return sign_bit(type);
  return 0;
}

std::uint64_t max_bits(IntType type) {
  if (type.is_signed) {
    if (type.bits >= 64) return 0x7fffffffffffffffULL;
    return (1ULL << (type.bits - 1)) - 1ULL;
  }
  return mask_for_bits(type.bits);
}

int compare_int(std::uint64_t a, std::uint64_t b, IntType type) {
  if (type.is_signed) {
    const std::int64_t sa = signed_bits(a, type.bits);
    const std::int64_t sb = signed_bits(b, type.bits);
    if (sa < sb) return -1;
    if (sa > sb) return 1;
    return 0;
  }
  const std::uint64_t ua = wrap_bits(a, type.bits);
  const std::uint64_t ub = wrap_bits(b, type.bits);
  if (ua < ub) return -1;
  if (ua > ub) return 1;
  return 0;
}

IntRange IntRange::top(IntType type) {
  IntRange range;
  range.kind = Kind::Top;
  range.type = type;
  return range;
}

IntRange IntRange::bottom(IntType type) {
  IntRange range;
  range.kind = Kind::Bottom;
  range.type = type;
  return range;
}

IntRange IntRange::full(IntType type) {
  return IntRange::range(type, min_bits(type), max_bits(type));
}

IntRange IntRange::constant(IntType type, std::uint64_t raw_bits) {
  const std::uint64_t raw = wrap_bits(raw_bits, type.bits);
  return IntRange::range(type, raw, raw);
}

IntRange IntRange::range(IntType type, std::uint64_t lo_bits,
                         std::uint64_t hi_bits) {
  const std::uint64_t lo = wrap_bits(lo_bits, type.bits);
  const std::uint64_t hi = wrap_bits(hi_bits, type.bits);
  if (compare_int(lo, hi, type) > 0) return IntRange::top(type);
  IntRange range;
  range.kind = Kind::Range;
  range.type = type;
  range.lo = lo;
  range.hi = hi;
  return range;
}

bool IntRange::contains(std::uint64_t bits) const {
  if (kind == Kind::Top) return true;
  if (kind == Kind::Bottom) return false;
  const std::uint64_t raw = wrap_bits(bits, type.bits);
  return compare_int(lo, raw, type) <= 0 && compare_int(raw, hi, type) <= 0;
}

bool IntRange::is_full_domain() const {
  if (kind != Kind::Range) return false;
  return lo == min_bits(type) && hi == max_bits(type);
}

IntRange intersect_ranges(const IntRange& a, const IntRange& b) {
  if (a.kind == IntRange::Kind::Bottom || b.kind == IntRange::Kind::Bottom)
    return IntRange::bottom(a.type);
  if (a.kind == IntRange::Kind::Top) return b;
  if (b.kind == IntRange::Kind::Top) return a;
  const std::uint64_t lo =
      compare_int(a.lo, b.lo, a.type) >= 0 ? a.lo : b.lo;
  const std::uint64_t hi =
      compare_int(a.hi, b.hi, a.type) <= 0 ? a.hi : b.hi;
  if (compare_int(lo, hi, a.type) > 0) return IntRange::bottom(a.type);
  return IntRange::range(a.type, lo, hi);
}

IntRange join_ranges(const IntRange& a, const IntRange& b) {
  if (a.kind == IntRange::Kind::Bottom) return b;
  if (b.kind == IntRange::Kind::Bottom) return a;
  if (a.kind == IntRange::Kind::Top || b.kind == IntRange::Kind::Top)
    return IntRange::top(a.type);
  const std::uint64_t lo =
      compare_int(a.lo, b.lo, a.type) <= 0 ? a.lo : b.lo;
  const std::uint64_t hi =
      compare_int(a.hi, b.hi, a.type) >= 0 ? a.hi : b.hi;
  IntRange result = IntRange::range(a.type, lo, hi);
  if (result.is_full_domain()) return IntRange::top(a.type);
  return result;
}

IntRange widen_range(const IntRange& old_range, const IntRange& new_range) {
  if (old_range.kind == IntRange::Kind::Top ||
      new_range.kind == IntRange::Kind::Top)
    return IntRange::top(old_range.type);
  if (old_range.kind == IntRange::Kind::Bottom) return new_range;
  if (new_range.kind == IntRange::Kind::Bottom) return old_range;
  if (compare_int(new_range.lo, old_range.lo, old_range.type) < 0 ||
      compare_int(new_range.hi, old_range.hi, old_range.type) > 0)
    return IntRange::top(old_range.type);
  return old_range;
}

ArithResult add_ranges(const IntRange& a, const IntRange& b) {
  const IntType type = a.type;
  if (a.kind == IntRange::Kind::Bottom || b.kind == IntRange::Kind::Bottom) {
    ArithResult result;
    result.range = IntRange::bottom(type);
    return result;
  }
  if (a.kind == IntRange::Kind::Top || b.kind == IntRange::Kind::Top) {
    ArithResult result = top_result(type);
    result.wrapped = true;
    result.reason =
        "an operand range is unknown, so arithmetic wrap-around is possible";
    return result;
  }
  const std::uint64_t corners[4] = {
      wrap_bits(a.lo + b.lo, type.bits),
      wrap_bits(a.lo + b.hi, type.bits),
      wrap_bits(a.hi + b.lo, type.bits),
      wrap_bits(a.hi + b.hi, type.bits)};
  if (add_overflows(a.lo, b.lo, type) || add_overflows(a.hi, b.lo, type) ||
      add_overflows(a.lo, b.hi, type) || add_overflows(a.hi, b.hi, type))
    return overflow_result(type);
  ArithResult result;
  combine_corners(corners, type, result.range);
  return result;
}

ArithResult sub_ranges(const IntRange& a, const IntRange& b) {
  const IntType type = a.type;
  if (a.kind == IntRange::Kind::Bottom || b.kind == IntRange::Kind::Bottom) {
    ArithResult result;
    result.range = IntRange::bottom(type);
    return result;
  }
  if (a.kind == IntRange::Kind::Top || b.kind == IntRange::Kind::Top) {
    ArithResult result = top_result(type);
    result.wrapped = true;
    result.reason =
        "an operand range is unknown, so arithmetic wrap-around is possible";
    return result;
  }
  const std::uint64_t corners[4] = {
      wrap_bits(a.lo - b.lo, type.bits),
      wrap_bits(a.lo - b.hi, type.bits),
      wrap_bits(a.hi - b.lo, type.bits),
      wrap_bits(a.hi - b.hi, type.bits)};
  if (sub_overflows(a.lo, b.lo, type) || sub_overflows(a.hi, b.lo, type) ||
      sub_overflows(a.lo, b.hi, type) || sub_overflows(a.hi, b.hi, type))
    return overflow_result(type);
  ArithResult result;
  combine_corners(corners, type, result.range);
  return result;
}

ArithResult mul_ranges(const IntRange& a, const IntRange& b) {
  const IntType type = a.type;
  if (a.kind == IntRange::Kind::Bottom || b.kind == IntRange::Kind::Bottom) {
    ArithResult result;
    result.range = IntRange::bottom(type);
    return result;
  }
  if (a.kind == IntRange::Kind::Top || b.kind == IntRange::Kind::Top) {
    ArithResult result = top_result(type);
    result.wrapped = true;
    result.reason =
        "an operand range is unknown, so arithmetic wrap-around is possible";
    return result;
  }
  const std::uint64_t corners[4] = {
      wrap_bits(a.lo * b.lo, type.bits),
      wrap_bits(a.lo * b.hi, type.bits),
      wrap_bits(a.hi * b.lo, type.bits),
      wrap_bits(a.hi * b.hi, type.bits)};
  if (mul_overflows(a.lo, b.lo, type) || mul_overflows(a.hi, b.lo, type) ||
      mul_overflows(a.lo, b.hi, type) || mul_overflows(a.hi, b.hi, type))
    return overflow_result(type);
  ArithResult result;
  combine_corners(corners, type, result.range);
  return result;
}

ArithResult div_ranges(const IntRange& a, const IntRange& b) {
  const IntType type = a.type;
  ArithResult result;
  result.range = IntRange::top(type);
  if (a.kind == IntRange::Kind::Bottom || b.kind == IntRange::Kind::Bottom) {
    result.range = IntRange::bottom(type);
    return result;
  }
  if (range_contains_zero(b)) {
    result.div_by_zero = true;
    result.reason = "divisor may be zero";
  }
  if (a.kind == IntRange::Kind::Top || b.kind == IntRange::Kind::Top) {
    return result;
  }
  if (range_contains_zero(b)) return result;
  if (type.is_signed && a.contains(min_bits(type)) && b.contains(~0ULL)) {
    // `min / -1` is the one signed division overflow.
    result.wrapped = true;
    result.reason = "possible signed division overflow (min / -1)";
    return result;
  }
  const std::uint64_t numerators[2] = {a.lo, a.hi};
  const std::uint64_t denominators[2] = {b.lo, b.hi};
  std::uint64_t corners[4];
  int index = 0;
  for (std::uint64_t n : numerators) {
    for (std::uint64_t d : denominators) {
      if (type.is_signed) {
        const std::int64_t sn = signed_bits(n, type.bits);
        const std::int64_t sd = signed_bits(d, type.bits);
        if (sd == 0) {
          result.div_by_zero = true;
          result.reason = "divisor may be zero";
          return result;
        }
        if (sn == std::numeric_limits<std::int64_t>::min() && sd == -1) {
          result.wrapped = true;
          result.reason = "possible signed division overflow (min / -1)";
          return result;
        }
        corners[index++] =
            wrap_bits(static_cast<std::uint64_t>(sn / sd), type.bits);
      } else {
        const std::uint64_t un = wrap_bits(n, type.bits);
        const std::uint64_t ud = wrap_bits(d, type.bits);
        corners[index++] = wrap_bits(un / ud, type.bits);
      }
    }
  }
  combine_corners(corners, type, result.range);
  return result;
}

ArithResult rem_ranges(const IntRange& a, const IntRange& b) {
  const IntType type = a.type;
  ArithResult result;
  result.range = IntRange::top(type);
  if (a.kind == IntRange::Kind::Bottom || b.kind == IntRange::Kind::Bottom) {
    result.range = IntRange::bottom(type);
    return result;
  }
  if (range_contains_zero(b)) {
    result.div_by_zero = true;
    result.reason = "divisor may be zero";
  }
  if (a.kind == IntRange::Kind::Top || b.kind == IntRange::Kind::Top)
    return result;
  if (range_contains_zero(b)) return result;
  if (type.is_signed && a.contains(min_bits(type)) && b.contains(~0ULL)) {
    result.range = IntRange::constant(type, 0);
    return result;
  }
  // Exact constant remainder.
  if (a.is_singleton() && b.is_singleton()) {
    if (type.is_signed) {
      const std::int64_t sn = signed_bits(a.lo, type.bits);
      const std::int64_t sd = signed_bits(b.lo, type.bits);
      if (sd == 0) {
        result.div_by_zero = true;
        return result;
      }
      if (sn == std::numeric_limits<std::int64_t>::min() && sd == -1) {
        result.range = IntRange::constant(type, 0);
        return result;
      }
      result.range = IntRange::constant(
          type, wrap_bits(static_cast<std::uint64_t>(sn % sd), type.bits));
    } else {
      const std::uint64_t un = wrap_bits(a.lo, type.bits);
      const std::uint64_t ud = wrap_bits(b.lo, type.bits);
      if (ud == 0) {
        result.div_by_zero = true;
        return result;
      }
      result.range =
          IntRange::constant(type, wrap_bits(un % ud, type.bits));
    }
    return result;
  }
  // Conservative sign-aware bounds: |remainder| < max |divisor| and the
  // remainder has the dividend's sign (truncated division).
  const std::uint64_t max_abs_divisor =
      type.is_signed
          ? ([&]() {
              const std::int64_t lo = signed_bits(b.lo, type.bits);
              const std::int64_t hi = signed_bits(b.hi, type.bits);
              const std::uint64_t abs_lo =
                  lo == std::numeric_limits<std::int64_t>::min()
                      ? (1ULL << 63)
                      : static_cast<std::uint64_t>(lo < 0 ? -lo : lo);
              const std::uint64_t abs_hi =
                  hi == std::numeric_limits<std::int64_t>::min()
                      ? (1ULL << 63)
                      : static_cast<std::uint64_t>(hi < 0 ? -hi : hi);
              return std::max(abs_lo, abs_hi);
            })()
          : max_bits(type);
  if (type.is_signed) {
    auto abs_bits = [](std::int64_t v) -> std::uint64_t {
      return v < 0 ? (0ULL - static_cast<std::uint64_t>(v))
                   : static_cast<std::uint64_t>(v);
    };
    const std::int64_t alo = signed_bits(a.lo, type.bits);
    const std::int64_t ahi = signed_bits(a.hi, type.bits);
    if (alo >= 0) {
      const std::uint64_t upper =
          std::min<std::uint64_t>(static_cast<std::uint64_t>(ahi),
                                  max_abs_divisor - 1);
      result.range = IntRange::range(type, 0, upper);
      return result;
    }
    if (ahi <= 0) {
      const std::uint64_t upper =
          std::min<std::uint64_t>(abs_bits(alo), max_abs_divisor - 1);
      result.range = IntRange::range(
          type, wrap_bits(0ULL - upper, type.bits), 0);
      return result;
    }
    const std::uint64_t bound = std::min<std::uint64_t>(
        max_abs_divisor - 1,
        std::max(abs_bits(alo), abs_bits(ahi)));
    result.range = IntRange::range(type, wrap_bits(0ULL - bound, type.bits),
                                   wrap_bits(bound, type.bits));
    return result;
  }
  const std::uint64_t upper =
      std::min<std::uint64_t>(a.hi, max_abs_divisor - 1);
  result.range = IntRange::range(type, 0, upper);
  return result;
}

ArithResult negate_range(const IntRange& a) {
  const IntType type = a.type;
  ArithResult result;
  result.range = IntRange::top(type);
  if (a.kind == IntRange::Kind::Bottom) {
    result.range = IntRange::bottom(type);
    return result;
  }
  if (a.kind == IntRange::Kind::Top) {
    result.wrapped = true;
    result.reason =
        "the operand range is unknown, so negation wrap-around is possible";
    return result;
  }
  if (type.is_signed) {
    if (a.contains(min_bits(type))) {
      result.wrapped = true;
      result.reason = "negating the minimum signed value wraps";
      return result;
    }
    const std::uint64_t lo = wrap_bits(0ULL - a.hi, type.bits);
    const std::uint64_t hi = wrap_bits(0ULL - a.lo, type.bits);
    result.range = IntRange::range(type, lo, hi);
    return result;
  }
  // Unsigned negation is subtraction from zero modulo 2^bits.
  if (a.lo == 0 && a.hi == 0) {
    result.range = IntRange::constant(type, 0);
    return result;
  }
  if (a.lo == 0) return result;
  result.range = IntRange::range(type, wrap_bits(0ULL - a.hi, type.bits),
                                 wrap_bits(0ULL - a.lo, type.bits));
  return result;
}

ArithResult bitwise_not_range(const IntRange& a) {
  const IntType type = a.type;
  ArithResult result;
  result.range = IntRange::top(type);
  if (a.kind == IntRange::Kind::Bottom) {
    result.range = IntRange::bottom(type);
    return result;
  }
  if (!a.is_singleton()) return result;
  result.range =
      IntRange::constant(type, wrap_bits(~a.lo, type.bits));
  return result;
}

ArithResult bitwise_binary_ranges(const IntRange& a, const IntRange& b,
                                  int op) {
  const IntType type = a.type;
  ArithResult result;
  result.range = IntRange::top(type);
  if (a.kind == IntRange::Kind::Bottom || b.kind == IntRange::Kind::Bottom) {
    result.range = IntRange::bottom(type);
    return result;
  }
  if (!a.is_singleton() || !b.is_singleton()) return result;
  std::uint64_t value = 0;
  if (op == 0) value = a.lo & b.lo;
  else if (op == 1) value = a.lo | b.lo;
  else value = a.lo ^ b.lo;
  result.range = IntRange::constant(type, value);
  return result;
}

ArithResult shift_ranges(const IntRange& value, const IntRange& amount,
                         bool left, bool arithmetic_right) {
  const IntType type = value.type;
  ArithResult result;
  result.range = IntRange::top(type);
  if (value.kind == IntRange::Kind::Bottom ||
      amount.kind == IntRange::Kind::Bottom) {
    result.range = IntRange::bottom(type);
    return result;
  }
  if (!value.is_singleton() || !amount.is_singleton()) return result;
  const std::uint64_t count_bits = amount.lo;
  if (amount.type.is_signed && signed_bits(count_bits, amount.type.bits) < 0) {
    result.unsupported = true;
    result.reason = "negative shift count";
    return result;
  }
  const std::uint64_t count = wrap_bits(count_bits, amount.type.bits);
  if (count >= type.bits) {
    result.unsupported = true;
    result.reason = "shift count is not less than the operand bit width";
    return result;
  }
  const std::uint64_t raw = value.lo;
  if (left) {
    result.range =
        IntRange::constant(type, wrap_bits(raw << count, type.bits));
    return result;
  }
  if (count == 0) {
    result.range = IntRange::constant(type, raw);
    return result;
  }
  if (type.is_signed && arithmetic_right) {
    const std::uint64_t mask = mask_for_bits(type.bits);
    const bool negative = (raw & sign_bit(type)) != 0;
    std::uint64_t shifted = raw >> count;
    if (negative) shifted |= wrap_bits(mask << (type.bits - count), type.bits);
    result.range = IntRange::constant(type, wrap_bits(shifted, type.bits));
    return result;
  }
  result.range = IntRange::constant(type, wrap_bits(raw >> count, type.bits));
  return result;
}

IntRange cast_range(const IntRange& source, IntType destination,
                    bool& truncated) {
  truncated = false;
  if (source.kind == IntRange::Kind::Bottom)
    return IntRange::bottom(destination);
  if (source.kind == IntRange::Kind::Top)
    return IntRange::top(destination);
  const IntType from = source.type;
  if (destination.bits < from.bits) {
    // Narrowing truncates the bit pattern. The interval maps to a single exact
    // range only when every source value fits unchanged in the destination's
    // value domain; otherwise the truncation can wrap and the result is Top.
    bool inside = false;
    if (from.is_signed) {
      const std::int64_t slo = signed_bits(source.lo, from.bits);
      const std::int64_t shi = signed_bits(source.hi, from.bits);
      if (destination.is_signed) {
        const std::int64_t dst_hi = signed_bits(max_bits(destination),
                                                destination.bits);
        const std::int64_t dst_lo = signed_bits(min_bits(destination),
                                                destination.bits);
        inside = slo >= dst_lo && shi <= dst_hi;
      } else {
        // destination.bits < from.bits <= 64, so the unsigned maximum fits
        // in int64 (at most 2^63 - 1).
        const std::int64_t dst_hi =
            static_cast<std::int64_t>(max_bits(destination));
        inside = slo >= 0 && shi <= dst_hi;
      }
    } else {
      if (destination.is_signed) {
        const std::uint64_t dst_hi = max_bits(destination);
        inside = source.hi <= dst_hi;
      } else {
        inside = source.hi <= mask_for_bits(destination.bits);
      }
    }
    if (inside) {
      return IntRange::range(destination,
                             wrap_bits(source.lo, destination.bits),
                             wrap_bits(source.hi, destination.bits));
    }
    truncated = true;
    return IntRange::top(destination);
  }
  std::uint64_t lo = wrap_bits(source.lo, destination.bits);
  std::uint64_t hi = wrap_bits(source.hi, destination.bits);
  if (destination.bits > from.bits && from.is_signed) {
    lo = wrap_bits(static_cast<std::uint64_t>(signed_bits(source.lo, from.bits)),
                   destination.bits);
    hi = wrap_bits(static_cast<std::uint64_t>(signed_bits(source.hi, from.bits)),
                   destination.bits);
  }
  if (compare_int(lo, hi, destination) <= 0)
    return IntRange::range(destination, lo, hi);
  // Equal-width signedness changes and signed-to-unsigned widening can fold
  // negative values to the top of the domain; the image is not one interval.
  return IntRange::top(destination);
}

Truth compare_ranges(int comparison, const IntRange& a, const IntRange& b,
                     IntType type) {
  // Use the full type domain for an unknown value: every value of type T is
  // inside T's own bounds even when the analysis has no narrower range.
  const IntRange ar = a.kind == IntRange::Kind::Top ? IntRange::full(type) : a;
  const IntRange br = b.kind == IntRange::Kind::Top ? IntRange::full(type) : b;
  if (ar.kind == IntRange::Kind::Bottom || br.kind == IntRange::Kind::Bottom)
    return Truth::Unknown;
  switch (comparison) {
    case 0:  // equal
      if (ar.is_singleton() && br.is_singleton() && ar.lo == br.lo)
        return Truth::True;
      if (compare_int(ar.hi, br.lo, type) < 0 ||
          compare_int(br.hi, ar.lo, type) < 0)
        return Truth::False;
      return Truth::Unknown;
    case 1:  // not equal
      return truth_not(compare_ranges(0, a, b, type));
    case 2:  // less
      if (compare_int(ar.hi, br.lo, type) < 0) return Truth::True;
      if (compare_int(ar.lo, br.hi, type) >= 0) return Truth::False;
      return Truth::Unknown;
    case 3:  // less or equal
      if (compare_int(ar.hi, br.lo, type) <= 0) return Truth::True;
      if (compare_int(ar.lo, br.hi, type) > 0) return Truth::False;
      return Truth::Unknown;
    case 4:  // greater
      if (compare_int(ar.lo, br.hi, type) > 0) return Truth::True;
      if (compare_int(ar.hi, br.lo, type) <= 0) return Truth::False;
      return Truth::Unknown;
    case 5:  // greater or equal
      if (compare_int(ar.lo, br.hi, type) >= 0) return Truth::True;
      if (compare_int(ar.hi, br.lo, type) < 0) return Truth::False;
      return Truth::Unknown;
    default:
      return Truth::Unknown;
  }
}

Truth truth_not(Truth value) {
  switch (value) {
    case Truth::True: return Truth::False;
    case Truth::False: return Truth::True;
    default: return Truth::Unknown;
  }
}

Truth truth_and(Truth a, Truth b) {
  if (a == Truth::False || b == Truth::False) return Truth::False;
  if (a == Truth::True && b == Truth::True) return Truth::True;
  return Truth::Unknown;
}

Truth truth_or(Truth a, Truth b) {
  if (a == Truth::True || b == Truth::True) return Truth::True;
  if (a == Truth::False && b == Truth::False) return Truth::False;
  return Truth::Unknown;
}

}  // namespace nve

}  // namespace nirq
