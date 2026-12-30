#include "car_variants.h"
#include "session_control.h"
#include "replay.h"
#include "replay_settings.h"
#include "race_options.h"
#include "model_owners.h"
#include "render.h"

void stcc_start_replay_scene(void) {
    stcc_set_presentation(false);
    stcc_prepare_frontend_models();
    stcc_session.replay_mode = stcc_replaying() ? STCC_REPLAY_PLAYBACK : STCC_REPLAY_OFF;
    stcc_prepare_recording();
    stcc_run.pause_allowed = false;
    stcc_session.phase = STCC_SESSION_LOAD;
}

void stcc_begin_replay_session(void) {
    if (stcc_session.replay_mode == STCC_REPLAY_PLAYBACK) {
        stcc_recordings[STCC_MAIN_RECORDING].cursor = 0;
        if (!stcc_recordings[STCC_MAIN_RECORDING].length) {
            stcc_restore_playback_settings();
            stcc_session.replay_mode = STCC_REPLAY_OFF;
            return;
        }
    } else if (stcc_session.replay_mode == STCC_REPLAY_RECORD) {
        uint32_t capacity =
            stcc_options.game_mode == STCC_MODE_TIME_TRIAL ? STCC_TRIAL_SAMPLES : STCC_RACE_SAMPLES;
        stcc_reset_recording(STCC_MAIN_RECORDING, capacity);
    }

    if (stcc_options.game_mode == STCC_MODE_TIME_TRIAL && stcc_options.ghost) {
        stcc_recordings[STCC_GHOST_RECORDING].cursor = 0;
        if (!stcc_recordings[STCC_GHOST_RECORDING].length)
            stcc_options.ghost = 0;
    }

    stcc_begin_replay_course();
}

void stcc_restore_replay_car(void) {
    unsigned car = stcc_session.restore_touring_car;
    if (car < STCC_TOURING_CARS)
        stcc_reload_car_model(car);
    stcc_session.restore_touring_car = STCC_CAR_COUNT;
}
