#include "car_variants.h"
#include "track_scene.h"
#include "fixed_point.h"
#include <string.h>
#include "session_control.h"
#include "player_motion.h"
#include "race_options.h"
#include "replay_settings.h"
#include "vehicle_sound.h"
#include "vehicle_contacts.h"
#include "vehicle_body.h"
#include "vehicle_tuning.h"
#include "vehicle_learning.h"
#include "vehicle_parameters.h"
#include "game_error.h"
#include "vehicle_pose.h"

#include "simulation_math.h"

static void initialize_engine(StccVehicleBody *body, StccVehicleParameters *parameters) {
    body->motion.player.engine =
        (StccVehicleEngine){.previous_rate = 0x6fb37,
                            .rate = 0x7d00000,
                            .mode = (uint8_t)stcc_session.selection[body->pose.slot].transmission,
                            .gear = 1,
                            .duration = 60};
    parameters->drive.rate = 0x3200000;
    stcc_setup_vehicle_sound(parameters);
}

void stcc_vehicle_set_race_scales(void) {
    StccPlayerMotionState *motion = &stcc_player_motion;
    unsigned course = stcc_active_course();
    motion->surface_scale = course >= 4 && course <= 6 ? 0xe666 : 0x10000;
    motion->split_scale = stcc_options.side == STCC_SIDE_PC ? 0x115c2 : 0x103c3;
}

uint32_t stcc_vehicle_sample_steering(StccVehicleParameters *parameters) {
    StccVehicleParameterSteering *steering = &parameters->steering;
    uint32_t target = stcc_vehicle_steering_value(parameters->input->steering, steering->scale);
    steering->filtered += stcc_q16_mul(target - steering->filtered, 0xfd70);
    return 0u - steering->filtered;
}

static void configure_driver(StccVehicleParameters *parameters, uint32_t car) {
    StccGameMode mode = stcc_options.game_mode;
    StccPlayerMotionState *motion = &stcc_player_motion;
    motion->drafting_enabled = false;
    if (mode == STCC_MODE_MIRROR_CHALLENGE || mode == STCC_MODE_PYLON_CHALLENGE ||
        mode == STCC_MODE_REVERSE_CHALLENGE) {
        parameters->control_enabled = true;
        parameters->sound_enabled = true;
        parameters->track_sound_enabled = mode != STCC_MODE_MIRROR_CHALLENGE;
        return;
    }

    bool local = parameters->entity == 0;
    bool paired = stcc_session.paired_active;
    bool audible = !stcc_session.championship_ending;
    uint32_t selection = stcc_active_course();
    bool silent_track =
        stcc_session.race_modifier != 0 && (selection == 5 || selection == 7 || selection == 8);
    parameters->track_sound_enabled = !paired && !silent_track;
    parameters->control_enabled =
        local ? audible : mode == STCC_MODE_PAIRED || mode == STCC_MODE_RIVAL;
    parameters->sound_enabled = (local || paired) && audible;
    parameters->special_wear = car == STCC_KIND_SUPRA || car == STCC_KIND_MERCEDES ||
                               car == STCC_KIND_MERCEDES_ALT || car == STCC_KIND_PROTO;
    if (stcc_options.side == STCC_SIDE_PC) {
        parameters->impact_wear_enabled = stcc_options.damage == 1 && (local || paired);
        if (mode == STCC_MODE_CHAMPIONSHIP || mode == STCC_MODE_GRAND_PRIX ||
            mode == STCC_MODE_EXHIBITION)
            motion->drafting_enabled = stcc_options.boost == 1;
        else if (mode == STCC_MODE_PAIRED || mode == STCC_MODE_RIVAL)
            motion->drafting_enabled = stcc_options.drafting == 1;
    }
}

void stcc_update_player_pose(StccVehicleBody *body, const StccVehicleParameters *parameters) {
    const StccVehicleParameterGround *ground = &parameters->ground;
    StccVehiclePose *model = &body->pose;
    const StccVehiclePlayerBody *p = &body->motion.player;

    model->section = p->section;
    model->progress = p->progress;
    for (unsigned i = 0; i < 3; ++i) {
        model->position[i] = body->position[i];
        model->velocity[i] = body->velocity[i];
        model->rotation[i] = body->rotation[i];
    }
    model->display_turn = p->steering;
    model->wheel_angle = p->wheel_angle;
    for (unsigned i = 0; i < 4; ++i) {
        model->compression[i] = p->compression[i];
        model->height[i] = ground->height[i] - body->position[1];
    }
    model->surfaces = body->surfaces;
    model->yaw_velocity = body->angular_velocity[1];
}

void stcc_vehicle_reset_player(StccVehicleBody *body) {
    body->role = STCC_BODY_PLAYER;
    body->motion.player = (StccVehiclePlayerBody){0};
}

void stcc_setup_player_car(StccVehicleBody *body,
                           const StccDrivingInput *input,
                           const StccVehicleSnapshot *snapshot) {
    if (!body || !input || body->pose.entity >= STCC_MAX_CARS || body->pose.slot >= 2)
        stcc_fatal("Player construction requires a vehicle, display state and input");

    stcc_vehicle_reset_player(body);
    body->pose.kind = body->kind;
    body->pose.display_kind = body->display_kind;
    body->pose.edge_mode = 0;
    body->pose.stalled = 0;

    StccVehicleParameters *parameters =
        stcc_vehicle_parameters_initialize(body->pose.entity, input);
    StccVehiclePlayerBody *player = &body->motion.player;
    StccPlayerMotionState *motion = &stcc_player_motion;
    configure_driver(parameters, body->kind);

    if (snapshot) {
        stcc_tune_from_replay(parameters, snapshot);
    } else {
        const StccVehicleConfiguration *selected = stcc_selected_configuration(body->pose.entity);
        stcc_tune_car(parameters,
                      body->kind,
                      stcc_options.side == STCC_SIDE_PC,
                      stcc_session.race_modifier != 0,
                      selected ? &selected->setup : NULL);
    }

    initialize_engine(body, parameters);

    memset(body->acceleration, 0, sizeof body->acceleration);
    memset(body->velocity, 0, sizeof body->velocity);
    memset(body->angular_velocity, 0, sizeof body->angular_velocity);
    parameters->ground.inverse_mass = stcc_q16_ratio(0x10000, parameters->tuning.handling.mass);
    body->turn_factor[0] = 0x20;
    body->turn_factor[1] = stcc_q16_ratio(0x10000, parameters->tuning.handling.yaw_inertia);
    body->turn_factor[2] = 0x41;

    for (unsigned i = 0; i < 4; ++i) {
        player->compression[i] = 0x3333;
        parameters->normal[i][1] = 0x10000;
    }
    player->rest_steering = stcc_vehicle_sample_steering(parameters);
    stcc_update_player_pose(body, parameters);
    *stcc_vehicle_impact(body->pose.entity) = (StccVehicleImpact){0};
    stcc_vehicle_reset_grip(parameters);
    motion->drafting = 0;

    if (body->kind == STCC_KIND_PROTO)
        stcc_begin_learning();
}
