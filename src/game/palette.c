#include "display.h"
#include "palette.h"
#include "color_cube.h"
#include "game_error.h"
#include "image_pixels.h"
#include <stdbool.h>
#include <string.h>

/* The 18 replaceable slots flank the fixed color cube and gray ramp. */
static const uint8_t dynamic_slots[] = {
    1, 2, 3, 4, 5, 6, 7, 8, 9, 246, 247, 248, 249, 250, 251, 252, 253, 254};

StccAppliedPalette stcc_palette;
static uint32_t standard_colors[256], sky_colors[256];
static unsigned allocated;
static StccPaletteKind requested;
static bool pending;

static uint32_t endpoint_color(unsigned index) {
    /* The system endpoint constants are in RGB order. */
    static const uint32_t rgb[20] = {0x000000, 0x800000, 0x008000, 0x808000, 0x000080,
                                     0x800080, 0x008080, 0xc0c0c0, 0xc0dcc0, 0xa6caf0,
                                     0xfffbf0, 0xa0a0a4, 0x808080, 0xff0000, 0x00ff00,
                                     0xffff00, 0x0000ff, 0xff00ff, 0x00ffff, 0xffffff};
    uint32_t value;
    if (index >= 256 || (index >= 10 && index < 246))
        return 0;
    value = rgb[index < 10 ? index : index - 236];
    return ((value >> 16) & 255u) | (value & 0xff00u) | ((value & 255u) << 16);
}

void stcc_initialize_palettes(void) {
    unsigned i, r, g, b, next = 10;
    for (i = 0; i < 10; ++i) {
        standard_colors[i] = endpoint_color(i);
        standard_colors[246 + i] = endpoint_color(246 + i);
    }

    for (i = 0; i < 26; ++i) {
        uint32_t value = (12u + i * 248u) / 25u;
        standard_colors[220 + i] = value | (value << 8) | (value << 16);
    }
    for (r = 0; r < 6; ++r)
        for (g = 0; g < 6; ++g)
            for (b = 0; b < 6; ++b) {
                uint32_t red = (2u + r * 248u) / 5u, green = (2u + g * 248u) / 5u,
                         blue = (2u + b * 248u) / 5u;
                if (r != g || g != b)
                    standard_colors[next++] = red | (green << 8) | (blue << 16);
            }

    memcpy(sky_colors, standard_colors, sizeof sky_colors);
    memset(stcc_palette.colors, 0, sizeof stcc_palette.colors);
    allocated = 0;
    stcc_request_palette(STCC_PALETTE_SKY);
}

void stcc_reset_dynamic_palette(void) {
    allocated = 0;
}

static uint32_t distance(uint32_t first, uint32_t second) {
    int32_t red = (int32_t)(first & 255u) - (int32_t)(second & 255u);
    int32_t green = (int32_t)((first >> 8) & 255u) - (int32_t)((second >> 8) & 255u);
    int32_t blue = (int32_t)((first >> 16) & 255u) - (int32_t)((second >> 16) & 255u);
    return (uint32_t)(red * red + green * green + blue * blue);
}

static uint8_t sky_index(uint32_t color) {
    uint32_t nearest = UINT32_MAX;
    uint8_t best = 0;
    for (unsigned i = 0; i < allocated; ++i) {
        uint8_t slot = dynamic_slots[i];
        uint32_t error = distance(sky_colors[slot], color);
        if (!error)
            return slot;
        if (error < nearest) {
            nearest = error;
            best = (uint8_t)i;
        }
    }

    /* On saturation, the game returns the list position (0..17).
     * An exact match above returns the palette slot even when full. */
    if (allocated == sizeof dynamic_slots / sizeof *dynamic_slots)
        return best;

    uint8_t slot = dynamic_slots[allocated++];
    sky_colors[slot] = color;
    return slot;
}

void stcc_decode_colors(const uint8_t *bgr,
                        uint16_t *palette,
                        unsigned count,
                        StccPixelFormat format,
                        StccPaletteKind kind) {
    if (format == STCC_PIXELS_RGB565) {
        for (unsigned i = 0; i < count; ++i)
            palette[i] = stcc_pack_bgr(bgr + 4 * i);
        return;
    }

    for (unsigned i = 0; i < count; ++i, bgr += 4) {
        uint32_t color = bgr[2] | ((uint32_t)bgr[1] << 8) | ((uint32_t)bgr[0] << 16);
        if (color == 0xf800u)
            palette[i] = 0;
        else
            palette[i] = kind == STCC_PALETTE_SKY
                             ? sky_index(color)
                             : stcc_index_rgb(color & 255u, color >> 8 & 255u, color >> 16 & 255u);
    }
}

void stcc_request_palette(StccPaletteKind kind) {
    requested = kind;
    pending = true;
}

const uint32_t *stcc_requested_colors(void) {
    return requested == STCC_PALETTE_SKY ? sky_colors : standard_colors;
}

void stcc_apply_palette(void) {
    memcpy(stcc_palette.colors, stcc_requested_colors(), sizeof stcc_palette.colors);
    if (++stcc_palette.serial == 0)
        ++stcc_palette.serial;
    stcc_set_display_palette(stcc_palette.colors);
}

void stcc_apply_pending_palette(void) {
    if (pending) {
        pending = false;
        stcc_apply_palette();
    }
}
