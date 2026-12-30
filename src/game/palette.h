#ifndef STCC_GAME_PALETTE_H
#define STCC_GAME_PALETTE_H

#include "pixel_format.h"
#include <stdint.h>

typedef enum StccPaletteKind {
    STCC_PALETTE_STANDARD,
    STCC_PALETTE_SKY
} StccPaletteKind;

void stcc_initialize_palettes(void);
void stcc_reset_dynamic_palette(void);
void stcc_decode_colors(const uint8_t *bgr,
                        uint16_t *palette,
                        unsigned count,
                        StccPixelFormat format,
                        StccPaletteKind kind);

/* Sprite uploads use the colors last applied to the display. A palette
 * requested during a frame takes effect at the next presentation. */
typedef struct StccAppliedPalette {
    uint32_t colors[256];
    uint32_t serial;
} StccAppliedPalette;

extern StccAppliedPalette stcc_palette;
void stcc_request_palette(StccPaletteKind kind);
const uint32_t *stcc_requested_colors(void);
void stcc_apply_palette(void);
void stcc_apply_pending_palette(void);

#endif
