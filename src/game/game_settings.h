#ifndef STCC_GAME_SETTINGS_H
#define STCC_GAME_SETTINGS_H

#include <stdbool.h>
#include <stdint.h>

enum {
    STCC_GHOST_COURSES = 5,
    STCC_GHOST_NAME_BYTES = 13,
    STCC_LEARNING_NAME_BYTES = 27
};

typedef struct StccGhostPreferences {
    uint32_t manual;
    char selected[STCC_GHOST_COURSES][STCC_GHOST_NAME_BYTES];
} StccGhostPreferences;

typedef struct StccGameSettings {
    uint32_t display_mode, half_height, texture_quality, speed_units;
    StccGhostPreferences ghosts;
    uint8_t learning_name[STCC_LEARNING_NAME_BYTES];
    bool show_fps;
} StccGameSettings;

extern StccGameSettings stcc_settings;

void stcc_default_settings(void);
const char *stcc_learning_filename(void);
void stcc_record_cursor_change(bool value);
void stcc_set_learning_filename(const char *name);

#endif
