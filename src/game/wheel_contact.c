#include "wheel_contact.h"

#include <stdbool.h>
#include "fixed_point.h"
#include "math3d.h"
#include "game_error.h"
#include "race_ranking.h"
#include "track_geometry.h"

static uint32_t suspension_force(StccVehiclePlayerBody *player,
                                 const StccVehicleTuning *tuning,
                                 unsigned wheel,
                                 uint32_t depth) {
    const uint32_t travel = 0x3333;
    const StccHandling *car = &tuning->handling;
    const uint32_t spring = wheel < 2 ? car->front_spring : car->rear_spring;
    const uint32_t damping = wheel < 2 ? car->front_damping : car->rear_damping;
    uint32_t bump = 0;
    if (depth > travel) {
        bump = stcc_q16_mul(depth - travel, stcc_sar32(car->mass, 2));
        depth = travel;
    }

    uint32_t rebound = player->compression[wheel] - depth;
    player->compression[wheel] = depth;
    uint32_t force = bump + stcc_q16_mul(depth, spring) - stcc_q16_mul(rebound, damping);
    return stcc_i32(force) < 0 ? 0 : force;
}

static void measure_slip(StccVehiclePlayerBody *player,
                         const StccWheelMotion *frame,
                         unsigned wheel,
                         const uint32_t normal[3]) {
    uint32_t side[3], tangent[3], projected[3], sliding[3];
    stcc_q16_cross(side, normal, wheel < 2 ? frame->steered : frame->forward);
    stcc_q16_cross(tangent, side, normal);
    stcc_vector_project(projected, normal, frame->delta[wheel]);

    for (unsigned axis = 0; axis < 3; ++axis)
        sliding[axis] = frame->delta[wheel][axis] - projected[axis];

    player->contact_side[wheel][0] = stcc_q16_dot(side, sliding);
    player->contact_side[wheel][1] = stcc_q16_dot(tangent, sliding);
}

static uint8_t sample_wheel(StccVehiclePlayerBody *player,
                            StccWheelMotion *frame,
                            StccVehicleParameters *parameters,
                            unsigned wheel,
                            StccDriverState control) {
    StccTrackContact contact;
    stcc_sample_track(
        &contact, frame->position[wheel], frame->predicted_center, frame->contact_segment);
    frame->contact_segment = contact.segment;

    uint32_t *force = frame->contact_force[wheel];
    bool has_plane = !contact.wall && !(contact.surface & STCC_SURFACE_MISSING);

    if (has_plane) {
        player->segment = contact.segment;
        parameters->ground.height[wheel] = contact.depth + frame->position[wheel][1];
    }

    if (has_plane && stcc_i32(contact.depth) > 0) {
        uint32_t *normal = parameters->normal[wheel];
        uint32_t load = suspension_force(player, &parameters->tuning, wheel, contact.depth);
        frame->suspension_force[wheel] = load;
        for (unsigned axis = 0; axis < 3; ++axis) {
            /* Add with word wrap before halving the history sample. */
            normal[axis] = stcc_sar32(contact.normal[axis] + normal[axis], 1);
            force[axis] = stcc_q16_mul(normal[axis], load);
        }

        if (control != STCC_DRIVER_ROLLING_START)
            measure_slip(player, frame, wheel, normal);
    } else {
        force[0] = force[2] = 0;
        force[1] = has_plane ? stcc_q16_mul(contact.depth, 0x59b10) : 0;
        frame->suspension_force[wheel] = 0;
        player->compression[wheel] = 0;
        player->contact_side[wheel][0] = player->contact_side[wheel][1] = 0;
    }

    return contact.surface;
}

void stcc_vehicle_sample_wheels(StccVehicleBody *body,
                                StccWheelMotion *frame,
                                StccVehicleParameters *parameters,
                                StccDriverState control) {
    StccVehiclePlayerBody *player = &body->motion.player;
    for (unsigned wheel = 0; wheel < 4; ++wheel) {
        body->surfaces.wheel[wheel] = sample_wheel(player, frame, parameters, wheel, control);

        /* Only the first wheel determines the section. Later samples
         * advance the search seed for the next wheel. */
        if (wheel == 0)
            player->section = player->segment & 0xfffu;
    }
}
