#ifndef STCC_GAME_IMAGE_PIXELS_H
#define STCC_GAME_IMAGE_PIXELS_H

#include "file_bytes.h"
#include <stddef.h>

/* The source uses only the high five green bits, including on RGB565. */
static inline uint16_t stcc_pack_bgr(const uint8_t bgr[3]) {
    return (uint16_t)(((bgr[2] & 0xf8u) << 8) | ((bgr[1] & 0xf8u) << 3) | (bgr[0] >> 3));
}

static inline void stcc_expand_pixels(uint8_t *output,
                                      const uint8_t *indices,
                                      size_t count,
                                      const uint16_t palette[256],
                                      unsigned pixel_bytes) {
    if (pixel_bytes == 1) {
        for (size_t i = 0; i < count; ++i)
            output[i] = (uint8_t)palette[indices[i]];
    } else {
        for (size_t i = 0; i < count; ++i)
            stcc_write_le16(output + i * 2u, palette[indices[i]]);
    }
}

#endif
