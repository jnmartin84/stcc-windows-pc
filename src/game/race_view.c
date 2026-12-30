#include "math3d.h"
#include "fixed_point.h"
#include "timer.h"
#include "render.h"
#include "track_objects.h"
#include "session_control.h"
#include "course_configuration.h"
#include "race_rules.h"
#include "race_notice.h"
#include "scene_frame.h"
#include "vehicle_pose.h"
#include "race_view.h"
#include "car_selection.h"
#include "effect_nodes.h"
#include "race_ranking.h"
#include "race_camera.h"
#include "vehicle_draw.h"
#include "model_geometry.h"
#include "matrix.h"
#include "track_scene.h"
#include "sky.h"
#include "track_guide.h"
#include "game_error.h"

typedef struct ParkedCamera {
    uint32_t heading, turn_step;
} ParkedCamera;

static ParkedCamera parked[STCC_RACE_VIEW_COUNT];

void stcc_hide_race_view(unsigned player) {
    stcc_session.view[stcc_local_player_index(player)].active = false;
    stcc_set_presentation(false);
}

void stcc_hide_race_views(void) {
    stcc_session.view[1].active = false;
    stcc_hide_race_view(0);
}

void stcc_park_camera(unsigned player) {
    StccRaceView *view = &stcc_session.view[stcc_local_player_index(player)];
    const StccVehiclePose *vehicle = &stcc_grid.body[player].pose;

    const StccTrackCameraLine *line = stcc_track_camera_line(stcc_extend16(vehicle->section));
    if (!line)
        stcc_fatal("Parked camera is outside the course guide");

    /* The turn reverses at the centerline. Round each Q16 product before
     * taking the signed difference. */
    uint32_t side = stcc_q16_mul(line->direction[1], vehicle->position[0] - line->center[0]) -
                    stcc_q16_mul(line->direction[0], vehicle->position[2] - line->center[1]);
    parked[player] =
        stcc_i32(side) < 0 ? (ParkedCamera){0, 0x28f} : (ParkedCamera){0x3243f, 0u - 0x28f};
    view->parked = true;
}

static void draw_parked_view(unsigned player, const StccVehiclePose *vehicle) {
    ParkedCamera *camera = &parked[player];
    camera->heading += camera->turn_step;
    stcc_scene_identity();
    stcc_scene_translate((uint32_t[]){0, 0, 0x50000});
    stcc_scene_rotate(STCC_X, 0x2cae);
    stcc_scene_rotate(STCC_Y, camera->heading);
    stcc_scene_translate((uint32_t[]){
        0u - vehicle->position[0], 0xffff0000u - vehicle->position[1], 0u - vehicle->position[2]});

    stcc_draw_course(stcc_course_view(vehicle));
    stcc_update_sky(player);
    stcc_draw_vehicle(vehicle, true);
}

static void
check_wrong_way(unsigned player, const StccVehiclePose *car, const uint32_t tangent[3]) {
    uint32_t facing[3];
    stcc_heading_vector(facing, car->rotation[1]);
    int32_t dot = stcc_i32(stcc_q16_dot(tangent, facing));
    if (stcc_race.setup.reversed ? dot > 0 : dot < 0)
        stcc_warn_wrong_way(player);
}

static void active_view(unsigned player, const StccVehiclePose *subject) {
    stcc_update_race_camera(player, subject);
    stcc_order_nearby_cars(player);

    const StccTrackCenter *center = stcc_track_center(subject->section);
    stcc_draw_course(stcc_course_view(subject));
    stcc_update_sky(player);

    /* Detail is assigned before visibility culling. A hidden opponent still
     * consumes a place in the first three cars. */
    bool draw_subject = stcc_session.view[player].mode > STCC_VIEW_PRIMARY;
    if (draw_subject)
        stcc_draw_vehicle(subject, true);
    unsigned detail_limit = draw_subject ? 2 : 3;
    for (unsigned rank = 1; rank < stcc_session.classified_count; ++rank) {
        const StccVehiclePose *car = stcc_grid.nearby[rank];
        if (!stcc_vehicle_disabled(car) && stcc_track_visible(stcc_extend16(car->section)))
            stcc_draw_vehicle(car, rank <= detail_limit);
    }
    check_wrong_way(player, subject, center->direction);
}

static void prepare_view(unsigned player, bool split_screen) {
    StccRaceView *view = &stcc_session.view[player];
    if (!view->active || !stcc_race.participant_count) {
        if (view->parked)
            view->parked = false;
        else if (!split_screen && stcc_schedule.changing)
            stcc_hold_frame();
        return;
    }

    const StccVehiclePose *subject = &stcc_grid.body[player].pose;

    if (view->parked)
        draw_parked_view(player, subject);
    else
        active_view(player, subject);
}

void stcc_prepare_race_views(bool split_screen) {
    if (split_screen) {
        stcc_scene.view_mode =
            stcc_selection.pair_mode ? STCC_LAYOUT_DIAGONAL : STCC_LAYOUT_STACKED;
        stcc_scene_identity();
        prepare_view(0, true);

        /* Both views see the same effects. Advance them only once, after
         * drawing the first player's view. */
        stcc_draw_track_objects();
        stcc_effects_draw();
        if (stcc_session.player_status[0] == STCC_DRIVER_RACING)
            stcc_draw_rear_markers();

        stcc_geometry_begin_second_view();
        stcc_geometry_set_focal_length(stcc_session.view_scale.horizontal);
        stcc_scene_identity();
        prepare_view(1, true);
    } else {
        if (stcc_session.view_suspended)
            return;
        prepare_view(0, false);
    }

    stcc_update_track_objects();
    stcc_effects_update();
    if (split_screen) {
        if (stcc_session.player_status[1] == STCC_DRIVER_RACING)
            stcc_draw_rear_markers();
        stcc_geometry_finish_view();
    }
}
