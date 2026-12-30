#ifndef STCC_GAME_MATH_PROFILE_H
#define STCC_GAME_MATH_PROFILE_H

#ifdef STCC_DREAMCAST
#define STCC_FLOAT_MATH 1
#include "dreamcast_math.h"
#else

/* The first rendered 3D scene changes the precision of subsequent
 * simulation steps, including later races. Both use round-to-nearest. */
typedef enum StccPrecision {
    STCC_STARTUP_PRECISION = 53,
    STCC_GAME_PRECISION = 64
} StccPrecision;

extern StccPrecision stcc_precision;
#endif

#endif
