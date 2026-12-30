#ifndef STCC_GAME_DRAFTING_H
#define STCC_GAME_DRAFTING_H

#include "vehicle_pose.h"

uint32_t stcc_vehicle_drafting_gap(const StccVehiclePose *following);
uint32_t stcc_vehicle_slipstream(const StccVehiclePose *source);

#endif
