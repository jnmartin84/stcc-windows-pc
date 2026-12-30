#ifndef STCC_GAME_VEHICLE_AI_H
#define STCC_GAME_VEHICLE_AI_H

#include "vehicle_body.h"

void stcc_setup_opponent(StccVehicleBody *body);
void stcc_setup_learned_driver(StccVehicleBody *body);
void stcc_step_opponent(StccVehicleBody *body);

#endif
