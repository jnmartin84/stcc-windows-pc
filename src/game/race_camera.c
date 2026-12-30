#include "fixed_point.h"
#include "broadcast_camera.h"
#include "session_control.h"
#include "race_ranking.h"
#include "player_input.h"
#include "race_options.h"
#include "driving_input.h"
#include "race_camera.h"
#include "scene_frame.h"
#include "race_view.h"
#include "vehicle_body.h"
#include "vehicle_pose.h"
#include "matrix.h"
#include "math3d.h"
#include "view_direction.h"
#include "fixed_trig.h"
#include "game_error.h"

/* The requested driving mode can differ from the displayed view while
 * the chase camera closes the gap. Grid shots return to the previous mode. */
typedef struct RaceCamera {
    StccViewMode target_mode, previous_mode;
    uint32_t remaining, reciprocal;
    uint32_t pitch, pitch_velocity, heading, distance;
} RaceCamera;

enum {
    CAMERA_PITCH_BIAS = 0x1653
};

static RaceCamera cameras[STCC_RACE_VIEW_COUNT];

void stcc_apply_camera_input(bool reset_distance) {
    uint32_t pressed = stcc_player_inputs[0].pressed;
    StccRaceView *view = &stcc_session.view[0];

    if (pressed & 0x70u)
        view->mode = STCC_VIEW_BROADCAST;
    else if (pressed & 0x700u) {
        view->mode = STCC_VIEW_PRIMARY;
        if (reset_distance)
            cameras[0].distance = 0;
    } else if (pressed & STCC_MENU_UP)
        view->mode = STCC_VIEW_REVERSE;
    else if (pressed & STCC_MENU_DOWN) {
        cameras[0].target_mode = STCC_VIEW_CHASE;
        view->mode = STCC_VIEW_CHASE;
    } else if (pressed & STCC_MENU_LEFT)
        view->mode = STCC_VIEW_RIGHT;
    else if (pressed & STCC_MENU_RIGHT)
        view->mode = STCC_VIEW_LEFT;
}

static void translate_subject(const StccVehiclePose *subject, uint32_t height) {
    const uint32_t translation[] = {
        0u - subject->position[0], height - subject->position[1], 0u - subject->position[2]};
    stcc_scene_translate(translation);
}

static void start_shot(RaceCamera *camera, unsigned ticks) {
    camera->remaining = ticks;
    camera->reciprocal = 65536u / ticks;
}

static uint32_t shot_progress(const RaceCamera *camera) {
    return 0x10000u - stcc_q16_mul(camera->remaining << 16, camera->reciprocal);
}

static void
cinematic_orbit(RaceCamera *camera, StccRaceView *view, const StccVehiclePose *subject) {
    const uint32_t progress = shot_progress(camera);
    const uint32_t phase = stcc_q16_mul(progress, 0x3243f);
    const uint32_t arc = stcc_scaled_sin(phase, 0x120000);
    const uint32_t radius = stcc_q16_mul(0x10000u - progress, arc) + 0x40000u;
    const uint32_t reverse_phase = 0x3243fu - phase;
    const uint32_t translation[] = {stcc_scaled_sin(reverse_phase, stcc_q16_mul(radius, 0x3333)),
                                    progress - 0x20000u,
                                    stcc_scaled_cos(reverse_phase, radius)};

    stcc_orbit_vehicle(subject, translation);

    /* Cut back to the driving view with 19 ticks left in the pan. */
    if (camera->remaining >= 20) {
        --camera->remaining;
        return;
    }

    camera->target_mode = camera->previous_mode;
    if (camera->target_mode == STCC_VIEW_CHASE) {
        view->mode = STCC_VIEW_CHASE;
        camera->distance = 0;
    } else {
        view->mode = STCC_VIEW_PRIMARY;
    }
}

static void cinematic_approach(RaceCamera *camera, StccRaceView *view) {
    const uint32_t progress = shot_progress(camera);
    const StccVehiclePose *subject = &stcc_lead_car;
    const uint32_t offset[] = {0xffff0000, 0x18000, 0x50000};
    const uint32_t rotation[] = {subject->rotation[0],
                                 stcc_q16_mul(progress, 0xa0d9u) + subject->rotation[1],
                                 subject->rotation[2]};
    uint32_t scaled[3], matrix[12], eye[3];

    stcc_vector_scale_to(scaled, offset, stcc_q16_mul(progress, 0x30000u) + 0x50000u);
    stcc_matrix_from_rotation(matrix, rotation);
    stcc_transform_vector(eye, matrix, scaled);
    for (unsigned axis = 0; axis < 3; ++axis)
        eye[axis] = 0u - eye[axis];
    stcc_aim_camera(eye);
    for (unsigned axis = 0; axis < 3; ++axis)
        eye[axis] -= subject->position[axis];
    stcc_scene_translate(eye);

    if (--camera->remaining == 0) {
        view->mode = STCC_VIEW_ORBIT;
        start_shot(camera, 120);
    }
}

void stcc_start_race_camera(unsigned index, StccViewMode mode) {
    static const uint32_t headings[] = {
        0xfffe6de1, 0xfffe6de1, 0xfffe6de1, 0, 0xfffe6de1, 0xfffe6de1, 0, 0xfffe6de1, 0xfffe6de1};
    unsigned course = stcc_i32(stcc_session.race_index) < 0 ? 0 : stcc_session.race_index;
    if (index >= STCC_RACE_VIEW_COUNT)
        stcc_fatal("Race camera index exceeds the view count");

    if (course >= sizeof headings / sizeof headings[0])
        stcc_fatal("Race camera course exceeds its heading table");

    stcc_session.view[index].mode = mode;
    stcc_session.view[index].active = true;
    cameras[index] =
        (RaceCamera){.heading = headings[course], .target_mode = mode, .previous_mode = mode};
}

void stcc_start_grid_camera(bool lead_car) {
    RaceCamera *camera = &cameras[0];
    camera->previous_mode = stcc_session.view[0].mode;
    camera->target_mode = lead_car ? STCC_VIEW_APPROACH : STCC_VIEW_ORBIT;
    stcc_session.view[0].mode = camera->target_mode;
    start_shot(camera, lead_car ? 120 : 150);
}

static void update_pitch(RaceCamera *camera, uint32_t acceleration) {
    uint32_t force = stcc_q16_mul(0x3333, acceleration);
    force += stcc_q16_mul(0u - 0x28f5u,
                          stcc_sar32(acceleration + camera->pitch_velocity, 1) + camera->pitch);
    force += stcc_q16_mul(0u - 0xa3du, camera->pitch_velocity);

    uint32_t change;
    if (!stcc_q16_divide(&change, force, 0x3333))
        stcc_fatal("Race camera pitch exceeds the fixed-point range");

    camera->pitch_velocity += change;
    camera->pitch += camera->pitch_velocity;
}

static uint32_t follow_heading(uint32_t heading, const StccVehiclePose *subject) {
    uint32_t motion[3] = {subject->velocity[0], 0, subject->velocity[2]};
    uint32_t facing[3], previous[3];
    stcc_heading_vector(facing, subject->rotation[1]);
    uint32_t speed = stcc_vector_normalize(motion, motion);
    stcc_heading_vector(previous, heading);

    if (stcc_i32(speed) > 0x10000)
        speed = 0x10000;
    uint32_t ratio = stcc_q16_mul(0x1999, speed);
    uint32_t turn = stcc_q16_mul(stcc_cross_y(previous, motion), ratio) +
                    stcc_q16_mul(stcc_cross_y(previous, facing), 0x10000u - ratio);
    return stcc_wrap_angle(heading + stcc_q16_mul(0x1999, turn));
}

void stcc_update_race_camera(unsigned index, const StccVehiclePose *subject) {
    RaceCamera *camera = &cameras[index];
    StccRaceView *view = &stcc_session.view[index];

    update_pitch(camera, stcc_grid.body[index].acceleration[2]);
    if (view->mode == STCC_VIEW_CHASE || view->mode == STCC_VIEW_DISTANT)
        camera->heading = follow_heading(camera->heading, subject);
    else
        camera->heading = stcc_wrap_angle(subject->rotation[1]);

    uint32_t translation[3];
    switch (view->mode) {
    case STCC_VIEW_PRIMARY:
        stcc_scene.subdivision = 2;
        if (stcc_driving[index].pressed & STCC_DRIVE_CHANGE_VIEW) {
            camera->target_mode = STCC_VIEW_CHASE;
            view->mode = STCC_VIEW_CHASE;
        }
        translation[0] = 0;
        translation[1] = camera->distance - 0xccccu;
        translation[2] = 0xffff0a3e;
        stcc_scene_translate(translation);
        stcc_scene_rotate(STCC_Z, 0u - (uint32_t)(stcc_i32(subject->rotation[2]) / 2));
        stcc_scene_rotate(STCC_X, (uint32_t)(stcc_i32(subject->rotation[0] - camera->pitch) / -48));
        stcc_scene_rotate(STCC_Y, 0u - camera->heading);
        translate_subject(subject, 0);
        if (camera->target_mode == STCC_VIEW_CHASE)
            camera->distance = 0;
        return;
    case STCC_VIEW_CHASE: {
        stcc_scene.subdivision = 1;
        if (stcc_driving[index].pressed & STCC_DRIVE_CHANGE_VIEW)
            camera->target_mode = STCC_VIEW_PRIMARY;
        uint32_t offset = stcc_options.alternate_camera == 1 ? 0x1ccccu : 0x18000u;
        translation[0] = 0;
        translation[1] = 0xffff8000;
        translation[2] = stcc_q16_mul(camera->distance, 0x30000u) + offset;
        stcc_scene_translate(translation);
        stcc_scene_rotate(STCC_X, CAMERA_PITCH_BIAS - stcc_sar32(subject->rotation[0], 1));
        stcc_scene_rotate(STCC_Y, 0u - camera->heading);
        translate_subject(subject, 0xffffcccdu - stcc_q16_mul(camera->distance, 0x6666u));
        if (camera->target_mode == STCC_VIEW_PRIMARY) {
            camera->distance = stcc_q16_mul(camera->distance, 0xe666u);
            if (stcc_i32(camera->distance) < 0x1999) {
                camera->distance = 0;
                view->mode = STCC_VIEW_PRIMARY;
            }
        } else {
            camera->distance = 0x10000u - stcc_q16_mul(0x10000u - camera->distance, 0xe666u);
        }
        return;
    }
    case STCC_VIEW_DISTANT:
        translation[0] = 0;
        translation[1] = 0xffff8000;
        translation[2] = 0xa0000;
        stcc_scene_translate(translation);
        stcc_scene_rotate(STCC_X, CAMERA_PITCH_BIAS - stcc_sar32(subject->rotation[0], 1));
        stcc_scene_rotate(STCC_Y, 0u - camera->heading);
        translate_subject(subject, 0xffff6667);
        return;
    case STCC_VIEW_REVERSE:
        if (stcc_session.player_status[index] == STCC_DRIVER_ON_GRID) {
            camera->distance = 0x20000;
        } else {
            camera->distance -= 0x1999u;
            if (stcc_i32(camera->distance) < 0)
                camera->distance = 0;
        }
        translation[0] = 0;
        translation[1] = 0xffff0001;
        translation[2] = camera->distance + 0x40000u;
        stcc_scene_translate(translation);
        stcc_scene_rotate(STCC_X, 0u - stcc_sar32(subject->rotation[0] + CAMERA_PITCH_BIAS, 1));
        stcc_scene_rotate(STCC_Y, 0x3243fu - camera->heading);
        translate_subject(subject, 0);
        return;
    case STCC_VIEW_LEFT:
    case STCC_VIEW_RIGHT:
        translation[0] = view->mode == STCC_VIEW_RIGHT ? 0x1999u : 0xffffe667u;
        translation[1] = 0xffff0001;
        translation[2] = 0x3cccc;
        stcc_scene_translate(translation);
        stcc_scene_rotate(STCC_X, 0u - stcc_sar32(subject->rotation[0] + CAMERA_PITCH_BIAS, 1));
        stcc_scene_rotate(
            STCC_Y, (view->mode == STCC_VIEW_RIGHT ? 0x3333u : 0xffffcccdu) - camera->heading);
        translate_subject(subject, 0);
        return;
    case STCC_VIEW_APPROACH:
        cinematic_approach(camera, view);
        return;
    case STCC_VIEW_ORBIT:
        cinematic_orbit(camera, view, subject);
        return;
    case STCC_VIEW_BROADCAST:
        stcc_update_broadcast_camera();
        return;
    case STCC_VIEW_UNSET:
    case STCC_VIEW_RESET:
    default:
        camera->distance = 0;
        view->mode = STCC_VIEW_PRIMARY;
        camera->target_mode = STCC_VIEW_PRIMARY;
        return;
    }
}
