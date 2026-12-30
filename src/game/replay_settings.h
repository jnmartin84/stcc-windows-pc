#ifndef STCC_GAME_REPLAY_SETTINGS_H
#define STCC_GAME_REPLAY_SETTINGS_H
#include "vehicle_tuning.h"
#include "race_options.h"
#include "race_result.h"
#include <stdint.h>
#include <stddef.h>
typedef struct StccRacePreferences {
    uint8_t difficulty, laps, boost, damage;
} StccRacePreferences;

/* A file replay temporarily owns one side's race options and, when
 * present, its car tune. The input device itself stays live. */
typedef struct StccPlayback {
    bool active, has_tuning;
    uint8_t player;
    uint32_t controller;
    StccGameSide original_side;
    uint8_t trial_variant, ghost;
    StccRacePreferences preferences;
    StccVehicleConfiguration tuning;
} StccPlayback;

extern StccPlayback stcc_playback;
/* Recordings capture the active race. The dialog can edit the next one. */
StccRacePreferences stcc_live_preferences(StccGameSide side);
StccRacePreferences stcc_race_preferences(StccGameSide side);
void stcc_set_race_preferences(StccGameSide side, StccRacePreferences preferences);

/* These fields are stored in a replay alongside the recorded input.
 * The file codec handles the original column order and signed byte fields. */
typedef struct StccReplayInfo {
    StccGameMode mode;
    StccGameSide side;
    uint8_t flags, transmission, vehicle, course, modifier;
    StccRacePreferences preferences;
    uint8_t name[8];
    uint32_t time;
    uint8_t has_tuning;
    StccVehicleConfiguration tuning;
    uint8_t controller, recorded_vehicle, ghost, reserved[4], trial_variant;
    uint32_t sample_offset, result_sequence, result_sequence_status;
    uint32_t rank, rank_time;
    StccStandings standings;
    uint32_t result_phase, reserved_ticks, result_status;
} StccReplayInfo;

const StccVehicleConfiguration *stcc_selected_configuration(unsigned entity);
void stcc_enter_playback(const StccReplayInfo *info);
void stcc_restore_playback_settings(void);

#endif
