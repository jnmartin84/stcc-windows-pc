#include "car_variants.h"
#include "vehicle_recovery.h"
#include "geometry_view.h"
#include "result_panel.h"
#include "race_step.h"
#include "broadcast_camera.h"
#include "cinematic.h"
#include "course_configuration.h"
#include "devices.h"
#include "ending_scroll.h"
#include "fixed_point.h"
#include "game_error.h"
#include "menu_scores.h"
#include "model_owners.h"
#include "motion_resource.h"
#include "podium.h"
#include "race_assets.h"
#include "race_camera.h"
#include "race_hud_draw.h"
#include "race_notice.h"
#include "race_options.h"
#include "race_ranking.h"
#include "race_records.h"
#include "race_resources.h"
#include "race_rules.h"
#include "race_vehicle_setup.h"
#include "race_view.h"
#include "render.h"
#include "replay.h"
#include "session_control.h"
#include "simulation_math.h"
#include "sound_events.h"
#include "starting_path.h"
#include "timer.h"
#include "vehicle_body.h"
#include "vehicle_contacts.h"
#include "vehicle_learning.h"
#include "vehicle_pose.h"
#include <stddef.h>
#include <stdbool.h>

static void prepare_qualifying_car(void);
static void drive_qualifying_lap(void);
static void qualifying_result(void);
static void show_qualifying_scores(void);
static void qualifying_return(void);
static void championship_select(void);
static void championship_load(void);
static void championship_result(void);
static void championship_standings(void);
static void show_championship_result(void);
static void advance_race_index(void);
static void complete_championship(void);
static void show_championship_timeout(void);
static void update_podium(void);
static void championship_advance(void);
static void championship_return(void);
static void championship_ending(void);
static void championship_timeout(void);

/* Timers belong to one active screen. Some screens include the tick at zero
 * and others also include the following tick. */
static int championship_ticks;
static unsigned finish_delay;

static const uint32_t qualifying_ticks[] = {1350, 1200, 1050, 900};

void stcc_start_qualifying(void) {
    const StccRaceOptions *options = &stcc_options;
    stcc_schedule.changing = false;
    stcc_race.course.start_section = STCC_QUALIFYING_START;
    stcc_session.race_index = UINT32_MAX;

    unsigned difficulty = options->difficulty[stcc_active_side()] & 3u;
    stcc_session.race_ticks = stcc_course_ticks(qualifying_ticks[difficulty]);

    stcc_race.course.laps = 1;
    stcc_race.cars[0].completed_laps = 0;
    stcc_race.cars[0].elapsed = 0;
    stcc_race.cars[0].lap_time = 0;
    stcc_session.total_times[0] = 0;
    stcc_session.positions[0] = 0;
    stcc_session.view[0].parked = false;
    stcc_prepare_race(0);
    stcc_race_step = prepare_qualifying_car;
}

static void prepare_qualifying_car(void) {
    stcc_session.player_status[0] = STCC_DRIVER_INACTIVE;
    stcc_begin_replay_session();
    stcc_place_player(0, false, NULL);
    if (stcc_use_broadcast_camera())
        stcc_prepare_broadcast_camera();
    stcc_start_on_grid(drive_qualifying_lap);
}

static void drive_qualifying_lap(void) {
    StccRaceEntry *entry = &stcc_race.cars[0];
    const StccVehiclePose *driver = &stcc_grid.body[0].pose;

    entry->elapsed += STCC_RACE_CLOCK_STEP;
    entry->lap_time = entry->elapsed;
    if (stcc_i16(driver->progress) >= 328) {
        if (driver->kind == STCC_KIND_PROTO)
            stcc_finish_learning_lap(0);
        entry->lap_time = stcc_finish_line_time(driver, entry->elapsed, 28);
        stcc_session.qualifying_time = entry->lap_time;
        stcc_record_best_lap(entry->lap_time);
        stcc_session.motion_override = false;
        stcc_race_step = qualifying_result;
    } else if (stcc_i32(stcc_session.race_ticks--) < 0) {
        /* The driver still gets one update at zero. */
        stcc_session.qualifying_time = STCC_UNFINISHED_TIME;
        stcc_session.motion_override = false;
        stcc_race_step = qualifying_result;
    }

    stcc_update_race_notices(0);
    stcc_update_race_hud(0);
}

/* Ending playback can restore the session. Use the restored laps and clock
 * for the finish checks on the same tick. */
static void drive_championship_race(void) {
    stcc_update_race_contacts();
    stcc_session.positions[0] = stcc_grid.rank[0];
    if (stcc_session.championship_ending) {
        if (!stcc_update_credits()) {
            stcc_run.input_delay = 0;
            stcc_session.player_status[0] = STCC_DRIVER_INACTIVE;
            stcc_session.championship_ending = false;
            stcc_reset_sounds();
            stcc_finish_credits_replay();
            stcc_race_step = championship_return;
        }
    } else {
        stcc_update_race_hud(0);
        if (stcc_i32(stcc_session.race_ticks) > 0)
            --stcc_session.race_ticks;
    }

    if (stcc_i32(stcc_session.race_ticks) <= 0) {
        stcc_race_step = championship_timeout;
    } else if (stcc_advance_race_clock(0)) {
        unsigned course = stcc_course_index(stcc_session.race_index);
        stcc_session.total_times[0] += stcc_session.course_times[course];
        stcc_race_step = championship_result;
    }

    if (!stcc_session.motion_override) {
        if (!stcc_session.championship_ending)
            stcc_update_race_notices(0);
        if (stcc_i32(stcc_race.cars[0].completed_laps) < stcc_i32(stcc_race.course.laps - 1))
            stcc_schedule_recovery();
    }
}

static void show_qualifying_result(void) {
    if (stcc_session.qualifying_time == STCC_UNFINISHED_TIME)
        stcc_update_result_panel();
    else
        stcc_update_player_result(0);

    if (championship_ticks-- < 0) {
        stcc_session.player_status[0] = STCC_DRIVER_INACTIVE;
        stcc_race_step = qualifying_return;
    }
    stcc_stop_steering_force(0);
}

static void qualifying_result(void) {
    stcc_run.pause_allowed = false;
    stcc_end_replay_course();
    championship_ticks = 90;
    stcc_race_step = show_qualifying_result;

    /* Only the completed lap draws its first panel immediately. */
    if (stcc_session.qualifying_time == STCC_UNFINISHED_TIME) {
        stcc_begin_timeout_panel();
    } else {
        stcc_show_race_result(0, stcc_race.cars[0].lap_time, UINT32_MAX);
        show_qualifying_result();
    }
}

static void qualifying_return(void) {
    stcc_hide_race_view(0);
    stcc_select_driver_palette(stcc_session.selection[0].vehicle);
    stcc_reset_sounds();
    stcc_race.participant_count = 0;

    stcc_begin_scores(0);
    championship_ticks = 0;
    stcc_session.motion_override = true;
    stcc_start_cinematic();
    stcc_race_step = show_qualifying_scores;
}

static void show_qualifying_scores(void) {
    stcc_apply_view_scale();
    stcc_update_scores();
    stcc_update_garage();

    switch (stcc_session.score_status) {
    case STCC_SCORES_LOADING:
        championship_ticks = 150;
        stcc_set_qualifying_order();
        break;
    case STCC_SCORES_WAITING:
        if (championship_ticks == 0) {
            stcc_session.score_status = STCC_SCORES_READY;
            stcc_session.motion_override = false;
        } else {
            --championship_ticks;
        }
        break;
    case STCC_SCORES_READY:
        break;
    case STCC_SCORES_FINISHED:
        if (championship_ticks-- < 0) {
            stcc_session.music_choice &= 7;
            stcc_select_music(stcc_session.music_choice);
            stcc_control_sound(STCC_SFX_CROWD_VOLUME, 0);
            stcc_race_step = championship_select;
        }
        break;
    }
}

static void championship_select(void) {
    const StccRaceOptions *options = &stcc_options;
    unsigned layout = options->lap_setting[stcc_active_side()];
    bool alternate = stcc_session.race_modifier != 0;
    if (layout >= 4)
        stcc_fatal("Championship lap setting exceeds the course table");

    StccCourseFamily family = alternate ? STCC_COURSES_ALTERNATE : STCC_COURSES_NORMAL;
    stcc_select_courses(family, layout, 0);
    stcc_race.setup.format = STCC_FORMAT_CHAMPIONSHIP;
    for (unsigned i = 0; i < 4; ++i)
        stcc_session.course_times[stcc_course_index(i)] = 0;
    stcc_session.course_count = 4;
    stcc_race.participant_count = 0;
    stcc_clear_series_times();
    stcc_session.total_times[0] = 0;
    stcc_session.finish_time = STCC_NO_TIME;
    stcc_session.race_ticks = 0;
    stcc_session.race_index = stcc_options.first_race;
    stcc_session.motion_override = false;
    stcc_race_step = championship_load;
}

static void championship_load(void) {
    if (stcc_session.championship_ending)
        stcc_begin_credits();

    const StccCourseStage *stage = stcc_course_stage(stcc_session.race_index);
    stcc_configure_timing(stage);
    stcc_reset_race_rules(8);
    stcc_session.view[0].parked = false;
    if (stcc_schedule.changing) {
        stcc_hold_frame();
        stcc_load_frontend_model();
        stcc_session.view_suspended = false;
    }
    stcc_prepare_race(stage->course);
    stcc_start_rolling(drive_championship_race);
}

static void update_finished_field(void) {
    stcc_advance_race_clock(0);
    stcc_stop_steering_force(0);
}

static void championship_result(void) {
    update_finished_field();
    stcc_park_camera(0);

    unsigned course = stcc_course_index(stcc_session.race_index);
    stcc_show_race_result(0, stcc_session.course_times[course], course < 3 ? course : 6);
    stcc_run.pause_allowed = false;
    stcc_end_replay_course();
    championship_ticks = 90;
    stcc_race_step = show_championship_result;
}

static void show_championship_result(void) {
    update_finished_field();
    bool finished = championship_ticks-- < 0;
    if (finished)
        stcc_session.player_status[0] = STCC_DRIVER_INACTIVE;

    if (stcc_session.championship_ending) {
        /* Credits can end one tick before a normal result. */
        if (!stcc_update_credits() && championship_ticks < 0) {
            stcc_leave_credits();
            stcc_reset_sounds();
            stcc_race_step = championship_return;
            stcc_finish_credits_replay();
            stcc_session.championship_ending = false;
        }
    } else {
        stcc_update_player_result(0);
        if (finished)
            stcc_race_step = advance_race_index;
    }
}

typedef enum StandingsPhase {
    OPEN_SCORES,
    WAIT_FOR_SCORES,
    CLOSE_FIELD,
    ADD_TIMES,
    SHOW_TOTALS,
    OPEN_FINAL_SCORES,
    REVEAL_SCORES,
    FINISH_SCORES
} StandingsPhase;

static StandingsPhase standings_phase;

static void advance_race_index(void) {
    update_finished_field();
    unsigned next = ++stcc_session.race_index;
    if (next == stcc_session.course_count) {
        stcc_race_step = complete_championship;
        return;
    }

    if (next == stcc_session.course_count - 1) {
        if (stcc_options.side == STCC_SIDE_ARCADE && stcc_progression.arcade_progress < 1)
            stcc_progression.arcade_progress = 1;
    } else {
        stcc_reset_sounds();
    }
    standings_phase = OPEN_SCORES;
    stcc_race_step = championship_standings;
}

static void complete_championship(void) {
    update_finished_field();
    if (stcc_session.replay_mode == STCC_REPLAY_PLAYBACK) {
        stcc_race_step = championship_return;
        return;
    }

    if (stcc_options.side == STCC_SIDE_PC && stcc_progression.pc_progress < 3 &&
        stcc_race.championship[0].vehicle == STCC_CAR_PROTO_ALT)
        stcc_progression.pc_progress = 3;
    stcc_race_step = championship_ending;
}

static void record_championship_progress(void) {
    if (stcc_options.side == STCC_SIDE_ARCADE && stcc_session.race_modifier &&
        stcc_progression.arcade_progress < 3)
        stcc_progression.arcade_progress = 3;
    else if (stcc_options.side == STCC_SIDE_PC && stcc_progression.pc_progress < 1)
        stcc_progression.pc_progress = 1;
}

/* At the end of the regular championship the combined times come before the
 * scores. In the earlier rounds the scores open while the field is racing. */
static void championship_standings(void) {
    bool final = stcc_session.race_index == stcc_session.course_count - 1;
    switch (standings_phase) {
    case OPEN_SCORES:
        stcc_advance_race_clock(0);
        if (final) {
            stcc_session.finish_time = stcc_session.total_times[0];
            stcc_trigger_sound(46);
            championship_ticks = 10;
            standings_phase = CLOSE_FIELD;
            return;
        }
        stcc_hide_race_view(0);
        stcc_begin_scores(stcc_session.race_index);
        standings_phase = WAIT_FOR_SCORES;
        break;

    case WAIT_FOR_SCORES:
        if (!final)
            stcc_advance_race_clock(0);
        if (stcc_session.score_status == STCC_SCORES_WAITING) {
            if (final) {
                stcc_session.player_status[0] = STCC_DRIVER_INACTIVE;
                championship_ticks = 5;
                standings_phase = REVEAL_SCORES;
            } else {
                championship_ticks = 0;
                standings_phase = CLOSE_FIELD;
            }
        }
        break;

    case CLOSE_FIELD:
        stcc_advance_race_clock(0);
        if (championship_ticks == 0) {
            stcc_session.player_status[0] = STCC_DRIVER_INACTIVE;
            stcc_estimate_unfinished_times();
            championship_ticks = final ? 5 : 0;
            standings_phase = ADD_TIMES;
        } else {
            --championship_ticks;
        }
        if (final)
            return;
        break;

    case ADD_TIMES:
        stcc_advance_race_clock(0);
        if (championship_ticks-- < 0) {
            stcc_add_round_times();
            if (final) {
                record_championship_progress();
                stcc_collect_course_times();
                championship_ticks = 150;
                standings_phase = SHOW_TOTALS;
            } else {
                stcc_session.score_status = STCC_SCORES_READY;
                stcc_race.participant_count = 0;
                championship_ticks = 30;
                standings_phase = FINISH_SCORES;
            }
        }
        if (final)
            return;
        break;

    case SHOW_TOTALS:
        stcc_update_result_panel();
        if (championship_ticks > 0) {
            --championship_ticks;
            return;
        }
        stcc_race.participant_count = 0;
        stcc_hide_race_view(0);
        standings_phase = OPEN_FINAL_SCORES;
        break;

    case OPEN_FINAL_SCORES:
        stcc_begin_scores(stcc_session.race_index);
        if (stcc_session.race_index < 3)
            stcc_trigger_sound(40);
        standings_phase = WAIT_FOR_SCORES;
        break;

    case REVEAL_SCORES:
        if (championship_ticks-- < 0) {
            championship_ticks = 0;
            stcc_session.score_status = STCC_SCORES_READY;
            standings_phase = FINISH_SCORES;
        }
        break;

    case FINISH_SCORES:
        if (stcc_session.score_status == STCC_SCORES_FINISHED) {
            if (championship_ticks > 0) {
                --championship_ticks;
            } else {
                stcc_race_step = championship_advance;
                if (final)
                    return;
            }
        }
        break;
    }
    stcc_update_scores();
}

static void championship_advance(void) {
    uint32_t count = stcc_session.course_count, index = stcc_session.race_index;
    if (index == count - 1) {
        if (stcc_race.championship[0].entity >= 1) {
            stcc_race_step = championship_return;
            return;
        }
        stcc_progression.course_unlock[stcc_active_side()] = 1;
    }
    stcc_race_step = championship_load;
}

static void championship_return(void) {
    stcc_set_presentation(false);
    stcc_session.phase = STCC_SESSION_RESULTS_START;
}

static void championship_ending(void) {
    unsigned course = stcc_session.race_modifier ? 6 : 3;
    stcc_reset_sounds();
    stcc_load_race_resources(course);
    stcc_prepare_rolling_grid(course);
    stcc_load_podium_drivers();
    stcc_load_motion(STCC_MOTION_ENDING);

    stcc_session.championship_ending = true;
    stcc_begin_podium();
    stcc_load_race_art(course);
    stcc_race.participant_count = 0;
    stcc_trigger_sound(0x7e);
    stcc_session.view_suspended = true;
    stcc_race_step = update_podium;
}

static void update_podium(void) {
    if (!stcc_update_podium())
        return;

    stcc_schedule.changing = true;
    stcc_session.view_suspended = false;
    stcc_reset_sounds();

    stcc_session.race_index = 2;
    stcc_session.replay_mode = STCC_REPLAY_PLAYBACK;
    stcc_start_race_camera(0, STCC_VIEW_BROADCAST);
    stcc_race_step = championship_load;
}

static void championship_timeout(void) {
    stcc_stop_steering_force(0);
    stcc_run.pause_allowed = false;
    stcc_end_replay_course();
    if (stcc_session.race_index < stcc_session.course_count - 1)
        stcc_collect_course_times();
    else
        stcc_begin_result_message();

    stcc_reset_sounds();
    championship_ticks = 150;
    finish_delay = 4;
    stcc_race_step = show_championship_timeout;
}

static void show_championship_timeout(void) {
    stcc_stop_steering_force(0);
    if (finish_delay && --finish_delay == 0)
        stcc_session.player_status[0] = STCC_DRIVER_FINISHING;

    stcc_update_race_contacts();
    stcc_update_result_panel();
    if (championship_ticks-- == 0) {
        stcc_race_step = championship_return;
        stcc_hide_race_view(0);
        stcc_session.player_status[0] = STCC_DRIVER_INACTIVE;
    }
}
