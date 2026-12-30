#ifndef STCC_GAME_CAR_VARIANTS_H
#define STCC_GAME_CAR_VARIANTS_H

#include <stdint.h>

/* Selection order in replay descriptions and player entries. */
typedef enum StccCarModel {
    STCC_CAR_ALFA,
    STCC_CAR_MERCEDES,
    STCC_CAR_OPEL,
    STCC_CAR_SUPRA,
    STCC_CAR_CELICA,
    STCC_CAR_DELTA,
    STCC_CAR_ALFA_ALT,
    STCC_CAR_MERCEDES_ALT,
    STCC_CAR_OPEL_ALT,
    STCC_CAR_SUPRA_ALT,
    STCC_CAR_PROTO,
    STCC_CAR_PROTO_ALT,
    STCC_CAR_COUNT
} StccCarModel;

/* Body numbers in simulation, tuning and garage data. The lead car has
 * a body of its own and never appears in the selectable model list. */
typedef enum StccCarKind {
    STCC_KIND_ALFA,
    STCC_KIND_ALFA_ALT,
    STCC_KIND_MERCEDES,
    STCC_KIND_MERCEDES_ALT,
    STCC_KIND_OPEL,
    STCC_KIND_OPEL_ALT,
    STCC_KIND_SUPRA,
    STCC_KIND_SUPRA_ALT,
    STCC_KIND_LEAD,
    STCC_KIND_CELICA,
    STCC_KIND_DELTA,
    STCC_KIND_PROTO,
    STCC_KIND_PROTO_ALT,
    STCC_KIND_COUNT
} StccCarKind;

/* The first eight display values select a touring car by body. Replay
 * and camera records can also request the lead car or either player
 * livery, independently of the chassis used for physics. */
enum {
    STCC_TOURING_CARS = 4,
    STCC_DISPLAY_LEAD = STCC_KIND_LEAD,
    STCC_DISPLAY_PLAYER,
    STCC_DISPLAY_RIVAL
};

typedef struct StccCarVariant {
    uint8_t body, garage, paired_badge, driver_palette;
    const char *name;
} StccCarVariant;

extern const StccCarVariant stcc_car_variants[STCC_CAR_COUNT];

#endif
