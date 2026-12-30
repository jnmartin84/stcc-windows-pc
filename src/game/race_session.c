#include "asset_path.h"
#include "file_bytes.h"
#include "car_variants.h"
#include "geometry_view.h"
#include "race_session.h"
#include "car_selection.h"
#include "configuration.h"
#include "display.h"
#include "effect_nodes.h"
#include "effect_types.h"
#include "fixed_point.h"
#include "game_error.h"
#include "ghost_files.h"
#include "matrix.h"
#include "model_geometry.h"
#include "model_owners.h"
#include "model_resource.h"
#include "motion_resource.h"
#include "player_input.h"
#include "race_lifecycle.h"
#include "race_options.h"
#include "race_result.h"
#include "race_rules.h"
#include "race_update.h"
#include "render.h"
#include "replay.h"
#include "replay_settings.h"
#include "scene_frame.h"
#include "session_control.h"
#include "sky.h"
#include "sound_events.h"
#include "timer.h"
#include "race_vehicle_setup.h"
#include <string.h>

static unsigned return_frame, return_ticks;

/* Each displayed pose stores three little-endian signed coordinates.
 * The remaining translation and rotation components are always zero. */
typedef struct SelectionReturnPose {
    uint8_t x[2], z[2], yaw[2];
} SelectionReturnPose;

enum { RETURN_FRAMES = 76 };
static SelectionReturnPose return_poses[RETURN_FRAMES][8];

void stcc_reset_race_session(void) {
    return_frame = 0;
    stcc_reset_car_selection();
    stcc_reset_race_choices();
}

static void refresh_trial_ghosts(void) {
    if (!stcc_race.setup.ghost_list_initialized) {
        stcc_reset_recording(STCC_GHOST_RECORDING, STCC_TRIAL_SAMPLES);
        memset(stcc_session.ghost_available, 0, sizeof stcc_session.ghost_available);
        stcc_race.setup.ghost_list_initialized = true;
    }

    for (unsigned course = 0; course < 5; ++course)
        stcc_session.ghost_available[course] = stcc_load_ghost(STCC_MAIN_RECORDING, course);
}

static void begin_selection(void) {
    stcc_session.race_entered = true;
    stcc_session.interactive = true;
    stcc_prepare_frontend_models();
    stcc_reset_sounds();
    StccGameMode mode = stcc_options.game_mode;
    if (mode == STCC_MODE_RIVAL)
        stcc_session.paired_active = true;
    if (stcc_session.replay_mode != STCC_REPLAY_PLAYBACK) {
        if (mode == STCC_MODE_TIME_TRIAL)
            refresh_trial_ghosts();
        else if (!stcc_session.paired_active) {
            stcc_load_selection_models();
        }
        stcc_session.race_layout = STCC_RACE_LAYOUT_STANDARD;
    }
    stcc_set_view_scale(STCC_DEFAULT_FOCAL_LENGTH);
    for (unsigned player = 0; player < 2; ++player) {
        StccPlayerSelection *entry = &stcc_session.selection[player];
        entry->flags = stcc_run.update_count & 7u;
    }
    stcc_selection.step = STCC_SELECT_BEGIN;
    stcc_session.phase = STCC_SESSION_SELECT;
}

static void update_selection(void) {
    if (stcc_session.paired_active) {
        stcc_update_race_choices(false);
        if (stcc_session.scene == STCC_SCENE_TITLE)
            stcc_session.local_player_count = 1;
    } else {
        stcc_prepare_recording();
        if (stcc_session.replay_mode == STCC_REPLAY_PLAYBACK)
            stcc_selection.step = STCC_SELECT_FINISHED;
        else if (stcc_options.game_mode == STCC_MODE_TIME_TRIAL)
            stcc_update_race_choices(true);
        else
            stcc_update_car_selection();
    }

    if (stcc_selection.step != STCC_SELECT_FINISHED)
        return;

    if (stcc_options.game_mode == STCC_MODE_RIVAL)
        stcc_session.paired_active = false;
    if (stcc_options.game_mode == STCC_MODE_TIME_TRIAL && stcc_options.ghost) {
        uint32_t previous = stcc_recordings[STCC_GHOST_RECORDING].course;
        if (stcc_load_ghost(STCC_GHOST_RECORDING, stcc_session.selection[0].course) &&
            previous != stcc_session.selection[0].course && previous <= INT32_MAX)
            stcc_session.ghost_available[stcc_course_index(previous)] = false;
    }
    stcc_reset_sounds();
    stcc_set_presentation(false);
    stcc_assign_grid_slots();
    stcc_session.qualifying_time = 0;
    unsigned players = stcc_session.paired_active ? 2 : 1;
    for (unsigned player = 0; player < players; ++player) {
        const StccPlayerSelection *entry = &stcc_session.selection[player];
        stcc_session.entrants[player] =
            (StccEntryCar){.transmission = entry->transmission, .vehicle = entry->vehicle};
    }
    stcc_session.phase = STCC_SESSION_SELECTED;
}

/* Race results, replay completion and the eight-part record display. */
static void start_results(void) {
    stcc_release_replay_checkpoint();
    stcc_leave_race_display();
    if (stcc_options.game_mode == STCC_MODE_TIME_TRIAL &&
        stcc_session.selection[1].vehicle == STCC_CAR_PROTO &&
        stcc_session.selection[0].vehicle != STCC_CAR_PROTO) {
        stcc_load_selected_car(stcc_session.selection[0].vehicle);
    }
    stcc_begin_results(stcc_session.finish_time);
    if (stcc_options.game_mode == STCC_MODE_MIRROR_CHALLENGE) {
        stcc_scene.view_flip = 0;
        stcc_timing.flipped = false;
    }
    stcc_session.phase = STCC_SESSION_RESULTS;
}

static void update_results(void) {
    if (stcc_update_results() && stcc_session.paired_active)
        stcc_session.phase = STCC_SESSION_BEGIN;

#ifdef STCC_DREAMCAST
    /* Save after record entry and before the next selection or race. */
    if (stcc_session.phase != STCC_SESSION_RESULTS && !stcc_playback.active)
        stcc_save_profile();
#endif

    if (stcc_session.phase != STCC_SESSION_EXIT_START)
        return;
    if (stcc_playback.active) {
        stcc_end_lead_animation();
        stcc_run.pause_allowed = false;
        if (stcc_options.game_mode == STCC_MODE_TIME_TRIAL && !stcc_options.trial_variant &&
            stcc_replaying())
            stcc_save_trial_ghost();
        stcc_restore_playback_settings();
        stcc_exit_to_title();
        stcc_run.title_returned = 1;
        stcc_session.return_to_menu = true;
    } else if (stcc_options.game_mode == STCC_MODE_TIME_TRIAL) {
        if (!stcc_options.trial_variant)
            stcc_save_trial_ghost();
        stcc_session.phase = STCC_SESSION_BEGIN;
    }
}

static void reset_return_display(void) {
    if (!stcc_read_binary("RETURN.BIN", return_poses, sizeof return_poses))
        stcc_fatal("Cannot read RETURN.BIN. Run tools/prepare.py again.");

    return_frame = 0;
    if (stcc_options.game_mode == STCC_MODE_MIRROR_CHALLENGE) {
        stcc_scene.view_flip = 0;
        stcc_timing.flipped = false;
    }
}

/* The final pose stays on screen until the next scene starts. */
static bool animate_return_display(void) {
    static const unsigned headers[8] = {20, 18, 21, 19, 22, 24, 19, 23};
    StccModelResource *resource = stcc_models.frontend;
    if (!resource || resource->header_count <= 24)
        stcc_fatal("Missing model for the record display");

    stcc_scene.view_mode = STCC_LAYOUT_FULL;
    stcc_apply_view_scale();
    stcc_geometry_set_focal_length(STCC_DEFAULT_FOCAL_LENGTH);
    stcc_push_matrix();
    for (unsigned i = 0; i < 8; ++i) {
        const SelectionReturnPose *stored = &return_poses[return_frame][i];
        StccMotionPose pose = {
            .translation = {stcc_read_le_s16(stored->x), 0, stcc_read_le_s16(stored->z)},
            .rotation = {0, stcc_read_le_s16(stored->yaw), 0}};
        stcc_scene_identity();
        stcc_apply_pose(&pose, 0);
        stcc_submit_model(resource, headers[i], STCC_MESH_OBJECT);
    }
    stcc_pop_matrix();
    if (return_frame == RETURN_FRAMES - 1)
        return true;
    ++return_frame;
    return false;
}

static void finish_return(void) {
    stcc_race.participant_count = 0;
    bool select_again = stcc_options.game_mode == STCC_MODE_TIME_TRIAL ||
                        stcc_options.game_mode == STCC_MODE_PAIRED ||
                        stcc_options.game_mode == STCC_MODE_RIVAL;
    stcc_session.scene = select_again ? STCC_SCENE_RACE : STCC_SCENE_TITLE;
    stcc_session.phase = STCC_SESSION_BEGIN;
    stcc_black_backdrop(0);
    stcc_set_frame_skip_limit(1);
    stcc_set_presentation(false);
    stcc_reset_sounds();
    stcc_session.return_to_menu = true;
}

void stcc_update_race_session(void) {
    StccSessionPhase phase = stcc_session.phase;
    stcc_set_frame_skip_limit(phase == STCC_SESSION_LOAD || phase == STCC_SESSION_DRIVE);
    switch (phase) {
    case STCC_SESSION_BEGIN:
        begin_selection();
        break;
    case STCC_SESSION_SELECT:
        update_selection();
        break;
    case STCC_SESSION_SELECTED:
        stcc_session.phase = STCC_SESSION_LOAD;
        break;
    case STCC_SESSION_LOAD:
        stcc_initialize_race();
        break;
    case STCC_SESSION_DRIVE:
        stcc_update_race();
        break;
    case STCC_SESSION_RESULTS_START:
        start_results();
        break;
    case STCC_SESSION_RESULTS:
        update_results();
        break;
    case STCC_SESSION_EXIT_START:
        stcc_reset_sounds();
        stcc_set_presentation(false);
        stcc_wait_menu_ticks(2);
        stcc_session.phase = STCC_SESSION_EXIT_MUTE;
        break;
    case STCC_SESSION_EXIT_MUTE:
        stcc_reset_sounds();
        stcc_session.phase = STCC_SESSION_EXIT_MODELS;
        break;
    case STCC_SESSION_EXIT_MODELS:
        stcc_prepare_frontend_models();
        stcc_set_presentation(true);
        reset_return_display();
        stcc_session.phase = STCC_SESSION_EXIT_INTRO;
        break;
    case STCC_SESSION_EXIT_INTRO:
        stcc_trigger_sound(49);
        stcc_black_backdrop(1);
        stcc_set_frame_skip_limit(4);
        stcc_set_presentation(true);
        return_ticks = 15;
        stcc_session.phase = STCC_SESSION_EXIT_WAIT;
        break;
    case STCC_SESSION_EXIT_WAIT:
        if (--return_ticks == 0)
            stcc_session.phase = STCC_SESSION_EXIT_POSE;
        break;
    case STCC_SESSION_EXIT_POSE:
        return_ticks = 30;
        stcc_session.phase = STCC_SESSION_EXIT_ANIMATE;
        break;
    case STCC_SESSION_EXIT_ANIMATE:
        if (animate_return_display()) {
            if (return_ticks)
                --return_ticks;
            else
                finish_return();
        }
        break;
    default:
        stcc_fatal("Unknown offline race session phase");
    }
}
