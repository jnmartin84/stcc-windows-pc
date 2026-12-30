#ifndef STCC_GAME_SIMULATION_MATH_H
#define STCC_GAME_SIMULATION_MATH_H

#include "fixed_point.h"
#include "math_profile.h"
#include <stdbool.h>

/* Each operation converts to integer once, after its final multiply or
 * division. The coefficients used here are normal binary32 constants. */
#ifdef STCC_FLOAT_MATH

static inline uint32_t stcc_scale_float(uint32_t value, float coefficient) {
    return stcc_float_truncate(stcc_float_signed(value) * coefficient);
}

static inline uint32_t stcc_scale_product(uint32_t a, uint32_t b, float coefficient) {
    return stcc_float_truncate(stcc_float_signed(a) * stcc_float_signed(b) * coefficient);
}

static inline uint32_t stcc_product_ratio(uint32_t a, uint32_t b, uint32_t denominator) {
    if (!denominator)
        return 0;
    return stcc_float_truncate(stcc_float_signed(a) * stcc_float_signed(b) *
                               stcc_float_reciprocal(stcc_float_signed(denominator)));
}

static inline uint32_t stcc_planar_length(uint32_t x, uint32_t y) {
    float a = stcc_float_signed(x), b = stcc_float_signed(y);
    return stcc_float_truncate(stcc_float_root(a * a + b * b));
}

static inline uint32_t stcc_q16_ratio(uint32_t numerator, uint32_t denominator) {
    return stcc_product_ratio(numerator, 65536, denominator);
}

static inline uint32_t stcc_q16_sqrt(uint32_t value) {
    if (stcc_i32(value) < 0)
        return 0;
    return stcc_float_truncate(stcc_float_root(stcc_float_signed(value) * 65536.0f));
}
#else
uint32_t stcc_scale_float(uint32_t value, float coefficient);
uint32_t stcc_scale_product(uint32_t a, uint32_t b, float coefficient);
uint32_t stcc_product_ratio(uint32_t a, uint32_t b, uint32_t denominator);
uint32_t stcc_planar_length(uint32_t x, uint32_t y);

/* Floating division converted to Q16. The drivetrain also needs a checked
 * integer division, which faults on a zero divisor or a signed overflow. */
uint32_t stcc_q16_ratio(uint32_t numerator, uint32_t denominator);
uint32_t stcc_q16_sqrt(uint32_t value);
#endif

uint32_t stcc_steering_feedback(
    uint32_t lateral, uint32_t magnitude, uint32_t slip, uint32_t force, bool reverse);

#endif
