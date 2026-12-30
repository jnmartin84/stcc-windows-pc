#ifndef STCC_DC_MODEL_BANK_H
#define STCC_DC_MODEL_BANK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Only the active scene owns a region in the PVR texture heap. The bank
 * stays open across qualifying, garage, race and cinematic transitions. */
void stcc_dc_open_model_bank(const char *name);
bool stcc_dc_model_bank_active(void);
void stcc_dc_bind_model_textures(void);
void stcc_dc_close_model_bank(void);

typedef enum StccPackedFormat {
    STCC_DC_ARGB1555 = 0,
    STCC_DC_PAL4 = 1,
    STCC_DC_PAL8 = 2
} StccPackedFormat;

typedef struct StccPackedTexture {
    uint32_t bytes;
    uint16_t width, height;
    uint8_t format, palette;
    bool keyed;
} StccPackedTexture;

void stcc_dc_set_model_palette(const uint8_t *colors, unsigned count);
void stcc_dc_reserve_model_region(size_t bytes);
void stcc_dc_release_model_region(void);
uint32_t
stcc_dc_upload_model_texture(const void *pixels, const StccPackedTexture *texture, size_t offset);

#endif
