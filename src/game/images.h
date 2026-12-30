#ifndef STCC_GAME_IMAGES_H
#define STCC_GAME_IMAGES_H
#include <stddef.h>
#include <stdint.h>
#include "mrg.h"

enum {
    STCC_LOADING_STRIP = 2398,
    STCC_IMAGE_COUNT = STCC_LOADING_STRIP + 1
};

typedef enum StccImageEncoding {
    STCC_IMAGE_RGB565,
    STCC_IMAGE_RLE16,
    STCC_IMAGE_INDEXED,
    STCC_IMAGE_RLE8,
    STCC_IMAGE_MASK
} StccImageEncoding;

typedef struct StccSpriteTexture {
    uint32_t handle, palette_serial;
    uint16_t width, height;
} StccSpriteTexture;

typedef struct StccImage {
    uint8_t *pixels;
    size_t bytes;
    int16_t width, height;
    StccImageEncoding encoding;
    StccSpriteTexture texture;
} StccImage;

typedef struct StccBackdropImage {
    const uint8_t *pixels;
    int width, height;
    size_t bytes;
    unsigned pixel_bytes;
    uint32_t texture_handle;
    uint16_t first_word;
} StccBackdropImage;

extern StccBackdropImage stcc_backdrop;
void stcc_clear_backdrop(void);
void stcc_select_backdrop(int slot, int width, int height);
/* Takes ownership of decoded sky pixels. */
void stcc_use_sky(uint8_t *pixels, size_t bytes, int width, int height, unsigned pixel_bytes);

/* Lookup never allocates. A missing sprite is a valid state between sheets. */
StccImage *stcc_find_image(int slot);
/* Decode a consecutive group into independently owned image slots. */
bool stcc_load_images(StccArchive *archive, uint32_t first, uint32_t slot, uint32_t count);

typedef struct StccImageRun {
    unsigned first, slot, count;
} StccImageRun;

void stcc_load_sheet_runs(const char *name, const StccImageRun *runs, size_t count);
void stcc_load_sheet(const char *name, unsigned first, unsigned slot, unsigned count);

int stcc_decode_image(int32_t slot, const uint8_t *source, size_t bytes);
const char *stcc_image_error(void);
void stcc_release_images(unsigned first, unsigned count);
void stcc_clear_images(void);
void stcc_close_images(void);
void stcc_drop_sprite_textures(void);
void stcc_drop_image_texture(StccImage *image);

void stcc_blit_rows(int destination, int source, int x, int y, int top, int height);
void stcc_blit_image(int destination, int source, int x, int y);
void stcc_restore_image_rect(int destination, int source, int x, int y, int width, int height);
#endif
