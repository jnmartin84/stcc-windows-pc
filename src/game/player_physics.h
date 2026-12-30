#ifndef STCC_GAME_PLAYER_PHYSICS_H
#define STCC_GAME_PLAYER_PHYSICS_H
#include <stdint.h>
#include "vehicle_body.h"
/* The tangent is sampled before integration, including on a section crossing. */
void stcc_step_player(StccVehicleBody *body, const uint32_t direction[3]);
#endif
