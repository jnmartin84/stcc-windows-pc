#include "car_variants.h"
#include "session_control.h"
#include "broadcast_camera.h"
#include "fixed_point.h"
#include "fixed_trig.h"
#include "game_error.h"
#include "matrix.h"
#include "math3d.h"
#include <stdbool.h>
#include "menu_playback.h"
#include "race_ranking.h"
#include "race_rules.h"
#include "track_scene.h"
#include "view_direction.h"

static struct {
    const StccVehiclePose *subject;
    unsigned course;
    uint32_t phase;
} camera;

bool stcc_use_broadcast_camera(void) {
    return stcc_replaying() || stcc_i32(stcc_session.selection[0].vehicle) >= STCC_CAR_PROTO_ALT;
}

void stcc_prepare_broadcast_camera(void) {
    unsigned count = stcc_race.participant_count;
    if (!count || count > STCC_MAX_CARS)
        stcc_fatal("Broadcast camera requires one to eight cars");
    /* Broadcast shots always follow the first driver, even on a split view. */
    camera.subject = &stcc_grid.body[0].pose;
    unsigned course = stcc_track_scene.course;
    camera.course = course ? course : 1;
    camera.phase = 0x3ed4f;
}

static bool
trackside_camera(const StccVehiclePose *subject, uint32_t position[3], uint32_t *scale) {
    static const int16_t sections[3][9] = {{80, 123, 182, 226, 249, 285, -1},
                                           {70, 101, 128, 147, 192, 223, 257, 263, -1},
                                           {70, 95, 141, 168, 199, 237, 271, -1}};
    static const unsigned families[7] = {0, 0, 1, 2, 0, 1, 2};
    if (camera.course >= 7)
        return false;

    int section = stcc_i16(subject->section);
    unsigned family = families[camera.course];
    int radius = stcc_session.championship_ending ? 9 : family == 1 ? 10 : 12;
    for (unsigned i = 0; sections[family][i] != -1; ++i) {
        int center = sections[family][i];
        if (center - radius < section && section < center + radius)
            return stcc_trackside_camera(family, i, position, scale);
    }
    return false;
}

static void look_from_track(const StccVehiclePose *subject, uint32_t position[3], uint32_t scale) {
    position[1] += 0x50000;
    uint32_t direction[3], translation[3] = {0};
    for (unsigned i = 0; i < 3; ++i)
        direction[i] = subject->position[i] - position[i];

    translation[2] = stcc_q16_mul(0u - stcc_vector_length(direction), scale);
    stcc_scene_translate(translation);
    stcc_aim_camera(direction);
    for (unsigned i = 0; i < 3; ++i)
        translation[i] = 0u - position[i];
    stcc_scene_translate(translation);
}

static void orbit_driver(const StccVehiclePose *subject) {
    /* The orbit samples X and Z one angular step ahead. The camera phase
     * advances by half that step with the original integer truncation. */
    uint32_t angle = stcc_wrap_angle(camera.phase + 1143);
    camera.phase = stcc_wrap_angle(camera.phase + 571);
    uint32_t translation[3] = {0u - stcc_scaled_sin(angle, 0x30000),
                               0u - (0x10000 + stcc_scaled_sin(1143, 0x10000)),
                               0u - stcc_scaled_cos(angle, 0x40000)};

    stcc_orbit_vehicle(subject, translation);
}

void stcc_update_broadcast_camera(void) {
    if (camera.course >= 9)
        stcc_fatal("Broadcast camera course exceeds its table");
    if (!camera.subject)
        stcc_fatal("Broadcast camera has no prepared subject");

    uint32_t position[3], scale;
    stcc_scene_identity();
    if (trackside_camera(camera.subject, position, &scale))
        look_from_track(camera.subject, position, scale);
    else
        orbit_driver(camera.subject);
}
