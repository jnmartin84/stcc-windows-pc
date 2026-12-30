#ifndef STCC_GAME_VIEW_DIRECTION_H
#define STCC_GAME_VIEW_DIRECTION_H

#include "vehicle_pose.h"

/* The camera looks down this vector. The model uses the inverse rotation. */
void stcc_aim_camera(const uint32_t vector[3]);
void stcc_aim_model(const uint32_t vector[3]);
void stcc_orbit_vehicle(const StccVehiclePose *car, const uint32_t offset[3]);

#endif
