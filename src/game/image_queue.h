#ifndef STCC_GAME_IMAGE_QUEUE_H
#define STCC_GAME_IMAGE_QUEUE_H

#include <stddef.h>
#include <stdint.h>

typedef enum StccSpriteArea {
    STCC_SPRITE_INSIDE,
    STCC_SPRITE_CLIP,
    STCC_SPRITE_RECTANGLE
} StccSpriteArea;

typedef struct StccSprite {
    int16_t x, y;
    int16_t source_x, source_y, width, height;
    uint16_t item;
    uint8_t area;
} StccSprite;

typedef struct StccSpriteList {
    StccSprite *sprites;
    size_t count, capacity;
} StccSpriteList;

/* Pause draws the last submitted race HUD underneath the new menu.
 * Each list keeps its own allocation so the two can trade places. */
typedef struct StccSpriteQueue {
    StccSpriteList pending, previous;
    size_t limit;
} StccSpriteQueue;

extern StccSpriteQueue stcc_sprites;
extern StccSpriteQueue stcc_overlay;

void stcc_queue_image(int32_t item, int32_t x, int32_t y);
void stcc_queue_overlay(int32_t item, int32_t x, int32_t y);
void stcc_queue_rows(int32_t item, int32_t x, int32_t y, int32_t source_y, int32_t height);
void stcc_queue_tile(uint32_t x, uint32_t y, uint16_t item, uint32_t row, uint32_t height);
void stcc_queue_rectangle(
    int32_t item, int32_t x, int32_t y, int32_t left, int32_t top, int32_t right, int32_t bottom);
void stcc_reset_sprites(void);
void stcc_close_sprites(void);

#endif
