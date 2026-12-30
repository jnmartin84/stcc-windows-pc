#ifndef STCC_GAME_MODEL_OWNERS_H
#define STCC_GAME_MODEL_OWNERS_H
#include "model_resource.h"
#include "model_catalog.h"
#include <stdbool.h>
/* These aliases refer to loaded models. A release invalidates every alias,
 * including alternate liveries and the next animation frame. */
typedef struct StccSceneModels {
    StccModelResource *loaded;
#ifdef STCC_DREAMCAST
    bool textures_changed;
#endif
    StccModelResource *touring[STCC_TOURING_CARS];
    StccModelResource *players[2], *lead;
    StccModelResource *frontend, *driver_secondary, *qualifier, *stage[STCC_STAGE_MODELS];
} StccSceneModels;

extern StccSceneModels stcc_models;
void stcc_models_forget(StccModelResource *resource);

typedef enum StccLeadAnimation {
    STCC_LEAD_STATIC,
    STCC_LEAD_ANIMATED,
    STCC_LEAD_RELEASING
} StccLeadAnimation;

extern StccLeadAnimation stcc_lead_animation;
void stcc_end_lead_animation(void);
void stcc_models_after_render(void);
void stcc_select_lead_frame(unsigned frame);

void stcc_prepare_frontend_models(void);
void stcc_load_frontend_model(void);
void stcc_load_attract_model(void);
void stcc_load_qualifying_model(void);
StccModelResource *stcc_car_model(unsigned display_kind);
void stcc_load_selection_models(void);
void stcc_set_special_preview(bool enabled, bool variant);
void stcc_set_carousel_models(bool alternate, bool extra_cars);
void stcc_restore_selection_models(void);
void stcc_load_selected_car(uint32_t vehicle);
void stcc_reload_car_model(uint32_t vehicle);
void stcc_load_paired_cars(uint32_t first, uint32_t second);
void stcc_load_lead_car(void);
void stcc_load_lead_frames(StccModelResource *frames[STCC_LEAD_FRAMES]);
void stcc_load_podium_drivers(void);
void stcc_select_driver_palette(uint32_t vehicle);

void stcc_load_course_models(const StccCourseFiles *files, unsigned model, unsigned palette);

#endif
