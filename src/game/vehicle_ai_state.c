#include "vehicle_ai_state.h"

#include "math3d.h"
#include "simulation_math.h"
#include "track_geometry.h"
#include "vehicle_motion.h"
#include <string.h>

static uint32_t spring_force(uint32_t *compression, uint32_t depth) {
    const uint32_t limit = 0x3333, stiffness = 0x166c40, damping = 0x285c73;
    uint32_t previous = *compression;
    if (stcc_i32(depth) < 0) {
        *compression = 0;
        return stcc_q16_mul(depth, 0xb3620);
    }

    uint32_t bump = 0;
    if (depth > limit) {
        bump = stcc_q16_mul(depth - limit, 0xfa0000);
        depth = limit;
    }

    *compression = depth;
    uint32_t force =
        bump + stcc_q16_mul(depth, stiffness) - stcc_q16_mul(previous - depth, damping);
    return stcc_i32(force) < 0 ? 0 : force;
}

static void wall_impulse(uint32_t impulse[3],
                         const uint32_t wheel[3],
                         const uint32_t center[3],
                         const StccTrackContact *contact,
                         bool learned) {
    static const uint32_t up[] = {0, 0x10000, 0};
    uint32_t offset[3], tangent[3];
    for (unsigned axis = 0; axis < 3; ++axis)
        offset[axis] = wheel[axis] - center[axis];
    stcc_q16_cross(tangent, up, contact->normal);

    uint32_t moment = stcc_q16_dot(offset, tangent);
    uint32_t denominator = stcc_q16_mul(0x3e80000, stcc_q16_mul(moment, moment)) + 0xfa00000u;
    uint32_t ratio;
    if (learned)
        ratio = stcc_q16_ratio(0x1f40000, denominator);
    else
        ratio = stcc_q16_quotient(0x1f40000, denominator);

    uint32_t strength = stcc_q16_mul(stcc_q16_mul(ratio, 0xfa00000), contact->depth);
    for (unsigned axis = 0; axis < 3; ++axis)
        impulse[axis] += stcc_q16_mul(contact->normal[axis], strength);
}

void stcc_ai_apply_contacts(StccAiFrame *frame, StccVehicleBody *body) {
    StccVehiclePose *car = &body->pose;
    StccVehicleOpponentBody *opponent = &body->motion.opponent;
    StccVehicleImpact *impact = stcc_vehicle_impact(car->entity);
    StccChassis chassis;
    for (unsigned axis = 0; axis < 3; ++axis)
        frame->angular_velocity[axis] =
            axis == 1 ? car->yaw_velocity : body->angular_velocity[axis];

    stcc_chassis_predict(&chassis, car, frame->angular_velocity, frame->forward);

    uint32_t segment = opponent->segment & 0xfffu;
    for (unsigned wheel = 0; wheel < 4; ++wheel) {
        const uint32_t *mount = stcc_wheel_mounts[wheel];
        uint32_t position[3];
        stcc_transform_point(position, chassis.matrix, mount);

        StccTrackContact contact;
        stcc_sample_track(&contact, position, chassis.center, segment);

        segment = contact.segment;
        if (wheel == 0)
            opponent->segment = segment;

        car->surfaces.wheel[wheel] = contact.surface;
        uint32_t *force = opponent->wheel_force[wheel];
        if (contact.wall) {
            /* A wall imparts an impulse and keeps the previous spring load. */
            wall_impulse(impact->linear, position, chassis.center, &contact, opponent->learned);
            opponent->speed = stcc_q16_mul(opponent->speed, 0xfefa);
        } else {
            car->height[wheel] = position[1] - car->position[1] + contact.depth;
            uint32_t load = spring_force(&car->compression[wheel], contact.depth);
            for (unsigned axis = 0; axis < 3; ++axis)
                force[axis] = stcc_q16_mul(contact.normal[axis], load);
        }

        stcc_chassis_load_wheel(&chassis, wheel, car->compression[wheel], force);
    }

    stcc_chassis_apply_inertia(&chassis, body->acceleration);
    for (unsigned axis = 0; axis < 3; ++axis) {
        uint32_t *turn = &impact->angular[axis];
        *turn = stcc_q16_mul(*turn, 0x4000);
        frame->angular_velocity[axis] +=
            stcc_q16_mul(chassis.torque[axis] + *turn, body->turn_factor[axis]);

        frame->force[axis] = stcc_q16_mul(chassis.force[axis] + impact->linear[axis], 65);
        frame->velocity[axis] = car->velocity[axis] + frame->force[axis];
        frame->planar_velocity[axis] = axis == 1 ? 0 : frame->velocity[axis];
    }
}

void stcc_ai_integrate(const StccAiFrame *frame, StccVehicleBody *body, uint32_t damping) {
    StccVehiclePose *car = &body->pose;
    uint32_t velocity[3] = {frame->planar_velocity[0],
                            frame->velocity[1] + frame->planar_velocity[1],
                            frame->planar_velocity[2]};

    bool learned = body->motion.opponent.learned;
    if (!learned) {
        if (stcc_vehicle_disabled(car))
            memset(velocity, 0, sizeof velocity);
        else
            car->surfaces = (StccWheelSurfaces){0};
    }

    for (unsigned axis = 0; axis < 3; ++axis) {
        car->position[axis] += velocity[axis];
        body->acceleration[axis] = learned ? 0 : velocity[axis] - car->velocity[axis];
        body->angular_velocity[axis] = stcc_limit_signed(frame->angular_velocity[axis], 0x6666);
        car->rotation[axis] = stcc_wrap_angle(car->rotation[axis] + body->angular_velocity[axis]);
    }

    car->velocity[0] = stcc_q16_mul(velocity[0], damping);
    car->velocity[1] = velocity[1] - 734u;
    car->velocity[2] = stcc_q16_mul(velocity[2], damping);
    car->yaw_velocity = stcc_q16_mul(body->angular_velocity[1], damping);
    car->rotation[2] = stcc_vehicle_damp_tilt(car->rotation[2], body->angular_velocity[2]);
    car->rotation[0] = stcc_vehicle_damp_tilt(car->rotation[0], body->angular_velocity[0]);

    uint32_t wheel_rate = stcc_q16_mul(stcc_q16_dot(frame->forward, velocity), 0x35555);
    car->wheel_angle = stcc_wrap_angle(car->wheel_angle + wheel_rate);
}
