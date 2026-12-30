#include "binary.h"
#include "../simulation_math.h"

#include <string.h>

static StccBinary coefficient_value(float coefficient) {
    uint32_t bits;
    memcpy(&bits, &coefficient, sizeof bits);
    return (StccBinary){
        (bits & 0x7fffffu) | 0x800000u, (int)((bits >> 23) & 255u) - 150, bits >> 31, 0};
}

uint32_t stcc_scale_float(uint32_t value, float coefficient) {
    StccBinary factor = coefficient_value(coefficient);
    return stcc_binary_truncate(stcc_binary_multiply(stcc_binary_integer(value), factor));
}

uint32_t stcc_scale_product(uint32_t a, uint32_t b, float coefficient) {
    StccBinary product = stcc_binary_multiply(stcc_binary_integer(a), stcc_binary_integer(b));
    return stcc_binary_truncate(stcc_binary_multiply(product, coefficient_value(coefficient)));
}

uint32_t stcc_product_ratio(uint32_t a, uint32_t b, uint32_t denominator) {
    StccBinary product = stcc_binary_multiply(stcc_binary_integer(a), stcc_binary_integer(b));
    return stcc_binary_truncate(stcc_binary_divide(product, stcc_binary_integer(denominator)));
}

uint32_t stcc_q16_ratio(uint32_t numerator, uint32_t denominator) {
    StccBinary value =
        stcc_binary_divide(stcc_binary_integer(numerator), stcc_binary_integer(denominator));
    return stcc_binary_truncate(stcc_binary_scale(value, 16));
}

uint32_t stcc_q16_sqrt(uint32_t value) {
    return stcc_i32(value) < 0 ? 0 : stcc_binary_integer_root((uint64_t)value << 16);
}

uint32_t stcc_planar_length(uint32_t x, uint32_t y) {
    /* Round each square independently before adding the two components. */
    StccBinary a = stcc_binary_integer(x), b = stcc_binary_integer(y);
    StccBinary sum = stcc_binary_add(stcc_binary_multiply(a, a), stcc_binary_multiply(b, b));
    uint64_t square =
        sum.exponent >= 0 ? sum.significand << sum.exponent : sum.significand >> (-sum.exponent);
    return stcc_binary_integer_root(square);
}

/* Classify the rounded cosine at the endpoints. Inside the interval, keep
 * the full quotient for both the square root and the final angle. A nonzero
 * signed wheel speed divided by a positive word is always at least 2^-31. */
static StccBinary slip_angle(StccBinary ratio) {
    const StccBinary one = {1, 0, 0, 0};
    StccBinary stored = stcc_binary_round(ratio, 53);
    if (stored.significand && stored.exponent >= -63) {
        if (stored.exponent > 0 || stored.significand > (UINT64_C(1) << -stored.exponent))
            return (StccBinary){0, 0, ratio.negative, 1};
        if (stored.significand == (UINT64_C(1) << -stored.exponent))
            return ratio.negative ? (StccBinary){UINT64_C(0xc90fdaa22168c235), -62, 0, 0}
                                  : (StccBinary){0};
    }

    StccBinary upper = stcc_binary_add(one, ratio);
    StccBinary lower = stcc_binary_subtract(one, ratio);
    return stcc_binary_atan2(stcc_binary_root(stcc_binary_multiply(upper, lower)), ratio);
}

uint32_t stcc_steering_feedback(
    uint32_t lateral, uint32_t magnitude, uint32_t slip, uint32_t force, bool reverse) {
    if (stcc_i32(magnitude) < 0x10)
        return 0;

    StccBinary ratio =
        stcc_binary_divide(stcc_binary_integer(lateral), stcc_binary_integer(magnitude));
    StccBinary lost = stcc_binary_scale(stcc_binary_integer(slip), -16);
    StccBinary grip = stcc_binary_subtract(stcc_binary_integer(1), lost);
    StccBinary angle = stcc_binary_multiply(slip_angle(ratio), grip);
    StccBinary response = stcc_binary_scale(stcc_binary_integer(force), -16);
    response = stcc_binary_multiply(response, coefficient_value(1.5f));
    uint32_t feedback = stcc_binary_truncate(stcc_binary_multiply(angle, response));
    return reverse ? 0u - feedback : feedback;
}
