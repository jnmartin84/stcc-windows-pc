#ifndef STCC_GAME_MODEL_RESOURCE_H
#define STCC_GAME_MODEL_RESOURCE_H
#include "model_projection.h"
#include <stddef.h>
#include <stdint.h>
/* Native signed Q8 coordinates. The decoder handles byte order once. */
typedef struct StccModelPoint {
    int16_t xyz[3];
} StccModelPoint;

typedef struct StccModelPart {
    StccModelPoint *vertices;
    size_t vertex_count, face_count;
    StccModelFace *faces;
    struct StccModelPart *next;
} StccModelPart;

typedef struct StccModelResource {
    StccModelPart *parts;
    StccModelPart **headers;
    size_t header_count;
    uint32_t (*anchors)[3];
    StccModelTexture *textures;
    uint32_t texture_owner;
    struct StccModelResource *next_loaded;
} StccModelResource;

/* The podium's palette entry and any missing mesh both yield NULL. */
static inline const StccModelPart *stcc_model_part(const StccModelResource *model, size_t header) {
    return model && header < model->header_count ? model->headers[header] : NULL;
}

typedef enum StccModelLoadMode {
    STCC_MODEL_BASE,
    STCC_MODEL_DRIVER,
    STCC_MODEL_KEEP_OVERLAY,
    STCC_MODEL_QUALIFIER
} StccModelLoadMode;

/* Layout numbers are part of the extractor's BIN format contract. */
typedef enum StccModelLayout {
    STCC_BIN_CAR = 0,
    STCC_BIN_COURSE = 1,
    STCC_BIN_CINEMATIC = 2,
    STCC_BIN_FRONTEND = 3,
    STCC_BIN_PODIUM = 4,
    STCC_BIN_QUALIFIER = 5,
    STCC_BIN_LEAD = 6,
    STCC_BIN_EXTRA_CAR = 7,
    STCC_BIN_SECOND_PODIUM = 8
} StccModelLayout;

/* Bases belong to the source file format and are used only at decode. */
typedef struct StccModelLoadConfig {
    const char *geometry, *palette, *textures;
    StccModelLayout layout;
    uint32_t geometry_base, texture_base, texture_owner;
    StccModelLoadMode mode;
} StccModelLoadConfig;

StccModelResource *stcc_load_model(const StccModelLoadConfig *config);
void stcc_drop_model(StccModelResource *resource);
void stcc_free_model_data(StccModelResource *model);
void stcc_close_models(void);
#endif
