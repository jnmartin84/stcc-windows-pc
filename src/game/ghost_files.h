#ifndef STCC_GAME_GHOST_FILES_H
#define STCC_GAME_GHOST_FILES_H

#include "replay.h"
#include <stdbool.h>
#include <stdint.h>

typedef enum StccGhostSave {
    STCC_GHOST_SKIPPED,
    STCC_GHOST_SAVED,
    STCC_GHOST_SAVE_FAILED
} StccGhostSave;

void stcc_manage_ghosts(void);
StccGhostSave
stcc_save_ghost(unsigned course, uint32_t time, const uint8_t name[8], uint32_t vehicle);
bool stcc_load_ghost(StccRecordingSlot slot, unsigned course);

#endif
