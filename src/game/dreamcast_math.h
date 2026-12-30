#ifndef STCC_GAME_DREAMCAST_MATH_H
#define STCC_GAME_DREAMCAST_MATH_H

/* SH-4 arithmetic shares the desktop simulation state and update order. */
#include "fixed_point.h"
#include <math.h>
#include <stdint.h>
#include <string.h>
#ifdef __sh__
#include <dc/fmath.h>
#endif

static inline float stcc_float_signed(uint32_t word) {
    return (float)stcc_i32(word);
}

static inline float stcc_float_reciprocal(float value) {
#ifdef __sh__
    const float inverse = frsqrt(value * value);
    return value < 0.0f ? -inverse : inverse;
#else
    return 1.0f / value;
#endif
}

static inline float stcc_float_length_squared(float x, float y, float z) {
#ifdef __sh__
    return fipr_magnitude_sqr(x, y, z, 0.0f);
#else
    return x * x + y * y + z * z;
#endif
}

static inline float stcc_float_root(float value) {
#ifdef __sh__
    return value > 0.0f ? value * frsqrt(value) : 0.0f;
#else
    return sqrtf(value);
#endif
}

/* Truncate to a simulation word with modulo-2^32 wrap. A value outside
 * the signed 64-bit range produces zero. Read the encoding so fast-math
 * cannot discard the guard for non-finite values. */
static inline uint32_t stcc_float_truncate(float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof bits);
    unsigned exponent = (bits >> 23) & 255u;
    if (exponent < 127 + 31)
        return (uint32_t)(int32_t)value;

    /* At 2^55 the spacing between binary32 values reaches 2^32. */
    if (exponent >= 127 + 55)
        return 0;

    uint32_t significand = (bits & 0x7fffffu) | 0x800000u;
    uint32_t magnitude = significand << (exponent - 127 - 23);
    return bits >> 31 ? 0u - magnitude : magnitude;
}

#endif
