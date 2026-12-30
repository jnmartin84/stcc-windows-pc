#include "session_control.h"
#include "sound_events.h"
#include "vehicle_contacts.h"
#include "vehicle_response.h"
#include "track_geometry.h"
#include "game_error.h"
#include "vehicle_parameters.h"
#include "matrix.h"
#include "math3d.h"
#include "collision_numeric.h"
#include "vehicle_motion.h"
#include <string.h>
#include "race_options.h"
#include "native_state.h"
#include <stdbool.h>

static const uint32_t body_points[5][3] = {{0xffff0000u, 0, 0x20000},
                                           {0x10000, 0, 0x20000},
                                           {0xffff0000u, 0, 0xfffe0000u},
                                           {0x10000, 0, 0xfffe0000u},
                                           {0, 0, 0x20000}};

static uint32_t collision_force(const uint32_t point[3],
                                const uint32_t center[3],
                                const uint32_t normal[3],
                                uint32_t depth,
                                uint32_t stiffness,
                                uint32_t mass,
                                uint32_t force[3],
                                uint32_t lever[3]) {
    const uint32_t up[3] = {0, 0x10000, 0};
    uint32_t offset[3], factor, scale;
    unsigned axis;
    for (axis = 0; axis < 3; ++axis)
        offset[axis] = point[axis] - center[axis];
    stcc_q16_cross(lever, up, normal);
    factor = stcc_collision_factor(stcc_q16_dot(offset, lever), stiffness, mass);
    scale = stcc_q16_mul(factor, depth);
    for (axis = 0; axis < 3; ++axis)
        force[axis] = stcc_q16_mul(normal[axis], scale);
    return stcc_vector_length(force);
}

static void impact_wear(StccVehicleParameters *parameters, unsigned contact, uint32_t force) {
    static const uint8_t rear[6] = {0, 0, 1, 1, 0, 1};
    uint32_t limit, value, *damage;
    float coefficient;
    unsigned shift;
    if (parameters->impact_wear_enabled != 1)
        return;
    if (rear[contact]) {
        limit = 0x9999;
        coefficient = 1.0f / 1900.0f;
        shift = 1;
        damage = &parameters->rear_damage;
    } else {
        limit = 0x1999;
        coefficient = 1.0f / 19900.0f;
        shift = 4;
        damage = &parameters->front_damage;
    }
    value = *damage;
    if (stcc_i32(value) >= stcc_i32(limit))
        return;
    if (stcc_i32(force) >= 0x1f40000)
        force = 0x1f40000;
    *damage = value + stcc_sar32(stcc_scale_float(force, coefficient), shift);
}

void stcc_vehicle_ground_response(StccWheelMotion *frame, StccVehicleParameters *parameters) {
    StccVehicleParameterTimers *timers = &parameters->timers;
    uint32_t scale = parameters->ground.inverse_mass;
    const StccVehicleImpact *impact = stcc_vehicle_impact(parameters->entity);
    uint32_t length = stcc_vector_length(impact->linear);
    if (!length)
        return;

    if (timers->ground)
        --timers->ground;
    else if (stcc_i32(length) > 0x60000) {
        if (stcc_session.player_status[parameters->entity] == STCC_DRIVER_RACING)
            stcc_trigger_sound(STCC_SFX_CAR_IMPACT);
        timers->ground = 5;
    }

    for (unsigned axis = 0; axis < 3; ++axis) {
        frame->velocity[axis] += stcc_q16_mul(impact->linear[axis], scale);
        uint32_t torque = stcc_q16_mul(impact->angular[axis], frame->body->turn_factor[axis]);
        frame->angular_velocity[axis] += stcc_q16_mul(torque, 0x8000);
    }

    uint32_t value = parameters->front_damage;
    if (parameters->impact_wear_enabled == 1 && stcc_i32(value) < 0x10000) {
        if (stcc_i32(length) >= 0x640000)
            length = 0x640000;
        parameters->front_damage = value + stcc_sar32(stcc_scale_float(length, 1.0f / 20000.0f), 4);
    }
}

static void deflect_first_impact(const StccWheelMotion *frame,
                                 const uint32_t normal[3],
                                 uint32_t magnitude,
                                 uint32_t lever[3],
                                 uint32_t force[3]) {
    stcc_vector_project(lever, lever, frame->track_direction);
    stcc_vector_normalize(lever, lever);
    uint32_t correction = stcc_q16_mul(stcc_q16_dot(normal, frame->forward), magnitude);
    if (stcc_options.game_mode == STCC_MODE_REVERSE_CHALLENGE)
        correction = 0u - correction;
    for (unsigned axis = 0; axis < 3; ++axis)
        force[axis] -= stcc_q16_mul(lever[axis], correction);
}

static uint32_t sweep_body(StccWheelMotion *frame,
                           StccVehicleParameters *parameters,
                           const uint32_t matrix[12],
                           uint32_t stiffness,
                           uint32_t mass,
                           StccVehicleImpact *impact) {
    uint32_t peak = 0;
    bool first_contact = true;
    for (unsigned i = 0; i < 5; ++i) {
        StccTrackContact contact;
        uint32_t point[3];
        stcc_transform_point(point, matrix, body_points[i]);
        stcc_sample_track(&contact, point, frame->predicted_center, frame->contact_segment);
        frame->contact_segment = contact.segment;

        memcpy(parameters->normal[i], contact.normal, sizeof contact.normal);
        if (!contact.wall) {
            parameters->contact_height[i] = point[1] + contact.depth;
            continue;
        }

        uint32_t force[3], lever[3], local[3], torque[3];
        uint32_t magnitude = collision_force(point,
                                             frame->predicted_center,
                                             contact.normal,
                                             contact.depth,
                                             stiffness,
                                             mass,
                                             force,
                                             lever);
        impact_wear(parameters, i, magnitude);
        if (stcc_i32(magnitude) > stcc_i32(peak))
            peak = magnitude;
        if (first_contact) {
            deflect_first_impact(frame, contact.normal, magnitude, lever, force);
            first_contact = false;
        }
        parameters->contact_height[i] = 0xd8f10000u;

        /* Each point contributes independently. Summing wrapped words here
         * avoids storing a second set of forces for a later reverse pass. */
        stcc_unrotate_vector(local, frame->rotation, force);
        stcc_q16_cross(torque, local, body_points[i]);
        for (unsigned axis = 0; axis < 3; ++axis) {
            impact->angular[axis] -= torque[axis];
            impact->linear[axis] += force[axis];
        }
    }

    if (parameters->timers.impact)
        --parameters->timers.impact;
    else if (stcc_i32(peak) > 0x40000 && parameters->control_enabled) {
        stcc_trigger_sound(STCC_SFX_FIRST_WALL_IMPACT + (stcc_random() & 7u));
        parameters->timers.impact = 10;
    }
    return peak;
}

void stcc_vehicle_collision_response(StccWheelMotion *frame, StccVehicleParameters *parameters) {
    if (!frame || !frame->track_direction)
        stcc_fatal("Body collision requires a track and direction");

    uint32_t rotation[3], matrix[12];
    for (unsigned axis = 0; axis < 3; ++axis) {
        rotation[axis] = frame->body->rotation[axis] + frame->angular_velocity[axis];
        frame->predicted_center[axis] = frame->body->position[axis] + frame->velocity[axis];
    }

    stcc_matrix_from_rotation(matrix, rotation);
    for (unsigned axis = 0; axis < 3; ++axis)
        matrix[axis * 4 + 3] = frame->predicted_center[axis];

    uint32_t stiffness = parameters->tuning.handling.yaw_inertia;
    uint32_t mass = parameters->tuning.handling.mass;
    StccVehicleImpact impact = {0};
    uint32_t peak_force = sweep_body(frame, parameters, matrix, stiffness, mass, &impact);
    if (!peak_force)
        return;

    uint32_t speed = stcc_vector_normalize(frame->velocity, frame->velocity);
    speed -= stcc_q16_mul(peak_force, 0x83);
    if (stcc_i32(speed) < 0)
        speed = 0;

    /* X uses the full reciprocal. Y and Z use the rounded stored value. */
    uint32_t retained, stored;
    stcc_collision_inverse_mass(mass, &retained, &stored);
    for (unsigned axis = 0; axis < 3; ++axis) {
        frame->velocity[axis] = stcc_q16_mul(frame->velocity[axis], speed) +
                                stcc_q16_mul(impact.linear[axis], axis ? stored : retained);
        frame->angular_velocity[axis] +=
            stcc_q16_mul(impact.angular[axis], frame->body->turn_factor[axis]);
    }
}
