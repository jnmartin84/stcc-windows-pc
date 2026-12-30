#ifndef STCC_GAME_VEHICLE_AI_PLAN_H
#define STCC_GAME_VEHICLE_AI_PLAN_H

#include "track_guide.h"
#include "vehicle_ai_state.h"

uint32_t stcc_ai_lane(const uint32_t position[3], const StccTrackGuideLine *line);
void stcc_ai_plan(StccAiFrame *frame, StccVehicleBody *body);

#endif
