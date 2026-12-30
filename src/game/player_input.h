#ifndef STCC_GAME_PLAYER_INPUT_H
#define STCC_GAME_PLAYER_INPUT_H
#include <stddef.h>
#include "input_packet.h"
#include <stdint.h>
typedef struct StccPlayerInput {
    uint16_t held, pressed;
    bool unavailable;
} StccPlayerInput;

extern StccPlayerInput stcc_player_inputs[2];

enum StccMenuKey {
    STCC_MENU_PAGE_DOWN = 0x0010,
    STCC_MENU_PAGE_UP = 0x0040,
    STCC_MENU_CANCEL = 0x0100,
    STCC_MENU_SELECT = 0x0200,
    STCC_MENU_START = 0x0800,
    STCC_MENU_ACCEPT = 0x0600,
    STCC_MENU_CONFIRM = STCC_MENU_START | STCC_MENU_ACCEPT,
    STCC_MENU_UP = 0x1000,
    STCC_MENU_DOWN = 0x2000,
    STCC_MENU_LEFT = 0x4000,
    STCC_MENU_RIGHT = 0x8000,
    STCC_MENU_DIRECTIONS = 0xf000
};

typedef struct StccMenuRepeat {
    uint16_t previous[2], keys[2];
    uint32_t last_repeat[2];
} StccMenuRepeat;

void stcc_sample_viewport_keys(void);
void stcc_begin_menu_repeat(StccMenuRepeat *repeat);
void stcc_repeat_menu_keys(StccMenuRepeat *repeat,
                           unsigned player,
                           uint32_t now,
                           uint32_t delay_ms);
void stcc_clear_player_inputs(void);
void stcc_update_controls(void);
void stcc_exit_to_title(void);
void stcc_reset_race_controls(void);
#endif
