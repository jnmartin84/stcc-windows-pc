#ifndef STCC_GAME_MODEL_CONVERT_H
#define STCC_GAME_MODEL_CONVERT_H
#include "model_resource.h"
#include <stdbool.h>

typedef struct StccModelInputView {
    const uint8_t *data;
    size_t bytes;
} StccModelInputView;

typedef enum {
    STCC_TEXTURE_RGB565,
    STCC_TEXTURE_INDEXED,
    STCC_TEXTURE_BANK,   /* Geometry and package keys only. */
    STCC_TEXTURE_INDICES /* Original nibbles and palette for the bank builder. */
} StccTextureDecode;

/* BIN addresses are offsets in the source machines' model and texture banks.
 * They do not identify memory in the running game. */
typedef struct StccModelSource {
    StccModelInputView geometry, palette, texels;
    uint32_t geometry_base, texture_base;
    StccModelLayout layout;
    unsigned variant;
} StccModelSource;

/* Returns NULL on success. On failure all partial meshes and images are
 * released and the caller receives a diagnostic with static lifetime. */
const char *stcc_decode_model(StccModelResource *result,
                              const StccModelSource *source,
                              StccTextureDecode decode);

#endif
