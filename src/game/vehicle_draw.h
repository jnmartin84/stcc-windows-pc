#ifndef STCC_GAME_VEHICLE_DRAW_H
#define STCC_GAME_VEHICLE_DRAW_H
#include <stdint.h>
#include "vehicle_pose.h"
uint32_t stcc_vehicle_screen_size(const StccVehiclePose *car);
void stcc_draw_vehicle(const StccVehiclePose *car, int detailed);
void stcc_draw_optional_vehicle(const StccVehiclePose *car);
void stcc_draw_vehicle_marker(const StccVehiclePose *car);

#endif
