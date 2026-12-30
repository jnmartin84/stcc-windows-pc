#include "../math_profile.h"
#include "../fixed_trig.h"
#include "../fixed_point.h"

uint32_t stcc_scaled_sin(uint32_t angle, uint32_t scale) {
    float radians = stcc_float_signed(angle) * 0x1p-16f;
    return stcc_float_truncate(sinf(radians) * stcc_float_signed(scale));
}

uint32_t stcc_scaled_cos(uint32_t angle, uint32_t scale) {
    float radians = stcc_float_signed(angle) * 0x1p-16f;
    return stcc_float_truncate(cosf(radians) * stcc_float_signed(scale));
}

uint32_t stcc_q16_atan2(uint32_t y, uint32_t x) {
    return stcc_float_truncate(atan2f(stcc_float_signed(y), stcc_float_signed(x)) * 65536.0f);
}

void stcc_turn_sincos(uint32_t angle, uint32_t *sine, uint32_t *cosine) {
    const uint32_t signed_angle = stcc_extend16(angle);
    float radians = stcc_float_signed(signed_angle) * 0x1.921fb6p-14f;
    *cosine = stcc_float_truncate(cosf(radians) * 65536.0f);
    *sine = stcc_float_truncate(sinf(radians) * 65536.0f);
}

/* Map a camera direction to a 1024-column panorama. */
uint32_t stcc_panorama_column(uint32_t x, uint32_t z) {
    float angle = atan2f(stcc_float_signed(x), stcc_float_signed(z));
    return stcc_float_truncate((angle + 0x1.921fb6p+1f) * 0x1.45f306p+7f);
}
