#include "race_progress.h"
#include "car_variants.h"
#include "fixed_point.h"
#include "session_control.h"
#include "race_options.h"
#include "player_physics.h"
#include "player_motion.h"
#include "game_error.h"
#include "vehicle_parameters.h"
#include "vehicle_motion.h"
#include "wheel_contact.h"
#include "vehicle_response.h"
#include "vehicle_drive.h"
#include "vehicle_axle.h"
#include "vehicle_tuning.h"
#include "drafting.h"
#include "vehicle_sound.h"
#include "vehicle_learning.h"
#include "vehicle_ai.h"
#include "math3d.h"

static void suspension_response(const uint32_t compression[4], StccVehicleParameterGround *ground) {
    const uint32_t gain = 0x4ffff;
    uint32_t roll = compression[0] - compression[1];
    uint32_t pitch = compression[0] + compression[1] - compression[2] - compression[3];

    ground->roll = stcc_q16_mul(roll, gain);
    ground->pitch = stcc_q16_mul(pitch, gain);
}

static void measure_turn(StccWheelMotion *motion,
                         StccVehiclePlayerBody *player,
                         StccVehicleParameterGround *ground) {
    player->forward_speed = stcc_q16_dot(motion->velocity, motion->forward);
    ground->turn = 0;

    if (stcc_i32(player->forward_speed) > 0x5ed0) {
        uint32_t direction[3], cross[3];
        stcc_vector_normalize(direction, motion->velocity);
        stcc_q16_cross(cross, direction, motion->forward);
        ground->turn = cross[1];
    }
}

static void integrate_player(StccVehicleBody *body,
                             StccWheelMotion *motion,
                             StccVehicleParameters *parameters,
                             uint32_t neighbor) {
    StccDriverState control = stcc_session.player_status[body->pose.entity];
    stcc_vehicle_damp_player(motion, parameters, control, neighbor);

    /* The counter callback can change control state before integration. */
    if (control == STCC_DRIVER_RACING)
        stcc_vehicle_update_stall(parameters, motion->force[1]);

    stcc_integrate_player(
        motion, body, stcc_session.player_status[body->pose.entity], stcc_session.motion_override);
}

void stcc_step_player(StccVehicleBody *body, const uint32_t direction[3]) {
    StccWheelMotion motion;
    if (!body)
        stcc_fatal("Player update has no vehicle metadata");

    if (body->kind == STCC_KIND_PROTO_ALT) {
        stcc_step_opponent(body);
        return;
    }

    if (body->role != STCC_BODY_PLAYER)
        stcc_fatal("Player update requires a player vehicle");
    StccVehicleParameters *parameters = stcc_vehicle_parameters(body->pose.entity);
    if (!parameters)
        stcc_fatal("Player update has no vehicle parameters");

    StccVehiclePlayerBody *player = &body->motion.player;
    StccPlayerMotionState *state = &stcc_player_motion;
    int has_traffic = stcc_i32(stcc_session.classified_count) > 1;
    state->drafting =
        has_traffic && state->drafting_enabled ? stcc_vehicle_drafting_gap(&body->pose) : 0;
    uint32_t neighbor = has_traffic && stcc_options.game_mode != STCC_MODE_TIME_TRIAL
                            ? stcc_vehicle_slipstream(&body->pose)
                            : 0;

    if (stcc_session.player_status[body->pose.entity] == STCC_DRIVER_RACING)
        player->steering = stcc_vehicle_sample_steering(parameters);

    body->rotation[2] = stcc_vehicle_damp_tilt(body->rotation[2], body->angular_velocity[2]);
    body->rotation[0] = stcc_vehicle_damp_tilt(body->rotation[0], body->angular_velocity[0]);
    body->velocity[1] -= 734u;

    stcc_begin_wheel_motion(&motion, body, direction);

    stcc_vehicle_drive(body, parameters, &motion);
    if (stcc_options.game_mode != STCC_MODE_TIME_TRIAL)
        stcc_vehicle_ground_response(&motion, parameters);

    stcc_vehicle_collision_response(&motion, parameters);

    suspension_response(player->compression, &parameters->ground);
    stcc_vehicle_predict_wheels(&motion, player->steering);

    measure_turn(&motion, player, &parameters->ground);
    StccDriverState control = stcc_session.player_status[body->pose.entity];
    stcc_vehicle_sample_wheels(body, &motion, parameters, control);
    stcc_vehicle_sum_wheel_forces(&motion);
    if (control != STCC_DRIVER_INACTIVE && control != STCC_DRIVER_ROLLING_START &&
        !stcc_session.motion_override)
        stcc_vehicle_apply_axles(&motion, parameters);

    stcc_apply_wheel_forces(&motion, parameters->ground.inverse_mass);
    integrate_player(body, &motion, parameters, neighbor);

    player->progress = stcc_wrap_lap_progress(player->section, player->progress);
    player->wheel_angle = stcc_wrap_angle(player->engine.wheel_rate + player->wheel_angle);
    stcc_update_tire_sounds(body, parameters);
    stcc_update_player_pose(body, parameters);

    if ((stcc_options.game_mode != STCC_MODE_TIME_TRIAL || body->pose.entity != 1) &&
        body->kind == STCC_KIND_PROTO && !stcc_replaying())
        stcc_learn_driving_line(body, direction);

    if (stcc_session.player_status[body->pose.entity] != STCC_DRIVER_INACTIVE &&
        parameters->track_sound_enabled)
        stcc_update_track_sound(player->segment & 0xfffu);
}
