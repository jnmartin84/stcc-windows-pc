#ifndef STCC_GAME_IMAGE_RUN_H
#define STCC_GAME_IMAGE_RUN_H

#include <stdbool.h>
#include <stddef.h>
#include "file_bytes.h"

/* Sheet runs count pixels on disk. The expanded sheet counts bytes, so
 * RGB565 doubles both fields. Mask runs have no literal bytes to skip. */
typedef struct StccSheetRun {
    unsigned gap, length;
    size_t data;
} StccSheetRun;

static inline size_t stcc_run_size(unsigned length) {
    return 4u + ((length + 3u) & ~3u);
}

static inline bool
stcc_next_run(const uint8_t *pixels, size_t bytes, bool mask, size_t *cursor, StccSheetRun *run) {
    size_t position = *cursor;
    if (position > bytes || bytes - position < 4)
        return false;

    run->gap = stcc_read_le16(pixels + position);
    run->length = stcc_read_le16(pixels + position + 2);
    run->data = position + 4;

    size_t step = mask ? 4 : stcc_run_size(run->length);
    if ((!run->gap && !run->length) || step > bytes - position)
        return false;

    *cursor += step;
    return true;
}

#endif
