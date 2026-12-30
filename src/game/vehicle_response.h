#ifndef STCC_GAME_VEHICLE_RESPONSE_H
#define STCC_GAME_VEHICLE_RESPONSE_H
#include <stdint.h>
#include "vehicle_parameters.h"
struct StccWheelMotion;
void stcc_vehicle_ground_response(struct StccWheelMotion *frame, StccVehicleParameters *parameters);
void stcc_vehicle_collision_response(struct StccWheelMotion *frame,
                                     StccVehicleParameters *parameters);
#endif
