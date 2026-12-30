#include "pixel_format.h"
#include "file_bytes.h"
#include "fixed_point.h"
#include "model_convert.h"
#include <stdlib.h>
#include <string.h>
#include <limits.h>

/* The original BIN files contain big-endian geometry references and
 * four-bit texel indices. A header and its aliases share one native mesh.
 * The bank builder and both game targets use this same decoder. */
enum {
    MAX_MODEL_HEADERS = 72,
    MAX_MODEL_PIECES = 255
};

typedef struct ModelDecoder {
    StccModelResource *model;
    const StccModelSource *source;
    const char *error;
    size_t driver_palette;
    uint8_t variant_bytes[40];
    StccTextureDecode decode;
    uint32_t part_key[MAX_MODEL_HEADERS];

    struct {
        uint16_t key, color_index;
        unsigned header;
        StccModelTexture *image;
    } images[MAX_MODEL_PIECES];

    StccModelTexture **append_image;
    size_t mesh_count, image_count;
    size_t bank_offset;
} ModelDecoder;

static const uint16_t variants[2][10] = {
    {29456, 21008, 12560, 12300, 12044, 11788, 12044, 12300, 12560, 21008},
    {28432, 19984, 11536, 11276, 11020, 10764, 11020, 11276, 11536, 19984}};
// clang-format off
static const uint16_t fixed_palettes[5][16] = {
    {0x0000, 0x5273, 0x4e52, 0x4a31, 0x4610, 0x41ef, 0x3dce, 0x39ad,
     0x0000, 0x62f7, 0x5ed6, 0x5ab5, 0x5694, 0x5273, 0x4e52, 0x0000},
    {0x0000, 0x779c, 0x737b, 0x6f5a, 0x6b39, 0x6718, 0x62f7, 0x5ed6,
     0x0000, 0x62f7, 0x5ed6, 0x5ab5, 0x5694, 0x0000, 0x0000, 0x4a31},
    {0x0000, 0x6b39, 0x5ed6, 0x5273, 0x4610, 0x39ad, 0x2d4a, 0x1ce7,
     0x0421, 0x3dd4, 0x148f, 0x106d, 0x0c4b, 0x084a, 0x0428, 0x0427},
    {0x0000, 0x29b0, 0x3613, 0x1ce7, 0x14a5, 0x0c63, 0x014a, 0x01ad,
     0x002b, 0x0060, 0x04a0, 0x08e0, 0x0c02, 0x1802, 0x5294, 0x30e1},
    {0x03e0, 0x4631, 0x4210, 0x3def, 0x35ad, 0x318c, 0x294a, 0x2529,
     0x2108, 0x1ce7, 0x18c6, 0x14a5, 0x1084, 0x0c63, 0x0842, 0x0421},
};
// clang-format on

static bool fail(ModelDecoder *c, const char *message) {
    c->error = message;
    return false;
}

static bool range(StccModelInputView v, size_t at, size_t bytes) {
    return v.data && at <= v.bytes && bytes <= v.bytes - at;
}

static bool palette(ModelDecoder *c, unsigned header, uint16_t index, uint16_t colors[16]) {
    const StccModelLayout layout = c->source->layout;
    const StccModelInputView geometry = c->source->geometry;
    const uint16_t *fixed = NULL;
    const uint8_t *source = NULL;
    int32_t offset;
    unsigned i;
    if ((layout == STCC_BIN_CAR || layout == STCC_BIN_LEAD || layout == STCC_BIN_EXTRA_CAR) &&
        (header == 2 || header == 3) && index == 0x70)
        fixed = fixed_palettes[4];
    else if (layout == STCC_BIN_QUALIFIER && header >= 37 && header <= 53)
        fixed = fixed_palettes[3];
    else if (layout == STCC_BIN_PODIUM || layout == STCC_BIN_SECOND_PODIUM) {
        if (header <= 67) {
            offset = ((int32_t)index - 0x60) / 16;
            if (header > 16 && header <= 33)
                offset += layout == STCC_BIN_SECOND_PODIUM ? 8 : 2;
            else if (header > 33 && header <= 50)
                offset += 4;
            else if (header > 50)
                offset += 6;
            if (offset < 0 || !range(geometry, c->driver_palette + (size_t)offset * 32, 32))
                return fail(c, "Driver model palette exceeds its asset");
            source = geometry.data + c->driver_palette + (size_t)offset * 32;
        } else if (index == 0xd0)
            fixed = fixed_palettes[0];
        else if (index == 0xe0)
            fixed = fixed_palettes[1];
        else if (index == 0xf0)
            fixed = fixed_palettes[2];
        else
            return fail(c, "Driver model palette selector is unsupported");
    } else {
        offset = (int32_t)index;
        if (layout == STCC_BIN_QUALIFIER || layout == STCC_BIN_EXTRA_CAR)
            offset -= 0x80;
        offset *= 2;
        if (offset < 0 || !range(c->source->palette, (size_t)offset, 32))
            return fail(c, "Model palette exceeds its asset");
        source = c->source->palette.data + offset;
    }
    for (i = 0; i < 16; ++i) {
        uint16_t v = fixed ? fixed[i] : stcc_read_be16(source + i * 2u);
        /* Lead-car animation writes little-endian colors into a big-endian palette. */
        if (!fixed && layout == STCC_BIN_LEAD) {
            size_t at = (size_t)(source - c->source->palette.data) + i * 2u;
            if (at >= 0xc0 && at < 0xd4)
                v = stcc_read_be16(c->variant_bytes + at - 0xc0);
            else if (at >= 0xe0 && at < 0xf4)
                v = stcc_read_be16(c->variant_bytes + 20 + at - 0xe0);
        }
        /* Only index zero is transparent. Other black entries use the first
         * nonzero shade so they stay visible when uploaded. */
        StccPixelFormat format =
            c->decode == STCC_TEXTURE_INDEXED ? STCC_PIXELS_INDEXED : STCC_PIXELS_RGB565;
        colors[i] = stcc_display_color(v ? v : 1, format);
    }
    return true;
}

static bool read_texture(ModelDecoder *c,
                         StccModelTexture *image,
                         unsigned header,
                         uint16_t key,
                         uint16_t color_index,
                         StccTextureDecode decode) {
    const StccModelLayout layout = c->source->layout;
    /* The package catalog supplies both the image and its coverage. */
    if (decode == STCC_TEXTURE_BANK)
        return true;

    /* The frontend shares a tail texture. Its higher indices alias the
     * same source bytes, but remain distinct keys in the course package. */
    uint32_t at = (uint32_t)key * 8u;
    if (layout == STCC_BIN_FRONTEND && at >= 0x47000)
        at = 0x40000;
    if (0x25c00000u + at < c->source->texture_base)
        return fail(c, "Model texture precedes its source");

    at = 0x25c00000u + at - c->source->texture_base;
    size_t pixels = (size_t)image->width * image->height;
    size_t bytes = pixels / 2;
    if (!pixels || !range(c->source->texels, at, bytes))
        return fail(c, "Model texture exceeds its source");

    const uint8_t *indices = c->source->texels.data + at;
    uint16_t colors[16];
    if (!palette(c, header, color_index, colors))
        return false;

    if (decode == STCC_TEXTURE_RGB565 || decode == STCC_TEXTURE_INDEXED) {
        image->indexed = decode == STCC_TEXTURE_INDEXED;
        image->pixels = malloc(image->indexed ? pixels : pixels * 2u);
        if (!image->pixels)
            return fail(c, "Model texel allocation failed");

        /* Palette entry zero is transparent even when the palette file
         * supplies a nonzero color for it. The high nibble comes first. */
        colors[0] = 0;
        for (size_t i = 0; i < bytes; ++i) {
            unsigned a = indices[i] >> 4, b = indices[i] & 15u;
            image->keyed |= a == 0 || b == 0;
            if (image->indexed) {
                image->pixels[i * 2] = (uint8_t)colors[a];
                image->pixels[i * 2 + 1] = (uint8_t)colors[b];
            } else {
                stcc_write_le16(image->pixels + i * 4, colors[a]);
                stcc_write_le16(image->pixels + i * 4 + 2, colors[b]);
            }
        }
        return true;
    }

    /* The package builder keeps the original nibbles and palette. */
    for (size_t i = 0; i < bytes; ++i) {
        if (!(indices[i] & 15u) || !(indices[i] >> 4)) {
            image->keyed = 1;
            break;
        }
    }
    image->palette = malloc(sizeof colors);
    image->pixels = malloc(bytes);
    if (!image->palette || !image->pixels)
        return fail(c, "Model palette or index allocation failed");
    memcpy(image->palette, colors, sizeof colors);
    memcpy(image->pixels, indices, bytes);
    return true;
}

/* Two course assets sample the same texture at 8x32 and 16x8. The second
 * sampling size borrows a prefix of the same pixels, with its own GL name. */
static StccModelTexture *
texture_view(ModelDecoder *c, StccModelTexture *base, uint16_t width, uint16_t height) {
    if (!width || !height || (size_t)width * height > (size_t)base->width * base->height) {
        fail(c, "Model texture view exceeds its source");
        return NULL;
    }

    for (StccModelTexture *view = base; view; view = view->other_size)
        if (view->width == width && view->height == height)
            return view;

    StccModelTexture *view = calloc(1, sizeof *view);
    if (!view) {
        fail(c, "Model texture view allocation failed");
        return NULL;
    }
    view->width = width;
    view->height = height;
    view->keyed = base->keyed;
    view->indexed = base->indexed;
    view->pixels = base->pixels;
    view->other_size = base->other_size;
    base->other_size = view;
    return view;
}

static StccModelTexture *face_texture(ModelDecoder *c, unsigned header, const uint8_t *src) {
    uint16_t key = stcc_read_be16(src) & 0xfffcu;
    uint16_t width = (src[2] & 31u) * 8u, height = src[3];
    if (!width || !height) {
        fail(c, "Model texture has empty dimensions");
        return NULL;
    }
    for (size_t i = 0; i < c->image_count; ++i) {
        if (c->images[i].key != key)
            continue;

        StccModelTexture *base = c->images[i].image;
        if (base->width == width && base->height == height)
            return base;

        /* The bank contains only the original size. Expand the one aliased
         * source with its first face's palette for the alternate upload. */
        if (!base->pixels && c->source->texels.data &&
            !read_texture(
                c, base, c->images[i].header, key, c->images[i].color_index, STCC_TEXTURE_RGB565))
            return NULL;
        return texture_view(c, base, width, height);
    }

    if (c->image_count >= MAX_MODEL_PIECES) {
        fail(c, "Model has too many textures");
        return NULL;
    }
    StccModelTexture *image = calloc(1, sizeof *image);
    if (!image) {
        fail(c, "Model texture allocation failed");
        return NULL;
    }
    *c->append_image = image;
    c->append_image = &image->next;
    image->width = width;
    image->height = height;
    uint16_t color_index = stcc_read_be16(src + 8);
    c->images[c->image_count].color_index = color_index;
    c->images[c->image_count].header = header;
    c->images[c->image_count].key = key;
    c->images[c->image_count++].image = image;
    return read_texture(c, image, header, key, color_index, c->decode) ? image : NULL;
}

static bool read_part(ModelDecoder *c, unsigned header, uint32_t key) {
    const StccModelInputView geometry = c->source->geometry;
    if (!key || key < c->source->geometry_base)
        return fail(c, "Model geometry precedes its source");

    c->part_key[header] = key;
    for (unsigned i = 0; i < header; ++i) {
        if (c->part_key[i] == key) {
            c->model->headers[header] = c->model->headers[i];
            return true;
        }
    }

    size_t offset = key - c->source->geometry_base;
    if (!range(geometry, offset, 4))
        return fail(c, "Model vertex count exceeds its source");
    size_t vertices = stcc_read_be32(geometry.data + offset);
    size_t vertex_at = offset + 4;
    if (vertices > INT32_MAX || vertices > (SIZE_MAX - 3u) / 6 ||
        !range(geometry, vertex_at, vertices * 6u) || vertex_at + vertices * 6u > SIZE_MAX - 3u)
        return fail(c, "Model vertices exceed their source");

    size_t faces_at = (vertex_at + vertices * 6u + 3u) & ~(size_t)3u;
    if (!range(geometry, faces_at, 4))
        return fail(c, "Model face count exceeds its source");
    size_t faces = stcc_read_be32(geometry.data + faces_at);
    if (faces > INT32_MAX || faces > SIZE_MAX / sizeof(StccModelFace) ||
        !range(geometry, faces_at + 4, faces * 12u))
        return fail(c, "Model faces exceed their source");

    StccModelPart *part = calloc(1, sizeof *part);
    if (!part)
        return fail(c, "Model part allocation failed");
    part->next = c->model->parts;
    c->model->parts = part;
    c->model->headers[header] = part;
    ++c->mesh_count;
    part->vertex_count = vertices;
    part->face_count = faces;
    if (vertices)
        part->vertices = calloc(vertices, sizeof *part->vertices);
    if (faces)
        part->faces = calloc(faces, sizeof *part->faces);
    if ((vertices && !part->vertices) || (faces && !part->faces))
        return fail(c, "Model mesh allocation failed");

    for (size_t i = 0; i < vertices; ++i) {
        const uint8_t *point = geometry.data + vertex_at + i * 6u;
        for (unsigned axis = 0; axis < 3; ++axis)
            part->vertices[i].xyz[axis] = (int16_t)stcc_i16(stcc_read_be16(point + axis * 2u));
    }

    for (size_t i = 0; i < faces; ++i) {
        const uint8_t *src = geometry.data + faces_at + 4 + i * 12u;
        StccModelFace *face = &part->faces[i];
        const StccModelTexture *image = face_texture(c, header, src);
        if (!image)
            return false;

        face->material.image = image;
        face->material.flags = src[2] >> 5;
        if (stcc_read_be16(src) & 1)
            face->material.flags |= STCC_FACE_DOUBLE_SIDED;
        if (stcc_read_be16(src + 10) & 1)
            face->material.flags |= STCC_FACE_TRANSLUCENT;
        for (unsigned corner = 0; corner < 4; ++corner) {
            unsigned index = src[4 + corner];
            if (index >= vertices)
                return fail(c, "Model face index exceeds vertex count");
            face->indices[corner] = (uint8_t)index;
        }
    }

    /* Existing STTB banks key each image by its byte position after the
     * header and aligned Q8 meshes. No such byte array is built here. */
    uint64_t bytes = 8u + ((vertices * 6u + 3u) & ~(size_t)3u) + (uint64_t)faces * 12u;
    if (bytes > UINT32_MAX - c->bank_offset)
        return fail(c, "Model bank geometry size overflows");
    c->bank_offset += (size_t)bytes;
    return true;
}

static bool read_model(ModelDecoder *c) {
    const StccModelLayout layout = c->source->layout;
    const StccModelInputView geometry = c->source->geometry;
    static const uint8_t header_counts[] = {
        [STCC_BIN_CAR] = 34,
        [STCC_BIN_COURSE] = 60,
        [STCC_BIN_CINEMATIC] = 60,
        [STCC_BIN_FRONTEND] = 41,
        [STCC_BIN_PODIUM] = 72,
        [STCC_BIN_QUALIFIER] = 54,
        [STCC_BIN_LEAD] = 48,
        [STCC_BIN_EXTRA_CAR] = 34,
        [STCC_BIN_SECOND_PODIUM] = 72,
    };
    if ((unsigned)layout >= sizeof header_counts / sizeof header_counts[0])
        return fail(c, "Unknown model format");

    StccModelResource *model = c->model;
    size_t header_at = 0;
    unsigned headers = header_counts[layout];
    bool driver = layout == STCC_BIN_PODIUM || layout == STCC_BIN_SECOND_PODIUM;
    if (driver) {
        if (!range(geometry, 0x118, 4))
            return fail(c, "Missing driver palette header");
        uint32_t at = stcc_read_be32(geometry.data + 0x118);
        if (at < c->source->geometry_base)
            return fail(c, "Driver palette precedes its source");
        c->driver_palette = at - c->source->geometry_base;
    }

    if (layout == STCC_BIN_LEAD) {
        for (unsigned i = 0; i < 10; ++i) {
            unsigned v = (c->source->variant + i) % 10u;
            stcc_write_le16(c->variant_bytes + i * 2u, variants[0][v]);
            stcc_write_le16(c->variant_bytes + 20 + i * 2u,
                            variants[c->decode == STCC_TEXTURE_INDEXED ? 0 : 1][v]);
        }
    }

    if (layout == STCC_BIN_COURSE || layout == STCC_BIN_CINEMATIC) {
        size_t start = layout == STCC_BIN_COURSE ? 0 : 0x3c0;
        if (!range(geometry, start, headers * 12u))
            return fail(c, "Missing course anchors");
        model->anchors = calloc(headers, sizeof *model->anchors);
        if (!model->anchors)
            return fail(c, "Course anchor allocation failed");
        for (unsigned i = 0; i < headers; ++i) {
            const uint8_t *anchor = geometry.data + start + i * 12;
            for (unsigned axis = 0; axis < 3; ++axis)
                model->anchors[i][axis] = stcc_read_be32(anchor + axis * 4);
        }
        header_at = start + headers * 12u;
        c->bank_offset = headers * 12u;
    }

    if (!range(geometry, header_at, headers * 4u))
        return fail(c, "Model header table exceeds its source");
    model->headers = calloc(headers, sizeof *model->headers);
    if (!model->headers)
        return fail(c, "Model header allocation failed");

    model->header_count = headers;
    c->bank_offset += headers * 4u;
    for (unsigned i = 0; i < headers; ++i) {
        /* Header 70 is a palette pointer in both podium files. */
        if (driver && i == 70)
            continue;
        if (!read_part(c, i, stcc_read_be32(geometry.data + header_at + i * 4u)))
            return false;
    }

    if (1 + (model->anchors != NULL) + c->mesh_count + c->image_count > MAX_MODEL_PIECES)
        return fail(c, "Model exceeds its original piece limit");

    for (StccModelTexture *image = model->textures; image; image = image->next) {
        size_t bytes = (size_t)image->width * image->height * 2;
        if (bytes > UINT32_MAX - c->bank_offset)
            return fail(c, "Model texture bank offset overflows");
        for (StccModelTexture *view = image; view; view = view->other_size)
            view->bank_offset = (uint32_t)c->bank_offset;
        c->bank_offset += bytes;
    }
    return true;
}

const char *stcc_decode_model(StccModelResource *result,
                              const StccModelSource *source,
                              StccTextureDecode decode) {
    if (!result || result->headers || result->parts || result->textures || result->anchors ||
        !source || (unsigned)decode > STCC_TEXTURE_INDICES)
        return "Invalid model output or texture format";

    ModelDecoder *c = calloc(1, sizeof *c);
    if (!c)
        return "Model decoder workspace allocation failed";

    c->model = result;
    c->source = source;
    c->decode = decode;
    c->append_image = &result->textures;
    if (!read_model(c))
        stcc_free_model_data(result);

    const char *error = c->error;
    free(c);
    return error;
}
