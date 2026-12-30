#ifndef STCC_GAME_RACE_HUD_DRAW_H
#define STCC_GAME_RACE_HUD_DRAW_H
#include <stdint.h>
#include <stdbool.h>

void stcc_reset_hud(void);
void stcc_select_ranking_sheet(void);
void stcc_draw_wrong_way(unsigned player);
void stcc_hud_sprite(int x, int y, unsigned image, int frame);
int stcc_hud_clock(int x, int y, uint32_t packed, unsigned image, bool omit_leading_zero);

void stcc_update_race_hud(uint32_t player);
void stcc_update_start_banner(unsigned player);
void stcc_hud_large_time(int x, int y, uint32_t packed);
void stcc_draw_replay_status(void);

#endif
