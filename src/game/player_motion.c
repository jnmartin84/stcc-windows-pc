#include "player_motion.h"
#include "fixed_point.h"
#include "session_control.h"
#include "matrix.h"
#include "math3d.h"
#include <string.h>

StccPlayerMotionState stcc_player_motion;

static void align_to_course(StccWheelMotion *frame) {
    const StccVehicleBody *body = frame->body;
    uint32_t heading[3];
    stcc_heading_vector(heading, body->rotation[1]);
    uint32_t turn = stcc_cross_y(heading, frame->track_direction);
    uint32_t steering = stcc_q16_mul(0x28f, stcc_q16_mul(turn, body->motion.player.forward_speed));

    for (unsigned axis = 0; axis < 3; ++axis) {
        frame->angular_velocity[axis] = stcc_q16_mul(frame->angular_velocity[axis], 0xa3d7);
        frame->velocity[axis] = stcc_q16_mul(frame->velocity[axis], 0xfae7);
    }
    frame->angular_velocity[1] += steering;
}

void stcc_vehicle_damp_player(StccWheelMotion *frame,
                              StccVehicleParameters *parameters,
                              StccDriverState control,
                              uint32_t neighbor) {
    const StccVehicleTuning *tuning = &parameters->tuning;
    StccVehicleParameterGround *ground = &parameters->ground;
    const uint32_t *inertia = frame->body->turn_factor;
    uint32_t drafting = stcc_player_motion.drafting;

    if (control >= STCC_DRIVER_ROLLING_START || stcc_session.motion_override)
        frame->velocity[0] = frame->velocity[2] = 0;

    uint32_t pitch = stcc_q16_mul(ground->pitch, tuning->handling.pitch_gain);
    uint32_t roll = stcc_q16_mul(ground->roll, tuning->handling.roll_gain);
    frame->angular_velocity[0] += stcc_q16_mul(pitch, inertia[0]);
    frame->angular_velocity[2] += stcc_q16_mul(roll, inertia[2]);
    if (control == STCC_DRIVER_FINISHING)
        align_to_course(frame);

    uint32_t turn_gain = stcc_q16_mul(tuning->handling.turn_gain, drafting + 0x10000u);
    uint32_t yaw =
        frame->angular_velocity[1] - stcc_q16_mul(turn_gain, ground->turn - ground->previous_turn);
    ground->previous_turn = ground->turn;
    frame->angular_velocity[1] = stcc_q16_mul(yaw, tuning->handling.yaw_retention);

    for (unsigned axis = 0; axis < 3; ++axis)
        frame->angular_velocity[axis] = stcc_limit_signed(frame->angular_velocity[axis], 0x147a);
    frame->angular_velocity[1] = stcc_limit_signed(frame->angular_velocity[1], 0x1999);

    uint32_t retention = tuning->handling.velocity_retention - parameters->front_damage;
    if (parameters->material)
        retention -= 0x83u;
    retention += stcc_q16_mul(neighbor, 0x10000u - retention);
    if (stcc_i32(retention) > 0x10000)
        retention = 0x10000;
    if (stcc_i32(drafting) > 0)
        retention += stcc_q16_mul(drafting, 0x10000u - retention);

    for (unsigned axis = 0; axis < 3; ++axis)
        frame->velocity[axis] = stcc_q16_mul(frame->velocity[axis], retention);
}

/* The counter callback can change control between damping and this step.
 * Integrate the angle before clearing angular velocity on an inactive car. */
void stcc_integrate_player(StccWheelMotion *frame,
                           StccVehicleBody *body,
                           StccDriverState control,
                           uint32_t override_motion) {
    for (unsigned axis = 0; axis < 3; ++axis) {
        body->rotation[axis] =
            stcc_wrap_angle(body->rotation[axis] + frame->angular_velocity[axis]);
        body->position[axis] += frame->velocity[axis];
        body->acceleration[axis] = control != STCC_DRIVER_ROLLING_START && !override_motion
                                       ? frame->velocity[axis] - body->velocity[axis]
                                       : 0;
        body->velocity[axis] = frame->velocity[axis];
        body->angular_velocity[axis] =
            control == STCC_DRIVER_INACTIVE ? 0 : frame->angular_velocity[axis];
    }
}
