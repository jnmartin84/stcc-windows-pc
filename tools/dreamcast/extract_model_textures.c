#include "game/model_catalog.h"
#include "game/model_files.h"
#include "game/asset_path.h"
#include "game/file_bytes.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    STXI_HEADER_BYTES = 32,
    STXI_DESCRIPTOR_BYTES = 64,
};

static uint32_t crc32_bytes(const uint8_t *data, size_t bytes) {
    uint32_t crc = UINT32_MAX;
    size_t i;

    for (i = 0; i < bytes; ++i) {
        unsigned bit;

        crc ^= data[i];
        for (bit = 0; bit < 8; ++bit)
            crc = (crc >> 1) ^ (0xedb88320u & (uint32_t)-(int32_t)(crc & 1u));
    }
    return ~crc;
}

/* The extractor takes a Bin directory directly. The game's file reader
 * owns all format-specific handling, including optional overlays. */
static const char *bin_directory;

FILE *stcc_open_binary(const char *name) {
    char *path = stcc_resolve_path(bin_directory, name);
    if (!path)
        return NULL;

    FILE *file = fopen(path, "rb");
    if (!file)
        fprintf(stderr, "cannot open %s: %s\n", path, strerror(errno));
    free(path);
    return file;
}

static bool write_intermediate(const char *path, const StccModelResource *model) {
    size_t texture_count = 0;
    for (const StccModelTexture *texture = model->textures; texture; texture = texture->next)
        ++texture_count;
    size_t descriptors_bytes = texture_count * STXI_DESCRIPTOR_BYTES;
    size_t payload_at = STXI_HEADER_BYTES + descriptors_bytes;
    size_t total = payload_at;
    uint8_t *file, *descriptor, *payload;
    FILE *output;

    for (const StccModelTexture *texture = model->textures; texture; texture = texture->next) {
        size_t bytes = (size_t)texture->width * texture->height / 2;
        if (bytes > UINT32_MAX || total > UINT32_MAX - bytes)
            return false;
        total += bytes;
    }
    file = (uint8_t *)calloc(total ? total : 1u, 1u);
    if (!file)
        return false;
    memcpy(file, "STXI", 4);
    stcc_write_le16(file + 4, 1);
    stcc_write_le16(file + 6, STXI_HEADER_BYTES);
    stcc_write_le32(file + 8, (uint32_t)total);
    stcc_write_le32(file + 12, model->texture_owner);
    stcc_write_le32(file + 16, (uint32_t)texture_count);
    stcc_write_le32(file + 20, STXI_HEADER_BYTES);
    stcc_write_le32(file + 24, (uint32_t)payload_at);
    descriptor = file + STXI_HEADER_BYTES;
    payload = file + payload_at;
    for (const StccModelTexture *texture = model->textures; texture;
         texture = texture->next, descriptor += STXI_DESCRIPTOR_BYTES) {
        size_t index_bytes = (size_t)texture->width * texture->height / 2;
        size_t j;

        stcc_write_le32(descriptor, texture->bank_offset);
        stcc_write_le16(descriptor + 4, texture->width);
        stcc_write_le16(descriptor + 6, texture->height);
        stcc_write_le16(descriptor + 8, texture->keyed);
        stcc_write_le32(descriptor + 12, (uint32_t)(payload - file));
        stcc_write_le32(descriptor + 16, (uint32_t)index_bytes);
        for (j = 0; j < 16; ++j)
            stcc_write_le16(descriptor + 20 + j * 2u, texture->palette[j]);
        memcpy(payload, texture->pixels, index_bytes);
        payload += index_bytes;
    }
    stcc_write_le32(file + 28, crc32_bytes(file + STXI_HEADER_BYTES, total - STXI_HEADER_BYTES));
    output = fopen(path, "wb");
    if (!output) {
        fprintf(stderr, "cannot create %s: %s\n", path, strerror(errno));
        free(file);
        return false;
    }
    bool ok = fwrite(file, 1, total, output) == total;
    if (fclose(output) != 0)
        ok = false;
    free(file);
    return ok;
}

static bool extract(const char *directory, const StccModelLoadConfig *config, unsigned variants) {
    StccModelFiles files;
    const char *error = stcc_read_model_files(
        &files, config, STCC_TEXTURE_INDICES, config->mode == STCC_MODEL_DRIVER);

    for (unsigned i = 0; i < variants && !error; ++i) {
        StccModelResource model = {0};
        error = stcc_decode_variant(&model, &files, i);
        if (error)
            break;

        char filename[32];
        snprintf(filename, sizeof filename, "owner-%03u.stxi", (unsigned)model.texture_owner);
        char *path = stcc_resolve_path(directory, filename);
        if (!path || !write_intermediate(path, &model))
            error = "Cannot write texture descriptors";
        else
            puts(filename);

        free(path);
        stcc_free_model_data(&model);
    }
    stcc_free_model_files(&files);

    if (error)
        fprintf(stderr, "%s: %s\n", config->geometry, error);
    return !error;
}

static bool extract_shared(const char *directory) {
    for (unsigned i = 0; i < STCC_CAR_ASSETS; ++i)
        if (!extract(directory, &stcc_car_assets[i], 1))
            return false;
    if (!extract(directory, &stcc_lead_asset, STCC_LEAD_FRAMES))
        return false;

    for (unsigned i = 0; i < STCC_QUALIFIER_ASSETS; ++i)
        if (!extract(directory, &stcc_qualifier_assets[i], 1))
            return false;
    if (!extract(directory, &stcc_qualifier_intro_asset, 1))
        return false;

    for (unsigned i = 0; i < 2; ++i)
        if (!extract(directory, &stcc_podium_assets[i], 1))
            return false;
    return extract(directory, &stcc_frontend_asset, 1);
}

static bool extract_stage(const char *directory,
                          const StccCourseFiles *files,
                          unsigned model,
                          unsigned palette) {
    for (unsigned i = 0; i < STCC_STAGE_MODELS; ++i) {
        StccModelLoadConfig config = stcc_course_asset(files, model, palette, i);
        if (!extract(directory, &config, 1))
            return false;
    }
    return true;
}

int main(int argc, char **argv) {
    bool list = argc == 2 && !strcmp(argv[1], "--list");
    if (!list && argc != 4) {
        fprintf(stderr, "usage: %s --list | BIN_DIR WORK_DIR shared|SCENE\n", argv[0]);
        return 2;
    }

    bin_directory = argv[1];
    if (!list && !strcmp(argv[3], "shared"))
        return extract_shared(argv[2]) ? 0 : 1;

    for (unsigned course = 0; course < STCC_COURSE_FILES; ++course) {
        const StccCourseFiles *files = &stcc_courses[course];
        for (unsigned model = 0; model < STCC_STAGE_VARIANTS; ++model) {
            if (!files->model[model].textures)
                continue;
            for (unsigned palette = 0; palette < STCC_STAGE_PALETTES; ++palette) {
                if (!files->palette[palette])
                    continue;

                char scene[48];
                snprintf(scene, sizeof scene, "course-%u-%u-%u", course, model, palette);
                if (list)
                    puts(scene);
                else if (!strcmp(argv[3], scene))
                    return extract_stage(argv[2], files, model, palette) ? 0 : 1;
            }
        }
    }

    if (list) {
        puts("special");
        return 0;
    }
    if (!strcmp(argv[3], "special"))
        return extract_stage(argv[2], &stcc_special_course, 0, 0) ? 0 : 1;

    fprintf(stderr, "Unknown model scene %s\n", argv[3]);
    return 2;
}
