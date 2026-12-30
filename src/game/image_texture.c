#include "game_error.h"
#include "hardware_renderer.h"
#include "image_gpu.h"
#include "image_run.h"
#include "palette.h"
#ifdef STCC_DREAMCAST
#include "dreamcast/gfx/dc_texture.h"
#endif
#include <stdlib.h>

typedef struct SpriteUpload {
    void *pixels;
    unsigned width, height;
} SpriteUpload;

static void store_rgb565(void *pixels, size_t at, uint16_t color) {
#ifdef STCC_DREAMCAST
    ((uint16_t *)pixels)[at] = stcc_dc_opaque1555(color);
#else
    uint8_t *out = (uint8_t *)pixels + at * 4u;
    unsigned r = color >> 11, g = (color >> 5) & 63u, b = color & 31u;

    out[0] = (uint8_t)((r << 3) | (r >> 2));
    out[1] = (uint8_t)((g << 2) | (g >> 4));
    out[2] = (uint8_t)((b << 3) | (b >> 2));
    out[3] = 255;
#endif
}

static void store_indexed(void *pixels, size_t at, uint8_t index) {
    const uint32_t color = stcc_palette.colors[index];

#ifdef STCC_DREAMCAST
    ((uint16_t *)pixels)[at] = (uint16_t)(UINT16_C(0x8000) | ((color & 0xf8u) << 7) |
                                          ((color & 0xf800u) >> 6) | ((color >> 19) & 0x1fu));
#else
    uint8_t *out = (uint8_t *)pixels + at * 4u;

    out[0] = (uint8_t)color;
    out[1] = (uint8_t)(color >> 8);
    out[2] = (uint8_t)(color >> 16);
    out[3] = 255;
#endif
}

static void put_run(const SpriteUpload *upload,
                    unsigned x,
                    unsigned y,
                    unsigned length,
                    const uint8_t *source,
                    StccImageEncoding encoding) {
    for (unsigned i = 0; i < length; ++i) {
#ifdef STCC_DREAMCAST
        size_t at = stcc_dc_twiddled_pixel(x + i, y, upload->width, upload->height);
#else
        size_t at = (size_t)y * upload->width + x + i;
#endif
        if (encoding == STCC_IMAGE_MASK)
            store_rgb565(upload->pixels, at, 0);
        else if (encoding == STCC_IMAGE_RLE8 || encoding == STCC_IMAGE_INDEXED)
            store_indexed(upload->pixels, at, source[i]);
        else
            store_rgb565(upload->pixels, at, stcc_read_le16(source + 2 * i));
    }
}

/* The staging block starts transparent. Only literal pixels become opaque,
 * including RGB565 black. The same rule applies to mask silhouettes. */
static const char *decode_sprite(const StccImage *image, const SpriteUpload *upload) {
    unsigned width = image->width, height = image->height;
    unsigned stride =
        image->encoding == STCC_IMAGE_RGB565 || image->encoding == STCC_IMAGE_RLE16 ? 2 : 1;

    if (image->encoding == STCC_IMAGE_RGB565 || image->encoding == STCC_IMAGE_INDEXED) {
        size_t pitch = width * stride;
        if (pitch * height > image->bytes)
            return "Flat image asset is truncated";
        for (unsigned y = 0; y < height; ++y)
            put_run(upload, 0, y, width, image->pixels + y * pitch, image->encoding);
        return NULL;
    }

    bool mask = image->encoding == STCC_IMAGE_MASK;
    if (!mask && image->encoding != STCC_IMAGE_RLE16 && image->encoding != STCC_IMAGE_RLE8)
        return "Image asset encoding is unsupported by hardware";

    size_t cursor = 0;
    for (unsigned y = 0; y < height; ++y) {
        for (unsigned x = 0; x < width;) {
            StccSheetRun run;
            if (!stcc_next_run(image->pixels, image->bytes, mask, &cursor, &run) ||
                (stride == 2 && ((run.gap | run.length) & 1u)))
                return "Run image asset payload is invalid";

            x += run.gap / stride;
            unsigned length = run.length / stride;
            if (x > width || length > width - x)
                return "Run image asset exceeds its declared width";

            put_run(upload, x, y, length, image->pixels + run.data, image->encoding);
            x += length;
        }
    }
    return NULL;
}

const StccSpriteTexture *stcc_prepare_sprite(StccImage *image) {
#ifdef STCC_DREAMCAST
    /* PowerVR draws masks as merged solid rectangles. */
    if (image->encoding == STCC_IMAGE_MASK)
        return NULL;
#endif
    bool indexed = image->encoding == STCC_IMAGE_INDEXED || image->encoding == STCC_IMAGE_RLE8;
    uint32_t serial = indexed ? stcc_palette.serial : 0;
    if (image->texture.handle && image->texture.palette_serial == serial)
        return &image->texture;

    stcc_drop_image_texture(image);
    if (image->width <= 0 || image->height <= 0)
        stcc_fatal("Image asset has invalid dimensions");

#ifdef STCC_DREAMCAST
    unsigned width = stcc_dc_texture_size(image->width);
    unsigned height = stcc_dc_texture_size(image->height);
    size_t pixel_bytes = 2;
#else
    unsigned width = image->width, height = image->height;
    size_t pixel_bytes = 4;
#endif
    if (!width || !height || (size_t)width * height > SIZE_MAX / pixel_bytes)
        stcc_fatal("Image asset exceeds hardware texture dimensions");

    size_t bytes = (size_t)width * height * pixel_bytes;
    SpriteUpload upload = {calloc(1, bytes), width, height};
    if (!upload.pixels)
        stcc_fatal("Image asset texture staging allocation failed");

    const char *error = decode_sprite(image, &upload);
    if (error) {
        free(upload.pixels);
        stcc_fatal(error);
    }

#ifdef STCC_DREAMCAST
    uint32_t handle = stcc_dc_upload_sprite(upload.pixels, bytes, width, height);
#else
    uint32_t handle = stcc_hardware_renderer_upload_rgba(upload.pixels, bytes, width, height);
#endif
    free(upload.pixels);
    if (!handle)
        stcc_fatal(stcc_hardware_renderer_error());

    image->texture = (StccSpriteTexture){
        .handle = handle, .palette_serial = serial, .width = width, .height = height};
    return &image->texture;
}

#ifdef STCC_DREAMCAST
void stcc_prepare_pause_sprites(void) {
    const StccSpriteList *queues[] = {&stcc_sprites.pending, &stcc_overlay.pending};
    for (unsigned layer = 0; layer < 2; ++layer) {
        const StccSpriteList *list = queues[layer];
        for (size_t i = 0; i < list->count; ++i) {
            const StccSprite *sprite = &list->sprites[i];
            StccImage *image = stcc_find_image(sprite->item);
            if (!image || sprite->height <= 0 || !image->pixels || !image->bytes)
                continue;
            stcc_prepare_sprite(image);
        }
    }
}
#endif
