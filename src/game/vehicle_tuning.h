#ifndef STCC_GAME_VEHICLE_TUNING_H
#define STCC_GAME_VEHICLE_TUNING_H
#include "car_variants.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
struct StccVehicleBody;
struct StccDrivingInput;

/* The first 21 words of a recorded setup are the Q16 handling values.
 * The fourth coefficient is scaled and saved, but has no known live reader. */
typedef struct StccHandling {
    uint32_t velocity_retention, pitch_gain, roll_gain, replay_coefficient;
    uint32_t mass, yaw_inertia, yaw_retention, turn_gain;
    uint32_t front_grip, rear_grip, grip_scale, front_inertia, rear_inertia;
    uint32_t traction_limit, engine_force, brake_force;
    uint32_t front_spring, front_damping, rear_spring, rear_damping;
    uint32_t drive_split;
} StccHandling;

typedef struct StccVehicleTuning {
    StccHandling handling;
    const uint32_t *front, *rear;
    uint32_t gear_coefficient;
} StccVehicleTuning;

typedef struct StccVehicleSnapshot {
    StccHandling handling;
    uint8_t front_type, rear_type, impact_wear, reserved;
    uint32_t steering, gear_coefficient;
} StccVehicleSnapshot;

void stcc_setup_player_car(struct StccVehicleBody *body,
                           const struct StccDrivingInput *input,
                           const StccVehicleSnapshot *snapshot);

enum StccTuningSetting {
    STCC_TUNE_GEAR,
    STCC_TUNE_STEERING,
    STCC_TUNE_TRACTION,
    STCC_TUNE_FRONT_SPRING,
    STCC_TUNE_REAR_SPRING,
    STCC_TUNE_BRAKES,
    STCC_TUNING_COUNT
};

/* Date components in a saved setup are packed decimal, including the month. */
typedef struct StccSetupDate {
    uint8_t century, year, month, day, hour, minute;
} StccSetupDate;

typedef struct StccCarSetup {
    uint8_t vehicle, transmission;
    int8_t adjustment[STCC_TUNING_COUNT];
    StccSetupDate saved;
} StccCarSetup;

typedef struct StccVehicleConfiguration {
    StccCarSetup setup;
    uint8_t reserved[2];
} StccVehicleConfiguration;

struct StccVehicleParameters;

void stcc_tune_car(struct StccVehicleParameters *parameters,
                   StccCarKind kind,
                   bool pc,
                   bool alternate,
                   const StccCarSetup *setup);
void stcc_tune_from_replay(struct StccVehicleParameters *parameters,
                           const StccVehicleSnapshot *snapshot);
uint32_t stcc_tyre_response(const uint32_t *curve, uint32_t coordinate);
uint32_t stcc_engine_torque(uint32_t rate);
uint32_t stcc_vehicle_steering_value(uint8_t input, uint32_t scale);

void stcc_vehicle_set_race_scales(void);

#endif
