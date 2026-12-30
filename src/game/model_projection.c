#include "fixed_point.h"
#include "model_projection.h"
#include "game_error.h"
#include <limits.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#ifdef STCC_DREAMCAST
#include <dc/fmath.h>
#endif

static void
near_intersection(const StccModelVertex *first, const StccModelVertex *last, StccModelVertex *out) {
#ifdef STCC_DREAMCAST
    const float denominator = first->z - last->z;
    float factor;

    if (denominator == 0.0f)
        stcc_fatal("Model near intersection divides by zero");
    factor = (first->z - (float)STCC_NEAR_PLANE) * frsqrt(denominator * denominator);
    if (denominator < 0.0f)
        factor = -factor;
    out->x = first->x + (last->x - first->x) * factor;
    out->y = first->y + (last->y - first->y) * factor;
    out->z = (float)STCC_NEAR_PLANE;
#else
    const int32_t before = stcc_i32((uint32_t)first->z - (uint32_t)STCC_NEAR_PLANE);
    const int32_t denominator = stcc_i32((uint32_t)first->z - (uint32_t)last->z);
    int64_t factor, product;
    if (!denominator)
        stcc_fatal("Model near intersection divides by zero");
    factor = ((int64_t)before * 65536) / denominator;
    if (factor < INT32_MIN || factor > INT32_MAX)
        stcc_fatal("Model near intersection exceeds signed Q16 range");
    product = (int64_t)stcc_i32((uint32_t)last->x - (uint32_t)first->x) * factor;
    out->x = stcc_i32((uint32_t)first->x + (uint32_t)((uint64_t)product >> 16));
    product = (int64_t)stcc_i32((uint32_t)last->y - (uint32_t)first->y) * factor;
    out->y = stcc_i32((uint32_t)first->y + (uint32_t)((uint64_t)product >> 16));
    out->z = STCC_NEAR_PLANE;
#endif
}

/* Keep four corners even across the near plane. An outside corner moves
 * along its crossing edge when just one of its neighbors is inside. */
static const StccModelVertex *clip_near(const StccModelVertex input[4], StccModelVertex output[4]) {
    bool front[4];
    unsigned count = 0;
    for (unsigned i = 0; i < 4; ++i) {
        front[i] = input[i].z > STCC_NEAR_PLANE;
        count += front[i];
    }
    if (!count)
        return NULL;
    if (count == 4)
        return input;

    for (unsigned i = 0; i < 4; ++i) {
        unsigned next = (i + 1) & 3u, previous = (i + 3) & 3u;
        if (front[i]) {
            output[i] = input[i];
        } else if (front[next] != front[previous]) {
            near_intersection(&input[i], &input[front[next] ? next : previous], &output[i]);
        } else {
            output[i] = input[i];
            output[i].z = STCC_NEAR_PLANE;
        }
    }
    return output;
}

/* The signed remainder has magnitude below one pixel. Multiplication by
 * 4096 after the division also avoids overflowing a large off-screen point. */
static void project_axis(int32_t value,
                         int32_t depth,
                         int32_t scale,
                         int32_t center,
                         int32_t *integer,
                         int16_t *fraction) {
    const int64_t product = (int64_t)value * scale;
    const int64_t quotient = product / depth;
    if (quotient < INT32_MIN || quotient > INT32_MAX)
        stcc_fatal("Geometry projection exceeds signed 32-bit range");

    *integer = stcc_i32((uint32_t)quotient + (uint32_t)center);
    *fraction = (int16_t)((product % depth) * 4096 / depth);
}

static inline StccProjectedPoint
project_point(const StccProjection *projection, int32_t x, int32_t y, int32_t depth) {
    if (!depth)
        stcc_fatal("Geometry projection divides by zero");

    int32_t screen_x, screen_y;
    int16_t dx, dy;
    project_axis(x, depth, projection->scale_x, projection->center_x, &screen_x, &dx);
    project_axis(y, depth, projection->scale_y, projection->center_y, &screen_y, &dy);
#ifdef STCC_DREAMCAST
    /* Indicators still originate in the integer vehicle coordinate system. */
    return (StccProjectedPoint){screen_x + dx / 4096.0f, screen_y + dy / 4096.0f, depth};
#else
    return (StccProjectedPoint){screen_x, screen_y, dx, dy, depth};
#endif
}

/* Rear-view indicators are two triangles at a constant depth of one.
 * Offsets and the negated horizontal camera position wrap as Q16 values
 * before the projection's six-bit downshift. The repeated tip closes the
 * four-corner polygon used by both renderers. */
void stcc_project_marker(const StccProjection *projection,
                         uint32_t camera_x,
                         bool inset,
                         StccProjectedPoint points[4]) {
    const uint32_t center = 0u - 4u * camera_x;
    const uint32_t half_width = (inset ? 6u : 8u) << 16;
    const int32_t tip = (inset ? -43 : -44) * 1024;
    const int32_t base = (inset ? -37 : -36) * 1024;

    points[0] = project_point(projection, stcc_i32(stcc_sar32(center, 6)), tip, 65536);
    points[1] =
        project_point(projection, stcc_i32(stcc_sar32(center - half_width, 6)), base, 65536);
    points[2] =
        project_point(projection, stcc_i32(stcc_sar32(center + half_width, 6)), base, 65536);
    points[3] = points[0];
}

enum {
    DEPTH_AVERAGE = 2,
    DEPTH_FARTHEST = 4
};

static int32_t sort_depth(const StccModelVertex vertices[4], unsigned mode) {
    if (mode & DEPTH_AVERAGE) {
#ifdef STCC_DREAMCAST
        return (int32_t)((vertices[0].z + vertices[1].z + vertices[2].z + vertices[3].z) * 0.25f);
#else
        uint32_t sum = (uint32_t)vertices[0].z + (uint32_t)vertices[1].z + (uint32_t)vertices[2].z +
                       (uint32_t)vertices[3].z;
        return stcc_i32(sum) / 4;
#endif
    }

    StccModelCoordinate depth = vertices[0].z;
    for (unsigned i = 1; i < 4; ++i) {
        if (mode == DEPTH_FARTHEST ? vertices[i].z > depth : vertices[i].z < depth)
            depth = vertices[i].z;
    }
    return (int32_t)depth;
}

#ifdef STCC_DREAMCAST
/* Keep distant off-screen points in float range through rejection. Above
 * 2048 pixels every single-precision value is already a multiple of 1/4096. */
static inline float subpixel(float value) {
    if (value <= -2048.0f || value >= 2048.0f)
        return value;
    return (float)(int32_t)(value * 4096.0f) * (1.0f / 4096.0f);
}
#endif

static void project_vertices(const StccModelVertex vertices[4],
                             const StccProjection *projection,
                             unsigned depth_mode,
                             StccGeometryPacket *packet) {
    packet->depth = sort_depth(vertices, depth_mode);
    for (unsigned i = 0; i < 4; ++i) {
        const StccModelVertex *v = &vertices[i];
#ifdef STCC_DREAMCAST
        float inv_depth = frsqrt(v->z * v->z);
        float x = v->x * projection->scale_x * inv_depth + projection->center_x;
        float y = v->y * projection->scale_y * inv_depth + projection->center_y;
        packet->corner[i] = (StccProjectedPoint){subpixel(x), subpixel(y), (int32_t)v->z};
#else
        packet->corner[i] = project_point(projection, v->x, v->y, v->z);
#endif
    }
}

/* A packet is built directly in the retained frame. Its sorting index
 * stays valid even when the packet array grows. */
static StccGeometryPacket *next_packet(StccModelFrame *frame) {
    if (frame->used >= frame->limit)
        stcc_fatal("Too many projected faces for this view");
    if (frame->used == frame->capacity) {
        size_t capacity = frame->capacity ? frame->capacity * 2 : 256;
        if (capacity > frame->limit)
            capacity = frame->limit;
        if (capacity > UINT16_MAX)
            stcc_fatal("Projected face count exceeds the sort index range");

        StccGeometryPacket *packets = realloc(frame->packets, capacity * sizeof *packets);
        if (!packets)
            stcc_fatal("Cannot grow projected face buffer");
        frame->packets = packets;
        uint16_t *order = realloc(frame->order, capacity * sizeof *order);
        if (!order)
            stcc_fatal("Cannot grow geometry sort buffer");
        frame->order = order;
        frame->capacity = capacity;
    }
    return &frame->packets[frame->used++];
}

static void project_leaf(const StccFaceProjection *face,
                         const StccModelVertex vertices[4],
                         StccTextureTile tile,
                         bool clip,
                         unsigned depth_mode) {
    StccModelVertex clipped[4];
    const StccModelVertex *quad = clip ? clip_near(vertices, clipped) : vertices;
    if (!quad)
        return;

    StccGeometryPacket *packet = next_packet(face->frame);
    packet->tile = tile;
    packet->layer = face->layer;
    packet->material = face->material;
    packet->lit = face->light != NULL;
    if (face->light)
        packet->light = *face->light;

    project_vertices(quad, face->projection, depth_mode, packet);
}

/* Distance splits are still needed for some keyed and checkerboard faces. */
static const int32_t thresholds[4] = {589824, 196608, 65536, 21845};
static const uint8_t children[4][4] = {{0, 4, 8, 7}, {4, 1, 5, 8}, {7, 8, 6, 3}, {8, 5, 2, 6}};
#ifdef STCC_DREAMCAST
static float half(float a, float b) {
    return (a + b) * 0.5f;
}

static float center(float a, float b, float c, float d) {
    return (a + b + c + d) * 0.25f;
}
#else
static int32_t half(int32_t a, int32_t b) {
    return stcc_i32((uint32_t)a + (uint32_t)b) / 2;
}

static int32_t center(int32_t a, int32_t b, int32_t c, int32_t d) {
    return stcc_i32((uint32_t)a + (uint32_t)b + (uint32_t)c + (uint32_t)d) / 4;
}
#endif
static void split(const StccModelVertex input[4], StccModelVertex output[9]) {
    unsigned i;
    for (i = 0; i < 4; i++)
        output[i] = input[i];
    for (i = 0; i < 4; i++) {
        const unsigned next = (i + 1) & 3u;
        output[4 + i].x = half(input[i].x, input[next].x);
        output[4 + i].y = half(input[i].y, input[next].y);
        output[4 + i].z = half(input[i].z, input[next].z);
    }
    output[8].x = center(output[6].x, output[5].x, output[7].x, output[4].x);
    output[8].y = center(output[6].y, output[5].y, output[4].y, output[7].y);
    output[8].z = center(output[5].z, output[4].z, output[7].z, output[6].z);
}

static void subdivide(const StccFaceProjection *face,
                      const StccModelVertex vertices[4],
                      unsigned limit,
                      StccTextureTile tile) {
    if (tile.level >= limit) {
        project_leaf(face, vertices, tile, true, DEPTH_FARTHEST);
        return;
    }

    unsigned visible = 0, distant = 0;
    for (unsigned i = 0; i < 4; ++i) {
        visible += vertices[i].z >= 0;
        distant += vertices[i].z >= thresholds[tile.level];
    }
    if (!visible)
        return;
    if (distant == 4) {
        project_leaf(face, vertices, tile, false, DEPTH_FARTHEST);
        return;
    }

    StccModelVertex expanded[9];
    split(vertices, expanded);
    for (unsigned i = 0; i < 4; ++i) {
        StccTextureTile child = {
            tile.level + 1, tile.column * 2 + (i & 1), tile.row * 2 + (i >> 1)};
        StccModelVertex quad[4];
        for (unsigned j = 0; j < 4; ++j)
            quad[j] = expanded[children[i][j]];
        subdivide(face, quad, limit, child);
    }
}

void stcc_project_face(const StccFaceProjection *face,
                       const StccModelVertex vertices[4],
                       unsigned subdivisions) {
    const StccTextureTile whole = {0};
    if (subdivisions == 0) {
        project_leaf(face, vertices, whole, true, face->material->flags & STCC_FACE_DEPTH_MODE);
    } else {
        if (subdivisions > sizeof thresholds / sizeof *thresholds)
            stcc_fatal("Invalid model subdivision count");
        subdivide(face, vertices, subdivisions, whole);
    }
}
