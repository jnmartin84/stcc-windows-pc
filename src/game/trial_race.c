#include "vehicle_recovery.h"
#include "result_panel.h"
#include "race_step.h"
#include "broadcast_camera.h"
#include "course_configuration.h"
#include "devices.h"
#include "fixed_point.h"
#include "image_queue.h"
#include "model_owners.h"
#include "player_input.h"
#include "race_assets.h"
#include "race_hud_draw.h"
#include "race_notice.h"
#include "race_options.h"
#include "race_ranking.h"
#include "race_records.h"
#include "race_result.h"
#include "race_rules.h"
#include "race_vehicle_setup.h"
#include "race_view.h"
#include "render.h"
#include "replay.h"
#include "session_control.h"
#include "simulation_math.h"
#include "sound_bank.h"
#include "sound_events.h"
#include "vehicle_contacts.h"

static unsigned load_delay;
static int result_ticks;

static void trial_race_run(void);
static void single_race_load(void);
static void single_race_run(void);

void stcc_start_trial(void) {
    stcc_reset_trial_records();
    stcc_timing.endless_laps = 0;
    if (stcc_options.game_mode == STCC_MODE_TIME_TRIAL)
        stcc_race_stats.special_best = stcc_current_trial()->lap.time;

    stcc_session.race_index = 0;
    stcc_session.race_ticks = 0;
    stcc_session.total_times[1] = 0;
    stcc_session.total_times[0] = 0;
    stcc_session.finish_time = STCC_NO_TIME;
    stcc_session.view[1].parked = false;
    stcc_session.view[0].parked = false;
    if (stcc_options.game_mode == STCC_MODE_TIME_TRIAL) {
        stcc_session.positions[1] = 0;
        stcc_session.positions[0] = 0;
        if (stcc_options.ghost && stcc_i32(stcc_session.selection[1].vehicle) >= 0)
            stcc_race.setup.capacity += 1;
    }
    stcc_reset_race_rules(stcc_race.setup.capacity);
    stcc_grant_starting_time();
    const StccCourseStage *stage = stcc_course_stage(0);
    stcc_prepare_race(stage->course);
    stcc_start_rolling(trial_race_run);
}

static void update_timeout(void) {
    stcc_update_result_panel();
    if (result_ticks-- < 0) {
        stcc_hide_race_view(0);
        stcc_session.player_status[0] = STCC_DRIVER_INACTIVE;
        stcc_session.phase = STCC_SESSION_RESULTS_START;
    }
    stcc_stop_steering_force(0);
}

static void trial_race_expired(void) {
    stcc_run.pause_allowed = false;
    stcc_end_replay_course();
    stcc_begin_timeout_panel();
    result_ticks = 90;
    stcc_race_step = update_timeout;
    update_timeout();
}

static void wait_for_trophy(void) {
    stcc_queue_image(4, 0, 0);
    if (stcc_player_inputs[0].pressed & STCC_MENU_CONFIRM) {
        stcc_session.phase = STCC_SESSION_RESULTS_START;
        stcc_set_presentation(false);
    }
    stcc_stop_steering_force(0);
}

static void show_exhibition_trophy(void) {
    stcc_show_final_trophy();
    stcc_stop_all_sounds();
    stcc_trigger_sound(126);
    stcc_race_step = wait_for_trophy;
    stcc_stop_steering_force(0);
}

static void complete_race(void) {
    StccGameMode mode = stcc_options.game_mode;
    stcc_hide_race_view(0);
    if (mode == STCC_MODE_EXHIBITION && !stcc_session.positions[0] &&
        stcc_progression.pc_progress < 2) {
        stcc_progression.pc_progress = 2;
        stcc_set_presentation(false);
        stcc_race_step = show_exhibition_trophy;
        return;
    }

    if (mode == STCC_MODE_TIME_TRIAL && !stcc_options.trial_variant) {
        stcc_capture_trial_setup();
        if (stcc_options.ghost)
            stcc_restore_replay_car();
    }
    if (mode == STCC_MODE_GRAND_PRIX && stcc_progression.arcade_progress < 2)
        stcc_progression.arcade_progress = 2;

    if (mode != STCC_MODE_GRAND_PRIX && mode != STCC_MODE_REVERSE_CHALLENGE)
        stcc_session.player_status[1] = STCC_DRIVER_INACTIVE;
    stcc_session.player_status[0] = STCC_DRIVER_INACTIVE;
    stcc_session.phase = STCC_SESSION_RESULTS_START;
}

static void update_finish(void) {
    stcc_update_player_result(0);
    if (result_ticks-- < 0)
        complete_race();
    stcc_stop_steering_force(0);
}

static void begin_finish(void) {
    stcc_run.pause_allowed = false;
    stcc_end_replay_course();
    unsigned course = stcc_course_index(stcc_session.race_index);
    stcc_show_race_result(0, stcc_session.course_times[course], stcc_session.selection[0].course);
    stcc_park_camera(0);
    stcc_session.finish_time = stcc_session.total_times[0];
    result_ticks = 90;
    stcc_race_step = update_finish;
    stcc_stop_steering_force(0);
}

static void advance_clock(void) {
    if (stcc_i32(stcc_session.race_ticks) > 0)
        --stcc_session.race_ticks;
}

static void check_finish(void) {
    if (stcc_i32(stcc_session.race_ticks) <= 0) {
        stcc_race_step = trial_race_expired;
    } else if (stcc_advance_race_clock(0)) {
        unsigned index = stcc_course_index(stcc_session.race_index);
        stcc_session.total_times[0] += stcc_session.course_times[index];
        stcc_race_step = begin_finish;
    }
}

static void trial_race_run(void) {
    if (stcc_options.game_mode != STCC_MODE_TIME_TRIAL) {
        stcc_update_race_contacts();
        stcc_session.positions[0] = stcc_grid.rank[0];
        advance_clock();
    }
    stcc_update_race_hud(0);
    check_finish();
    stcc_update_race_notices(0);
}

/* The single-race countdown selects its own music before the start. */
void stcc_start_single_race(void) {
    const StccCourseStage *stage = stcc_course_stage(0);
    uint32_t count = stcc_race.setup.capacity;
    stcc_session.finish_time = STCC_NO_TIME;
    stcc_session.view[0].parked = false;
    stcc_session.race_index = 0;
    stcc_session.race_ticks = 0;
    stcc_session.total_times[0] = 0;
    stcc_session.positions[0] = count - 1;
    stcc_reset_race_rules(count);
    stcc_grant_starting_time();
    stcc_prepare_race(stage->course);
    load_delay = 30;
    stcc_race_step = single_race_load;
    stcc_select_driver_palette(stcc_session.selection[0].vehicle);
}

static void single_race_load(void) {
    if (load_delay) {
        --load_delay;
        return;
    }

    stcc_session.player_status[0] = STCC_DRIVER_INACTIVE;
    stcc_begin_replay_session();
    stcc_initialize_race_field();
    stcc_place_player(0, false, NULL);
    stcc_place_opponents(false);
    if (stcc_use_broadcast_camera())
        stcc_prepare_broadcast_camera();
    stcc_start_on_grid(single_race_run);
}

static void single_race_run(void) {
    stcc_update_race_contacts();
    stcc_session.positions[0] = stcc_grid.rank[0];
    stcc_update_race_hud(0);
    /* The HUD on standing starts shows the clock before it advances. */
    advance_clock();
    check_finish();
    if (!stcc_session.motion_override) {
        stcc_update_race_notices(0);
        if (stcc_i32(stcc_race.cars[0].completed_laps) < stcc_i32(stcc_race.course.laps - 1))
            stcc_schedule_recovery();
    }
}
