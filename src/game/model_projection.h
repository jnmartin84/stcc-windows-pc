#ifndef STCC_GAME_MODEL_PROJECTION_H
#define STCC_GAME_MODEL_PROJECTION_H
#include "model_material.h"
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

/* Keep the SH-4 transform result in its native representation. */
#ifdef STCC_DREAMCAST
typedef float StccModelCoordinate;
#else
typedef int32_t StccModelCoordinate;
#endif

typedef struct StccModelVertex {
    StccModelCoordinate x, y, z;
} StccModelVertex;

typedef struct StccProjection {
    int32_t scale_x, scale_y, center_x, center_y;
} StccProjection;

typedef struct StccModelFace {
    StccModelMaterial material;
    uint8_t indices[4];
#ifdef STCC_DREAMCAST
    /* Static course faces retain their course lighting after first use. */
    StccFaceLight static_light;
    uint8_t static_light_key;
#endif
} StccModelFace;

/* Larger layers draw first when both sort depths are near the camera. */
typedef enum StccDrawLayer {
    STCC_LAYER_FOREGROUND,
    STCC_LAYER_OBJECT,
    STCC_LAYER_SHADOW,
    STCC_LAYER_COURSE
} StccDrawLayer;

typedef struct StccTextureTile {
    uint8_t level, column, row;
} StccTextureTile;

typedef struct StccProjectedPoint {
#ifdef STCC_DREAMCAST
    float x, y;
#else
    /* Desktop projection truncates before adding the center. Keep the
     * signed Q12 remainder until half-height scaling and range checks. */
    int32_t x, y;
    int16_t dx, dy;
#endif
    int32_t depth;
} StccProjectedPoint;

typedef struct StccGeometryPacket {
    StccProjectedPoint corner[4];
    int32_t depth;
    StccTextureTile tile;
    uint8_t layer;
    /* Borrow the loaded face material until this frame is consumed. */
    const StccModelMaterial *material;
    bool lit;
    StccFaceLight light;
} StccGeometryPacket;

typedef struct StccModelReflection {
    float uv[4][2];
} StccModelReflection;

/* Buffers grow independently and are reused until geometry shutdown. A
 * paused scene keeps both packets and their sorted order for redrawing. */
typedef struct StccModelFrame {
    StccGeometryPacket *packets;
    uint16_t *order;
    size_t used, capacity, limit;
} StccModelFrame;

typedef struct StccFaceProjection {
    StccModelFrame *frame;
    const StccProjection *projection;
    const StccModelMaterial *material;
    StccDrawLayer layer;
    const StccFaceLight *light;
} StccFaceProjection;

void stcc_project_marker(const StccProjection *projection,
                         uint32_t camera_x,
                         bool inset,
                         StccProjectedPoint points[4]);
void stcc_project_face(const StccFaceProjection *face,
                       const StccModelVertex vertices[4],
                       unsigned subdivisions);

#endif
