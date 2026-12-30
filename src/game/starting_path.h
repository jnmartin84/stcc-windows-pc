#ifndef STCC_GAME_STARTING_PATH_H
#define STCC_GAME_STARTING_PATH_H
#include "vehicle_body.h"
#include <stdbool.h>

enum {
    STCC_RANKING_GRID = 9
};

void stcc_close_starting_paths(void);
void stcc_prepare_rolling_grid(unsigned course);
void stcc_prepare_starting_car(StccVehicleBody *body);
bool stcc_start_lead_car(void);
void stcc_advance_grid(void);

#endif
