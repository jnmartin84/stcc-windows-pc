#ifndef STCC_GAME_VEHICLE_AXLE_H
#define STCC_GAME_VEHICLE_AXLE_H
#include <stdint.h>
#include "vehicle_parameters.h"
#include "vehicle_motion.h"

void stcc_vehicle_apply_axles(StccWheelMotion *frame, StccVehicleParameters *parameters);
#endif
