#ifndef STCC_GAME_PLAYER_MOTION_H
#define STCC_GAME_PLAYER_MOTION_H
#include "vehicle_motion.h"
#include "vehicle_parameters.h"
/* Motion settings shared by the two local drivers. */
typedef struct StccPlayerMotionState {
    uint32_t drafting;
    uint32_t surface_scale, split_scale;
    bool drafting_enabled;
} StccPlayerMotionState;

extern StccPlayerMotionState stcc_player_motion;

void stcc_vehicle_damp_player(StccWheelMotion *frame,
                              StccVehicleParameters *parameters,
                              StccDriverState control,
                              uint32_t neighbor);
void stcc_integrate_player(StccWheelMotion *frame,
                           StccVehicleBody *body,
                           StccDriverState control,
                           uint32_t override_motion);
#endif
