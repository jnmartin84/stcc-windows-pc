#include "result_panel.h"
#include "race_step.h"
#include "broadcast_camera.h"
#include "course_configuration.h"
#include "fixed_point.h"
#include "game_error.h"
#include "model_owners.h"
#include "race_assets.h"
#include "race_hud_draw.h"
#include "race_notice.h"
#include "race_ranking.h"
#include "race_records.h"
#include "race_rules.h"
#include "race_vehicle_setup.h"
#include "race_view.h"
#include "replay.h"
#include "session_control.h"
#include "simulation_math.h"
#include "sound_events.h"
#include "track_guide.h"
#include "track_objects.h"
#include "vehicle_body.h"
#include <stddef.h>

static int result_ticks;

static void challenge_start(void);
static void challenge_run(void);
static void challenge_course_result(void);
static void challenge_finish(void);

/* Pylon stages are zero-based. The three races use courses 1 through 3. */
static void challenge_load(unsigned stage) {
    stcc_schedule.pylon_stage = stage;
    stcc_session.race_index = UINT32_MAX;
    stcc_race.course.laps = 1;
    stcc_race.cars[0].completed_laps = 0;
    stcc_race.cars[0].elapsed = 0;
    stcc_race.cars[0].lap_time = 0;
    stcc_session.positions[0] = 0;
    stcc_session.view[0].parked = false;
    stcc_prepare_race(stage + 1);
    stcc_load_qualifying_model();
    stcc_load_pylons(stage);

    stcc_session.race_index = stage;
    if (stage)
        stcc_begin_replay_course();
    else
        stcc_begin_replay_session();
    stcc_session.race_index = UINT32_MAX;
    stcc_race_step = challenge_start;
}

void stcc_start_challenge(void) {
    stcc_session.course_count = 3;
    for (unsigned i = 0; i < 3; ++i)
        stcc_session.course_times[i] = 0;
    stcc_session.total_times[0] = 0;
    challenge_load(0);
}

static void challenge_advance(void) {
    challenge_load(stcc_schedule.pylon_stage + 1);
}

static void challenge_start(void) {
    stcc_session.player_status[0] = STCC_DRIVER_INACTIVE;
    stcc_place_player(0, false, NULL);
    if (stcc_replaying())
        stcc_prepare_broadcast_camera();
    stcc_session.view[0].active = true;
    stcc_start_on_grid(challenge_run);
}

static void finish_stage(unsigned stage, StccRaceEntry *entry) {
    stcc_session.player_status[0] = STCC_DRIVER_FINISHING;
    uint32_t elapsed = stcc_finish_line_time(&stcc_grid.body[0].pose, entry->elapsed, 28);
    entry->lap_time = elapsed;

    /* The shipped courses have 150 pylons. The original perfect-run
     * exemption still tests for 300, so keep that threshold here. */
    uint32_t penalty = stcc_pylon_penalty();
    if (stcc_objects_remaining() == 300 && stcc_i32(elapsed) < (30 << 16))
        penalty = 0;

    /* Records use the unadjusted lap. The series includes penalties. */
    stcc_record_best_lap(elapsed);
    stcc_session.motion_override = false;
    entry->lap_time = elapsed + penalty;
    stcc_session.course_times[stage] = entry->lap_time;
    stcc_session.total_times[0] += entry->lap_time;

    stcc_end_replay_course();
    stcc_run.pause_allowed = false;
    stcc_park_camera(0);
    stcc_show_pylon_result(stage, elapsed, penalty);
    result_ticks = 150;
    stcc_race_step = challenge_course_result;
}

static void challenge_run(void) {
    static const int finish_sections[] = {328, 317, 313, 316};
    const unsigned stage = stcc_schedule.pylon_stage;
    if (stage >= sizeof finish_sections / sizeof finish_sections[0])
        stcc_fatal("Missing pylon stage finish section");

    StccRaceEntry *entry = &stcc_race.cars[0];
    stcc_session.race_ticks += 30;
    entry->elapsed += STCC_RACE_CLOCK_STEP;
    entry->lap_time = entry->elapsed;

    if (stcc_i16(stcc_grid.body[0].pose.progress) >= finish_sections[stage]) {
        finish_stage(stage, entry);
    } else if (stcc_i32(entry->elapsed) >= 0x0d2e22d0) {
        stcc_session.player_status[0] = STCC_DRIVER_INACTIVE;
        stcc_hide_race_view(0);
        stcc_clear_track_objects();
        stcc_session.phase = STCC_SESSION_EXIT_START;
        return;
    }

    stcc_update_race_notices(0);
    stcc_update_race_hud(0);
}

static void challenge_course_result(void) {
    stcc_update_player_result(0);
    if (result_ticks-- < 0) {
        stcc_session.player_status[0] = STCC_DRIVER_INACTIVE;
        if (stcc_schedule.pylon_stage + 1 >= stcc_session.course_count) {
            stcc_session.race_index = 3;
            result_ticks = 210;
            stcc_session.finish_time = stcc_session.total_times[0];
            stcc_collect_course_times();
            stcc_race_step = challenge_finish;
        } else
            stcc_race_step = challenge_advance;
    }
}

static void challenge_finish(void) {
    stcc_update_result_panel();
    if (result_ticks == 119)
        stcc_reset_sounds();
    if (result_ticks-- < 0) {
        stcc_session.player_status[0] = STCC_DRIVER_INACTIVE;
        stcc_hide_race_view(0);
        stcc_clear_track_objects();
        stcc_session.phase = STCC_SESSION_RESULTS_START;
    }
}
