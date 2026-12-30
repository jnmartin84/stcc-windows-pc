#include "vehicle_axle.h"

#include "devices.h"
#include "math3d.h"
#include "player_motion.h"
#include "race_ranking.h"
#include "race_rules.h"
#include "session_control.h"
#include "simulation_math.h"
#include "vehicle_feedback.h"
#include "vehicle_tuning.h"

/* The index of the left wheel is also the start of each axle's pair. */
enum {
    FRONT = 0,
    REAR = 2
};

typedef struct AxleGrip {
    uint32_t capacity, limit;
} AxleGrip;

static uint32_t surface_grip(const StccWheelSurfaces *contact, unsigned axle) {
    static const uint32_t surfaces[] = {
        0xf333, 0x10000, 0x10000, 0xcccc, 0xeb85, 0xf333, 0x10000, 0x10000};
    const uint32_t left = surfaces[contact->wheel[axle] & STCC_MATERIAL_MASK];
    const uint32_t right = surfaces[contact->wheel[axle + 1] & STCC_MATERIAL_MASK];
    return stcc_q16_mul(left < right ? left : right, stcc_player_motion.surface_scale);
}

static AxleGrip axle_grip(const StccWheelMotion *frame,
                          const StccHandling *handling,
                          unsigned wheel,
                          uint32_t remaining) {
    uint32_t grip = wheel == FRONT ? handling->front_grip : handling->rear_grip;
    uint32_t load = frame->suspension_force[wheel] + frame->suspension_force[wheel + 1];
    uint32_t capacity = stcc_q16_mul(stcc_q16_mul(remaining, grip), handling->grip_scale);
    capacity = stcc_q16_mul(capacity, load);

    uint32_t surface = surface_grip(&frame->body->surfaces, wheel);
    uint32_t limit =
        stcc_limit_magnitude(capacity, stcc_q16_mul(handling->traction_limit, surface));

    /* The front limit scales with the split, but its capacity for lateral
     * force and braking remains unscaled. */
    uint32_t scale = stcc_player_motion.split_scale;
    if (wheel == REAR)
        capacity = stcc_q16_mul(capacity, scale);

    return (AxleGrip){capacity, stcc_q16_mul(limit, scale)};
}

static void wear(uint32_t *grip, uint32_t difference, uint32_t decay) {
    uint32_t remaining = *grip - stcc_q16_mul(difference, decay);
    *grip = stcc_i32(remaining) < 0x9999 ? 0x9999 : remaining;
}

static void add_forces(StccWheelMotion *frame,
                       const StccVehicleParameters *parameters,
                       unsigned wheel,
                       uint32_t lateral,
                       uint32_t longitudinal) {
    const uint32_t *compression = frame->body->motion.player.compression;
    uint32_t suspension = stcc_sar32(compression[wheel] + compression[wheel + 1], 1);
    uint32_t normal[3], local[3], torque[3], side[3], forward[3], combined[3];
    const uint32_t lever[3] = {0, suspension - 0x6666u, stcc_wheel_mounts[wheel][2]};
    for (unsigned axis = 0; axis < 3; ++axis)
        normal[axis] =
            stcc_sar32(parameters->normal[wheel][axis] + parameters->normal[wheel + 1][axis], 1);
    stcc_vector_normalize(normal, normal);

    stcc_q16_cross(side, normal, wheel == 0 ? frame->steered : frame->forward);
    stcc_q16_cross(forward, side, normal);
    for (unsigned axis = 0; axis < 3; ++axis)
        combined[axis] =
            stcc_q16_mul(forward[axis], longitudinal) + stcc_q16_mul(side[axis], lateral);

    stcc_unrotate_vector(local, frame->rotation, combined);
    stcc_q16_cross(torque, local, lever);
    for (unsigned axis = 0; axis < 3; ++axis) {
        frame->torque[axis] -= torque[axis];
        frame->force[axis] += combined[axis];
    }
}

/* Both axles share the brake clamp, combined force limit and tyre curve.
 * Keep the original division rules for the two lateral force calculations. */
static uint32_t apply_axle(StccWheelMotion *frame,
                           StccVehicleParameters *parameters,
                           unsigned wheel,
                           AxleGrip grip,
                           uint32_t share,
                           uint32_t decay) {
    const StccVehiclePlayerBody *player = &frame->body->motion.player;
    const StccVehicleTuning *tuning = &parameters->tuning;
    const bool front = wheel == FRONT;
    uint32_t inertia = front ? tuning->handling.front_inertia : tuning->handling.rear_inertia;
    uint32_t side = player->contact_side[wheel][0] + player->contact_side[wheel + 1][0];
    uint32_t forward = player->contact_side[wheel][1] + player->contact_side[wheel + 1][1];
    uint32_t speed = stcc_planar_length(side, forward);
    uint32_t slip =
        stcc_i32(speed) > stcc_i32(inertia) ? stcc_q16_quotient(side, speed) : side * 5u;
    uint32_t demand = stcc_q16_mul(slip, grip.capacity);
    uint32_t lateral =
        0u - (front ? stcc_q16_ratio(demand, inertia) : stcc_q16_quotient(demand, inertia));

    uint32_t longitudinal = stcc_q16_mul(share, player->engine.force);
    if (stcc_i32(longitudinal) < 0) {
        longitudinal = stcc_limit_magnitude(longitudinal, stcc_q16_mul(forward, 0x701d42));
        if (stcc_i32(forward) < 0)
            longitudinal = 0u - longitudinal;
    }

    uint32_t length = stcc_planar_length(lateral, longitudinal);
    if (stcc_i32(length) > stcc_i32(grip.limit)) {
        uint32_t ratio = stcc_q16_quotient(grip.limit, length);
        uint32_t excess = 0x10000u - ratio;
        if (stcc_i32(parameters->maximum_slip) < stcc_i32(excess))
            parameters->maximum_slip = excess;

        const uint32_t *curve = front ? tuning->front : tuning->rear;
        uint32_t response = stcc_tyre_response(curve, stcc_q16_mul(excess, 0x640000));
        ratio = stcc_q16_mul(ratio, response);
        lateral = stcc_q16_mul(lateral, ratio);
        longitudinal = stcc_q16_mul(longitudinal, ratio);
        wear(front ? &parameters->front_grip : &parameters->rear_grip, excess, decay);

        if (front && stcc_session.replay_mode != STCC_REPLAY_PLAYING) {
            unsigned player = frame->body != &stcc_grid.body[0];
            stcc_update_steering_force(player, side, speed, excess, lateral, stcc_timing.flipped);
        }
    }

    add_forces(frame, parameters, wheel, lateral, longitudinal);
    return longitudinal;
}

void stcc_vehicle_apply_axles(StccWheelMotion *frame, StccVehicleParameters *parameters) {
    const StccHandling *handling = &parameters->tuning.handling;
    uint32_t command = frame->body->motion.player.engine.force;
    bool single_race = stcc_race.setup.format == STCC_FORMAT_SINGLE_RACE;
    uint32_t rear_decay = 0x1d;
    if (!single_race) {
        parameters->front_grip = 0x10000;
        parameters->rear_grip = 0x10000;
    } else if (!stcc_session.race_modifier && parameters->special_wear)
        rear_decay = 0xe;

    uint32_t rear_grip = parameters->rear_grip - parameters->rear_damage;
    if (stcc_i32(rear_grip) < 0x6666)
        rear_grip = 0x6666;
    AxleGrip front = axle_grip(frame, handling, FRONT, parameters->front_grip);
    AxleGrip rear = axle_grip(frame, handling, REAR, rear_grip);

    uint32_t split = handling->drive_split;
    if (stcc_i32(command) < 0) {
        uint32_t total = front.capacity + rear.capacity;
        split = stcc_i32(total) > 0x10 ? stcc_q16_quotient(front.capacity, total) : 0x8000;
    }

    parameters->maximum_slip = 0;
    apply_axle(frame, parameters, FRONT, front, 0x10000u - split, 0x13);
    uint32_t drive = apply_axle(frame, parameters, REAR, rear, split, rear_decay);
    stcc_vehicle_drive_feedback(
        &parameters->drive, stcc_i32(drive) < 0x10 ? command : drive, command);
}
