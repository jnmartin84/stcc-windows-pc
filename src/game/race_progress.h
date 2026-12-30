#ifndef STCC_GAME_RACE_PROGRESS_H
#define STCC_GAME_RACE_PROGRESS_H

#include "vehicle_body.h"

uint16_t stcc_wrap_lap_progress(uint16_t current, uint16_t previous);

void stcc_reset_splits(void);
void stcc_begin_splits(const StccVehicleBody *body);
void stcc_update_splits(const StccVehicleBody *body);
void stcc_finish_splits(const StccVehicleBody *body, uint32_t lap_time);
void stcc_advance_split_clock(void);
uint32_t stcc_take_split(unsigned player, uint32_t *difference);

#endif
