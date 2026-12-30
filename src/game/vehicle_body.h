#ifndef STCC_GAME_VEHICLE_BODY_H
#define STCC_GAME_VEHICLE_BODY_H
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#include "vehicle_pose.h"
#include "vehicle_tuning.h"
typedef enum StccDriverState {
    STCC_DRIVER_RACING = 0,
    STCC_DRIVER_FINISHING = 1,
    STCC_DRIVER_ROLLING_START = 2,
    STCC_DRIVER_ON_GRID = 3,
    STCC_DRIVER_INACTIVE = 4
} StccDriverState;

typedef enum StccVehicleBodyRole {
    STCC_BODY_PLAYER,
    STCC_BODY_OPPONENT
} StccVehicleBodyRole;

typedef struct StccVehicleEngine {
    uint32_t throttle, previous_rate, rate;
    uint32_t mode, gear, duration, wheel_rate, force;
} StccVehicleEngine;

typedef struct StccVehiclePlayerBody {
    uint32_t rest_steering, brake_force, compression[4], steering;
    uint32_t wheel_angle, slip, forward_speed, segment;
    uint16_t section, progress;
    StccVehicleEngine engine;
    uint32_t contact_side[4][2];
} StccVehiclePlayerBody;

typedef struct StccOpponentInstruments {
    uint32_t rate, gear, gear_ticks;
} StccOpponentInstruments;

typedef struct StccVehicleOpponentBody {
    uint32_t wheel_force[4][3], speed, target_speed, lane;
    uint32_t segment, lap, progress_penalty;
    StccOpponentInstruments hud;
    uint32_t difficulty;
    bool learned, progress_scaled;
} StccVehicleOpponentBody;

typedef struct StccVehicleBody {
    /* Simulation updates can change the body while a neighbor, the camera
     * or a replay still needs the last completed pose. */
    StccVehiclePose pose;
    /* The podium and learned drivers can show a different car or livery. */
    uint8_t kind, display_kind;
    StccWheelSurfaces surfaces;
    uint32_t position[3], velocity[3], rotation[3], acceleration[3];
    uint32_t angular_velocity[3], mass, turn_factor[3];
    StccVehicleBodyRole role;

    union {
        StccVehiclePlayerBody player;
        StccVehicleOpponentBody opponent;
    } motion;
} StccVehicleBody;

void stcc_vehicle_reset_player(StccVehicleBody *body);

#endif
