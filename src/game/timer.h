#ifndef STCC_GAME_TIMER_H
#define STCC_GAME_TIMER_H

#include <stdint.h>
#include <stdbool.h>

void stcc_clock_start(void);
uint32_t stcc_elapsed_ms(void);
void stcc_wait_menu_ticks(uint32_t ticks);

void stcc_reset_frame_timer(void);
void stcc_set_frame_skip_limit(unsigned limit);
void stcc_record_frame_time(void);
void stcc_hold_frame(void);
bool stcc_frame_due(void);
bool stcc_begin_render(void);
void stcc_wait_for_presentation(void);

#endif
