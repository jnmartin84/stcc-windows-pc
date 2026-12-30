#ifndef STCC_DC_TEXTURE_H
#define STCC_DC_TEXTURE_H

#include <stdint.h>
#include <stddef.h>

static inline uint16_t stcc_dc_texture_size(uint32_t value) {
    uint16_t size = 8;
    while (size < value && size < 1024)
        size <<= 1;
    return size >= value ? size : 0;
}

static inline uint16_t stcc_dc_opaque1555(uint16_t pixel) {
    return (uint16_t)(0x8000u | ((pixel & 0xffc0u) >> 1) | (pixel & 0x001fu));
}

static inline uint32_t spread_bits(uint32_t value) {
    value = (value | (value << 8)) & 0x00ff00ffu;
    value = (value | (value << 4)) & 0x0f0f0f0fu;
    value = (value | (value << 2)) & 0x33333333u;
    return (value | (value << 1)) & 0x55555555u;
}

/* Twiddle in cached RAM. The renderer can then upload the completed image
 * through the store queues in a single contiguous transfer. */
static inline size_t
stcc_dc_twiddled_pixel(unsigned x, unsigned y, unsigned width, unsigned height) {
    unsigned side = width < height ? width : height;
    unsigned mask = side - 1;
    return (spread_bits(x & mask) << 1) | spread_bits(y & mask) | (((x | y) & ~mask) * side);
}

#endif
