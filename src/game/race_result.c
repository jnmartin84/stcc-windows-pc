#include "render.h"
#include "player_input.h"
#include "display.h"
#include "vehicle_learning.h"
#include "session_control.h"
#include "race_options.h"
#include "sound_events.h"
#include "race_result.h"
#include "race_records.h"
#include "name_entry.h"
#include "ranking_screen.h"
#include "replay_files.h"
#include "vehicle_pose.h"
#include "car_selection.h"
#include "selection_assets.h"
#include "image_queue.h"
#include <string.h>

StccRaceResult stcc_result;
StccNameEntry stcc_name_entry;
StccResultDisplay stcc_result_ui;

void stcc_reset_results(void) {
    stcc_result = (StccRaceResult){0};
    stcc_name_entry = (StccNameEntry){0};
    stcc_result_ui = (StccResultDisplay){0};
    stcc_ranking_screen_reset();
    stcc_reset_replay_files();
    stcc_preview_car = (StccVehiclePose){0};
}

static void choose_trophy(void) {
    int arcade = stcc_progression.arcade_progress;
    int pc = stcc_progression.pc_progress;
    if (arcade != 3 && pc != 3) {
        stcc_run.result_sequence = STCC_RESULT_RESET;
        return;
    }

    stcc_result_ui.trophy = arcade < 3 ? 2 : pc < 3 ? 1 : 0;
    stcc_load_trophy(stcc_result_ui.trophy);
    if (arcade >= 3)
        stcc_progression.arcade_progress = 4;
    if (pc >= 3)
        stcc_progression.pc_progress = 4;
    stcc_trigger_sound(126);
    stcc_run.result_sequence = STCC_RESULT_TROPHY;
}

void stcc_show_final_trophy(void) {
    stcc_leave_race_display();
    stcc_result_ui.trophy = 4;
    stcc_load_trophy(stcc_result_ui.trophy);
    stcc_save_learning_file();
}

static void begin_standings(void) {
    if (!stcc_replaying())
        stcc_capture_standings(&stcc_result.standings);

    stcc_session.result_phase = STCC_RANKING_BEGIN;
    stcc_update_ranking_screen();
}

static void advance_results(void) {
    switch (stcc_run.result_sequence) {
    case STCC_RESULT_TROPHIES:
        choose_trophy();
        break;
    case STCC_RESULT_TROPHY:
        if (stcc_player_inputs[0].pressed & STCC_MENU_CONFIRM) {
            bool both = stcc_completed_both_sides();
            stcc_run.result_sequence = both ? STCC_RESULT_BONUS_START : STCC_RESULT_HIDE_TROPHY;
        }
        stcc_queue_image((int32_t)stcc_result_ui.trophy, 0, 0);
        break;
    case STCC_RESULT_BONUS_START:
        stcc_result_ui.trophy = 3;
        stcc_load_trophy(stcc_result_ui.trophy);
        stcc_run.result_sequence = STCC_RESULT_BONUS;
        break;
    case STCC_RESULT_BONUS:
        if (stcc_player_inputs[0].pressed & STCC_MENU_CONFIRM)
            stcc_run.result_sequence = STCC_RESULT_HIDE_TROPHY;
        stcc_queue_image((int32_t)stcc_result_ui.trophy, 0, 0);
        break;
    case STCC_RESULT_HIDE_TROPHY:
        stcc_set_presentation(false);
        stcc_run.result_sequence = STCC_RESULT_RESET;
        break;

    case STCC_RESULT_RESET:
        stcc_result_ui.record_variant = stcc_session.race_modifier != 0;
        stcc_run.result_sequence_status = STCC_RESULT_IDLE;
        stcc_run.result_sequence = STCC_RESULT_RANK;
        break;
    case STCC_RESULT_RANK:
        stcc_insert_ranking();
        stcc_run.result_sequence = STCC_RESULT_CHECK_NAME;
        break;
    case STCC_RESULT_CHECK_NAME:
        stcc_run.result_sequence =
            stcc_needs_record_name() ? STCC_RESULT_NAME_START : STCC_RESULT_SAVE_NAME;
        break;
    case STCC_RESULT_NAME_START:
        stcc_begin_name_entry();
        stcc_run.result_sequence = STCC_RESULT_NAME;
        break;
    case STCC_RESULT_NAME:
        if (stcc_update_name_entry())
            stcc_run.result_sequence = STCC_RESULT_SAVE_NAME;
        break;
    case STCC_RESULT_SAVE_NAME:
        stcc_store_record_name();
        stcc_run.result_sequence = STCC_RESULT_STANDINGS_START;
        break;

    case STCC_RESULT_STANDINGS_START:
        begin_standings();
        stcc_run.result_sequence = STCC_RESULT_STANDINGS;
        break;
    case STCC_RESULT_STANDINGS:
        stcc_update_ranking_screen();
        if (stcc_session.result_status == STCC_RESULT_COMPLETE)
            stcc_run.result_sequence = STCC_RESULT_FINISHED;
        break;
    case STCC_RESULT_FINISHED:
        stcc_run.result_sequence_status = STCC_RESULT_COMPLETE;
        break;
    default:
        stcc_run.result_sequence = STCC_RESULT_TROPHIES;
        break;
    }
}

void stcc_begin_results(uint32_t time) {
    stcc_run.result_sequence = STCC_RESULT_TROPHIES;
    stcc_ranking.time = time;
    stcc_update_results();
}

bool stcc_update_results(void) {
    if (stcc_session.paired_active || stcc_options.game_mode == STCC_MODE_RIVAL)
        stcc_update_paired_results();
    else
        advance_results();
    return stcc_run.result_sequence_status == STCC_RESULT_COMPLETE;
}
