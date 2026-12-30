#include "geometry_draw.h"
#include "game_error.h"
#include "math_profile.h"
#include "scene_frame.h"
#include "images.h"
#include <limits.h>

/* Close an interrupted pass before the platform tears down the renderer. */
static _Noreturn void abort_pass(void) {
    const char *message = stcc_hardware_renderer_error();
    stcc_hardware_renderer_end();
    stcc_fatal(message);
}

/* Split tiles use inclusive source texel bounds. Small source textures
 * sometimes reach a sub-texel child whose upper bound would be negative. */
static void
texture_coordinates(StccSceneVertex v[4], unsigned width, unsigned height, StccTextureTile tile) {
    const unsigned level = tile.level;
    const unsigned column = tile.column;
    const unsigned row = tile.row;
    const unsigned right = ((column + 1u) * width) >> level;
    const unsigned bottom = ((row + 1u) * height) >> level;

    v[0].u = v[3].u = (column * width) >> level;
    v[0].v = v[1].v = (row * height) >> level;
    v[1].u = v[2].u = right ? right - 1 : 0;
    v[2].v = v[3].v = bottom ? bottom - 1 : 0;
}

/* Whole-pixel winding loses thin roads at the horizon. Test the same
 * subpixel positions that reach the GPU and reject only when all corners
 * are outside a common edge. Keep triangles with a repeated fourth point. */
bool stcc_prepare_quad(const StccGeometryPacket *packet,
                       const StccViewport *viewport,
                       bool half_height,
                       bool reverse_winding,
                       StccSceneVertex vertices[4]) {
    const StccModelMaterial *material = packet->material;
    const unsigned flags = material ? material->flags : STCC_FACE_DOUBLE_SIDED;
    float x[4], y[4];
    unsigned outside = 15u;

    for (unsigned i = 0; i < 4; ++i) {
        const StccProjectedPoint *point = &packet->corner[i];
#ifdef STCC_DREAMCAST
        x[i] = point->x;
        y[i] = point->y;
#else
        x[i] = point->x + point->dx / 4096.0f;
        y[i] = point->y + point->dy / 4096.0f;
#endif
        if (half_height)
            y[i] *= 0.5f;
        unsigned side = (x[i] < viewport->left) | ((x[i] > viewport->right) << 1) |
                        ((y[i] < viewport->top) << 2) | ((y[i] > viewport->bottom) << 3);
        outside &= side;
    }
    if (outside)
        return false;

    const float area = (x[1] - x[0]) * (y[2] - y[0]) - (y[1] - y[0]) * (x[2] - x[0]) +
                       (x[2] - x[0]) * (y[3] - y[0]) - (y[2] - y[0]) * (x[3] - x[0]);
    const int positive = (flags & STCC_FACE_POSITIVE_WINDING) ^ reverse_winding;
    if (area == 0.0f || (!(flags & STCC_FACE_DOUBLE_SIDED) && (area > 0.0f) != positive))
        return false;

    for (unsigned i = 0; i < 4; ++i) {
        const StccProjectedPoint *point = &packet->corner[i];
        StccSceneVertex *vertex = &vertices[i];
#ifdef STCC_DREAMCAST
        vertex->x = x[i];
        vertex->y = y[i];
#else
        /* The desktop drops an odd Q12 half-step toward zero. Do this
         * after winding and clipping, which use the unrounded position. */
        int64_t qx = (int64_t)point->x * 4096 + point->dx;
        int64_t qy = (int64_t)point->y * 4096 + point->dy;
        if (half_height)
            qy /= 2;

        if (qx < INT32_MIN || qx > INT32_MAX || qy < INT32_MIN || qy > INT32_MAX)
            stcc_fatal("Model vertex exceeds the Q12 screen coordinate range");
        vertex->x = (int32_t)qx * (1.0f / 4096.0f);
        vertex->y = (int32_t)qy * (1.0f / 4096.0f);
#endif
        vertex->z = point->depth;
    }

    if (material)
        texture_coordinates(
            vertices, material->image->width, material->image->height, packet->tile);
    return true;
}

static void draw_marker(const StccVehicleMarker *marker,
                        const StccProjection *projection,
                        const StccViewport *viewport,
                        bool half_height) {
    StccGeometryPacket packet = {0};
    for (unsigned inset = 0; inset < 2; ++inset) {
        StccSceneVertex vertices[4];
        stcc_project_marker(projection, marker->camera_x, inset, packet.corner);
        if (!stcc_prepare_quad(&packet, viewport, half_height, 0, vertices))
            continue;
        if (!stcc_hardware_renderer_draw_indicator(vertices,
                                                   inset ? marker->fill : marker->outline))
            abort_pass();
    }
}

static void
clear_inset(const StccFrameSurface *surface, const StccViewport *viewport, bool half_height) {
    const int padding = half_height ? 1 : 2;
    if (viewport->left < 2 || viewport->top < padding || viewport->right + 2 >= surface->width ||
        viewport->bottom + padding >= surface->height)
        stcc_fatal("Rear-view mirror exceeds the frame surface");
    if (!stcc_hardware_renderer_begin(surface))
        stcc_fatal(stcc_hardware_renderer_error());

    for (int border = 1; border >= 0; --border) {
        int dx = 2 * border;
        int dy = padding * border;
        StccRect fill = {viewport->left - dx,
                         viewport->top - dy,
                         viewport->right + 1 - viewport->left + dx * 2,
                         viewport->bottom + 1 - viewport->top + dy * 2};
        uint16_t color = border ? 0 : stcc_backdrop.first_word;
        if (!stcc_fill_rect(fill, color))
            abort_pass();
    }
    if (!stcc_hardware_renderer_end())
        stcc_fatal(stcc_hardware_renderer_error());
}

void stcc_draw_view(const StccModelCollection *scene,
                    const StccFrameSurface *surface,
                    bool half_height) {
    const StccGeometryView *view = &scene->view;
    StccViewport viewport = view->bounds;
    if (half_height) {
        viewport.top /= 2;
        viewport.bottom /= 2;
    }

    if (view->flip)
        clear_inset(surface, &viewport, half_height);

    const StccModelFrame *frame = &scene->frame;
    bool reverse = view->flip != stcc_scene.view_flip;
#ifndef STCC_DREAMCAST
    if (!frame->used && !scene->marker_count)
        return;
#endif
    if (!stcc_hardware_renderer_begin_scene(surface, &viewport, stcc_scene.environment))
        stcc_fatal(stcc_hardware_renderer_error());

    for (size_t i = 0; i < frame->used; ++i) {
        const StccGeometryPacket *packet = &frame->packets[frame->order[i]];
        StccModelQuad face;
        if (!stcc_prepare_quad(packet, &viewport, half_height, reverse, face.vertices))
            continue;

        face.material = packet->material;
        face.light = packet->lit ? &packet->light : NULL;
        face.depth_enabled = packet->layer == STCC_LAYER_COURSE;
        if (!stcc_hardware_renderer_draw_model_quad(&face))
            abort_pass();
    }
    for (size_t i = 0; i < scene->marker_count; ++i)
        draw_marker(&scene->markers[i], &view->projection, &viewport, half_height);
#ifndef STCC_FLOAT_MATH
    stcc_precision = STCC_GAME_PRECISION;
#endif
    if (!stcc_hardware_renderer_end())
        stcc_fatal(stcc_hardware_renderer_error());
}
