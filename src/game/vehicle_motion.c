#include "fixed_point.h"
#include "vehicle_motion.h"
#include "matrix.h"
#include <string.h>
#include "math3d.h"

const uint32_t stcc_wheel_mounts[4][3] = {{0xffff4ccdu, 0xffff999au, 0x14cccu},
                                          {0xb333u, 0xffff999au, 0x14cccu},
                                          {0xffff4ccdu, 0xffff999au, 0xfffeb334u},
                                          {0xb333u, 0xffff999au, 0xfffeb334u}};

/* Only damp roll or pitch while the car is tipping away from level.
 * Both multiplications truncate independently. */
uint32_t stcc_vehicle_damp_tilt(uint32_t angle, uint32_t angular_velocity) {
    if ((angle ^ angular_velocity) & UINT32_C(0x80000000))
        return angle;

    uint32_t correction = stcc_q16_mul(angle, angle);
    if (stcc_i32(angle) < 0)
        correction = 0u - correction;
    return angle - stcc_q16_mul(0x1cccc, correction);
}

void stcc_chassis_predict(StccChassis *chassis,
                          const StccVehiclePose *car,
                          const uint32_t angular_velocity[3],
                          uint32_t forward[3]) {
    uint32_t rotation[3];
    uint32_t *matrix = chassis->matrix;
    for (unsigned axis = 0; axis < 3; ++axis) {
        rotation[axis] = car->rotation[axis] + angular_velocity[axis];
        chassis->center[axis] = car->position[axis] + car->velocity[axis];
        chassis->force[axis] = chassis->torque[axis] = 0;
    }

    stcc_matrix_from_rotation(matrix, rotation);
    for (unsigned axis = 0; axis < 3; ++axis) {
        matrix[axis * 4 + 3] = chassis->center[axis];
        forward[axis] = matrix[axis * 4 + 2];
        chassis->column_scale[axis] = matrix[axis] + matrix[axis + 4] + matrix[axis + 8];
    }
}

static void apply_torque(StccChassis *chassis, const uint32_t force[3], const uint32_t lever[3]) {
    /* The original force calculation scales by column sums. A rotation
     * here would change the way a car leans into turns. */
    uint32_t local[3], torque[3];
    for (unsigned axis = 0; axis < 3; ++axis)
        local[axis] = stcc_q16_mul(chassis->column_scale[axis], force[axis]);

    stcc_q16_cross(torque, local, lever);
    for (unsigned axis = 0; axis < 3; ++axis)
        chassis->torque[axis] -= torque[axis];
}

void stcc_chassis_load_wheel(StccChassis *chassis,
                             unsigned wheel,
                             uint32_t compression,
                             const uint32_t force[3]) {
    const uint32_t *mount = stcc_wheel_mounts[wheel];
    uint32_t lever[] = {mount[0], mount[1] + compression, mount[2]};
    apply_torque(chassis, force, lever);
    for (unsigned axis = 0; axis < 3; ++axis)
        chassis->force[axis] += force[axis];
}

void stcc_chassis_apply_inertia(StccChassis *chassis, const uint32_t acceleration[3]) {
    static const uint32_t mass_offset[] = {0, 0xffffb334u, 0};
    uint32_t drag[3];
    for (unsigned axis = 0; axis < 3; ++axis)
        drag[axis] = stcc_q16_mul(acceleration[axis], 0xc80000);
    apply_torque(chassis, drag, mass_offset);
}

void stcc_begin_wheel_motion(StccWheelMotion *frame,
                             const StccVehicleBody *body,
                             const uint32_t direction[3]) {
    frame->body = body;
    frame->track_direction = direction;
    frame->contact_segment = body->motion.player.segment;
    memcpy(frame->velocity, body->velocity, sizeof frame->velocity);
    memcpy(frame->angular_velocity, body->angular_velocity, sizeof frame->angular_velocity);

    stcc_matrix_from_rotation(frame->rotation, body->rotation);
    for (unsigned axis = 0; axis < 3; ++axis)
        frame->forward[axis] = frame->rotation[axis * 4 + 2];
}

void stcc_vehicle_predict_wheels(StccWheelMotion *frame, uint32_t angle) {
    const StccVehicleBody *body = frame->body;
    uint32_t rotation[3], matrix[12];
    for (unsigned axis = 0; axis < 3; ++axis) {
        rotation[axis] = body->rotation[axis] + frame->angular_velocity[axis];
        frame->predicted_center[axis] = body->position[axis] + frame->velocity[axis];
    }

    stcc_matrix_from_rotation(matrix, rotation);
    for (unsigned wheel = 0; wheel < 4; ++wheel) {
        uint32_t previous[3];
        stcc_transform_vector(previous, frame->rotation, stcc_wheel_mounts[wheel]);
        stcc_transform_vector(frame->position[wheel], matrix, stcc_wheel_mounts[wheel]);
        for (unsigned axis = 0; axis < 3; ++axis) {
            frame->position[wheel][axis] += frame->predicted_center[axis];
            frame->delta[wheel][axis] =
                frame->position[wheel][axis] - previous[axis] - body->position[axis];
        }
    }

    /* Both front wheels steer together. The rear axle follows the body. */
    memcpy(matrix, frame->rotation, sizeof matrix);
    stcc_matrix_rotate(matrix, STCC_Y, angle);
    for (unsigned axis = 0; axis < 3; ++axis)
        frame->steered[axis] = matrix[axis * 4 + 2];
}

void stcc_vehicle_sum_wheel_forces(StccWheelMotion *frame) {
    const StccVehiclePlayerBody *player = &frame->body->motion.player;
    for (unsigned axis = 0; axis < 3; ++axis)
        frame->torque[axis] = frame->force[axis] = 0;

    for (unsigned wheel = 0; wheel < 4; ++wheel) {
        const uint32_t *force = frame->contact_force[wheel];
        uint32_t local[3], cross[3];
        const uint32_t lever[3] = {stcc_wheel_mounts[wheel][0],
                                   player->compression[wheel] - 0x6666u,
                                   stcc_wheel_mounts[wheel][2]};
        stcc_unrotate_vector(local, frame->rotation, force);
        stcc_q16_cross(cross, local, lever);
        for (unsigned axis = 0; axis < 3; ++axis) {
            frame->torque[axis] -= cross[axis];
            frame->force[axis] += force[axis];
        }
    }
}

void stcc_apply_wheel_forces(StccWheelMotion *frame, uint32_t inverse_mass) {
    for (unsigned axis = 0; axis < 3; ++axis) {
        frame->force[axis] = stcc_q16_mul(frame->force[axis], inverse_mass);
        frame->velocity[axis] += frame->force[axis];
        frame->angular_velocity[axis] +=
            stcc_q16_mul(frame->torque[axis], frame->body->turn_factor[axis]);
    }
}
