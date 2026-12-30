#include "../simulation_math.h"

uint32_t stcc_steering_feedback(
    uint32_t lateral, uint32_t magnitude, uint32_t slip, uint32_t force, bool reverse) {
    if (stcc_i32(magnitude) < 0x10)
        return 0;

    float ratio = stcc_float_signed(lateral) * stcc_float_reciprocal(stcc_float_signed(magnitude));
    /* FSRRA can put a unit ratio just outside the domain of acos. */
    ratio = fmaxf(-1.0f, fminf(1.0f, ratio));
    float angle = atan2f(stcc_float_root((1.0f + ratio) * (1.0f - ratio)), ratio);
    float response = angle * (1.0f - stcc_float_signed(slip) * 0x1p-16f) *
                     (stcc_float_signed(force) * 0x1.8p-16f);
    return stcc_float_truncate(reverse ? -response : response);
}
