#ifndef STCC_GAME_VEHICLE_FEEDBACK_H
#define STCC_GAME_VEHICLE_FEEDBACK_H

#include "vehicle_parameters.h"

uint32_t stcc_drive_response_denominator(uint32_t mass);
void stcc_vehicle_drive_feedback(StccVehicleParameterDrive *drive,
                                 uint32_t speed,
                                 uint32_t engine_force);

#endif
