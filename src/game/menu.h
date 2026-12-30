#ifndef STCC_GAME_MENU_H
#define STCC_GAME_MENU_H
#include <stdint.h>
#include <stdbool.h>
#include "player_input.h"
typedef enum StccMenuPage {
    STCC_PAGE_TITLE_INIT = 0,
    STCC_PAGE_ALTERNATE_START = 1,
    STCC_PAGE_ALTERNATE_SHOW = 2,
    STCC_PAGE_TITLE_START = 3,
    STCC_PAGE_TITLE_INPUT = 4,
    STCC_PAGE_PRIMARY_START = 5,
    STCC_PAGE_PRIMARY_SHOW = 6,
    STCC_PAGE_MODE_START = 7,
    STCC_PAGE_MODE_INPUT = 8,
    STCC_PAGE_RECORDS_START = 15,
    STCC_PAGE_RECORDS_INPUT = 16,
    STCC_PAGE_GARAGE_START = 19,
    STCC_PAGE_GARAGE_EDIT = 20,
    STCC_PAGE_GARAGE_EXIT = 21,
    STCC_PAGE_START_GAME = 28,
    STCC_PAGE_BOOT = 32,
    STCC_PAGE_EVENT_COUNTDOWN = 41,
    STCC_PAGE_EVENT_START = 42,
    STCC_PAGE_EVENT_SHOW = 43,
    STCC_PAGE_EVENT_RELEASE = 44,
    STCC_PAGE_NETWORK_DISABLED = 45
} StccMenuPage;

typedef enum StccTitlePhase {
    STCC_TITLE_READY,
    STCC_TITLE_APPEAR,
    STCC_TITLE_LEAVE
} StccTitlePhase;

/* Frontend input cadence and title animation survive individual menu pages.
 * These are ordinary fields, separate from saved race/ranking records. */
typedef struct StccMenuControls {
    StccMenuRepeat repeat;
    uint32_t title_frame, title_time;
    StccMenuPage page;
    uint32_t title_countdown, calendar_selection;
    uint32_t title_ticks;
    StccTitlePhase title_phase;
    int title_shade;
    int title_choice, choice_offset, choice_spacing;
    bool title_skip, title_transition, alternate_backdrop;
    uint8_t date_name[16], calendar_mode, unlock_level;
    uint8_t mode_choice[2], mode_available[2][8];
    uint8_t challenge_unlocked, challenge_override;
} StccMenuControls;

extern StccMenuControls stcc_menu;
void stcc_initialize_menu(void);
void stcc_open_records(void);
void stcc_update_records(void);

#endif
