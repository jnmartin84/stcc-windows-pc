#include "binary.h"
#include "../game_error.h"
#include <errno.h>
#include <fenv.h>
#include <float.h>
#include <math.h>
#include <stdbool.h>
#include <string.h>

#if defined(__clang__)
#pragma STDC FENV_ACCESS ON
#endif

_Static_assert(FLT_RADIX == 2 && DBL_MANT_DIG == 53 && DBL_MAX_EXP == 1024 &&
                   DBL_MIN_EXP == -1021 && sizeof(double) == sizeof(uint64_t),
               "binary64 double required");

/* Round the inputs to binary64 before calling libm. */
static bool input_double(StccBinary value, double *out) {
    uint64_t bits = (uint64_t)(value.negative != 0) << 63;
    int exponent;
    if (value.invalid)
        return false;
    if (value.significand) {
        /* Bound the representation before adding exponents. */
        if (value.exponent < -1100 || value.exponent > 1100)
            return false;
        value = stcc_binary_round(value, 53);
        unsigned width = stcc_binary_width(value.significand);
        exponent = value.exponent + (int)width - 1;
        if (exponent < -1022 || exponent > 1023)
            return false;
        bits |= (uint64_t)(exponent + 1023) << 52;
        bits |= (value.significand << (53 - width)) & UINT64_C(0x000fffffffffffff);
    }
    memcpy(out, &bits, sizeof bits);
    return true;
}

/* Keep the host rounding mode, exception flags and errno intact. Store
 * the result before restoring the environment on excess-precision hosts. */
typedef struct TrigEnvironment {
    fenv_t saved;
    int error;
} TrigEnvironment;

static void begin_trig(TrigEnvironment *environment) {
    environment->error = errno;
    if (feholdexcept(&environment->saved))
        stcc_fatal("Cannot save floating point environment");
    if (fesetround(FE_TONEAREST)) {
        fesetenv(&environment->saved);
        stcc_fatal("Cannot select nearest rounding for trigonometry");
    }
}

static void end_trig(const TrigEnvironment *environment) {
    if (fesetenv(&environment->saved))
        stcc_fatal("Cannot restore floating point environment");
    errno = environment->error;
}

static StccBinary wave(StccBinary angle, bool cosine) {
    double radians;
    if (!input_double(angle, &radians))
        return (StccBinary){.negative = angle.negative, .invalid = 1};
    if (fabs(radians) > 0x1p63)
        return angle;

    TrigEnvironment environment;
    begin_trig(&environment);
    volatile double result = cosine ? cos(radians) : sin(radians);
    end_trig(&environment);
    return stcc_binary_from_double(result);
}

StccBinary stcc_binary_sin(StccBinary value) {
    return wave(value, false);
}

StccBinary stcc_binary_cos(StccBinary value) {
    return wave(value, true);
}

StccBinary stcc_binary_atan2(StccBinary y, StccBinary x) {
    double vertical, horizontal;
    if (!input_double(y, &vertical) || !input_double(x, &horizontal))
        return (StccBinary){.negative = y.negative, .invalid = 1};

    TrigEnvironment environment;
    begin_trig(&environment);
    volatile double result = atan2(vertical, horizontal);
    end_trig(&environment);
    return stcc_binary_from_double(result);
}
