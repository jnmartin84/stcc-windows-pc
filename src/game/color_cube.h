#ifndef STCC_GAME_COLOR_CUBE_H
#define STCC_GAME_COLOR_CUBE_H
#include <stdint.h>

/* Slots 10..219 hold the 6x6x6 cube in RGB order with its six gray
 * entries removed. A separate 26-step gray ramp starts at 220. */
static inline uint8_t stcc_index_rgb(int red, int green, int blue) {
    int rg = red - green, gb = green - blue, br = blue - red;

    if (rg * rg > 576 || gb * gb > 576 || br * br > 576) {
        /* The original averages close red and green components even
         * when the quantized color subsequently falls on the gray ramp. */
        if (rg * rg <= 64)
            red = green = (red + green) / 2;

        int r = (red * 5 + 124) / 248;
        int g = (green * 5 + 124) / 248;
        int b = (blue * 5 + 124) / 248;
        if (r != g || g != b) {
            int slot = (r * 6 + g) * 6 + b;
            /* Gray positions in the complete cube are 0, 43, 86, ... */
            int omitted = (slot + 42) / 43;
            return (uint8_t)(10 + slot - omitted);
        }
    }

    int gray = ((red + green + blue) * 25 + 372) / 744;
    return (uint8_t)(220 + (gray > 25 ? 25 : gray));
}

static inline uint8_t stcc_index_rgb555(uint16_t word) {
    return stcc_index_rgb((word & 31) * 8, (word >> 5 & 31) * 8, (word >> 10 & 31) * 8);
}

#endif
