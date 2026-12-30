#include "geometry_view.h"
#include "fixed_point.h"
#include "session_control.h"
#include "track_objects.h"
#include "race_options.h"
#include "race_rules.h"
#include "track_scene.h"
#include "vehicle_body.h"
#include "vehicle_pose.h"
#include "race_update.h"
#include "race_step.h"
#include "game_error.h"
#include <stdbool.h>
#include "paired_race.h"
#include "race_progress.h"
#include "race_ranking.h"
#include "race_view.h"
#include "matrix.h"
#include "vehicle_ai.h"
#include "player_physics.h"
#include "vehicle_contacts.h"

static void update_player(unsigned player) {
    StccVehicleBody *body = &stcc_grid.body[player];
    const StccVehiclePose *car = stcc_previous_grid_pose(player);
    const StccTrackCenter *center = stcc_track_center(car->section);
    stcc_step_player(body, center->direction);

    if (stcc_session.player_status[player] == STCC_DRIVER_RACING && !stcc_session.motion_override &&
        stcc_vehicle_disabled(&body->pose)) {
        stcc_run.pause_allowed = false;
        stcc_session.player_status[1] = STCC_DRIVER_INACTIVE;
        stcc_session.player_status[0] = STCC_DRIVER_INACTIVE;
        stcc_hide_race_views();
        stcc_clear_track_objects();
        stcc_session.phase = STCC_SESSION_EXIT_START;
    }
}

static void update_opponent(unsigned index) {
    StccVehicleBody *body = &stcc_grid.body[index];
    if (stcc_vehicle_disabled(&body->pose))
        return;

    stcc_step_opponent(body);
    if (stcc_vehicle_disabled(&body->pose))
        stcc_disable_vehicle_contacts(body->pose.entity);
}

static void update_vehicles(void) {
    if (stcc_session.local_player_count > 2 ||
        stcc_session.local_player_count > stcc_race.participant_count ||
        stcc_race.participant_count > STCC_MAX_CARS)
        stcc_fatal("Invalid field size during vehicle update");

    unsigned index = 0;
    for (; index < stcc_session.local_player_count; ++index)
        update_player(index);

    /* A driver can change roles during the update. Start at the first
     * vehicle that the player loop did not advance. */
    for (; index < stcc_race.participant_count; ++index)
        update_opponent(index);

    for (index = 0; index < stcc_session.local_player_count; ++index)
        stcc_update_splits(&stcc_grid.body[index]);
}

static void prepare_rear_view(void) {
    if (stcc_session.paired_active || stcc_session.view[0].parked || !stcc_session.view[0].active ||
        stcc_session.view[0].mode > STCC_VIEW_PRIMARY ||
        stcc_session.player_status[0] != STCC_DRIVER_RACING ||
        stcc_i32(stcc_session.race_index) < 0)
        return;

    const StccVehiclePose *car = stcc_previous_grid_pose(0);
    stcc_draw_mirror(stcc_course_view(car));
}

void stcc_update_race(void) {
    if (stcc_session.view[0].active)
        stcc_apply_view_scale();
    stcc_scene_identity();

    /* Standings and finish decisions observe positions from the start of
     * this tick. Rival races share paired rules with a single camera. */
    stcc_update_standings();
    bool rival = stcc_options.game_mode == STCC_MODE_RIVAL;
    stcc_prepare_race_views(!rival && stcc_session.paired_active);

    if (rival || stcc_session.paired_active) {
        stcc_update_paired_race();
        stcc_advance_split_clock();
    } else {
        if (!stcc_race_step)
            stcc_fatal("No race mode is active");
        stcc_race_step();
    }

    if (stcc_race.participant_count) {
        update_vehicles();
        if (stcc_race.participant_count)
            prepare_rear_view();
    }
}
