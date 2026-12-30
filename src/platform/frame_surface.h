#ifndef STCC_FRAME_SURFACE_H
#define STCC_FRAME_SURFACE_H
#include <stddef.h>
#include <stdint.h>

/* Logical top-down coordinates shared by the game and both renderers.
 * GPU-backed RGB565 frames have no CPU pixel allocation. Indexed frames
 * retain the byte indices so a palette change can recolor the display. */
typedef struct StccFrameSurface {
    uint8_t *pixels;
    size_t bytes;
    int32_t width, height, pitch;
    unsigned bits, buffer;
} StccFrameSurface;

static inline StccFrameSurface stcc_frame_rows(const StccFrameSurface *frame, int alternate) {
    StccFrameSurface target = *frame;
    if (alternate) {
        target.height = (target.height + 1) / 2;
        target.pitch *= 2;
    }
    return target;
}

#endif
