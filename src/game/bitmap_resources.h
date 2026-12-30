#ifndef STCC_GAME_BITMAP_RESOURCES_H
#define STCC_GAME_BITMAP_RESOURCES_H

#include "pixel_format.h"
#include <stddef.h>

typedef struct StccBitmap {
    uint8_t *pixels;
    size_t bytes;
    uint32_t width, height;
} StccBitmap;

/* Returns an error message on failure. On success the caller owns pixels. */
const char *stcc_load_bitmap(const char *path, StccPixelFormat format, StccBitmap *image);

#endif
