#ifndef STCC_GAME_RACE_OPTIONS_H
#define STCC_GAME_RACE_OPTIONS_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "vehicle_tuning.h"
/* These numbers persist in profiles and replay descriptions. */
typedef enum StccGameMode {
    STCC_MODE_CHAMPIONSHIP = 0,
    STCC_MODE_PAIRED = 1,
    STCC_MODE_TIME_TRIAL = 2,
    STCC_MODE_GRAND_PRIX = 3,
    STCC_MODE_MIRROR_CHALLENGE = 4,
    STCC_MODE_PYLON_CHALLENGE = 5,
    STCC_MODE_REVERSE_CHALLENGE = 6,
    STCC_MODE_EXHIBITION = 7,
    STCC_MODE_RIVAL = 8
} StccGameMode;

static inline bool stcc_is_challenge(StccGameMode mode) {
    return mode >= STCC_MODE_MIRROR_CHALLENGE && mode <= STCC_MODE_REVERSE_CHALLENGE;
}

typedef enum StccGameSide {
    STCC_SIDE_ARCADE,
    STCC_SIDE_PC,
    STCC_SIDE_COUNT
} StccGameSide;

typedef struct StccRaceOptions {
    StccGameSide side;
    StccGameMode game_mode;
    uint8_t difficulty[STCC_SIDE_COUNT], lap_setting[STCC_SIDE_COUNT];
    uint8_t boost, damage, show_difference;
    uint8_t alternate_layout, alternate_camera, name_format;
    int8_t timezone;

    uint8_t preferred_car, selected_car, first_race;
    uint8_t course, course_variant, drafting, handicap;
    uint8_t trial_course, trial_variant, ghost, ghost_preference;
    uint8_t special_opponents, record_flags;

    /* Carried unchanged from STCC.DAT into the replay header. */
    uint8_t replay_adjustments[8];
} StccRaceOptions;

extern StccRaceOptions stcc_options;
void stcc_race_options_defaults(void);
StccGameSide stcc_active_side(void);

enum {
    STCC_GARAGE_SLOTS = 4
};

extern StccVehicleConfiguration stcc_garage[STCC_GARAGE_SLOTS];

void stcc_reset_race_options(void);
#endif
