#ifndef STCC_PRECISION_BINARY_H
#define STCC_PRECISION_BINARY_H
#include <stdint.h>
#include <limits.h>
/* Finite values used inside desktop math operations. The value is
 * (-1)^negative times significand times 2^exponent. */
typedef struct StccBinary {
    uint64_t significand;
    int exponent, negative, invalid;
} StccBinary;

static inline unsigned stcc_binary_width(uint64_t value) {
#if defined(__GNUC__) || defined(__clang__)
    return value ? sizeof(unsigned long long) * CHAR_BIT - __builtin_clzll(value) : 0;
#else
    unsigned n = 0;
    while (value) {
        ++n;
        value >>= 1;
    }
    return n;
#endif
}

StccBinary stcc_binary_from_double(double value);
StccBinary stcc_binary_integer(uint32_t word);
StccBinary stcc_binary_round(StccBinary value, unsigned bits);
StccBinary stcc_binary_scale(StccBinary value, int power);
StccBinary stcc_binary_multiply(StccBinary a, StccBinary b);
StccBinary stcc_binary_add(StccBinary a, StccBinary b);
StccBinary stcc_binary_subtract(StccBinary a, StccBinary b);
StccBinary stcc_binary_divide(StccBinary a, StccBinary b);
/* Finite square root with integer limbs and the selected precision/rounding. */
StccBinary stcc_binary_root(StccBinary value);
StccBinary stcc_binary_store_float(StccBinary value);
uint32_t stcc_binary_truncate(StccBinary value);
uint32_t stcc_binary_integer_root(uint64_t sum);

/* Transcendental functions evaluate explicitly rounded double inputs. */
StccBinary stcc_binary_sin(StccBinary value);
StccBinary stcc_binary_cos(StccBinary value);
StccBinary stcc_binary_atan2(StccBinary y, StccBinary x);

#endif
