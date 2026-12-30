#ifndef STCC_GAME_RACE_RANKING_H
#define STCC_GAME_RACE_RANKING_H

#include "vehicle_body.h"

/* Slots stay fixed throughout a race. The camera orders nearby cars separately
 * from the standings, which are part of the session restored after a replay. */
typedef struct StccRaceGrid {
    StccVehicleBody body[STCC_MAX_CARS];
    const StccVehiclePose *nearby[STCC_MAX_CARS];
    uint8_t rank[STCC_MAX_CARS];
    unsigned slots_seen;
} StccRaceGrid;

extern StccRaceGrid stcc_grid;

void stcc_reset_grid(void);
const StccVehiclePose *stcc_previous_grid_pose(unsigned slot);
void stcc_update_standings(void);
void stcc_order_nearby_cars(unsigned player);

#endif
