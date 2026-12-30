#ifndef STCC_DREAMCAST_PVR_CONFIG_H
#define STCC_DREAMCAST_PVR_CONFIG_H

/* KOS divides each main-RAM DMA buffer between alternating frames.  The TA
 * vertex buffer is shared by every enabled polygon list in one frame. */
enum {
    STCC_DC_FRAME_VERTEX_BYTES = 512 * 1024,
    STCC_DC_PUNCH_THROUGH_BUFFER_BYTES = 512 * 1024,
    STCC_DC_TRANSLUCENT_BUFFER_BYTES = 128 * 1024,
    STCC_DC_DMA_LIST_FINISH_BYTES = 64,
    STCC_DC_ENABLED_LIST_COUNT = 3,
    STCC_DC_PVR_LIST_COUNT = 5,
    /* At 640x480: 300 tiles * 3 lists * 128 bytes * 2 buffers per set.
     * Four overflow sets leave about 4.72 MiB for textures after PVR init. */
    STCC_DC_OPB_OVERFLOW_COUNT = 4,
};

#endif
