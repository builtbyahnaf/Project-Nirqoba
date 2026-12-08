// runtime/src/math.cpp
// Math helper implementations for Nirqoba Phase 2 & 4.
#include "nirqoba/runtime/math.h"

#include <cmath>
#include <limits>

using namespace std;

extern "C" {

int64_t nrq_pow_i64(int64_t base, int64_t exp) {
    if (exp < 0) return 0;
    // Unsigned arithmetic wraps by definition; signed overflow is undefined and
    // the final squaring in the loop overflows even for in-range results.
    uint64_t result = 1;
    uint64_t current = static_cast<uint64_t>(base);
    uint64_t power = static_cast<uint64_t>(exp);
    while (power > 0) {
        if (power & 1) {
            result *= current;
        }
        current *= current;
        power >>= 1;
    }
    return static_cast<int64_t>(result);
}

double nrq_pow_f64(double base, double exp) {
    return std::pow(base, exp);
}

// Phase 4 math primitives.
double nrq_sqrt(double val)  { return std::sqrt(val); }
double nrq_sin(double val)   { return std::sin(val); }
double nrq_cos(double val)   { return std::cos(val); }
double nrq_abs(double val)   { return std::fabs(val); }
double nrq_floor(double val) { return std::floor(val); }
double nrq_ceil(double val)  { return std::ceil(val); }
double nrq_round(double val) { return std::round(val); }
double nrq_min(double left, double right) { return std::fmin(left, right); }
double nrq_max(double left, double right) { return std::fmax(left, right); }

// Quantized (minifloat) conversion. The pattern is the sign bit (when there is
// one), a biased exponent and a mantissa, in that order from the top bit. Zero
// exponent means a subnormal and an all-ones exponent means infinity (a non-zero
// mantissa makes it a NaN), which is the IEEE arrangement the narrow formats
// copy. Rounding is to nearest, with halfway values away from zero.
namespace {

double minifloat_scale(int exponent) { return std::ldexp(1.0, exponent); }

// All-ones exponent field. Shifting a 32-bit 1 by 32 is undefined, so the
// full-width format is answered directly.
uint32_t minifloat_exponent_mask(int exponent_bits) {
    return exponent_bits >= 32 ? 0xFFFFFFFFu
                               : (1u << exponent_bits) - 1u;
}

int minifloat_bias(int exponent_bits) {
    return static_cast<int>((1u << (exponent_bits - 1)) - 1u);
}

}  // namespace

uint32_t nrq_minifloat_encode_bits(double value, int width, int exponent_bits,
                                  int has_sign) {
    const int sign_bits = has_sign ? 1 : 0;
    const int mantissa_bits = width - sign_bits - exponent_bits;
    if (width <= 0 || exponent_bits <= 0 || mantissa_bits < 0 || width > 32)
        return 0;
    const int bias = minifloat_bias(exponent_bits);
    const uint32_t max_exponent = minifloat_exponent_mask(exponent_bits);
    const uint32_t sign_bit = has_sign ? (1u << (width - 1)) : 0u;
    // A NaN keeps a non-zero mantissa under the all-ones exponent.
    if (value != value)
        return sign_bit | (max_exponent << mantissa_bits) | 1u;
    const bool negative = has_sign && std::signbit(value);
    const double magnitude = std::fabs(value);
    uint32_t out = 0;
    if (std::isinf(magnitude)) {
        out = max_exponent << mantissa_bits;
    } else if (magnitude == 0.0) {
        out = 0;
    } else {
        int exponent = 0;
        // magnitude = fraction * 2^exponent with fraction in [0.5, 1).
        const double fraction = std::frexp(magnitude, &exponent);
        const int unbiased = exponent - 1;
        if (unbiased < 1 - bias) {
            // Subnormal: the implicit leading one is gone, so the mantissa is
            // measured in units of 2^(1 - bias - mantissa_bits).
            const double unit = minifloat_scale(1 - bias - mantissa_bits);
            const long long mantissa =
                (long long)std::floor(magnitude / unit + 0.5);
            if (mantissa >= (1LL << mantissa_bits))
                out = 1u << mantissa_bits;
            else
                out = (uint32_t)mantissa;
        } else if (unbiased > (int)max_exponent - 1 - bias) {
            out = max_exponent << mantissa_bits;
        } else {
            const long long unit = 1LL << mantissa_bits;
            long long mantissa = (long long)std::floor((fraction * 2.0 - 1.0) *
                                                          (double)unit +
                                                      0.5);
            long long field = unbiased + bias;
            if (mantissa >= unit) {
                mantissa = 0;
                field += 1;
            }
            if (field >= (long long)max_exponent)
                out = max_exponent << mantissa_bits;
            else
                out = ((uint32_t)field << mantissa_bits) | (uint32_t)mantissa;
        }
    }
    if (negative) out |= sign_bit;
    if (width < 32) out &= (1u << width) - 1u;
    return out;
}

double nrq_minifloat_decode_bits(uint32_t bits, int width, int exponent_bits,
                                int has_sign) {
    const int sign_bits = has_sign ? 1 : 0;
    const int mantissa_bits = width - sign_bits - exponent_bits;
    if (width <= 0 || exponent_bits <= 0 || mantissa_bits < 0 || width > 32)
        return 0.0;
    if (width < 32) bits &= (1u << width) - 1u;
    const uint32_t max_exponent = minifloat_exponent_mask(exponent_bits);
    const bool negative = has_sign && ((bits >> (width - 1)) & 1u) != 0u;
    const uint32_t exponent_field =
        (bits >> mantissa_bits) & max_exponent;
    const uint32_t mantissa_field = bits & ((1u << mantissa_bits) - 1u);
    const int bias = minifloat_bias(exponent_bits);
    const double mantissa =
        (double)mantissa_field / minifloat_scale(mantissa_bits);
    double value = 0.0;
    if (exponent_field == max_exponent) {
        value = mantissa_field == 0 ? std::numeric_limits<double>::infinity()
                                    : std::numeric_limits<double>::quiet_NaN();
    } else if (exponent_field == 0) {
        value = mantissa * minifloat_scale(1 - bias);
    } else {
        value = (1.0 + mantissa) * minifloat_scale((int)exponent_field - bias);
    }
    return negative ? -value : value;
}

}  // extern "C"
