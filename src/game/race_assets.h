#ifndef STCC_GAME_RACE_ASSETS_H
#define STCC_GAME_RACE_ASSETS_H
#include <stdint.h>

void stcc_prepare_race(unsigned course);
void stcc_show_race_card(unsigned course, uint32_t laps);
void stcc_load_race_art(unsigned course);
void stcc_load_staff(void);

#endif
