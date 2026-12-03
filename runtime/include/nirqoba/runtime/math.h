// runtime/include/nirqoba/runtime/math.h
// C ABI math functions exposed by the Nirqoba runtime.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// Integer/float exponentiation (Phase 2).
int64_t nrq_pow_i64(int64_t base, int64_t exp);
double  nrq_pow_f64(double base, double exp);

// Standard math functions (Phase 4).
double nrq_sqrt(double val);
double nrq_sin(double val);
double nrq_cos(double val);
double nrq_abs(double val);
double nrq_floor(double val);
double nrq_ceil(double val);
// Nearest integer, halfway cases away from zero, as a float (Phase 16b).
double nrq_round(double val);

// Quantized (minifloat) conversion. A quantized float is a bit pattern of
// `width` bits: the sign bit, `exponent_bits` of biased exponent and the rest
// mantissa. `nrq_minifloat_encode_bits` rounds a standard double into that
// pattern; `nrq_minifloat_decode_bits` gives the value back. When
// `has_sign` is zero the pattern is an unsigned float: no sign bit and a
// larger mantissa. (Phase 0.967)
uint32_t nrq_minifloat_encode_bits(double value, int width, int exponent_bits,
                                  int has_sign);
double nrq_minifloat_decode_bits(uint32_t bits, int width, int exponent_bits,
                                int has_sign);
// Floating comparison helpers. The language keeps integer `min`/`max` exact by
// lowering them to a compare and a select, so only the float forms live here.
double nrq_min(double left, double right);
double nrq_max(double left, double right);

#ifdef __cplusplus
}
#endif
