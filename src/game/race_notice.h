#ifndef STCC_GAME_RACE_NOTICE_H
#define STCC_GAME_RACE_NOTICE_H

#include <stdint.h>

void stcc_clear_race_notices(void);
void stcc_warn_wrong_way(unsigned player);
void stcc_show_time_bonus(void);
void stcc_update_race_notices(unsigned player);
void stcc_show_final_lap(void);
void stcc_begin_start_lights(unsigned player);
void stcc_schedule_race_sound(uint32_t event);

#endif
