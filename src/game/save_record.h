#ifndef STCC_GAME_SAVE_RECORD_H
#define STCC_GAME_SAVE_RECORD_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

enum {
    STCC_SAVE_HEADER = 16
};

typedef enum StccSaveKind {
    STCC_SAVE_LEARNING = 'A',
    STCC_SAVE_GHOST = 'G',
    STCC_SAVE_REPLAY = 'R'
} StccSaveKind;

uint8_t stcc_byte_sum(const uint8_t *data, size_t size);
void stcc_save_header(uint8_t header[STCC_SAVE_HEADER],
                      StccSaveKind kind,
                      uint32_t skip,
                      const uint8_t *payload,
                      uint32_t size);
bool stcc_validate_save(FILE *file, StccSaveKind kind);

#endif
