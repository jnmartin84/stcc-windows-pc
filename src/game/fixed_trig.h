#ifndef STCC_GAME_FIXED_TRIG_H
#define STCC_GAME_FIXED_TRIG_H
#include <stdint.h>
/* Q16 radians. Scale is applied before the final truncation. */
uint32_t stcc_scaled_sin(uint32_t angle, uint32_t scale);
uint32_t stcc_scaled_cos(uint32_t angle, uint32_t scale);
uint32_t stcc_panorama_column(uint32_t x, uint32_t z);
uint32_t stcc_q16_atan2(uint32_t y, uint32_t x);

static inline uint32_t stcc_q16_sin(uint32_t angle) {
    return stcc_scaled_sin(angle, 0x10000);
}

static inline uint32_t stcc_q16_cos(uint32_t angle) {
    return stcc_scaled_cos(angle, 0x10000);
}

/* Rotation matrices use a full turn of 65536 units. Both outputs are Q16. */
void stcc_turn_sincos(uint32_t angle, uint32_t *sine, uint32_t *cosine);

#endif
