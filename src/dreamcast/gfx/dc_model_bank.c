/* STTB catalog and PowerVR scene ownership. A course can keep this catalog
 * while selecting different car sets for qualifying, the garage and racing. */
#include "dc_model_bank.h"
#include "game/asset_path.h"
#include "game/file_bytes.h"
#include "game/game_error.h"
#include "game/hardware_renderer.h"
#include "game/model_owners.h"
#include <limits.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    HEADER_BYTES = 64,
    RECORD_BYTES = 16,
    BLOCK_RECORDS = 256,
    BANK_TRANSPARENT = 1
};

typedef struct BankResource {
    uint32_t owner, first, count;
} BankResource;

typedef struct BankDescriptor {
    uint32_t offset;
    uint16_t image;
    bool keyed;
} BankDescriptor;

typedef struct BankImage {
    uint32_t file_offset, handle;
    StccPackedTexture texture;
    bool selected;
} BankImage;

typedef struct ModelBank {
    FILE *file;
    char name[48];
    BankResource *resources;
    BankDescriptor *descriptors;
    BankImage *images;
    size_t resource_count, descriptor_count, image_count;
    size_t active_images, active_bytes;
} ModelBank;

static ModelBank bank;

static void read_at(size_t offset, void *data, size_t bytes) {
    if (offset > LONG_MAX || fseek(bank.file, (long)offset, SEEK_SET) ||
        fread(data, 1, bytes, bank.file) != bytes)
        stcc_fatal("Cannot read model texture bank");
}

/* Check the package once when opening it. No per-frame pixel hashing. */
static void verify_payload(size_t remaining, uint32_t expected) {
    uint32_t table[256];
    for (unsigned i = 0; i < 256; ++i) {
        uint32_t value = i;
        for (unsigned bit = 0; bit < 8; ++bit)
            value = (value >> 1) ^ ((value & 1) ? 0xedb88320u : 0);
        table[i] = value;
    }

    uint8_t buffer[8192];
    uint32_t crc = UINT32_MAX;
    while (remaining) {
        size_t bytes = remaining < sizeof buffer ? remaining : sizeof buffer;
        if (fread(buffer, 1, bytes, bank.file) != bytes)
            stcc_fatal("Truncated model texture bank");
        for (size_t i = 0; i < bytes; ++i)
            crc = table[(uint8_t)(crc ^ buffer[i])] ^ (crc >> 8);
        remaining -= bytes;
    }
    if (~crc != expected)
        stcc_fatal("Invalid model texture bank CRC");
}

static void check_table(size_t start, size_t count, size_t stride, size_t limit) {
    if (start > limit || count > (limit - start) / stride)
        stcc_fatal("Model texture bank tables overlap or exceed the file");
}

/* Read the directory in fixed blocks so the raw tables never coexist in
 * memory with the decoded catalog. All three record types occupy 16 bytes. */
static const uint8_t *record(uint8_t *block, size_t start, size_t count, size_t index) {
    size_t slot = index % BLOCK_RECORDS;
    if (!slot) {
        size_t entries = count - index;
        if (entries > BLOCK_RECORDS)
            entries = BLOCK_RECORDS;
        read_at(start + index * RECORD_BYTES, block, entries * RECORD_BYTES);
    }
    return block + slot * RECORD_BYTES;
}

static void decode_image(BankImage *image, const uint8_t *src, size_t data_start, size_t length) {
    size_t offset = stcc_read_le32(src);
    uint32_t bytes = stcc_read_le32(src + 4);
    unsigned width = stcc_read_le16(src + 8);
    unsigned height = stcc_read_le16(src + 10);
    unsigned format = stcc_read_le16(src + 12);
    unsigned palette = stcc_read_le16(src + 14);
    if (width < 8 || height < 8 || width > 1024 || height > 1024 || (width & (width - 1u)) ||
        (height & (height - 1u)) || offset < data_start || offset > length ||
        bytes > length - offset)
        stcc_fatal("Invalid model texture dimensions or file span");

    size_t pixels = width * height;
    bool valid = (format == STCC_DC_ARGB1555 && bytes == pixels * 2 && !palette) ||
                 (format == STCC_DC_PAL4 && bytes == pixels / 2 && palette < 64) ||
                 (format == STCC_DC_PAL8 && bytes == pixels && palette < 4);
    if (!valid)
        stcc_fatal("Invalid model texture encoding or palette");

    image->file_offset = offset;
    image->texture = (StccPackedTexture){
        .bytes = bytes, .width = width, .height = height, .format = format, .palette = palette};
}

static void read_catalog(const uint8_t *header, size_t length) {
    size_t resources = stcc_read_le32(header + 20);
    size_t descriptors = stcc_read_le32(header + 24);
    size_t images = stcc_read_le32(header + 28);
    size_t palette = stcc_read_le32(header + 32);
    size_t data = stcc_read_le32(header + 36);
    size_t colors = stcc_read_le16(header + 44);
    bank.resource_count = stcc_read_le16(header + 12);
    bank.image_count = stcc_read_le16(header + 14);
    bank.descriptor_count = stcc_read_le32(header + 16);

    if (resources < HEADER_BYTES || data > length || colors > 1024)
        stcc_fatal("Invalid model texture bank layout");
    check_table(resources, bank.resource_count, RECORD_BYTES, descriptors);
    check_table(descriptors, bank.descriptor_count, RECORD_BYTES, images);
    check_table(images, bank.image_count, RECORD_BYTES, palette);
    check_table(palette, colors, 2, data);

    bank.resources = calloc(bank.resource_count, sizeof *bank.resources);
    bank.descriptors = calloc(bank.descriptor_count, sizeof *bank.descriptors);
    bank.images = calloc(bank.image_count, sizeof *bank.images);
    if ((!bank.resources && bank.resource_count) || (!bank.descriptors && bank.descriptor_count) ||
        (!bank.images && bank.image_count))
        stcc_fatal("Cannot allocate model texture catalog");

    uint8_t block[RECORD_BYTES * BLOCK_RECORDS];
    for (size_t i = 0; i < bank.resource_count; ++i) {
        const uint8_t *src = record(block, resources, bank.resource_count, i);
        BankResource *resource = &bank.resources[i];
        resource->owner = stcc_read_le32(src);
        resource->first = stcc_read_le32(src + 4);
        resource->count = stcc_read_le32(src + 8);
        check_table(resource->first, resource->count, 1, bank.descriptor_count);
    }

    for (size_t i = 0; i < bank.descriptor_count; ++i) {
        const uint8_t *src = record(block, descriptors, bank.descriptor_count, i);
        BankDescriptor *descriptor = &bank.descriptors[i];
        descriptor->offset = stcc_read_le32(src);
        descriptor->image = stcc_read_le16(src + 4);
        descriptor->keyed = (stcc_read_le16(src + 10) & BANK_TRANSPARENT) != 0;
        if (descriptor->image >= bank.image_count || !stcc_read_le16(src + 6) ||
            !stcc_read_le16(src + 8))
            stcc_fatal("Invalid model texture descriptor");
    }

    for (size_t i = 0; i < bank.image_count; ++i) {
        const uint8_t *src = record(block, images, bank.image_count, i);
        decode_image(&bank.images[i], src, data, length);
    }

    if (colors) {
        read_at(palette, block, colors * 2);
        stcc_dc_set_model_palette(block, colors);
    }
}

bool stcc_dc_model_bank_active(void) {
    return bank.file != NULL;
}

void stcc_dc_close_model_bank(void) {
    if (!bank.file)
        return;
    stcc_dc_release_model_region();
    fclose(bank.file);
    free(bank.resources);
    free(bank.descriptors);
    free(bank.images);
    bank = (ModelBank){0};
}

void stcc_dc_open_model_bank(const char *name) {
    stcc_dc_close_model_bank();
    char *path = stcc_asset_path(STCC_DC_DIR, name);
    bank.file = path ? fopen(path, "rb") : NULL;
    free(path);
    if (!bank.file || fseek(bank.file, 0, SEEK_END))
        stcc_fatal("Cannot open model texture bank");

    long length = ftell(bank.file);
    if (length < HEADER_BYTES)
        stcc_fatal("Truncated model texture bank header");
    uint8_t header[HEADER_BYTES];
    read_at(0, header, sizeof header);
    if (memcmp(header, "STTB", 4) || stcc_read_le16(header + 4) != 1 ||
        stcc_read_le16(header + 6) != HEADER_BYTES || stcc_read_le32(header + 8) != (size_t)length)
        stcc_fatal("Unsupported model texture bank header");

    verify_payload(length - HEADER_BYTES, stcc_read_le32(header + 48));
    read_catalog(header, length);
    snprintf(bank.name, sizeof bank.name, "%s", name);
    stcc_models.textures_changed = true;
}

static const BankResource *find_resource(uint32_t owner) {
    for (size_t i = 0; i < bank.resource_count; ++i)
        if (bank.resources[i].owner == owner)
            return &bank.resources[i];

    char message[128];
    snprintf(message,
             sizeof message,
             "Model texture owner %lu is absent from %s",
             (unsigned long)owner,
             bank.name);
    stcc_fatal(message);
}

static const BankDescriptor *
find_descriptor(const BankResource *resource, unsigned ordinal, uint32_t offset) {
    const BankDescriptor *entries = resource->count ? bank.descriptors + resource->first : NULL;
    /* The packer uses model order. Accept a reordered catalog by checking
     * the source offset within this resource alone. */
    if (ordinal < resource->count && entries[ordinal].offset == offset)
        return &entries[ordinal];
    for (unsigned i = 0; i < resource->count; ++i)
        if (entries[i].offset == offset)
            return &entries[i];

    char message[160];
    snprintf(message,
             sizeof message,
             "Model texture owner %lu offset 0x%08lx is absent from %s",
             (unsigned long)resource->owner,
             (unsigned long)offset,
             bank.name);
    stcc_fatal(message);
}

typedef struct ScenePlan {
    size_t images, bytes, largest;
    bool changed;
} ScenePlan;

static ScenePlan plan_textures(void) {
    ScenePlan plan = {0};
    for (size_t i = 0; i < bank.image_count; ++i)
        bank.images[i].selected = false;

    for (StccModelResource *model = stcc_models.loaded; model; model = model->next_loaded) {
        if (!model->textures)
            continue;
        const BankResource *resource = find_resource(model->texture_owner);
        unsigned ordinal = 0;
        for (StccModelTexture *view = model->textures; view; view = view->next) {
            const BankDescriptor *entry = find_descriptor(resource, ordinal++, view->bank_offset);
            BankImage *image = &bank.images[entry->image];
            if (image->texture.width < view->width || image->texture.height < view->height)
                stcc_fatal("Packaged texture is smaller than its model view");

            view->bank_index = entry->image;
            if (image->selected)
                continue;
            image->selected = true;
            if (!image->handle || image->texture.keyed != entry->keyed)
                plan.changed = true;
            image->texture.keyed = entry->keyed;
            /* The smallest valid image is 8 x 8 PAL4. All payload lengths
             * are multiples of the PowerVR 32-byte transfer alignment. */
            size_t bytes = image->texture.bytes;
            if (bytes > SIZE_MAX - plan.bytes)
                stcc_fatal("Model texture region size overflow");
            plan.bytes += bytes;
            if (bytes > plan.largest)
                plan.largest = bytes;
            ++plan.images;
        }
    }
    if (plan.images != bank.active_images)
        plan.changed = true;
    return plan;
}

/* Upload consecutive selected images with one read when they fit. No staging
 * memory survives the scene load. The region follows catalog order. */
static void upload_textures(ScenePlan plan) {
    bank.active_images = bank.active_bytes = 0;
    for (size_t i = 0; i < bank.image_count; ++i)
        bank.images[i].handle = 0;
    if (!plan.images)
        return;

    size_t capacity = plan.largest < 16384 ? 16384 : plan.largest;
    uint8_t *buffer = memalign(32, capacity);
    if (!buffer)
        stcc_fatal("Cannot allocate model texture upload buffer");
    stcc_dc_reserve_model_region(plan.bytes);

    for (size_t i = 0; i < bank.image_count;) {
        if (!bank.images[i].selected) {
            ++i;
            continue;
        }

        size_t start = bank.images[i].file_offset;
        size_t bytes = bank.images[i].texture.bytes;
        size_t end = i + 1;
        while (end < bank.image_count) {
            const BankImage *next = &bank.images[end];
            if (!next->selected || next->file_offset != start + bytes ||
                next->texture.bytes > capacity - bytes)
                break;
            bytes += next->texture.bytes;
            ++end;
        }

        read_at(start, buffer, bytes);
        for (; i < end; ++i) {
            BankImage *image = &bank.images[i];
            const void *pixels = buffer + (image->file_offset - start);
            image->handle =
                stcc_dc_upload_model_texture(pixels, &image->texture, bank.active_bytes);
            bank.active_bytes += image->texture.bytes;
            ++bank.active_images;
        }
    }
    free(buffer);
}

/* The bank supplies the primary shape. A few course faces reinterpret a
 * prefix of its pixels at a second width. Those uploads belong to the model. */
static void release_model_pixels(StccModelTexture *texture) {
    if (!texture->pixels)
        return;

    for (StccModelTexture *view = texture->other_size; view; view = view->other_size) {
        if (!view->handle) {
            size_t bytes = (size_t)view->width * view->height * 2;
            view->handle = stcc_hardware_renderer_upload_rgb565(
                view->pixels, bytes, view->width, view->height, view->keyed);
            if (!view->handle)
                stcc_fatal(stcc_hardware_renderer_error());
        }
    }

    size_t bytes = (size_t)texture->width * texture->height * 2;
    stcc_hardware_renderer_retire_pixels(texture->pixels, bytes);
    free(texture->pixels);
    for (StccModelTexture *view = texture; view; view = view->other_size)
        view->pixels = NULL;
}

void stcc_dc_bind_model_textures(void) {
    if (!stcc_models.textures_changed || !bank.file)
        return;

    ScenePlan plan = plan_textures();
    if (plan.changed)
        stcc_dc_release_model_region();

    /* Retire menu cache entries before requesting the contiguous region. */
    for (StccModelResource *model = stcc_models.loaded; model; model = model->next_loaded)
        for (StccModelTexture *view = model->textures; view; view = view->next)
            release_model_pixels(view);
    if (plan.changed)
        upload_textures(plan);

    for (StccModelResource *model = stcc_models.loaded; model; model = model->next_loaded) {
        for (StccModelTexture *view = model->textures; view; view = view->next) {
            const BankImage *image = &bank.images[view->bank_index];
            view->handle = image->handle;
            view->keyed = image->texture.keyed;
        }
    }
    stcc_models.textures_changed = false;
}
