#ifndef STCC_GAME_VEHICLE_DRIVE_H
#define STCC_GAME_VEHICLE_DRIVE_H

#include "vehicle_body.h"
#include "vehicle_motion.h"
#include "vehicle_parameters.h"

void stcc_vehicle_drive(StccVehicleBody *body,
                        StccVehicleParameters *parameters,
                        const StccWheelMotion *frame);

#endif
