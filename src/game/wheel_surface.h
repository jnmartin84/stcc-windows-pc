#ifndef STCC_GAME_WHEEL_SURFACE_H
#define STCC_GAME_WHEEL_SURFACE_H

#include <stdint.h>

/* A course surface combines its grip material, a camera selector and
 * the result of the wheel's search for a supporting face. The recorded
 * scene format stores one such byte per wheel in front-to-rear order. */
enum {
    STCC_MATERIAL_MASK = 7,
    STCC_MATERIAL_PIT = 7,
    STCC_SURFACE_CLOSEUP = 8,
    STCC_SURFACE_CODE = STCC_MATERIAL_MASK | STCC_SURFACE_CLOSEUP,
    STCC_SURFACE_MISSING = 0x80
};

typedef struct StccWheelSurfaces {
    uint8_t wheel[4];
} StccWheelSurfaces;

#endif
