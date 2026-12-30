/* Dreamcast platform display and presentation services. */
#include "game/game_error.h"
#include "game/bitmap_resources.h"
#include "game/hardware_renderer.h"
#include "game/platform.h"
#include "dc_platform.h"
#include "platform/frame_surface.h"
#include "dreamcast/platform/dc_pvr_config.h"
#include "dreamcast/gfx/vram_heap.h"

#include <dc/pvr.h>
#include <dc/video.h>

#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void *punch_through_vertices;
static void *translucent_vertices;
static int initialized;
static pvr_ptr_t texture_heap;
static char failure[192];
static char debug_text[32];

int stcc_dreamcast_platform_fail(const char *message) {
    snprintf(
        failure, sizeof failure, "%s", message ? message : "Dreamcast platform operation failed");
    return 0;
}

int stcc_dc_open_display(void) {
    pvr_init_params_t parameters = {
        .opb_sizes = {PVR_BINSIZE_32, PVR_BINSIZE_0, PVR_BINSIZE_32, PVR_BINSIZE_0, PVR_BINSIZE_32},
        .vertex_buf_size = STCC_DC_FRAME_VERTEX_BYTES,
        .dma_enabled = 1,
        .opb_overflow_count = STCC_DC_OPB_OVERFLOW_COUNT,
    };
    failure[0] = 0;
    if (initialized)
        return 1;
    vid_set_mode(DM_640x480, PM_RGB565);
    if (pvr_init(&parameters) < 0)
        return stcc_dreamcast_platform_fail("KallistiOS PVR initialization failed");
    /* This KOS dlmalloc rounds its first sbrk request to 4096 bytes. Leave
     * one 32-byte allocation header and its 32-byte minimum top chunk;
     * requesting available-minus-header alone would round past VRAM's end. */
    size_t pages = pvr_mem_available() & ~(size_t)4095u;
    size_t texture_bytes = pages ? pages - 64u : 0;
    texture_heap = texture_bytes ? pvr_mem_malloc(texture_bytes) : NULL;
    if (!texture_heap || !stcc_dc_vram_init(texture_heap, texture_bytes)) {
        if (texture_heap)
            pvr_mem_free(texture_heap);
        texture_heap = NULL;
        pvr_shutdown();
        return stcc_dreamcast_platform_fail("Cannot reserve Dreamcast texture heap");
    }
    pvr_set_bg_color(0.0f, 0.0f, 0.0f);
    pvr_set_zclip(0.0f);
    punch_through_vertices = memalign(32, STCC_DC_PUNCH_THROUGH_BUFFER_BYTES);
    translucent_vertices = memalign(32, STCC_DC_TRANSLUCENT_BUFFER_BYTES);
    if (!punch_through_vertices || !translucent_vertices) {
        free(punch_through_vertices);
        free(translucent_vertices);
        punch_through_vertices = NULL;
        translucent_vertices = NULL;
        stcc_dc_vram_close();
        pvr_mem_free(texture_heap);
        texture_heap = NULL;
        pvr_shutdown();
        return stcc_dreamcast_platform_fail("Dreamcast polygon-list allocation failed");
    }
    pvr_set_vertbuf(PVR_LIST_PT_POLY, punch_through_vertices, STCC_DC_PUNCH_THROUGH_BUFFER_BYTES);
    pvr_set_vertbuf(PVR_LIST_TR_POLY, translucent_vertices, STCC_DC_TRANSLUCENT_BUFFER_BYTES);
    initialized = 1;
    return 1;
}

int stcc_platform_configure(uint32_t width, uint32_t height, int fullscreen) {
    if (!initialized || !fullscreen || width != 640 || height != 480)
        return stcc_dreamcast_platform_fail("Unsupported Dreamcast display mode");
    return 1;
}

enum {
    PAUSE_TILE_COUNT = 2,
    PAUSE_TILE_WIDTH = 512
};

typedef struct PauseTile {
    uint32_t handle;
    uint32_t x, width;
} PauseTile;

typedef struct PauseBitmap {
    uint32_t width, height;
    uint32_t tile_count;
    PauseTile tiles[PAUSE_TILE_COUNT];
} PauseBitmap;

static PauseBitmap background;

void stcc_platform_release_pause(void) {
    for (unsigned i = 0; i < background.tile_count; ++i)
        stcc_hardware_renderer_release_texture(background.tiles[i].handle);
    background = (PauseBitmap){0};
}

const char *stcc_platform_load_pause(const char *path) {
    StccBitmap decoded = {0};
    uint32_t x = 0;
    const char *error = NULL;
    stcc_platform_release_pause();

    if (stcc_load_bitmap(path, STCC_PIXELS_RGB565, &decoded) || !decoded.width || !decoded.height ||
        decoded.width > 640 || decoded.height > 480)
        goto done;
    background.width = decoded.width;
    background.height = decoded.height;
    while (x < decoded.width && background.tile_count < PAUSE_TILE_COUNT) {
        PauseTile *tile = &background.tiles[background.tile_count];
        uint32_t width = decoded.width - x;

        if (width > PAUSE_TILE_WIDTH)
            width = PAUSE_TILE_WIDTH;
        tile->x = x;
        tile->width = width;
        const StccHardwareTexture image = {
            .pixels = decoded.pixels + (size_t)x * 2u,
            .bytes = decoded.bytes - (size_t)x * 2u,
            .width = (int32_t)width,
            .height = (int32_t)decoded.height,
            .pitch = (int32_t)decoded.width * 2,
        };
        tile->handle = stcc_dc_upload_image(&image);
        if (!tile->handle) {
            error = stcc_hardware_renderer_error();
            goto done;
        }
        ++background.tile_count;
        x += width;
    }
    if (x != decoded.width) {
        error = "Pause bitmap exceeds native PowerVR tile capacity";
        goto done;
    }

done:
    free(decoded.pixels);
    if (error)
        stcc_platform_release_pause();
    return error;
}

const char *stcc_platform_draw_pause(void) {
    StccFrameSurface surface;

    if (!background.tile_count)
        return NULL;
    surface = (StccFrameSurface){NULL,
                                 (size_t)background.width * background.height * 2u,
                                 (int32_t)background.width,
                                 (int32_t)background.height,
                                 (int32_t)background.width * 2,
                                 16,
                                 0};
    if (!stcc_hardware_renderer_begin(&surface)) {
        return stcc_hardware_renderer_error();
    }
    for (unsigned i = 0; i < background.tile_count; ++i) {
        const PauseTile *tile = &background.tiles[i];
        StccHardwareTexture texture = {
            .handle = tile->handle, .width = tile->width, .height = background.height};
        StccRect target = {(int)tile->x, 0, (int)tile->width, (int)background.height};
        StccTexRect source = stcc_texels(0, 0, target.width, target.height);
        if (!stcc_draw_region(&texture, source, target)) {
            stcc_hardware_renderer_end();
            return stcc_hardware_renderer_error();
        }
    }
    if (!stcc_hardware_renderer_end() || !stcc_platform_present_existing())
        return "Pause bitmap Dreamcast presentation failed";

    return NULL;
}

int stcc_platform_present_existing(void) {
    if (!initialized)
        return stcc_dreamcast_platform_fail("Dreamcast display is closed");
    if (!stcc_hardware_renderer_present_scene())
        return stcc_dreamcast_platform_fail(stcc_hardware_renderer_error());
    return 1;
}

bool stcc_hardware_renderer_ready(void) {
    return initialized;
}

StccKeySample stcc_sample_key(uint32_t key) {
    /* The Maple controller backend supplies no desktop key events. */
    (void)key;
    return (StccKeySample){0};
}

void stcc_platform_debug_text(const char *text) {
    if (text && strcmp(debug_text, text))
        printf("STCC: %s\n", text);
    snprintf(debug_text, sizeof debug_text, "%s", text ? text : "");
}

const char *stcc_platform_error(void) {
    return failure[0] ? failure : NULL;
}

void stcc_platform_close(void) {
    if (!initialized)
        return;
    stcc_hardware_renderer_close();
    free(punch_through_vertices);
    free(translucent_vertices);
    punch_through_vertices = NULL;
    translucent_vertices = NULL;
    stcc_dc_vram_close();
    pvr_mem_free(texture_heap);
    texture_heap = NULL;
    pvr_shutdown();
    initialized = 0;
}
