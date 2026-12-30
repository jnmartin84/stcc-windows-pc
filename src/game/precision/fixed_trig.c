#include "binary.h"
#include "../math_profile.h"
#include "../fixed_trig.h"
#include "../fixed_point.h"

uint32_t stcc_scaled_sin(uint32_t angle, uint32_t scale) {
    StccBinary radians = stcc_binary_scale(stcc_binary_integer(angle), -16);
    StccBinary sine = stcc_binary_sin(radians);
    return stcc_binary_truncate(stcc_binary_multiply(sine, stcc_binary_integer(scale)));
}

uint32_t stcc_scaled_cos(uint32_t angle, uint32_t scale) {
    StccBinary radians = stcc_binary_scale(stcc_binary_integer(angle), -16);
    StccBinary cosine = stcc_binary_cos(radians);
    return stcc_binary_truncate(stcc_binary_multiply(cosine, stcc_binary_integer(scale)));
}

uint32_t stcc_q16_atan2(uint32_t y, uint32_t x) {
    StccBinary angle = stcc_binary_atan2(stcc_binary_integer(y), stcc_binary_integer(x));
    return stcc_binary_truncate(stcc_binary_scale(angle, 16));
}

void stcc_turn_sincos(uint32_t angle, uint32_t *sine, uint32_t *cosine) {
    const uint32_t signed_angle = stcc_extend16(angle);
    StccBinary radians, value;
    /* Multiply the signed turn by the original double value of pi/32768,
     * rounding once before evaluating the two functions. */
    radians = stcc_binary_multiply(stcc_binary_integer(signed_angle),
                                   (StccBinary){UINT64_C(0x1921fb54442d18), -66, 0, 0});
    value = stcc_binary_cos(radians);
    *cosine = stcc_binary_truncate(stcc_binary_scale(value, 16));
    value = stcc_binary_sin(radians);
    *sine = stcc_binary_truncate(stcc_binary_scale(value, 16));
}

/* Map a camera direction to a 1024-column panorama. Keep the original
 * double constants on desktop, including the addition before scaling. */
uint32_t stcc_panorama_column(uint32_t x, uint32_t z) {
    static const StccBinary pi = {UINT64_C(0x1921fb54442d18), -51, 0, 0};
    static const StccBinary scale = {UINT64_C(0x145f306dc9c883), -45, 0, 0};
    StccBinary radians = stcc_binary_atan2(stcc_binary_integer(x), stcc_binary_integer(z));
    return stcc_binary_truncate(stcc_binary_multiply(stcc_binary_add(radians, pi), scale));
}
