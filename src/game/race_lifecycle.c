#include "car_variants.h"
#include "geometry_view.h"
#include "race_lifecycle.h"
#include "race_step.h"
#include "race_vehicle_setup.h"
#include "starting_path.h"
#include "broadcast_camera.h"
#include "race_notice.h"
#include "race_hud_draw.h"
#include "render.h"
#include "starter_effect.h"
#include "sound_events.h"
#include "vehicle_contacts.h"
#include "course_configuration.h"
#include "effect_nodes.h"
#include "ending_scroll.h"
#include "fixed_point.h"
#include "game_error.h"
#include "model_owners.h"
#include "motion_resource.h"
#include "paired_race.h"
#include "race_assets.h"
#include "race_camera.h"
#include "race_options.h"
#include "race_ranking.h"
#include "race_records.h"
#include "race_rules.h"
#include "race_view.h"
#include "replay.h"
#include "replay_settings.h"
#include "scene_frame.h"
#include "session_control.h"
#include "simulation_math.h"
#include "track_objects.h"
#include "vehicle_body.h"
#include "vehicle_learning.h"
#include "vehicle_parameters.h"
#include "vehicle_tuning.h"
#include <stddef.h>

StccRaceStep stcc_race_step;
static StccRaceStep after_start;
static unsigned grid_delay;

void stcc_reset_race_steps(void) {
    stcc_race_step = NULL;
    after_start = NULL;
    stcc_paired_race_begin();
    stcc_reset_credits();
}

/* Select the course order before loading any assets. A challenge course
 * can have the same layout as an ordinary race with different rules. */
static unsigned configure_race_mode(void) {
    StccGameMode mode = stcc_options.game_mode;
    StccPlayerSelection *player = &stcc_session.selection[0];
    StccCourseFamily family;
    unsigned layout = 0;
    StccRaceModeSetup *setup = &stcc_race.setup;
    unsigned first = 0;

    stcc_timing.flipped = mode == STCC_MODE_MIRROR_CHALLENGE;
    stcc_scene.view_flip = stcc_timing.flipped;
    setup->reversed = mode == STCC_MODE_REVERSE_CHALLENGE;
    setup->format = STCC_FORMAT_SINGLE_RACE;
    if (mode <= STCC_MODE_RIVAL && mode != STCC_MODE_TIME_TRIAL && mode != STCC_MODE_EXHIBITION)
        setup->ghost_list_initialized = false;

    switch (mode) {
    case STCC_MODE_CHAMPIONSHIP:
        setup->format = STCC_FORMAT_SPRINT;
        stcc_race.course.laps = 1;
        stcc_race_step = stcc_start_qualifying;
        return 0;

    case STCC_MODE_PAIRED:
    case STCC_MODE_RIVAL: {
        if (mode == STCC_MODE_RIVAL)
            stcc_session.paired_active = false;
        int choice = stcc_i8(player->course_layout);
        if (stcc_i32(player->course) < 0 || choice < -1 || choice > 2)
            stcc_fatal("Invalid paired race course or layout");

        bool special = player->course >= 4;
        family = special ? STCC_COURSES_SPECIAL : STCC_COURSES_NORMAL;
        layout = (unsigned)(choice + 1);
        first = special ? 0 : player->course;
        break;
    }

    case STCC_MODE_GRAND_PRIX:
        setup->capacity = 8;
        family = STCC_COURSES_ENDURANCE;
        first = player->course;
        stcc_race_step = stcc_start_single_race;
        break;

    case STCC_MODE_REVERSE_CHALLENGE:
        setup->capacity = 8;
        family = STCC_COURSES_SPECIAL;
        stcc_race_step = stcc_start_single_race;
        break;

    case STCC_MODE_PYLON_CHALLENGE:
        setup->format = STCC_FORMAT_SPRINT;
        stcc_race.course.laps = 1;
        stcc_race_step = stcc_start_challenge;
        family = STCC_COURSES_NORMAL;
        break;

    case STCC_MODE_MIRROR_CHALLENGE:
    case STCC_MODE_EXHIBITION:
        if (mode == STCC_MODE_EXHIBITION) {
            layout = stcc_options.lap_setting[stcc_active_side()];
            setup->format = STCC_FORMAT_CHAMPIONSHIP;
        }
        family = STCC_COURSES_SPECIAL;
        stcc_session.positions[0] = stcc_session.positions[1] = 7;
        player->course = 4;
        setup->capacity = 8;
        stcc_race_step = stcc_start_trial;
        break;

    case STCC_MODE_TIME_TRIAL:
    default:
        setup->capacity = 1;
        setup->format = STCC_FORMAT_TIME_TRIAL;
        family = STCC_COURSES_TRIAL;
        first = player->course;
        stcc_race_step = stcc_start_trial;
        break;
    }

    const StccCourseStage *stage = stcc_select_courses(family, layout, first);
    if (mode != STCC_MODE_PYLON_CHALLENGE)
        stcc_configure_timing(stage);
    if (mode == STCC_MODE_PAIRED || mode == STCC_MODE_RIVAL)
        stcc_paired_race_begin();
    return stage->course;
}

static void select_race_models(void) {
    unsigned first = stcc_session.selection[0].vehicle;
    unsigned second = stcc_session.selection[1].vehicle;

    if (!stcc_session.paired_active)
        stcc_restore_replay_car();
    else
        stcc_session.restore_touring_car = STCC_CAR_COUNT;

    if (stcc_session.paired_active || stcc_options.game_mode == STCC_MODE_RIVAL) {
        stcc_load_paired_cars(first, stcc_session.paired_active ? second : STCC_CAR_PROTO_ALT);
        return;
    }

    if (stcc_options.game_mode == STCC_MODE_TIME_TRIAL) {
        const StccReplay *ghost =
            stcc_options.ghost ? &stcc_recordings[STCC_GHOST_RECORDING] : NULL;
        second = ghost ? ghost->vehicle : UINT32_MAX;
        stcc_session.selection[1].vehicle = second;
        stcc_session.selection[1].transmission = ghost ? ghost->transmission : 0;

        /* The special ghost occupies the main model slot. The other car
         * may require loading an alternate paint scheme alongside it. */
        uint32_t alternate = second == STCC_CAR_PROTO ? first : second;
        if (stcc_i32(alternate) >= STCC_CAR_ALFA_ALT) {
            if (alternate <= STCC_CAR_SUPRA_ALT)
                stcc_session.restore_touring_car = (uint8_t)(alternate - STCC_CAR_ALFA_ALT);
            stcc_reload_car_model(alternate);
        } else if (stcc_i32(second) < 0 && stcc_options.ghost) {
            unsigned course = stcc_course_index(stcc_session.selection[0].course);
            stcc_session.ghost_available[course] = false;
        }
        if (second == STCC_CAR_PROTO)
            first = second;
    }

    stcc_load_selected_car(first);
    if (stcc_options.game_mode == STCC_MODE_TIME_TRIAL)
        stcc_session.title_cars_prepared = false;
}

void stcc_initialize_race(void) {
    if (!stcc_session.paired_active && stcc_options.game_mode != STCC_MODE_TIME_TRIAL &&
        !stcc_playback.active) {
        stcc_restore_selection_models();
    }
    unsigned course = configure_race_mode();
    stcc_session.music_choice &= 7u;
    stcc_select_music(stcc_session.music_choice);
    stcc_show_race_card(course, stcc_race.course.laps);
    stcc_race.card_prepared = true;
    stcc_race_stats.hud[0].phase = STCC_HUD_FIRST;
    stcc_session.motion_override = false;
    stcc_session.view[0].parked = false;
    stcc_session.view[1].parked = false;
    stcc_race.cars[1].completed_laps = 0;
    stcc_race.cars[0].completed_laps = 0;
    stcc_session.race_index = 0;
    stcc_session.course_count = 0;
    stcc_set_view_scale(STCC_DEFAULT_FOCAL_LENGTH);
    stcc_effects_reset();
    stcc_reset_grid();
    StccViewMode initial_view =
        stcc_session.replay_mode == STCC_REPLAY_PLAYBACK ||
                stcc_i32(stcc_session.selection[0].vehicle) >= STCC_CAR_PROTO_ALT
            ? STCC_VIEW_BROADCAST
            : STCC_VIEW_CHASE;
    stcc_start_race_camera(0, initial_view);
    stcc_start_race_camera(1, initial_view);
    select_race_models();
    stcc_load_lead_car();
    stcc_load_qualifying_model();
    stcc_load_motion(STCC_MOTION_QUALIFYING);
    stcc_clear_track_objects();
    if (stcc_options.game_mode != STCC_MODE_RIVAL && !stcc_replaying()) {
        stcc_learning.rival = stcc_learning.primary;
    }
    stcc_session.phase = STCC_SESSION_DRIVE;
}

/* Qualifying and the pylon challenge use a starter. Grand Prix and
 * reverse challenge start the field together and select music at green. */
static void grid_countdown(void) {
    bool sprint = stcc_race.setup.format == STCC_FORMAT_SPRINT;
    bool pylons = stcc_options.game_mode == STCC_MODE_PYLON_CHALLENGE;

    if (grid_delay) {
        unsigned delay = --grid_delay;
        if (delay == 2) {
            stcc_trigger_sound(pylons ? 46 : 34);
            stcc_session.player_status[0] = STCC_DRIVER_ON_GRID;
            stcc_prepare_race_hud(0);
            stcc_clear_race_notices();
            if (sprint)
                stcc_start_flag_signal();
            stcc_session.view[0].active = true;
        } else if (!delay) {
            stcc_session.view[0].active = true;
            stcc_set_presentation(true);
            stcc_begin_start_lights(0);
        }
        return;
    }

    stcc_update_race_notices(0);
    StccStartSignal signal = stcc_session.race_start[0].status;
    if (signal == STCC_START_WAITING)
        return;

    stcc_run.pause_allowed = true;
    stcc_update_race_hud(0);
    if (signal != STCC_START_GREEN)
        return;

    stcc_session.player_status[0] = STCC_DRIVER_RACING;
    if (sprint) {
        stcc_clear_race_contacts();
        stcc_update_race_contacts();
        stcc_set_presentation(true);
    } else {
        static const unsigned music[] = {35, 37, 36, 41, 47, 44, 43, 38, 42, 39, 40, 34, 124};
        stcc_initialize_race_contacts();
        if (stcc_options.game_mode == STCC_MODE_REVERSE_CHALLENGE)
            stcc_trigger_sound(124);
        else
            stcc_trigger_sound(music[stcc_options.selected_car]);
    }
    stcc_race_step = after_start;
}

void stcc_start_on_grid(StccRaceStep drive) {
    if (stcc_race.setup.format != STCC_FORMAT_SPRINT &&
        stcc_options.game_mode != STCC_MODE_REVERSE_CHALLENGE && stcc_options.selected_car >= 13)
        stcc_fatal("No starting music for this car");

    grid_delay = stcc_options.game_mode == STCC_MODE_PYLON_CHALLENGE ? 18 : 30;
    after_start = drive;
    stcc_race_step = grid_countdown;
}

static void reset_race_position(unsigned player) {
    StccVehicleBody *body = &stcc_grid.body[player];
    body->position[0] = body->pose.position[0];
    body->position[2] = body->pose.position[2];
}

/* Leave a full update between placing the grid and moving the lead car.
 * Replay can rewind the race inside the first step. The step and its
 * continuation belong to this run, outside the recorded session. */
typedef enum RollingPhase {
    ROLL_PLACE,
    ROLL_SETTLE,
    ROLL_CAMERA,
    ROLL_APPROACH,
    ROLL_LIGHTS
} RollingPhase;

static struct {
    RollingPhase phase;
    unsigned ticks;
} rolling;

static void place_rolling_field(bool championship) {
    stcc_session.player_status[0] = STCC_DRIVER_ROLLING_START;
    if (championship) {
        stcc_begin_replay_course();
        stcc_place_player(0, true, NULL);
        stcc_place_opponents(true);
        return;
    }

    stcc_session.player_status[1] = STCC_DRIVER_ROLLING_START;
    stcc_begin_replay_session();
    if (stcc_options.game_mode == STCC_MODE_TIME_TRIAL) {
        stcc_place_player(0, true, NULL);
        if (stcc_options.ghost)
            stcc_place_player(1, true, &stcc_recordings[STCC_GHOST_RECORDING]);
    } else {
        stcc_initialize_race_field();
        stcc_place_player(0, true, NULL);
        stcc_place_opponents(true);
    }

    stcc_initialize_race_contacts();
}

static void start_rolling_camera(bool championship) {
    stcc_session.player_status[0] = STCC_DRIVER_ROLLING_START;
    if (!championship)
        stcc_session.player_status[1] = STCC_DRIVER_ROLLING_START;

    bool lead_car = stcc_start_lead_car();
    stcc_start_grid_camera(lead_car);
    if (stcc_use_broadcast_camera()) {
        stcc_prepare_broadcast_camera();
        stcc_session.view[0].mode = STCC_VIEW_BROADCAST;
    }

    unsigned music;
    if (championship)
        music = stcc_session.championship_ending ? 35 : stcc_course_music(stcc_session.race_index);
    else if (stcc_options.game_mode == STCC_MODE_EXHIBITION)
        music = stcc_session.has_rally_profile ? 127 : 124;
    else
        music = stcc_course_music(stcc_session.selection[0].course);
    stcc_schedule_race_sound(music);
}

static void release_rolling_field(bool championship) {
    reset_race_position(0);
    if (championship) {
        stcc_session.player_status[0] = STCC_DRIVER_RACING;
        stcc_initialize_race_contacts();
    } else {
        if (stcc_options.game_mode != STCC_MODE_MIRROR_CHALLENGE &&
            stcc_options.game_mode != STCC_MODE_REVERSE_CHALLENGE && stcc_options.ghost)
            reset_race_position(1);
        stcc_session.player_status[1] = STCC_DRIVER_RACING;
        stcc_session.player_status[0] = STCC_DRIVER_RACING;
    }
    stcc_race_step = after_start;
    stcc_update_race_contacts();
}

static void rolling_start(void) {
    bool championship = stcc_options.game_mode == STCC_MODE_CHAMPIONSHIP;
    switch (rolling.phase) {
    case ROLL_PLACE:
        place_rolling_field(championship);
        rolling.phase = ROLL_SETTLE;
        break;
    case ROLL_SETTLE:
        rolling.phase = ROLL_CAMERA;
        break;
    case ROLL_CAMERA:
        start_rolling_camera(championship);
        rolling.ticks = 30;
        rolling.phase = ROLL_APPROACH;
        break;
    case ROLL_APPROACH:
        stcc_advance_grid();
        if (rolling.ticks == 3) {
            stcc_prepare_race_hud(0);
        } else if (rolling.ticks == 2) {
            stcc_clear_race_notices();
            stcc_session.view[0].active = true;
        }

        if (rolling.ticks) {
            --rolling.ticks;
        } else {
            if (championship) {
                stcc_schedule.changing = false;
                stcc_set_presentation(true);
            }
            stcc_begin_start_lights(0);
            rolling.ticks = 1;
            rolling.phase = ROLL_LIGHTS;
        }
        break;
    case ROLL_LIGHTS:
        if (rolling.ticks) {
            rolling.ticks = 0;
            stcc_set_presentation(true);
            if (!championship || !stcc_session.championship_ending)
                stcc_run.pause_allowed = true;
        }
        stcc_advance_grid();
        if (stcc_session.race_start[0].status == STCC_START_GREEN)
            release_rolling_field(championship);
        stcc_grant_starting_time();
        stcc_update_race_notices(0);
        break;
    }
}

void stcc_start_rolling(StccRaceStep drive) {
    rolling.phase = ROLL_PLACE;
    after_start = drive;
    stcc_race_step = rolling_start;
}
