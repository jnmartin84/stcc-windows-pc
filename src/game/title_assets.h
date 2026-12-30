#ifndef STCC_GAME_TITLE_ASSETS_H
#define STCC_GAME_TITLE_ASSETS_H
#include <stdint.h>
#include <stdbool.h>
void stcc_load_splash(bool primary);
void stcc_release_splash(bool primary);
void stcc_load_title_sheet(void);
void stcc_release_title_sheet(void);
void stcc_load_demo_overlay(void);
void stcc_release_demo_overlay(void);
void stcc_load_calendar(uint32_t page, int32_t day, int32_t hour);
void stcc_release_calendar(void);

#endif
