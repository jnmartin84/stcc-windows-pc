#ifndef STCC_GAME_COLLISION_NUMERIC_H
#define STCC_GAME_COLLISION_NUMERIC_H
#include "simulation_math.h"

uint32_t stcc_collision_factor(uint32_t lever, uint32_t stiffness, uint32_t mass);

void stcc_collision_inverse_mass(uint32_t mass, uint32_t *retained, uint32_t *stored);

/* The desktop collision code uses rounded binary32 distances and deltas
 * at specific points between high-precision operations. The SH-4 already
 * works in binary32, so all three products use the same fast reciprocal. */
#ifdef STCC_FLOAT_MATH
static inline uint32_t stcc_contact_distance(uint32_t x, uint32_t z) {
    float root = stcc_float_root(
        stcc_float_length_squared(stcc_float_signed(x), 0.0f, stcc_float_signed(z)));
    return root >= 2147483648.0f ? 0x80000000u : stcc_float_truncate(root);
}

static inline uint32_t stcc_contact_interpolate(uint32_t gap, uint32_t value, uint32_t delta) {
    return stcc_product_ratio(gap, value, delta);
}

static inline uint32_t stcc_contact_penetration(uint32_t gap, uint32_t distance, uint32_t delta) {
    return stcc_product_ratio(gap, distance, delta);
}

static inline uint32_t stcc_contact_normal(uint32_t delta, uint32_t distance) {
    return stcc_q16_ratio(delta, distance);
}
#else
uint32_t stcc_contact_distance(uint32_t x, uint32_t z);
uint32_t stcc_contact_interpolate(uint32_t gap, uint32_t value, uint32_t delta);
uint32_t stcc_contact_penetration(uint32_t gap, uint32_t distance, uint32_t delta);
uint32_t stcc_contact_normal(uint32_t delta, uint32_t distance);
#endif

#endif
