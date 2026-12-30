#ifndef STCC_GAME_VEHICLE_EFFECTS_H
#define STCC_GAME_VEHICLE_EFFECTS_H

#include "vehicle_pose.h"

void stcc_vehicle_effects_initialize(void);
void stcc_reset_vehicle_effects(void);
void stcc_reset_surface_effects(void);
void stcc_emit_vehicle_effects(const StccVehiclePose *car);

#endif
