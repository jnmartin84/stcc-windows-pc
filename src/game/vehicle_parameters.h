#ifndef STCC_GAME_VEHICLE_PARAMETERS_H
#define STCC_GAME_VEHICLE_PARAMETERS_H
#include "driving_input.h"
#include "vehicle_tuning.h"
typedef struct StccVehicleParameterTimers {
    uint32_t impact, ground, stall;
} StccVehicleParameterTimers;

typedef struct StccVehicleParameterGround {
    uint32_t height[4], previous_turn, turn, roll, pitch, inverse_mass;
} StccVehicleParameterGround;

typedef struct StccVehicleParameterSteering {
    uint32_t scale, filtered;
} StccVehicleParameterSteering;

typedef struct StccVehicleParameterDrive {
    uint32_t cooldown, brake, previous, rate, ratio, slip, factor;
} StccVehicleParameterDrive;

typedef struct StccVehicleSound {
    uint8_t pitch_event, exhaust_event, drivetrain_event, skid_event;
    uint8_t pitch, load, skid_level;
    bool skid_active;
} StccVehicleSound;

typedef struct StccVehicleParameters {
    const StccDrivingInput *input;
    uint32_t maximum_slip, entity;
    bool special_wear, sound_enabled, track_sound_enabled, control_enabled;
    uint8_t impact_wear_enabled, material;
    uint32_t front_grip, rear_grip, front_damage, rear_damage;
    uint32_t normal[5][3], contact_height[5];
    StccVehicleParameterTimers timers;
    StccVehicleParameterGround ground;
    StccVehicleParameterSteering steering;
    StccVehicleParameterDrive drive;
    StccVehicleSound sound;
    StccVehicleTuning tuning;
    /* A ghost replaces the active curves but leaves these recording IDs alone. */
    uint8_t front_type, rear_type;
} StccVehicleParameters;
struct StccVehicleBody;

StccVehicleParameters *stcc_vehicle_parameters_initialize(unsigned entity,
                                                          const StccDrivingInput *input);
StccVehicleParameters *stcc_vehicle_parameters(unsigned entity);
void stcc_vehicle_update_stall(StccVehicleParameters *parameters, uint32_t force_y);
uint32_t stcc_vehicle_sample_steering(StccVehicleParameters *parameters);
void stcc_update_player_pose(struct StccVehicleBody *body, const StccVehicleParameters *parameters);
void stcc_vehicle_reset_grip(StccVehicleParameters *parameters);

#endif
