#include "../collision_numeric.h"

/* Both impulse components use the same binary32 reciprocal. */
void stcc_collision_inverse_mass(uint32_t mass, uint32_t *retained, uint32_t *stored) {
    if (!mass) {
        *retained = *stored = 0;
        return;
    }
    *retained = stcc_float_truncate(0x1p32f * stcc_float_reciprocal(stcc_float_signed(mass)));
    *stored = *retained;
}

uint32_t stcc_collision_factor(uint32_t lever, uint32_t stiffness, uint32_t mass) {
    const float arm = stcc_float_signed(lever) * 0x1p-16f;
    const float inertia = stcc_float_signed(mass) * 0x1p-16f;
    const float body = stcc_float_signed(stiffness) * 0x1p-16f;
    const float denominator = inertia * arm * arm + body;
    return denominator != 0.0f
               ? stcc_float_truncate(body * inertia * 32768.0f * stcc_float_reciprocal(denominator))
               : 0;
}
