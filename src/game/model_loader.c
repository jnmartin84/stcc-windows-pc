#include "model_files.h"
#include "model_catalog.h"
#include "model_resource.h"
#include "model_owners.h"
#ifdef STCC_DREAMCAST
#include "dreamcast/gfx/dc_model_bank.h"
#endif
#include "display.h"
#include "effect_nodes.h"
#include "track_objects.h"
#include "hardware_renderer.h"
#include "game_error.h"
#include <stdbool.h>
#include <stdlib.h>

static bool driver_overlay;

static const char *prepare_images(StccModelResource *model) {
#ifdef STCC_DREAMCAST
    if (model->textures)
        stcc_models.textures_changed = true;
#else
    if (!stcc_hardware_renderer_ready())
        return NULL;

    for (StccModelTexture *image = model->textures; image; image = image->next) {
        for (StccModelTexture *view = image; view; view = view->other_size) {
            if (!view->pixels)
                return "Missing model pixels for texture upload";
            view->handle = stcc_hardware_renderer_upload_model(view);
            if (!view->handle)
                return stcc_hardware_renderer_error();
        }
        free(image->pixels);
        for (StccModelTexture *view = image; view; view = view->other_size)
            view->pixels = NULL;
    }
#endif
    return NULL;
}

static void destroy_model(StccModelResource *model) {
    for (StccModelTexture *image = model->textures; image; image = image->next) {
        if (image->pixels) {
            size_t bytes = (size_t)image->width * image->height * (image->indexed ? 1u : 2u);
            stcc_hardware_renderer_retire_pixels(image->pixels, bytes);
        }

#ifdef STCC_DREAMCAST
        StccModelTexture *view = image->other_size;
#else
        StccModelTexture *view = image;
#endif
        for (; view; view = view->other_size)
            if (view->handle)
                stcc_hardware_renderer_release_texture(view->handle);
    }
    stcc_free_model_data(model);
    free(model);
}

void stcc_drop_model(StccModelResource *model) {
    if (!model)
        return;

    StccModelResource **link = &stcc_models.loaded;
    while (*link && *link != model)
        link = &(*link)->next_loaded;
    if (!*link)
        stcc_fatal("Cannot release a model outside the loaded set");

    *link = model->next_loaded;
#ifdef STCC_DREAMCAST
    if (model->textures)
        stcc_models.textures_changed = true;
#endif
    stcc_effects_forget_model(model);
    stcc_forget_object_model(model);
    stcc_models_forget(model);
    destroy_model(model);
}

void stcc_close_models(void) {
    while (stcc_models.loaded)
        stcc_drop_model(stcc_models.loaded);

#ifdef STCC_DREAMCAST
    stcc_dc_close_model_bank();
    stcc_models.textures_changed = false;
#endif
    driver_overlay = false;
}

/* Read once for a whole animation. Only complete variants enter the loaded
 * list, which owns them until replacement or game shutdown. */
static void load_variants(const StccModelLoadConfig *config,
                          bool overlay,
                          StccModelResource **slots,
                          unsigned count) {
    StccModelFiles files;
#ifdef STCC_DREAMCAST
    StccTextureDecode format =
        stcc_dc_model_bank_active() ? STCC_TEXTURE_BANK : STCC_TEXTURE_RGB565;
#else
    StccTextureDecode format =
        stcc_display.format == STCC_PIXELS_INDEXED ? STCC_TEXTURE_INDEXED : STCC_TEXTURE_RGB565;
#endif
    const char *error = stcc_read_model_files(&files, config, format, overlay);

    for (unsigned i = 0; !error && i < count; ++i) {
        stcc_drop_model(slots[i]);
        StccModelResource *model = calloc(1, sizeof *model);
        if (!model) {
            error = "Model allocation failed";
            break;
        }

        error = stcc_decode_variant(model, &files, i);
        if (!error)
            error = prepare_images(model);
        if (error) {
            destroy_model(model);
            break;
        }

        model->next_loaded = stcc_models.loaded;
        stcc_models.loaded = model;
        slots[i] = model;
    }

    stcc_free_model_files(&files);
    if (error)
        stcc_fatal(error);
}

StccModelResource *stcc_load_model(const StccModelLoadConfig *config) {
    if (!config || !config->geometry || !config->palette || !config->textures)
        stcc_fatal("Incomplete model configuration");

    /* The attract and qualifier reloads retain the last optional overlay. */
    if (config->mode != STCC_MODEL_KEEP_OVERLAY)
        driver_overlay = config->mode == STCC_MODEL_DRIVER;

    StccModelResource *model = NULL;
    load_variants(config, driver_overlay, &model, 1);
    return model;
}

void stcc_load_lead_frames(StccModelResource *frames[STCC_LEAD_FRAMES]) {
    load_variants(&stcc_lead_asset, false, frames, STCC_LEAD_FRAMES);
}
