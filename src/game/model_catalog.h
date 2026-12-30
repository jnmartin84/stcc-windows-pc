#ifndef STCC_MODEL_CATALOG_H
#define STCC_MODEL_CATALOG_H

#include "car_variants.h"
#include "model_resource.h"
#include <stdbool.h>

enum {
    STCC_RIVAL_ASSET = STCC_CAR_COUNT,
    STCC_CAR_ASSETS,
    STCC_LEAD_FRAMES = 10,
    STCC_QUALIFIER_ASSETS = 5,
    STCC_COURSE_FILES = 6,
    STCC_STAGE_VARIANTS = 3,
    STCC_STAGE_PALETTES = 2,
    STCC_STAGE_MODELS = 4
};

extern const StccModelLoadConfig stcc_car_assets[STCC_CAR_ASSETS];
extern const StccModelLoadConfig stcc_lead_asset;
extern const StccModelLoadConfig stcc_qualifier_assets[STCC_QUALIFIER_ASSETS];
extern const StccModelLoadConfig stcc_qualifier_intro_asset;
extern const StccModelLoadConfig stcc_podium_assets[2];
extern const StccModelLoadConfig stcc_frontend_asset;

typedef struct StccCourseModelFiles {
    const char *geometry[3], *textures;
} StccCourseModelFiles;

typedef struct StccCourseFiles {
    StccCourseModelFiles model[STCC_STAGE_VARIANTS];
    const char *palette[STCC_STAGE_PALETTES], *area, *center, *collision;
} StccCourseFiles;

extern const StccCourseFiles stcc_courses[STCC_COURSE_FILES];
extern const StccCourseFiles stcc_special_course;

StccModelLoadConfig
stcc_course_asset(const StccCourseFiles *course, unsigned variant, unsigned palette, unsigned part);

#endif
