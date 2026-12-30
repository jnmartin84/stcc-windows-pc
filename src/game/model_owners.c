#include "model_catalog.h"
#include "session_control.h"
#include "model_owners.h"
#include "game_error.h"
#include "timer.h"

StccSceneModels stcc_models;
StccLeadAnimation stcc_lead_animation;

/* The carousel temporarily borrows the two player models for the rally
 * cars and the lead model for prototype previews. Keep the owned models
 * separate from the references used for drawing. */
static struct {
    StccModelResource *standard[STCC_TOURING_CARS], *saved_lead;
    StccModelResource *alternate[3], *rally[2], *prototype[2];
    StccModelResource *selected[2];
    StccModelResource *lead_frames[STCC_LEAD_FRAMES];
    unsigned next_frame;
} selection;

static void
clear_references(StccModelResource **references, size_t count, const StccModelResource *model) {
    for (size_t i = 0; i < count; ++i)
        if (references[i] == model)
            references[i] = NULL;
}

void stcc_models_forget(StccModelResource *model) {
    clear_references(stcc_models.touring, STCC_TOURING_CARS, model);
    clear_references(stcc_models.players, 2, model);
    clear_references(stcc_models.stage, STCC_STAGE_MODELS, model);
    clear_references(selection.standard, STCC_TOURING_CARS, model);
    clear_references(selection.alternate, 3, model);
    clear_references(selection.rally, 2, model);
    clear_references(selection.prototype, 2, model);
    clear_references(selection.selected, 2, model);
    clear_references(selection.lead_frames, STCC_LEAD_FRAMES, model);

    if (stcc_models.lead == model)
        stcc_models.lead = NULL;
    if (selection.saved_lead == model)
        selection.saved_lead = NULL;
    if (stcc_models.frontend == model)
        stcc_models.frontend = NULL;
    if (stcc_models.driver_secondary == model)
        stcc_models.driver_secondary = NULL;
    if (stcc_models.qualifier == model)
        stcc_models.qualifier = NULL;
}

StccModelResource *stcc_car_model(unsigned display_kind) {
    StccModelResource *model = NULL;
    if (display_kind < STCC_DISPLAY_LEAD)
        model = stcc_models.touring[display_kind / 2];
    else if (display_kind == STCC_DISPLAY_LEAD)
        model = stcc_models.lead;
    else if (display_kind <= STCC_DISPLAY_RIVAL)
        model = stcc_models.players[display_kind - STCC_DISPLAY_PLAYER];

    if (!model || !model->headers)
        stcc_fatal("Vehicle has no drawable model");
    return model;
}

static void release_models(StccModelResource *models[], unsigned count) {
    for (unsigned i = 0; i < count; ++i)
        stcc_drop_model(models[i]);
}

static void replace_model(StccModelResource **slot, const StccModelLoadConfig *config) {
    stcc_drop_model(*slot);
    *slot = stcc_load_model(config);
}

void stcc_load_selection_models(void) {
    for (unsigned i = 0; i < STCC_TOURING_CARS; ++i)
        selection.standard[i] = stcc_models.touring[i];
    selection.saved_lead = stcc_models.lead;

    /* Both Supra selections use the same texture. Only the other three
     * touring cars need a second model on the carousel. */
    for (unsigned i = 0; i < 3; ++i)
        replace_model(&selection.alternate[i], &stcc_car_assets[STCC_CAR_ALFA_ALT + i]);
    for (unsigned i = 0; i < 2; ++i)
        replace_model(&selection.rally[i], &stcc_car_assets[STCC_CAR_CELICA + i]);
    for (unsigned i = 0; i < 2; ++i)
        replace_model(&selection.prototype[i], &stcc_car_assets[STCC_CAR_PROTO + i]);
}

void stcc_restore_selection_models(void) {
    for (unsigned i = 0; i < STCC_TOURING_CARS; ++i) {
        if (selection.standard[i])
            stcc_models.touring[i] = selection.standard[i];
        selection.standard[i] = NULL;
    }

    stcc_models.players[0] = NULL;
    stcc_models.players[1] = NULL;
    stcc_models.lead = selection.saved_lead;

    release_models(selection.alternate, 3);
    release_models(selection.rally, 2);
    release_models(selection.prototype, 2);
    stcc_hold_frame();
}

void stcc_set_special_preview(bool enabled, bool variant) {
    stcc_models.lead = enabled ? selection.prototype[variant] : selection.saved_lead;
}

void stcc_set_carousel_models(bool alternate, bool extra_cars) {
    if (extra_cars) {
        stcc_models.players[0] = selection.rally[0];
        stcc_models.players[1] = selection.rally[1];
    } else if (!alternate) {
        stcc_models.touring[STCC_CAR_SUPRA] = selection.standard[STCC_CAR_SUPRA];
    }

    for (unsigned i = 0; i < 3; ++i)
        stcc_models.touring[i] = alternate ? selection.alternate[i] : selection.standard[i];
}

void stcc_prepare_frontend_models(void) {
    stcc_load_lead_car();
    stcc_load_frontend_model();
}

void stcc_load_frontend_model(void) {
    replace_model(&stcc_models.frontend, &stcc_frontend_asset);
}

void stcc_load_attract_model(void) {
    StccModelLoadConfig config = stcc_frontend_asset;
    config.mode = STCC_MODEL_KEEP_OVERLAY;
    replace_model(&stcc_models.frontend, &config);
}

void stcc_select_lead_frame(unsigned frame) {
    if (frame >= STCC_LEAD_FRAMES)
        stcc_fatal("Invalid lead car frame");
    selection.next_frame = frame;
}

void stcc_end_lead_animation(void) {
    if (stcc_lead_animation == STCC_LEAD_ANIMATED)
        stcc_lead_animation = STCC_LEAD_RELEASING;
}

/* The renderer finishes the current frame before its model can change. */
void stcc_models_after_render(void) {
    if (stcc_lead_animation == STCC_LEAD_ANIMATED) {
        StccModelResource *frame = selection.lead_frames[selection.next_frame];
        if (frame)
            stcc_models.lead = frame;
    } else if (stcc_lead_animation == STCC_LEAD_RELEASING) {
        release_models(selection.lead_frames, STCC_LEAD_FRAMES);
        stcc_lead_animation = STCC_LEAD_STATIC;
    }
}

void stcc_load_selected_car(uint32_t vehicle) {
    if (vehicle >= STCC_CAR_ASSETS) {
        stcc_fatal("Unknown car model selection");
    }
    stcc_hold_frame();
    replace_model(&selection.selected[0], &stcc_car_assets[vehicle]);
    stcc_models.players[0] = selection.selected[0];
}

void stcc_reload_car_model(uint32_t vehicle) {
    if (vehicle >= STCC_CAR_ASSETS)
        stcc_fatal("Unknown car model for reload");

    if (vehicle == STCC_CAR_CELICA || vehicle == STCC_CAR_DELTA)
        return;

    stcc_hold_frame();
    if (vehicle >= STCC_CAR_PROTO) {
        replace_model(&stcc_models.players[1], &stcc_car_assets[vehicle]);
    } else {
        unsigned car = stcc_car_variants[vehicle].body / 2;
        replace_model(&stcc_models.touring[car], &stcc_car_assets[vehicle]);
    }
}

void stcc_load_paired_cars(uint32_t first, uint32_t second) {
    if (first >= STCC_CAR_ASSETS || second >= STCC_CAR_ASSETS)
        stcc_fatal("Unknown paired car model");

    stcc_hold_frame();
    for (unsigned i = 0; i < 2; ++i) {
        unsigned car = i ? second : first;
        if (car == STCC_CAR_CELICA || car == STCC_CAR_DELTA)
            continue;

        /* The rival's alternate prototype has a second livery when the
         * recording comes from another player. */
        if (i && car >= STCC_CAR_PROTO_ALT)
            car = stcc_session.rival_is_own ? STCC_CAR_PROTO_ALT : STCC_RIVAL_ASSET;

        replace_model(&selection.selected[i], &stcc_car_assets[car]);
        stcc_models.players[i] = selection.selected[i];
    }
}

void stcc_load_lead_car(void) {
    stcc_hold_frame();
    stcc_load_lead_frames(selection.lead_frames);
    selection.next_frame = 0;
    stcc_models.lead = selection.lead_frames[0];
}

void stcc_load_podium_drivers(void) {
    stcc_hold_frame();
    stcc_drop_model(stcc_models.frontend);
    stcc_drop_model(stcc_models.driver_secondary);
    stcc_models.frontend = stcc_load_model(&stcc_podium_assets[0]);
    stcc_models.driver_secondary = stcc_load_model(&stcc_podium_assets[1]);
}

void stcc_load_course_models(const StccCourseFiles *files, unsigned model, unsigned palette) {
    for (unsigned i = 0; i < STCC_STAGE_MODELS; ++i) {
        StccModelLoadConfig config = stcc_course_asset(files, model, palette, i);
        stcc_drop_model(stcc_models.stage[i]);
        if (config.geometry && config.palette && config.textures)
            stcc_models.stage[i] = stcc_load_model(&config);
    }
}

void stcc_select_driver_palette(uint32_t vehicle) {
    if (vehicle > INT32_MAX)
        return; /* No driver selected. */
    if (vehicle >= STCC_CAR_COUNT)
        vehicle = STCC_CAR_PROTO_ALT;
    unsigned palette = stcc_car_variants[vehicle].driver_palette;
    replace_model(&stcc_models.qualifier, &stcc_qualifier_assets[palette]);
}

void stcc_load_qualifying_model(void) {
    replace_model(&stcc_models.qualifier, &stcc_qualifier_intro_asset);
}
