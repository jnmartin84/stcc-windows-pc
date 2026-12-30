#ifndef STCC_GAME_FIXED_POINT_H
#define STCC_GAME_FIXED_POINT_H

#include <stdint.h>
#include "game_error.h"

/* Simulation words wrap modulo 2^32. Express their signed interpretation
 * explicitly so even INT32_MIN and negative products have portable results. */
static inline int32_t stcc_i32(uint32_t bits) {
    return bits <= INT32_MAX ? (int32_t)bits : -1 - (int32_t)(UINT32_MAX - bits);
}

static inline int32_t stcc_i16(uint16_t bits) {
    return bits <= INT16_MAX ? (int32_t)bits : (int32_t)bits - 65536;
}

static inline int32_t stcc_i8(uint8_t bits) {
    return bits <= INT8_MAX ? (int32_t)bits : (int32_t)bits - 256;
}

static inline uint32_t stcc_extend8(uint8_t bits) {
    return (uint32_t)stcc_i8(bits);
}

static inline uint32_t stcc_extend16(uint16_t bits) {
    return (uint32_t)stcc_i16(bits);
}

static inline uint32_t stcc_abs32(uint32_t bits) {
    return stcc_i32(bits) < 0 ? 0u - bits : bits;
}

/* Sign-extending right shift for counts from zero through 31. */
static inline uint32_t stcc_sar32(uint32_t bits, unsigned shift) {
    return (bits & UINT32_C(0x80000000)) ? ~(~bits >> shift) : bits >> shift;
}

/* Truncate the low 16 bits after a signed product. A division by 65536
 * would round negative nonintegral products toward zero. */
static inline uint32_t stcc_q16_mul(uint32_t a, uint32_t b) {
    int64_t product = (int64_t)stcc_i32(a) * stcc_i32(b);
    return (uint32_t)((uint64_t)product >> 16);
}

/* The integer division used by the drivetrain must fit in a signed word. */
static inline int stcc_q16_divide(uint32_t *out, uint32_t numerator, uint32_t denominator) {
    if (!denominator)
        return 0;

    int64_t quotient = (int64_t)stcc_i32(numerator) * 65536 / stcc_i32(denominator);
    if (quotient < INT32_MIN || quotient > INT32_MAX)
        return 0;

    *out = (uint32_t)quotient;
    return 1;
}

static inline uint32_t stcc_q16_quotient(uint32_t numerator, uint32_t denominator) {
    uint32_t value;
    if (!stcc_q16_divide(&value, numerator, denominator))
        stcc_fatal("Integer division overflow or zero denominator");
    return value;
}

static inline uint32_t stcc_isqrt64(uint64_t value) {
    uint64_t root = 0, bit = UINT64_C(1) << 62;
    while (bit > value)
        bit >>= 2;
    while (bit) {
        if (value >= root + bit) {
            value -= root + bit;
            root = (root >> 1) + bit;
        } else
            root >>= 1;
        bit >>= 2;
    }
    return (uint32_t)root;
}

#endif
