#ifndef STCC_GAME_RACE_CAMERA_H
#define STCC_GAME_RACE_CAMERA_H

#include "race_view.h"
#include "vehicle_pose.h"

void stcc_start_race_camera(unsigned index, StccViewMode mode);
void stcc_start_grid_camera(bool lead_car);
void stcc_apply_camera_input(bool reset_distance);
void stcc_update_race_camera(unsigned index, const StccVehiclePose *subject);

#endif
