#ifndef STCC_GAME_WHEEL_CONTACT_H
#define STCC_GAME_WHEEL_CONTACT_H

#include "vehicle_motion.h"
#include "vehicle_parameters.h"

void stcc_vehicle_sample_wheels(StccVehicleBody *body,
                                StccWheelMotion *frame,
                                StccVehicleParameters *parameters,
                                StccDriverState control);

#endif
