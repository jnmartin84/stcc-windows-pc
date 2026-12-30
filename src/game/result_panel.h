#ifndef STCC_GAME_RESULT_PANEL_H
#define STCC_GAME_RESULT_PANEL_H

#include <stdbool.h>
#include <stdint.h>

/* The three championship races and the three pylon stages use the same
 * summary. Qualifying and individual finishes have separate displays. */
typedef enum StccPanelKind {
    STCC_PANEL_TIMES,
    STCC_PANEL_TIMEOUT,
    STCC_PANEL_MESSAGE
} StccPanelKind;

typedef enum StccPanelPhase {
    STCC_PANEL_DELAY,
    STCC_PANEL_SLIDE,
    STCC_PANEL_HEADING,
    STCC_PANEL_REVEAL,
    STCC_PANEL_HOLD,
    STCC_PANEL_DONE
} StccPanelPhase;

typedef struct StccRaceResultPanel {
    StccPanelKind kind;
    StccPanelPhase phase;
    int ticks, offset;
    unsigned position, courses, rows;
    uint32_t times[3], total;
} StccRaceResultPanel;

typedef enum StccPlayerResultPhase {
    STCC_FINISH_DELAY,
    STCC_FINISH_DISPLAY,
    STCC_FINISH_PAIR,
    STCC_FINISH_HOLD,
    STCC_FINISH_DONE
} StccPlayerResultPhase;

typedef struct StccPylonResult {
    uint32_t elapsed, penalty, adjusted;
    bool bonus;
} StccPylonResult;

typedef struct StccPlayerResult {
    StccPlayerResultPhase phase;
    int ticks;
    unsigned position;
    uint32_t selection, time;

    union {
        unsigned pair_image;

        StccPylonResult pylon;
    };
} StccPlayerResult;

void stcc_begin_timeout_panel(void);
void stcc_begin_result_message(void);
void stcc_collect_course_times(void);
void stcc_update_result_panel(void);

void stcc_show_race_result(unsigned player, uint32_t time, uint32_t choice);
void stcc_show_pylon_result(unsigned stage, uint32_t elapsed, uint32_t penalty);
void stcc_update_player_result(unsigned player);

#endif
