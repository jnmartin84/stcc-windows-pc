#ifndef STCC_GAME_RACE_RESULT_H
#define STCC_GAME_RACE_RESULT_H

#include <stdint.h>
#include <stdbool.h>

typedef struct StccResultRow {
    uint32_t packed_time;
    uint8_t name[8], course, transmission, vehicle;
} StccResultRow;

typedef struct StccStandings {
    uint32_t name_format, selected;
    StccResultRow rows[20];
} StccStandings;

typedef enum StccNamePhase {
    STCC_NAME_BEGIN,
    STCC_NAME_COVER,
    STCC_NAME_PREVIEW,
    STCC_NAME_REVEAL,
    STCC_NAME_EDIT,
    STCC_NAME_FILTER,
    STCC_NAME_ACCEPT,
    STCC_NAME_SLIDE,
    STCC_NAME_REPOSITION,
    STCC_NAME_CONTRACT,
    STCC_NAME_FINISH,
    STCC_NAME_DONE
} StccNamePhase;

/* A result is a snapshot. Replaying it must not depend on the lifetime
 * of a ranking table, replay file or UI animation. */
typedef struct StccRaceResult {
    uint32_t course, transmission, vehicle, name_format;
    StccNamePhase name_phase;
    int name_timer;
    uint8_t name[8];
    StccStandings standings;
} StccRaceResult;

typedef struct StccNameEntry {
    enum {
        NAME_TYPING,
        NAME_FULL,
        NAME_CONFIRMED
    } mode;

    unsigned scroll, cursor, character, previous_character;
    unsigned position, reveal;
    uint32_t model_depth;
    uint16_t vehicle_label, transmission_label, name_label;
    bool selection_blink;
} StccNameEntry;

typedef struct StccResultDisplay {
    uint32_t trophy, display_timer, record_variant;
    int checker_tick;
    uint16_t prompt;
    int motion[2], direction[2];
    bool replay_used, replay_blocked;
} StccResultDisplay;

extern StccRaceResult stcc_result;
extern StccNameEntry stcc_name_entry;
extern StccResultDisplay stcc_result_ui;

void stcc_reset_results(void);
void stcc_begin_results(uint32_t time);
bool stcc_update_results(void);
void stcc_show_final_trophy(void);
#endif
