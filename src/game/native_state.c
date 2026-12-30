#include "math_profile.h"
#include "cinematic.h"
#include "effect_nodes.h"
#include "vehicle_effects.h"
#include "track_objects.h"
#include "vehicle_learning.h"
#include "native_state.h"
#include "timer.h"
#include "race_session.h"
#include "race_progress.h"
#include "race_lifecycle.h"
#include "race_rules.h"
#include "race_notice.h"
#include "race_records.h"
#include "race_ranking.h"
#include "session_control.h"
#include "vehicle_contacts.h"
#include "menu.h"
#include "saved_car.h"
#include "game_settings.h"
#include "display.h"
#include "control_settings.h"
#include "race_result.h"
#include "race_hud_draw.h"
#include "replay_settings.h"

/* Keep the game's original 15-bit random sequence independent of libc. */
static _Thread_local uint32_t random_seed = 1;

uint32_t stcc_random(void) {
    random_seed = random_seed * 214013u + 2531011u;
    return (random_seed >> 16) & 0x7fffu;
}

void stcc_initialize_state(void) {
#ifndef STCC_FLOAT_MATH
    stcc_precision = STCC_STARTUP_PRECISION;
#endif
    random_seed = 1;
    stcc_clock_start();
    stcc_reset_race_session();
    stcc_reset_splits();
    stcc_reset_race_steps();
    stcc_reset_race_timing();
    stcc_reset_cinematics();
    stcc_effects_clear();
    stcc_vehicle_effects_initialize();
    stcc_release_track_objects();
    stcc_clear_race_notices();
    stcc_reset_learning();
    stcc_reset_race_records();
    stcc_reset_grid();
    stcc_session_reset();
    stcc_reset_vehicle_contacts();
    stcc_initialize_menu();
    stcc_reset_garage_editor();
    stcc_settings = (StccGameSettings){0};
    stcc_reset_display();
    stcc_controls = (StccControls){0};
    stcc_reset_results();
    stcc_reset_hud();
    stcc_playback = (StccPlayback){0};
}
