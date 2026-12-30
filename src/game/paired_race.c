#include "car_variants.h"
#include "race_camera.h"
#include "result_panel.h"
#include "render.h"
#include "fixed_point.h"
#include <string.h>
#include "broadcast_camera.h"
#include "devices.h"
#include "race_hud_draw.h"
#include "vehicle_contacts.h"
#include "session_control.h"
#include "course_configuration.h"
#include "race_options.h"
#include "sound_events.h"
#include "race_assets.h"
#include "race_records.h"
#include "race_notice.h"
#include "race_rules.h"
#include "paired_race.h"
#include "race_view.h"
#include "race_vehicle_setup.h"
#include "race_ranking.h"
#include "vehicle_body.h"
#include "replay.h"

/* Both players advance one shared finish timer. Each handicap applies
 * independently before the starting lights. */
typedef enum PairedStep {
    PAIR_SETUP,
    PAIR_INITIALIZE,
    PAIR_GRID,
    PAIR_HANDICAP,
    PAIR_LIGHTS,
    PAIR_DRIVE,
    PAIR_FINISH,
    PAIR_RESULT
} PairedStep;

static PairedStep steps[2];
static int32_t grid_delay[2];
static int finish_ticks;

void stcc_paired_race_begin(void) {
    steps[0] = steps[1] = PAIR_SETUP;
}

static void setup_player(unsigned player) {
    if (!player)
        stcc_session.pair_winner = 0;

    stcc_session.view[player].parked = false;
    stcc_session.race_index = 0;
    stcc_session.total_times[player] = 0;
    stcc_session.positions[player] = stcc_extend8(stcc_session.selection[player].handicap_side);
    stcc_session.race_ticks = 1;

    if (!player) {
        stcc_reset_race_rules(2);
        const StccCourseStage *stage = stcc_course_stage(0);
        stcc_prepare_race(stage->course);
    }

    steps[player] = PAIR_INITIALIZE;
}

static void initialize_player(unsigned player) {
    stcc_session.player_status[player] = STCC_DRIVER_INACTIVE;
    if (!player)
        stcc_initialize_race_field();
    stcc_place_player(player, false, NULL);

    if (!player) {
        const StccVehicleBody *body = &stcc_grid.body[0];
        if (stcc_options.game_mode == STCC_MODE_RIVAL && body->kind >= STCC_KIND_PROTO &&
            stcc_i32(stcc_session.selection[0].vehicle) >= STCC_CAR_PROTO_ALT)
            stcc_prepare_broadcast_camera();
    } else {
        stcc_initialize_race_contacts();
    }

    if (!player || stcc_options.game_mode != STCC_MODE_RIVAL)
        stcc_prepare_race_hud(player);
    grid_delay[player] = 30;
    stcc_session.race_start[player].status = STCC_START_WAITING;
    steps[player] = PAIR_GRID;
}

static uint32_t start_delay(unsigned player) {
    uint32_t handicap = stcc_extend8(stcc_session.selection[player].handicap);
    uint32_t scaled = (handicap * 15u) << 17;
    return stcc_sar32(stcc_q16_mul(scaled, 0x11154), 16);
}

static void wait_for_start(unsigned player) {
    PairedStep step = steps[player];
    int32_t *ticks = &grid_delay[player];

    if (!player || stcc_options.game_mode != STCC_MODE_RIVAL)
        stcc_update_race_hud(player);
    if (!player && step != PAIR_GRID)
        stcc_update_race_contacts();

    if (*ticks > 0) {
        if (--*ticks == 4 && step == PAIR_GRID) {
            if (!player)
                stcc_session.start_sound_played = false;
            stcc_trigger_sound(0x22);
            stcc_session.view[player].active = true;
            stcc_session.player_status[player] = STCC_DRIVER_ON_GRID;
        }
        return;
    }

    if (step == PAIR_GRID) {
        if (!player)
            stcc_clear_race_notices();
        *ticks = stcc_i32(start_delay(player));
        steps[player] = PAIR_HANDICAP;
        /* The second player can observe the first player's start on this tick. */
        if (!player)
            return;
    } else if (step == PAIR_HANDICAP) {
        stcc_begin_start_lights(player);
        steps[player] = PAIR_LIGHTS;
        return;
    }

    bool first_started = steps[0] == PAIR_LIGHTS || steps[0] == PAIR_DRIVE;
    if (!player || !first_started) {
        stcc_session.view[player].active = true;
        stcc_set_presentation(true);
        if (!player || stcc_options.game_mode != STCC_MODE_RIVAL)
            stcc_update_race_notices(player);
    }

    StccStartSignal signal = stcc_session.race_start[player].status;
    if (signal == STCC_START_WAITING)
        return;
    stcc_run.pause_allowed = true;
    if (signal != STCC_START_GREEN)
        return;

    if (!stcc_session.start_sound_played) {
        stcc_session.start_sound_played = true;
        stcc_schedule_race_sound(stcc_course_music(stcc_session.selection[player].course));
    }
    stcc_session.player_status[player] = STCC_DRIVER_RACING;
    steps[player] = PAIR_DRIVE;
}

static void drive(unsigned player) {
    if (!player)
        stcc_update_race_contacts();

    stcc_session.positions[player] = stcc_grid.rank[player];

    const int show_hud =
        !stcc_session.pair_winner && (!player || stcc_options.game_mode != STCC_MODE_RIVAL);
    if (show_hud)
        stcc_update_race_hud(player);
    if (!player || show_hud)
        stcc_update_race_notices(player);

    if (stcc_advance_race_clock(player) || stcc_session.pair_winner == 2 - player) {
        unsigned course = stcc_course_index(stcc_session.race_index);
        steps[player] = PAIR_FINISH;
        stcc_session.total_times[player] += stcc_session.course_times[course];
    }
    if (!player && stcc_options.game_mode == STCC_MODE_RIVAL &&
        stcc_i32(stcc_session.selection[0].vehicle) >= STCC_CAR_PROTO_ALT)
        stcc_apply_camera_input(false);
}

static void finish_player(unsigned player) {
    if (!stcc_session.pair_winner) {
        stcc_session.pair_winner = (uint8_t)(player + 1);
        uint16_t *wins =
            &stcc_session.pair_wins[stcc_options.game_mode != STCC_MODE_PAIRED][player];
        if (stcc_i16(*wins) < 180)
            ++*wins;
    }

    stcc_run.pause_allowed = false;
    if (steps[player] == PAIR_FINISH) {
        uint32_t time = stcc_session.course_times[stcc_course_index(stcc_session.race_index)];
        stcc_show_race_result(player, time, stcc_session.selection[player].course);
        steps[player] = PAIR_RESULT;
        stcc_park_camera(player);
        finish_ticks = 450;
    }

    /* A rival can finish before the local driver. Its result stays hidden
     * until player one also reaches the results screen. */
    if (stcc_session.paired_active || steps[0] == PAIR_RESULT) {
        stcc_update_player_result(player);
        /* Both players advance the same result timer, testing its old value. */
        if (finish_ticks-- < 0) {
            stcc_hide_race_view(player);
            if (stcc_options.game_mode == STCC_MODE_RIVAL) {
                stcc_session.paired_active = true;
                stcc_restore_replay_car();
            }
            stcc_session.player_status[player] = STCC_DRIVER_INACTIVE;
            stcc_session.phase = STCC_SESSION_RESULTS_START;
        }
    }
    stcc_stop_steering_force(player);
}

void stcc_update_paired_race(void) {
    for (unsigned player = 0; player < 2; ++player) {
        switch (steps[player]) {
        case PAIR_SETUP:
            setup_player(player);
            break;
        case PAIR_INITIALIZE:
            initialize_player(player);
            break;
        case PAIR_GRID:
        case PAIR_HANDICAP:
        case PAIR_LIGHTS:
            wait_for_start(player);
            break;
        case PAIR_DRIVE:
            drive(player);
            break;
        case PAIR_FINISH:
        case PAIR_RESULT:
            finish_player(player);
            break;
        }
    }
}
