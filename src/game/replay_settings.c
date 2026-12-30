#include "race_ranking.h"
#include "fixed_point.h"
#include "menu.h"
#include "race_records.h"
#include "session_control.h"
#include "race_options.h"
#include "replay_settings.h"
#include "game_error.h"
#include "model_owners.h"
#include <string.h>
#include "replay.h"
#include "race_result.h"
#include "images.h"
#include "image_queue.h"

StccPlayback stcc_playback;

StccRacePreferences stcc_live_preferences(StccGameSide side) {
    return (StccRacePreferences){stcc_options.difficulty[side],
                                 stcc_options.lap_setting[side],
                                 stcc_options.boost,
                                 stcc_options.damage};
}

static void apply_preferences(StccGameSide side, StccRacePreferences preferences) {
    stcc_options.difficulty[side] = preferences.difficulty;
    stcc_options.lap_setting[side] = preferences.laps;
    if (side == STCC_SIDE_PC) {
        stcc_options.boost = preferences.boost;
        stcc_options.damage = preferences.damage;
    }
}

/* The options dialog edits the next race even during playback. */
StccRacePreferences stcc_race_preferences(StccGameSide side) {
    if (stcc_playback.active && side == stcc_options.side)
        return stcc_playback.preferences;
    return stcc_live_preferences(side);
}

void stcc_set_race_preferences(StccGameSide side, StccRacePreferences preferences) {
    if (stcc_playback.active && side == stcc_options.side)
        stcc_playback.preferences = preferences;
    else
        apply_preferences(side, preferences);
}

const StccVehicleConfiguration *stcc_selected_configuration(unsigned entity) {
    unsigned slot = stcc_session.saved_selection[stcc_local_player_index(entity)];
    if (slot == UINT8_MAX)
        return NULL;
    if (slot >= STCC_GARAGE_SLOTS)
        stcc_fatal("Selected car is outside the garage");

    if (stcc_playback.active && stcc_playback.has_tuning && stcc_playback.player == entity)
        return &stcc_playback.tuning;
    return &stcc_garage[slot];
}

void stcc_enter_playback(const StccReplayInfo *info) {
    unsigned player = stcc_local_player_index(stcc_grid.body[0].pose.entity);
    StccGameSide side = info->side;
    stcc_playback = (StccPlayback){
        .active = true,
        .player = player,
        .has_tuning = info->has_tuning != 0,
        .tuning = info->tuning,
        .controller = stcc_extend8(info->controller),
        .original_side = stcc_options.side,
        .trial_variant = stcc_options.trial_variant,
        .ghost = stcc_options.ghost,
        .preferences = stcc_live_preferences(side),
    };

    stcc_session.paired_active = false;
    stcc_session.replay_mode = STCC_REPLAY_PLAYBACK;
    stcc_result_ui.replay_used = 1;
    stcc_session.scene = STCC_SCENE_RACE;
    stcc_session.phase = STCC_SESSION_BEGIN;
    stcc_menu.page = STCC_PAGE_START_GAME;
    stcc_clear_backdrop();

    stcc_options.side = info->side;
    stcc_options.game_mode = info->mode;
    if (info->mode == STCC_MODE_TIME_TRIAL)
        stcc_options.trial_variant = info->trial_variant;
    apply_preferences(side, info->preferences);

    StccPlayerSelection *selection = &stcc_session.selection[0];
    selection->flags = stcc_extend8(info->flags);
    selection->transmission = stcc_extend8(info->transmission);
    selection->vehicle = stcc_extend8(info->vehicle);
    selection->course = stcc_extend8(info->course);
    stcc_session.race_modifier = stcc_extend8(info->modifier);
    stcc_session.saved_selection[player] = info->has_tuning ? 0 : UINT8_MAX;

    stcc_run.result_sequence = info->result_sequence;
    stcc_run.result_sequence_status = info->result_sequence_status;
    stcc_ranking.position = info->rank;
    stcc_ranking.time = info->rank_time;
    stcc_session.result_phase = info->result_phase;
    stcc_session.replay_reserved_ticks = info->reserved_ticks;
    stcc_session.result_status = info->result_status;
    stcc_result.standings = info->standings;

    stcc_options.ghost = info->ghost == 1;
    stcc_recordings[STCC_MAIN_RECORDING].cursor = 0;
    stcc_clear_images();
    stcc_reset_sprites();
    stcc_session.race_layout = info->mode == STCC_MODE_PAIRED       ? STCC_RACE_LAYOUT_PAIRED
                               : info->mode == STCC_MODE_TIME_TRIAL ? STCC_RACE_LAYOUT_TRIAL
                               : info->mode == STCC_MODE_GRAND_PRIX ? STCC_RACE_LAYOUT_GRAND_PRIX
                                                                    : STCC_RACE_LAYOUT_STANDARD;
    stcc_session.paused = false;
}

void stcc_restore_playback_settings(void) {
    if (!stcc_playback.active)
        return;

    stcc_result_ui.replay_used = false;
    stcc_end_lead_animation();
    apply_preferences(stcc_active_side(), stcc_playback.preferences);

    if (stcc_playback.has_tuning)
        stcc_session.saved_selection[stcc_playback.player] = UINT8_MAX;

    stcc_options.side = stcc_playback.original_side;
    stcc_options.ghost = stcc_playback.ghost;
    if (stcc_options.game_mode == STCC_MODE_TIME_TRIAL)
        stcc_options.trial_variant = stcc_playback.trial_variant;
    stcc_playback.active = 0;
}
