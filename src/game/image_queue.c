#include "image_queue.h"
#include "fixed_point.h"
#include "display.h"
#include "game_error.h"
#include "images.h"
#include <stdlib.h>

StccSpriteQueue stcc_sprites = {.limit = 1300};
StccSpriteQueue stcc_overlay = {.limit = 10};

static void append(StccSpriteQueue *queue, StccSprite sprite) {
    StccSpriteList *list = &queue->pending;
    if (list->count == queue->limit)
        stcc_fatal("Sprite region exceeds its queue limit");

    if (list->count == list->capacity) {
        size_t capacity = list->capacity ? list->capacity * 2 : 64;
        if (capacity > queue->limit)
            capacity = queue->limit;
        StccSprite *sprites = realloc(list->sprites, capacity * sizeof *sprites);
        if (!sprites)
            stcc_fatal("Could not grow the sprite queue");
        list->sprites = sprites;
        list->capacity = capacity;
    }

    list->sprites[list->count++] = sprite;
}

static void queue_rows(StccSpriteQueue *queue,
                       int32_t item,
                       int32_t x,
                       int32_t y,
                       int32_t source_y,
                       int32_t height,
                       bool whole) {
    const StccImage *image = stcc_find_image(item);
    const StccFrameSurface *display = &stcc_display.back;
    if (!image || !image->pixels)
        return;

    /* Full images are already at the selected resolution. A tile's row
     * and height, like screen coordinates, are supplied in 640x480 units. */
    if (display->width == 320) {
        x /= 2;
        y /= 2;
        source_y /= 2;
        height /= 2;
    }
    if (whole) {
        if (queue->pending.count == queue->limit)
            return;
        height = image->height;
    } else if (stcc_i32((uint32_t)source_y + (uint32_t)height) > image->height)
        return;

    const int32_t right = stcc_i32((uint32_t)x + (uint32_t)image->width);
    if (right < 0 || x >= display->width)
        return;
    const int32_t bottom = stcc_i32((uint32_t)y + (uint32_t)height);
    const bool clipped = queue != &stcc_overlay &&
                         (x < 0 || y < 0 || right >= display->width || bottom >= display->height);

    append(queue,
           (StccSprite){.x = stcc_i16(x),
                        .y = stcc_i16(y),
                        .source_y = stcc_i16(source_y),
                        .height = stcc_i16(height),
                        .item = (uint16_t)item,
                        .area = clipped ? STCC_SPRITE_CLIP : STCC_SPRITE_INSIDE});
}

void stcc_queue_image(int32_t item, int32_t x, int32_t y) {
    queue_rows(&stcc_sprites, item, x, y, 0, 0, true);
}

void stcc_queue_overlay(int32_t item, int32_t x, int32_t y) {
    queue_rows(&stcc_overlay, item, x, y, 0, 0, true);
}

void stcc_queue_rows(int32_t item, int32_t x, int32_t y, int32_t source_y, int32_t height) {
    queue_rows(&stcc_sprites, item, x, y, source_y, height, false);
}

void stcc_queue_tile(uint32_t x, uint32_t y, uint16_t item, uint32_t row, uint32_t height) {
    stcc_queue_rows(item, stcc_i32(x), stcc_i32(y), stcc_i32(row * height), stcc_i32(height));
}

void stcc_queue_rectangle(
    int32_t item, int32_t x, int32_t y, int32_t left, int32_t top, int32_t right, int32_t bottom) {
    const StccImage *image = stcc_find_image(item);
    if (!image || !image->pixels)
        return;

    append(&stcc_sprites,
           (StccSprite){.x = stcc_i16(x),
                        .y = stcc_i16(y),
                        .source_x = stcc_i16(left),
                        .source_y = stcc_i16(top),
                        .width = stcc_i16((uint32_t)right - (uint32_t)left + 1u),
                        .height = stcc_i16((uint32_t)bottom - (uint32_t)top + 1u),
                        .item = (uint16_t)item,
                        .area = STCC_SPRITE_RECTANGLE});
}

void stcc_reset_sprites(void) {
    stcc_sprites.pending.count = 0;
    stcc_overlay.pending.count = 0;
}

static void release_queue(StccSpriteQueue *queue) {
    free(queue->pending.sprites);
    free(queue->previous.sprites);
    queue->pending = (StccSpriteList){0};
    queue->previous = (StccSpriteList){0};
}

void stcc_close_sprites(void) {
    release_queue(&stcc_sprites);
    release_queue(&stcc_overlay);
}
