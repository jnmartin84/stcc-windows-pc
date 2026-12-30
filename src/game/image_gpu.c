#include "image_run.h"
#include "game_error.h"
#include "images.h"
#include "hardware_renderer.h"
#include "image_gpu.h"
#include <stdlib.h>
#include <string.h>

/* Draw each sprite from the sheet uploaded for its slot. Transparent RLE
 * gaps stay transparent even when neighboring samples are opaque black.
 * Masks, alternate rows and headless output share one run traversal. */
typedef struct Span {
    int32_t x, y, width, texture_x, texture_y;
#ifdef STCC_DREAMCAST
    int32_t height;
#else
    size_t source;
#endif
} Span;

static Span *spans;
static size_t count, capacity;

typedef struct SpriteDraw {
    const StccFrameSurface *target;
    StccImage *image;
    const StccSprite *command;
    StccRect source;
    int x, y;
    bool alternate;
    bool shifted;
    bool textured;
} SpriteDraw;

/* A flat sheet advances by one source byte for each pixel clipped on
 * the left. At the top edge, flat sheets keep their height, RLE sheets
 * shorten the draw and only masks skip the clipped source rows. */
static bool crop_sprite(SpriteDraw *draw) {
    const StccSprite *cmd = draw->command;
    const StccImage *image = draw->image;
    const StccFrameSurface *target = draw->target;
    bool mask = image->encoding == STCC_IMAGE_MASK;
    bool flat = image->encoding == STCC_IMAGE_RGB565 || image->encoding == STCC_IMAGE_INDEXED;
    StccRect *src = &draw->source;

    draw->x = cmd->x;
    draw->y = cmd->y;
    *src = (StccRect){0, cmd->source_y, image->width, cmd->height};
    if (cmd->area == STCC_SPRITE_RECTANGLE) {
        src->x = cmd->source_x;
        src->width = cmd->width;
    } else if (cmd->area == STCC_SPRITE_CLIP) {
        if (draw->x < 0) {
            int skip = -draw->x;
            bool rgb = image->encoding == STCC_IMAGE_RGB565;
            draw->shifted = rgb && (skip & 1);
            src->x = rgb ? skip / 2 : skip;
            src->width -= skip;
            draw->x = 0;
        }
        if (src->width > target->width - draw->x)
            src->width = target->width - draw->x;

        if (draw->y < 0) {
            if (src->height + draw->y < 0)
                return false;
            if (mask)
                src->y -= draw->y;
            if (!flat)
                src->height += draw->y;
            draw->y = 0;
        }
        if ((!flat || cmd->y >= 0) && src->height > target->height - draw->y)
            src->height = target->height - draw->y;
    }

    if (mask && src->height > target->height - draw->y)
        src->height = target->height - draw->y;
    if (!flat && src->y < 0)
        src->y = 0;
    return src->width > 0 && src->height > 0;
}

static void add_span(
    const SpriteDraw *draw, int x, int y, int width, int64_t source, int texture_x, int texture_y) {
    const StccFrameSurface *target = draw->target;
    const StccImage *image = draw->image;
    bool mask = image->encoding == STCC_IMAGE_MASK;
    int pixel_bytes =
        image->encoding == STCC_IMAGE_RGB565 || image->encoding == STCC_IMAGE_RLE16 ? 2 : 1;

    if (draw->command->area == STCC_SPRITE_CLIP) {
        if (x < 0) {
            width += x;
            source -= x * pixel_bytes;
            texture_x -= x;
            x = 0;
        }
        if (width > target->width - x)
            width = target->width - x;
    }
    if (width <= 0)
        return;

    if (x < 0 || y < 0 || y >= target->height || width > target->width - x)
        stcc_fatal("Sprite stores exceed the logical surface");
    if (draw->textured && (texture_x < 0 || texture_y < 0 || texture_y >= image->height ||
                           width > image->width - texture_x))
        stcc_fatal("Sprite samples exceed the prepared image texture");
    if (!mask && (source < 0 || (uint64_t)source > image->bytes ||
                  (size_t)width * pixel_bytes > image->bytes - (size_t)source))
        stcc_fatal("Sprite samples exceed the owned image");

    if (count == capacity) {
        size_t next = capacity ? capacity * 2 : 128;
        if (next < capacity || next > SIZE_MAX / sizeof *spans)
            stcc_fatal("Sprite span size overflow");
        Span *grown = realloc(spans, next * sizeof *spans);
        if (!grown)
            stcc_fatal("Sprite span allocation failed");
        spans = grown;
        capacity = next;
    }

    Span *entry = &spans[count++];
    entry->x = x;
    entry->y = y;
    entry->width = width;
    entry->texture_x = texture_x;
    entry->texture_y = texture_y;
#ifdef STCC_DREAMCAST
    entry->height = 1;
#else
    entry->source = (size_t)source;
#endif
}

/* Alternate rows use the parity of the original destination before clipping. */
static bool skip_row(const SpriteDraw *draw, int row) {
    return draw->alternate && ((row + draw->command->y) & 1);
}

static void flat_spans(const SpriteDraw *draw) {
    const StccImage *image = draw->image;
    int pixel_bytes = image->encoding == STCC_IMAGE_INDEXED ? 1 : 2;
    StccRect src = draw->source;

    for (int row = 0; row < src.height; ++row) {
        if (skip_row(draw, row))
            continue;

        int64_t first = (int64_t)(src.y + row) * image->width + src.x;
        if (first < 0)
            stcc_fatal("Flat sprite starts before its sheet");

        add_span(draw,
                 draw->x,
                 draw->y + row,
                 src.width,
                 first * pixel_bytes + draw->shifted,
                 first % image->width,
                 first / image->width);
    }
}

/* The original subrectangle operator adjusts RGB565 runs in byte units.
 * Preserve both the destination shift and the separate source adjustment. */
static void run_span(const SpriteDraw *draw, int row, int start, const StccSheetRun *run) {
    const StccSprite *cmd = draw->command;
    int stride = draw->image->encoding == STCC_IMAGE_RLE16 ? 2 : 1;
    int length = run->length;
    int64_t source = run->data;
    int texture_x = start / stride;

    if (cmd->area == STCC_SPRITE_RECTANGLE) {
        int offset = start < cmd->source_x ? start - cmd->source_x : 0;
        int overflow = start + length - cmd->source_x - cmd->width;
        length -= offset;
        if (overflow > 0)
            length += overflow;
        start += offset * 2;
        source += (int64_t)offset * 4;
        texture_x += offset * 2;
        if ((start | length) & 1)
            stcc_fatal("Rectangle sprite has partial-word stores");
    }

    add_span(draw,
             cmd->x + start / stride,
             draw->y + row,
             length / stride,
             source,
             texture_x,
             draw->source.y + row);
}

static void encoded_spans(const SpriteDraw *draw) {
    const StccImage *image = draw->image;
    bool mask = image->encoding == STCC_IMAGE_MASK;
    bool rgb = image->encoding == STCC_IMAGE_RLE16;
    unsigned row_bytes = (unsigned)image->width * (rgb ? 2u : 1u);
    size_t cursor = 0;
    for (int row = -draw->source.y; row < draw->source.height; ++row) {
        bool visible = row >= 0 && !skip_row(draw, row);
        for (unsigned x = 0; x < row_bytes;) {
            StccSheetRun run;
            if (!stcc_next_run(image->pixels, image->bytes, mask, &cursor, &run))
                stcc_fatal("Truncated or empty sprite run");
            if (draw->textured && rgb && ((run.gap | run.length) & 1u))
                stcc_fatal("Sprite run has partial RGB565 pixels");

            x += run.gap;
            if (visible)
                run_span(draw, row, x, &run);
            x += run.length;
        }
    }
}

static int draw_spans(const StccSpriteTexture *prepared, int alternate) {
    int32_t offset_x, offset_y;
    size_t i;

    if (!count)
        return 1;
    offset_x = spans[0].x - spans[0].texture_x;
    offset_y = spans[0].y - spans[0].texture_y;
    if (!alternate) {
        int32_t min_x = spans[0].texture_x;
        int32_t min_y = spans[0].texture_y;
        int32_t max_x = min_x + spans[0].width;
        int32_t max_y = min_y + 1;
        int translated = 1;

        for (i = 0; i < count; ++i) {
            const Span *span = &spans[i];

            if (span->x - span->texture_x != offset_x || span->y - span->texture_y != offset_y)
                translated = 0;
            if (span->texture_x < min_x)
                min_x = span->texture_x;
            if (span->texture_y < min_y)
                min_y = span->texture_y;
            if (span->texture_x + span->width > max_x)
                max_x = span->texture_x + span->width;
            if (span->texture_y + 1 > max_y)
                max_y = span->texture_y + 1;
        }
        if (translated)
            return stcc_draw_sprite(prepared,
                                    (StccRect){min_x, min_y, max_x - min_x, max_y - min_y},
                                    min_x + offset_x,
                                    min_y + offset_y);
    }
    for (i = 0; i < count; ++i) {
        const Span *span = &spans[i];

        if (!stcc_draw_sprite(prepared,
                              (StccRect){span->texture_x, span->texture_y, span->width, 1},
                              span->x,
                              span->y))
            return 0;
    }
    return 1;
}

#ifdef STCC_DREAMCAST
/* Each scanline contains disjoint, ordered runs. Merge equal runs from
 * bottom to top in place, preserving the order of their first scanlines. */
static int draw_mask_spans(void) {
    size_t end = count;
    while (end) {
        const int32_t y = spans[end - 1].y;
        size_t first = end - 1, below = end;
        while (first && spans[first - 1].y == y)
            --first;
        for (size_t i = first; i < end; ++i) {
            Span *run = &spans[i];
            while (below < count && spans[below].y == y + 1 && spans[below].x < run->x)
                ++below;
            if (below < count && spans[below].y == y + 1 && spans[below].x == run->x &&
                spans[below].width == run->width) {
                run->height += spans[below].height;
                spans[below++].height = 0;
            }
        }
        end = first;
    }

    for (size_t i = 0; i < count; ++i) {
        const Span *rectangle = &spans[i];
        if (!rectangle->height)
            continue;
        StccRect rect = {rectangle->x, rectangle->y, rectangle->width, rectangle->height};
        if (!stcc_dc_fill_mask_rect(rect))
            return 0;
    }
    return 1;
}
#endif

/* Negative X on a flat clipped image advances the source by bytes.
 * An odd starting byte needs the same sheet viewed one byte later. Use
 * the original pitch, dropping the final half texel of every row. */
static void draw_shifted_sheet(const StccImage *image, int alternate) {
    StccHardwareTexture shifted = {.pixels = image->pixels + 1,
                                   .bytes = image->bytes - 1,
                                   .width = image->width - 1,
                                   .height = image->height,
                                   .pitch = image->width * 2};
    for (size_t i = 0; i < count;) {
        const Span *run = &spans[i];
        int rows = alternate ? 1 : (int)count;
        StccTexRect source = stcc_texels(run->texture_x, run->texture_y, run->width, rows);
        StccRect target = {run->x, run->y, run->width, rows};
        if (!stcc_draw_region(&shifted, source, target))
            stcc_fatal(stcc_hardware_renderer_error());
        i += rows;
    }
}

#ifndef STCC_DREAMCAST
/* Headless desktop rendering and the indexed display use the same checked
 * source offsets as the texture path. Validate storage before writing. */
static void
copy_spans(const StccFrameSurface *target, const StccImage *image, unsigned pixel_bytes) {
    if (!target->pixels || target->pitch <= 0 || (pixel_bytes != 1 && pixel_bytes != 2))
        stcc_fatal("Unsupported sprite target");
    const int mask = image->encoding == STCC_IMAGE_MASK;
    const int indexed = image->encoding == STCC_IMAGE_INDEXED || image->encoding == STCC_IMAGE_RLE8;
    if (!mask && pixel_bytes != (indexed ? 1u : 2u)) {
        if (image->encoding == STCC_IMAGE_RLE16 || image->encoding == STCC_IMAGE_RLE8)
            return;
        stcc_fatal("Flat image depth differs from its surface");
    }

    for (size_t i = 0; i < count; ++i) {
        const Span *run = &spans[i];
        uint64_t limit =
            (uint64_t)run->y * target->pitch + (uint64_t)(run->x + run->width) * pixel_bytes;
        if (limit > target->bytes)
            stcc_fatal("Sprite exceeds its backing surface");
    }
    for (size_t i = 0; i < count; ++i) {
        const Span *run = &spans[i];
        uint8_t *destination =
            target->pixels + (size_t)run->y * target->pitch + (size_t)run->x * pixel_bytes;
        size_t bytes = (size_t)run->width * pixel_bytes;
        if (mask)
            memset(destination, 0, bytes);
        else
            memcpy(destination, image->pixels + run->source, bytes);
    }
}
#endif

/* RLE gaps are transparent in the prepared texture. Most sprites therefore
 * need one quad, even when their original scanlines contain many runs. */
static bool single_quad(const SpriteDraw *draw) {
    if (draw->alternate || draw->shifted || draw->image->encoding == STCC_IMAGE_MASK)
        return false;
    if (draw->command->area == STCC_SPRITE_RECTANGLE && draw->image->encoding == STCC_IMAGE_RLE16)
        return false;

    StccRect src = draw->source;
    StccRect dst = {draw->x, draw->y, src.width, src.height};
    return stcc_rect_fits(src, draw->image->width, draw->image->height) &&
           stcc_rect_fits(dst, draw->target->width, draw->target->height);
}

static void collect_spans(const SpriteDraw *draw) {
    count = 0;
    const StccImage *image = draw->image;
    if (image->encoding == STCC_IMAGE_RGB565 || image->encoding == STCC_IMAGE_INDEXED)
        flat_spans(draw);
    else
        encoded_spans(draw);
}

void stcc_draw_sprite_list(const StccFrameSurface *surface,
                           const StccSpriteList *list,
                           bool alternate) {
    if (!list->count)
        return;

    bool gpu = surface->bits == 16 && stcc_hardware_renderer_ready();
#ifdef STCC_DREAMCAST
    if (!gpu)
        stcc_fatal("PowerVR requires a native RGB565 target");
#endif
    bool open = false;
    for (size_t i = 0; i < list->count; ++i) {
        const StccSprite *cmd = &list->sprites[i];
        StccImage *image = stcc_find_image(cmd->item);
        if (!image || !image->pixels || !image->bytes)
            stcc_fatal("Sprite has no image data");

        bool rectangle = cmd->area == STCC_SPRITE_RECTANGLE;
        if (rectangle && (image->encoding == STCC_IMAGE_RLE8 || image->encoding == STCC_IMAGE_MASK))
            continue;

        SpriteDraw draw = {.target = surface,
                           .image = image,
                           .command = cmd,
                           .alternate = alternate && !rectangle};
        if (!crop_sprite(&draw))
            continue;

        draw.textured = gpu && !draw.shifted;
        bool quad = gpu && single_quad(&draw);
        if (!quad) {
            collect_spans(&draw);
            if (!count)
                continue;
#ifndef STCC_DREAMCAST
            if (!gpu) {
                copy_spans(surface, image, surface->bits / 8);
                continue;
            }
#endif
        }

        /* Preparing the first texture before opening a PowerVR scene allows
         * a fragmented heap to compact before any headers point into it. */
        const StccSpriteTexture *texture = draw.shifted ? NULL : stcc_prepare_sprite(image);
        if (!open) {
            if (!stcc_hardware_renderer_begin(surface))
                stcc_fatal(stcc_hardware_renderer_error());
            open = true;
        }

#ifdef STCC_DREAMCAST
        if (image->encoding == STCC_IMAGE_MASK) {
            if (!draw_mask_spans())
                stcc_fatal(stcc_hardware_renderer_error());
            continue;
        }
#endif
        if (draw.shifted) {
            draw_shifted_sheet(image, draw.alternate);
            continue;
        }

        if (quad) {
            if (!stcc_draw_sprite(texture, draw.source, draw.x, draw.y))
                stcc_fatal(stcc_hardware_renderer_error());
        } else if (!draw_spans(texture, draw.alternate))
            stcc_fatal(stcc_hardware_renderer_error());
    }

    if (open && !stcc_hardware_renderer_end())
        stcc_fatal(stcc_hardware_renderer_error());
}

void stcc_release_sprite_spans(void) {
    free(spans);
    spans = NULL;
    count = capacity = 0;
}
