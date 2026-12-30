#include "binary.h"
#include <string.h>
#include "../fixed_point.h"
#include "../math_profile.h"

StccPrecision stcc_precision = STCC_STARTUP_PRECISION;

/* The desktop simulation rounds products and sums before writing single
 * precision intermediates. Two 64-bit limbs cover the range of the track,
 * contact and steering formulas on both 32-bit and 64-bit hosts. */
typedef struct Wide {
    uint64_t high, low;
} Wide;

static Wide multiply_words(uint64_t a, uint64_t b) {
    const uint64_t a0 = (uint32_t)a, a1 = a >> 32, b0 = (uint32_t)b, b1 = b >> 32;
    const uint64_t first = a0 * b0;
    const uint64_t second = a1 * b0 + (first >> 32);
    const uint64_t third = a0 * b1 + (uint32_t)second;
    Wide product = {a1 * b1 + (second >> 32) + (third >> 32), (third << 32) | (uint32_t)first};
    return product;
}

static Wide shift_word(uint64_t value, unsigned shift) {
    Wide result;
    if (!shift) {
        result.high = 0;
        result.low = value;
    } else if (shift < 64) {
        result.high = value >> (64 - shift);
        result.low = value << shift;
    } else {
        result.high = value << (shift - 64);
        result.low = 0;
    }
    return result;
}

static int compare(Wide a, Wide b) {
    return a.high != b.high ? (a.high > b.high ? 1 : -1)
           : a.low != b.low ? (a.low > b.low ? 1 : -1)
                            : 0;
}

static Wide add_words(Wide a, Wide b) {
    Wide result = {a.high + b.high, a.low + b.low};
    result.high += result.low < a.low;
    return result;
}

static Wide subtract_words(Wide a, Wide b) {
    Wide result = {a.high - b.high - (a.low < b.low), a.low - b.low};
    return result;
}

static void carry(StccBinary *number, unsigned precision) {
    if (!number->significand) {
        number->significand = UINT64_C(1) << 63;
        ++number->exponent;
    } else if (stcc_binary_width(number->significand) > precision) {
        number->significand >>= 1;
        ++number->exponent;
    }
}

static StccBinary rounded(Wide value, int exponent, int negative, unsigned precision) {
    StccBinary result = {value.low, exponent, negative, 0};
    const unsigned bits =
        value.high ? 64 + stcc_binary_width(value.high) : stcc_binary_width(value.low);
    unsigned shift;
    int guard, sticky;
    if (bits <= precision)
        return result;
    shift = bits - precision;
    result.exponent += (int)shift;
    if (shift < 64) {
        result.significand = (value.low >> shift) | (value.high << (64 - shift));
        guard = (int)((value.low >> (shift - 1)) & 1u);
        sticky = (value.low & ((UINT64_C(1) << (shift - 1)) - 1u)) != 0;
    } else if (shift == 64) {
        result.significand = value.high;
        guard = (int)(value.low >> 63);
        sticky = (value.low & UINT64_C(0x7fffffffffffffff)) != 0;
    } else {
        const unsigned high_shift = shift - 64;
        result.significand = value.high >> high_shift;
        guard = (int)((value.high >> (high_shift - 1)) & 1u);
        sticky = value.low != 0 || (value.high & ((UINT64_C(1) << (high_shift - 1)) - 1u)) != 0;
    }
    /* Round the discarded bits to nearest, breaking ties toward even. */
    if (guard && (sticky || (result.significand & 1u))) {
        ++result.significand;
        carry(&result, precision);
    }
    return result;
}

StccBinary stcc_binary_multiply(StccBinary a, StccBinary b) {
    const unsigned precision = stcc_precision;
    if (a.invalid)
        return a;
    if (b.invalid)
        return b;
    return rounded(multiply_words(a.significand, b.significand),
                   a.exponent + b.exponent,
                   a.negative != b.negative,
                   precision);
}

StccBinary stcc_binary_add(StccBinary a, StccBinary b) {
    const unsigned precision = stcc_precision;
    if (a.invalid)
        return a;
    if (b.invalid)
        return b;
    if (!a.significand)
        return rounded((Wide){0, b.significand}, b.exponent, b.negative, precision);
    if (!b.significand)
        return rounded((Wide){0, a.significand}, a.exponent, a.negative, precision);
    const int exponent = a.exponent < b.exponent ? a.exponent : b.exponent;
    const Wide left = shift_word(a.significand, (unsigned)(a.exponent - exponent));
    const Wide right = shift_word(b.significand, (unsigned)(b.exponent - exponent));
    if (a.negative == b.negative)
        return rounded(add_words(left, right), exponent, a.negative, precision);
    if (compare(left, right) >= 0)
        return rounded(subtract_words(left, right), exponent, a.negative, precision);
    return rounded(subtract_words(right, left), exponent, b.negative, precision);
}

StccBinary stcc_binary_divide(StccBinary a, StccBinary b) {
    const unsigned precision = stcc_precision;
    StccBinary result = {0, 0, a.negative != b.negative, 0};
    uint64_t quotient, remainder, denominator = b.significand;
    int exponent, shift;
    unsigned i;
    if (a.invalid || b.invalid || !denominator) {
        result.invalid = 1;
        return result;
    }
    if (!a.significand)
        return result;
    exponent = (int)stcc_binary_width(a.significand) - (int)stcc_binary_width(denominator);
    if (exponent >= 0) {
        if (a.significand < (denominator << exponent))
            --exponent;
    } else if ((a.significand << (-exponent)) < denominator)
        --exponent;
    shift = (int)precision - 1 - exponent;
    if (shift < 0)
        denominator <<= -shift;
    quotient = a.significand / denominator;
    remainder = a.significand % denominator;
    for (i = 0; shift > 0 && i < (unsigned)shift; ++i) {
        const int overflow = (remainder >> 63) != 0;
        remainder <<= 1;
        quotient <<= 1;
        if (overflow || remainder >= denominator) {
            remainder -= denominator;
            quotient |= 1u;
        }
    }
    result.significand = quotient;
    result.exponent = a.exponent - b.exponent + exponent - (int)precision + 1;
    const uint64_t complement = denominator - remainder;
    if (remainder > complement || (remainder == complement && (quotient & 1u))) {
        ++result.significand;
        carry(&result, precision);
    }
    return result;
}

uint32_t stcc_binary_truncate(StccBinary value) {
    uint64_t magnitude;
    if (value.invalid || !value.significand)
        return 0;
    if (value.exponent < 0)
        magnitude = value.exponent <= -64 ? 0 : value.significand >> (-value.exponent);
    else {
        if (stcc_binary_width(value.significand) + (unsigned)value.exponent > 64)
            return 0;
        magnitude = value.significand << value.exponent;
    }
    /* Out-of-range conversions have zero in the low 32 bits. */
    if (magnitude > (value.negative ? UINT64_C(0x8000000000000000) : UINT64_C(0x7fffffffffffffff)))
        return 0;
    return value.negative ? 0u - (uint32_t)magnitude : (uint32_t)magnitude;
}

StccBinary stcc_binary_from_double(double value) {
    uint64_t bits;
    unsigned exponent;
    StccBinary result;
    memcpy(&bits, &value, sizeof bits);
    exponent = (unsigned)((bits >> 52) & 0x7ffu);
    result = (StccBinary){bits & UINT64_C(0x000fffffffffffff),
                          exponent ? (int)exponent - 1075 : -1074,
                          (int)(bits >> 63),
                          exponent == 0x7ffu};
    if (exponent)
        result.significand |= UINT64_C(0x0010000000000000);
    return result;
}

StccBinary stcc_binary_integer(uint32_t word) {
    const int negative = stcc_i32(word) < 0;
    StccBinary result = {negative ? 0u - word : word, 0, negative, 0};
    return result;
}

StccBinary stcc_binary_round(StccBinary value, unsigned bits) {
    const Wide wide = {0, value.significand};
    if (value.invalid)
        return value;
    return rounded(wide, value.exponent, value.negative, bits);
}

StccBinary stcc_binary_scale(StccBinary value, int power) {
    value.exponent += power;
    return stcc_binary_round(value, stcc_precision);
}

StccBinary stcc_binary_subtract(StccBinary a, StccBinary b) {
    b.negative = !b.negative;
    return stcc_binary_add(a, b);
}

StccBinary stcc_binary_root(StccBinary value) {
    const unsigned bits = stcc_precision;
    Wide radicand, remainder = {0, 0};
    uint64_t root = 0;
    int exponent, root_exponent, i;
    StccBinary result;
    if (value.invalid || !value.significand)
        return value;
    if (value.negative) {
        value.invalid = 1;
        return value;
    }
    exponent = value.exponent + (int)stcc_binary_width(value.significand) - 1;
    root_exponent = exponent / 2;
    if (exponent < 0 && exponent % 2)
        --root_exponent;
    result = (StccBinary){0, root_exponent - 63, 0, 0};
    /* Scale to 127 or 128 bits. The integer root has 64 bits. Its exact
     * remainder supplies rounding information, without a host FP operation. */
    radicand = shift_word(value.significand, (unsigned)(value.exponent - 2 * result.exponent));
    for (i = 63; i >= 0; --i) {
        const unsigned pair =
            (unsigned)((i >= 32 ? radicand.high >> (2 * (i - 32)) : radicand.low >> (2 * i)) & 3u);
        Wide trial = shift_word(root, 2);
        trial.low |= 1u;
        remainder.high = (remainder.high << 2) | (remainder.low >> 62);
        remainder.low = (remainder.low << 2) | pair;
        root <<= 1;
        if (compare(remainder, trial) >= 0) {
            remainder = subtract_words(remainder, trial);
            root |= 1u;
        }
    }
    if (bits < 64) {
        /* Eleven bits are discarded. Folding the exact remainder into
         * their sticky bit avoids double rounding at 53 bits. */
        if (remainder.high || remainder.low)
            root |= 1u;
        return rounded((Wide){0, root}, result.exponent, 0, bits);
    }
    result.significand = root;
    if (compare(remainder, (Wide){0, root}) > 0) {
        ++result.significand;
        carry(&result, 64);
    }
    return result;
}

StccBinary stcc_binary_store_float(StccBinary value) {
    return stcc_binary_round(value, 24);
}

uint32_t stcc_binary_integer_root(uint64_t sum) {
    const unsigned bits = stcc_precision;
    const Wide wide = {0, sum};
    const StccBinary stored = rounded(wide, 0, 0, bits);
    const uint64_t value = stored.significand << stored.exponent;
    uint64_t root = stcc_isqrt64(value);
    if (!root || root * root == value)
        return (uint32_t)root;

    /* These sums are at most 2^63. Their integer roots fit in 32 bits, so
     * only rounding across the next whole unit can change the truncation. */
    unsigned shift = bits - stcc_binary_width(root);
    uint64_t next = root + 1;
    if (next * next - value <= (root >> shift))
        ++root;
    return (uint32_t)root;
}
