#ifndef STCC_GAME_MODEL_MATERIAL_H
#define STCC_GAME_MODEL_MATERIAL_H

#include <stdint.h>
#include <stdbool.h>

/* Positive camera-space depth in Q16 at the near clipping plane. */
enum {
    STCC_NEAR_PLANE = 0x6000
};

/* Lighting is uniform across the four corners, including split children. */
typedef struct StccFaceLight {
    uint8_t rgb[3];
} StccFaceLight;

/* Keep the original flag encoding for the model converter comparison. */
enum {
    STCC_FACE_POSITIVE_WINDING = 1,
    STCC_FACE_DEPTH_MODE = 6,
    STCC_FACE_DOUBLE_SIDED = 8,
    STCC_FACE_TRANSLUCENT = 0x40
};

/* A texture can have more than one sampling size in the course data.
 * Those views share texels and a bank key but can use distinct GL handles. */
typedef struct StccModelTexture {
    uint32_t bank_offset, handle;
    uint16_t width, height;
    uint8_t keyed, indexed;
#ifdef STCC_DREAMCAST
    uint16_t bank_index;
#endif
    uint8_t *pixels;
    uint16_t *palette;
    struct StccModelTexture *next, *other_size;
} StccModelTexture;

typedef struct StccModelMaterial {
    const StccModelTexture *image;
    uint16_t flags;
} StccModelMaterial;

/* Coverage belongs to the shared image. Packaged models learn it when the
 * scene binds its textures, before any face can be submitted. */
static inline bool stcc_face_opaque(const StccModelMaterial *material) {
    return !material->image->keyed && !(material->flags & STCC_FACE_TRANSLUCENT);
}

/* The original double-sided path ignores the checkerboard bit. */
static inline bool stcc_face_blends(const StccModelMaterial *material) {
    return (material->flags & (STCC_FACE_DOUBLE_SIDED | STCC_FACE_TRANSLUCENT)) ==
           STCC_FACE_TRANSLUCENT;
}

#endif
