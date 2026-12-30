#include "model_files.h"
#include "asset_path.h"
#include <stdlib.h>
#include <string.h>

static const char *read_bin(const char *name, StccFileData *input, bool optional) {
    FILE *file = stcc_open_binary(name);
    if (!file)
        return optional ? NULL : "Required model file is missing";

    bool ok = stcc_read_all(file, input);
    fclose(file);
    return ok ? NULL : "Cannot read model file";
}

static const char *extend_file(StccFileData *file, size_t bytes) {
    if (file->bytes > bytes)
        return "Model source exceeds its configured size";

    uint8_t *data = realloc(file->data, bytes);
    if (!data)
        return "Model file extension failed";

    memset(data + file->bytes, 0, bytes - file->bytes);
    file->data = data;
    file->bytes = bytes;
    return NULL;
}

static const char *add_driver_textures(StccFileData *textures, bool require_complete) {
    enum {
        START = 0x1c800,
        LENGTH = 0x6100
    };

    const char *error = extend_file(textures, START + LENGTH);
    if (error)
        return error;

    StccFileData extra = {0};
    error = read_bin("DRV1P1.BIN", &extra, !require_complete);
    if (!error && require_complete && extra.bytes < LENGTH)
        error = "Incomplete driver textures for bank";
    if (extra.bytes > LENGTH)
        error = "Driver textures exceed their overlay";

    if (!error && extra.bytes)
        memcpy(textures->data + START, extra.data, extra.bytes);
    free(extra.data);
    return error;
}

void stcc_free_model_files(StccModelFiles *files) {
    free(files->geometry.data);
    free(files->palette.data);
    free(files->textures.data);
    *files = (StccModelFiles){0};
}

static const char *read_pixels(StccModelFiles *files) {
    const StccModelLoadConfig *config = files->config;
    const char *error = read_bin(config->palette, &files->palette, false);
    if (!error)
        error = read_bin(config->textures, &files->textures, false);
    if (error)
        return error;

    /* Five shipped qualifier palettes have 32 colors. Zero-fill the missing
     * half here, leaving the BIN decoder strict for every other input. */
    if (config->mode == STCC_MODEL_QUALIFIER && files->geometry.bytes == 9764 &&
        files->palette.bytes == 64) {
        error = extend_file(&files->palette, 128);
        if (error)
            return error;
    }

    return files->overlay
               ? add_driver_textures(&files->textures, files->format == STCC_TEXTURE_INDICES)
               : NULL;
}

const char *stcc_read_model_files(StccModelFiles *files,
                                  const StccModelLoadConfig *config,
                                  StccTextureDecode format,
                                  bool overlay) {
    *files = (StccModelFiles){.config = config, .format = format, .overlay = overlay};
    const char *error = read_bin(config->geometry, &files->geometry, false);
    if (error || format == STCC_TEXTURE_BANK)
        return error;
    return read_pixels(files);
}

const char *stcc_decode_variant(StccModelResource *model, StccModelFiles *files, unsigned variant) {
    const StccModelLoadConfig *config = files->config;
    StccModelSource source = {.geometry = {files->geometry.data, files->geometry.bytes},
                              .palette = {files->palette.data, files->palette.bytes},
                              .texels = {files->textures.data, files->textures.bytes},
                              .geometry_base = config->geometry_base,
                              .texture_base = config->texture_base,
                              .layout = config->layout,
                              .variant = variant};

    const char *error = stcc_decode_model(model, &source, files->format);
    /* STTB stores the first size of a texture. Only models that reinterpret
     * those pixels with a second stride need the original BIN sources.
     * Release the geometry before reading them to limit peak memory. */
    if (!error && files->format == STCC_TEXTURE_BANK && !files->textures.data) {
        for (StccModelTexture *image = model->textures; image; image = image->next) {
            if (!image->other_size)
                continue;

            stcc_free_model_data(model);
            error = read_pixels(files);
            if (error)
                return error;

            source.palette = (StccModelInputView){files->palette.data, files->palette.bytes};
            source.texels = (StccModelInputView){files->textures.data, files->textures.bytes};
            error = stcc_decode_model(model, &source, files->format);
            break;
        }
    }
    if (!error)
        model->texture_owner = config->texture_owner + variant;
    return error;
}
