#include "image_pixels.h"
#include "fixed_point.h"
#include "image_run.h"
#include "images.h"
#include "display.h"
#include "palette.h"
#include "game_error.h"
#include "hardware_renderer.h"
#include <stdlib.h>
#include <string.h>

/* The menu borrows slots. A race backdrop owns either an indexed bitmap or
 * the texture uploaded in its place. Preserve the last dimensions while the
 * game is drawing a black transition screen. */
StccBackdropImage stcc_backdrop;
static uint8_t *owned_backdrop;

void stcc_clear_backdrop(void) {
    stcc_hardware_renderer_release_texture(stcc_backdrop.texture_handle);
    if (owned_backdrop) {
        stcc_hardware_renderer_retire_pixels(owned_backdrop, stcc_backdrop.bytes);
        free(owned_backdrop);
        owned_backdrop = NULL;
    }
    stcc_backdrop =
        (StccBackdropImage){.width = stcc_backdrop.width, .height = stcc_backdrop.height};
}

void stcc_use_sky(uint8_t *pixels, size_t bytes, int width, int height, unsigned pixel_bytes) {
    if (!pixels || width <= 0 || height <= 0 || (pixel_bytes != 1 && pixel_bytes != 2) ||
        (uint64_t)width * height * pixel_bytes > bytes) {
        free(pixels);
        stcc_fatal("Sky image does not cover its dimensions");
    }
    StccBackdropImage sky = {.width = width,
                             .height = height,
                             .bytes = bytes,
                             .pixel_bytes = pixel_bytes,
                             .first_word = bytes >= 2 ? stcc_read_le16(pixels) : pixels[0]};

    /* Free the previous sky before asking the GPU for a replacement. */
    stcc_clear_backdrop();
    if (pixel_bytes == 2 && stcc_hardware_renderer_ready()) {
        sky.texture_handle = stcc_hardware_renderer_upload_rgb565(pixels, bytes, width, height, 0);
        free(pixels);
        if (!sky.texture_handle)
            stcc_fatal(stcc_hardware_renderer_error());
    } else {
        sky.pixels = owned_backdrop = pixels;
    }
    stcc_backdrop = sky;
}

void stcc_select_backdrop(int slot, int width, int height) {
    const StccImage *image = stcc_find_image(slot);
    stcc_clear_backdrop();
    stcc_backdrop.width = width;
    stcc_backdrop.height = height;
    if (!image)
        return;
    stcc_backdrop.pixels = image->pixels;
    stcc_backdrop.bytes = image->bytes;
    if (image->bytes >= 2)
        stcc_backdrop.first_word = stcc_read_le16(image->pixels);
    stcc_backdrop.pixel_bytes = image->encoding == STCC_IMAGE_RGB565    ? 2
                                : image->encoding == STCC_IMAGE_INDEXED ? 1
                                                                        : 0;
}

/* Pages keep pointers stable while the scene borrows individual images.
 * The loading strip in the last slot survives regular sheet changes. */
enum {
    PAGE_SIZE = 64,
    PAGE_COUNT = (STCC_IMAGE_COUNT + PAGE_SIZE - 1) / PAGE_SIZE
};

static StccImage *pages[PAGE_COUNT];
static const char *diagnostic;

void stcc_drop_image_texture(StccImage *image) {
    if (image->texture.handle) {
        stcc_hardware_renderer_release_texture(image->texture.handle);
        image->texture = (StccSpriteTexture){0};
    }
}

static void release_pixels(StccImage *image) {
    stcc_drop_image_texture(image);
    if (!image->pixels)
        return;

    if (stcc_backdrop.pixels == image->pixels)
        stcc_clear_backdrop();
    stcc_hardware_renderer_retire_pixels(image->pixels, image->bytes);
    free(image->pixels);
    *image = (StccImage){0};
}

const char *stcc_image_error(void) {
    return diagnostic;
}

static int fail(const char *message) {
    diagnostic = message;
    return 0;
}

bool stcc_load_images(StccArchive *archive, uint32_t first, uint32_t slot, uint32_t count) {
    if (slot > STCC_IMAGE_COUNT || count > STCC_IMAGE_COUNT - slot)
        return fail("Image range exceeds the sprite table");

    for (uint32_t i = 0; i < count; ++i) {
        StccArchiveEntry entry;
        if (!stcc_archive_read(archive, first + i, &entry))
            return fail(stcc_archive_error());
        if (!stcc_decode_image((int32_t)(slot + i), entry.data, entry.bytes))
            return false;
    }
    return true;
}

/* Callers of this function own no open archive. Keep the recoverable
 * decoder inside this boundary so every error closes the file first. */
void stcc_load_sheet_runs(const char *name, const StccImageRun *runs, size_t count) {
    StccArchive archive;
    if (!stcc_archive_open_data(&archive, name))
        stcc_fatal(stcc_archive_error());

    bool loaded = true;
    for (size_t i = 0; i < count && loaded; ++i)
        loaded = stcc_load_images(&archive, runs[i].first, runs[i].slot, runs[i].count);
    stcc_archive_close(&archive);
    if (!loaded)
        stcc_fatal(stcc_image_error());
}

void stcc_load_sheet(const char *name, unsigned first, unsigned slot, unsigned count) {
    StccImageRun run = {first, slot, count};
    stcc_load_sheet_runs(name, &run, 1);
}

static unsigned page_length(unsigned page) {
    unsigned left = STCC_IMAGE_COUNT - page * PAGE_SIZE;
    return left < PAGE_SIZE ? left : PAGE_SIZE;
}

StccImage *stcc_find_image(int slot) {
    if ((unsigned)slot >= STCC_IMAGE_COUNT)
        stcc_fatal("Image slot is outside the sprite table");
    StccImage *page = pages[slot / PAGE_SIZE];
    if (!page)
        return NULL;
    StccImage *image = &page[slot % PAGE_SIZE];
    return image->pixels ? image : NULL;
}

void stcc_drop_sprite_textures(void) {
    for (unsigned page = 0; page < PAGE_COUNT; ++page) {
        if (pages[page])
            for (unsigned i = 0; i < page_length(page); ++i)
                stcc_drop_image_texture(&pages[page][i]);
    }
}

void stcc_release_images(unsigned first, unsigned count) {
    if (first > STCC_IMAGE_COUNT || count > STCC_IMAGE_COUNT - first)
        stcc_fatal("Image release range exceeds the sprite table");
    unsigned end = first + count;
    while (first < end) {
        unsigned page = first / PAGE_SIZE;
        unsigned next = (page + 1) * PAGE_SIZE;
        if (next > end)
            next = end;
        if (pages[page]) {
            for (unsigned slot = first; slot < next; ++slot)
                release_pixels(&pages[page][slot % PAGE_SIZE]);
        }
        first = next;
    }
}

void stcc_clear_images(void) {
    stcc_release_images(0, STCC_LOADING_STRIP);
}

void stcc_close_images(void) {
    stcc_release_images(0, STCC_IMAGE_COUNT);
    for (unsigned page = 0; page < PAGE_COUNT; ++page) {
        free(pages[page]);
        pages[page] = NULL;
    }
}

enum {
    IMAGE_HEADER_BYTES = 12 + 256 * 4
};

/* The input skip and length count pixels. Literal data is padded to four
 * bytes, and output runs use byte offsets in the selected pixel format. */
static int scan_runs(const uint8_t *source,
                     size_t bytes,
                     int mask,
                     uint32_t width,
                     uint32_t height,
                     unsigned pixel_bytes,
                     size_t *allocation) {
    size_t cursor = IMAGE_HEADER_BYTES;
    size_t amount = 0;
    for (uint32_t y = 0; y < height; ++y) {
        for (uint32_t x = 0; x < width;) {
            StccSheetRun run;
            if (!stcc_next_run(source, bytes, mask, &cursor, &run))
                return fail("Truncated or empty image run");

            size_t step = mask ? 4 : stcc_run_size(pixel_bytes * run.length);
            if (amount > UINT32_MAX - step)
                return fail("Image runs exceed the allocation limit");
            amount += step;
            x += run.gap + run.length;
        }
    }
    *allocation = amount;
    return 1;
}

static int expand_runs(uint8_t *destination,
                       size_t allocation,
                       const uint8_t *source,
                       size_t bytes,
                       uint32_t width,
                       uint32_t height,
                       const uint16_t palette[256],
                       unsigned pixel_bytes) {
    size_t cursor = 0;
    size_t output = 0;
    for (uint32_t y = 0; y < height; ++y) {
        for (uint32_t x = 0; x < width;) {
            StccSheetRun run;
            if (!stcc_next_run(source, bytes, false, &cursor, &run))
                return fail("Truncated or empty image run");

            /* Rows advance by the original pixel counts. The output cursor
             * follows the encoded 16-bit byte length. */
            uint16_t encoded = (uint16_t)(pixel_bytes * run.length);
            size_t step = stcc_run_size(encoded);
            if (output > allocation || step > allocation - output ||
                4u + (size_t)run.length * pixel_bytes > allocation - output)
                return fail("Sprite run exceeds its counted allocation");

            stcc_write_le16(destination + output, (uint16_t)(run.gap * pixel_bytes));
            stcc_write_le16(destination + output + 2, encoded);
            stcc_expand_pixels(
                destination + output + 4, source + run.data, run.length, palette, pixel_bytes);

            x += run.gap + run.length;
            output += step;
        }
    }
    return 1;
}

int stcc_decode_image(int32_t slot, const uint8_t *source, size_t bytes) {
    if ((unsigned)slot >= STCC_IMAGE_COUNT)
        return fail("Image load exceeds the sprite table");

    unsigned page = (unsigned)slot / PAGE_SIZE;
    if (!pages[page]) {
        pages[page] = calloc(page_length(page), sizeof(StccImage));
        if (!pages[page])
            return fail("Image slot page allocation failed");
    }
    StccImage *image = &pages[page][slot % PAGE_SIZE];
    if (image->pixels)
        return 1;
    if (!source || bytes < IMAGE_HEADER_BYTES || bytes > UINT32_MAX)
        return fail("Image header or palette is incomplete");

    const uint32_t width = stcc_read_le32(source + 4);
    const uint32_t height = stcc_read_le32(source + 8);
    const int compressed = (source[2] & 4u) != 0;
    const int mask = compressed && source[3] != 8;
    const uint8_t *data = source + IMAGE_HEADER_BYTES;
    uint16_t palette[256];
    const uint32_t pixel_bytes = stcc_display_format().pixel_bytes;
    /* Masks also prime all 256 colors in indexed display modes. */
    stcc_decode_colors(source + 12, palette, 256, stcc_display.format, STCC_PALETTE_STANDARD);

    size_t allocation;
    if (width > INT16_MAX || height > INT16_MAX)
        return fail("Sprite dimensions exceed 16-bit coordinates");
    if (compressed) {
        if (!scan_runs(source, bytes, mask, width, height, pixel_bytes, &allocation))
            return 0;
    } else {
        uint64_t pixels = (uint64_t)width * height;
        if (pixels > UINT32_MAX / pixel_bytes || pixels > bytes - IMAGE_HEADER_BYTES)
            return fail("Flat image exceeds its index data or allocation limit");
        allocation = (size_t)pixels * pixel_bytes;
    }

    uint8_t *pixels = malloc(allocation ? allocation : 1);
    if (!pixels)
        return fail("Image allocation failed");
    StccImageEncoding encoding;
    if (mask) {
        encoding = STCC_IMAGE_MASK;
        memcpy(pixels, data, allocation);
    } else if (compressed) {
        encoding = pixel_bytes == 1 ? STCC_IMAGE_RLE8 : STCC_IMAGE_RLE16;
        if (!expand_runs(pixels,
                         allocation,
                         data,
                         bytes - IMAGE_HEADER_BYTES,
                         width,
                         height,
                         palette,
                         pixel_bytes)) {
            free(pixels);
            return 0;
        }
    } else {
        encoding = pixel_bytes == 1 ? STCC_IMAGE_INDEXED : STCC_IMAGE_RGB565;
        stcc_expand_pixels(pixels, data, (size_t)width * height, palette, pixel_bytes);
    }
    *image = (StccImage){.pixels = pixels,
                         .bytes = allocation,
                         .width = stcc_i16(width),
                         .height = stcc_i16(height),
                         .encoding = encoding};
    return 1;
}

static void prepare_edit(StccImage *image) {
    stcc_drop_image_texture(image);
    stcc_hardware_renderer_retire_pixels(image->pixels, image->bytes);
}

static StccImage *flat_image(int slot) {
    StccImage *image = stcc_find_image(slot);
    if (!image || (image->encoding != STCC_IMAGE_RGB565 && image->encoding != STCC_IMAGE_INDEXED))
        stcc_fatal("Sprite edit requires an uncompressed image");
    return image;
}

static int edit_stride(const StccImage *dst, const StccImage *src) {
    int bytes = src->encoding == STCC_IMAGE_INDEXED ? 1 : 2;
    if (dst->encoding != src->encoding || (unsigned)bytes != stcc_display_format().pixel_bytes)
        stcc_fatal("Incompatible sprite formats during image edit");
    return bytes;
}

/* Keep forward traversal when an image is composed onto itself. */
static void blend_rows(StccImage *dst, const StccImage *src, int x, int y, int top, int height) {
    if (src->encoding != STCC_IMAGE_RGB565 && src->encoding != STCC_IMAGE_INDEXED)
        return;
    int bytes = edit_stride(dst, src);
    if (x <= -src->width || x >= dst->width || height <= 0 || y <= -height || y >= dst->height)
        return;

    int left = x < 0 ? -x : 0;
    if (x < 0)
        x = 0;
    if (y < 0) {
        top -= y;
        height += y;
        y = 0;
    }
    int width = src->width - left;
    if (width > dst->width - x)
        width = dst->width - x;
    if (height > dst->height - y)
        height = dst->height - y;
    if (top < 0 || top > src->height - height)
        stcc_fatal("Sprite edit exceeds source rows");

    prepare_edit(dst);
    uint16_t key = stcc_display.transparent_key;
    for (int row = 0; row < height; ++row) {
        const uint8_t *from = src->pixels + ((top + row) * src->width + left) * bytes;
        uint8_t *to = dst->pixels + ((y + row) * dst->width + x) * bytes;
        if (bytes == 1) {
            for (int i = 0; i < width; ++i) {
                if (from[i] != (uint8_t)key)
                    to[i] = from[i];
            }
        } else {
            for (int i = 0; i < width; ++i) {
                uint16_t color = stcc_read_le16(from + i * 2);
                if (color != key)
                    stcc_write_le16(to + i * 2, color);
            }
        }
    }
}

void stcc_blit_rows(int destination, int source, int x, int y, int top, int height) {
    const StccImage *src = stcc_find_image(source);
    if (src)
        blend_rows(flat_image(destination), src, x, y, top, height);
}

void stcc_blit_image(int destination, int source, int x, int y) {
    const StccImage *src = stcc_find_image(source);
    if (src)
        blend_rows(flat_image(destination), src, x, y, 0, src->height);
}

/* The garage clears 88 pixels at x=568 in a 640-pixel image. The last 16
 * belong to the next line, so check the entire span against the allocation. */
static bool fits_image(const StccImage *image, int x, int y, int width, int height, int bytes) {
    uint64_t last = ((uint64_t)y + height - 1) * image->width + x + width;
    return last <= image->bytes / bytes;
}

void stcc_restore_image_rect(int destination, int source, int x, int y, int width, int height) {
    if (width <= 0 || height <= 0 || destination == source)
        return;
    StccImage *dst = flat_image(destination);
    const StccImage *src = flat_image(source);
    int bytes = edit_stride(dst, src);
    if (x < 0 || y < 0 || !fits_image(src, x, y, width, height, bytes) ||
        !fits_image(dst, x, y, width, height, bytes))
        stcc_fatal("Sprite rectangle exceeds its backing image");

    prepare_edit(dst);
    for (int row = y; row < y + height; ++row) {
        const uint8_t *from = src->pixels + (row * src->width + x) * bytes;
        uint8_t *to = dst->pixels + (row * dst->width + x) * bytes;
        memcpy(to, from, (size_t)width * bytes);
    }
}
