#ifndef STCC_GAME_PIXEL_FORMAT_H
#define STCC_GAME_PIXEL_FORMAT_H

#include "color_cube.h"

/* Format values are the number of bytes in one pixel. */
typedef enum StccPixelFormat {
    STCC_PIXELS_INDEXED = 1,
    STCC_PIXELS_RGB565 = 2
} StccPixelFormat;

/* Model and sky words store red in the low five bits. RGB565 preserves
 * the original five bits of green and leaves bit 5 clear. */
static inline uint16_t stcc_display_color(uint16_t bgr555, StccPixelFormat format) {
    if (format == STCC_PIXELS_INDEXED)
        return bgr555 ? stcc_index_rgb555(bgr555) : 0;
    return (uint16_t)(((bgr555 & 0x001f) << 11) | ((bgr555 & 0x03e0) << 1) |
                      ((bgr555 & 0x7c00) >> 10));
}

#endif
