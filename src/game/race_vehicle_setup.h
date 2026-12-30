#ifndef STCC_GAME_RACE_VEHICLE_SETUP_H
#define STCC_GAME_RACE_VEHICLE_SETUP_H

#include "vehicle_pose.h"
#include "replay.h"
#include <stdbool.h>

void stcc_assign_grid_slots(void);
void stcc_place_grid_car(StccVehiclePose *car, unsigned index);
void stcc_place_player(unsigned player, bool rolling_start, const StccReplay *ghost);
void stcc_place_opponents(bool rolling_start);

#endif
