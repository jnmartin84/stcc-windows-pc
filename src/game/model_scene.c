#include "fixed_point.h"
#include "game_error.h"
#include "geometry_sort.h"
#include "model_scene.h"
#include "scene_frame.h"
#include "model_projection.h"
#include "model_geometry.h"
#include "scene_lighting.h"
#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <string.h>
#ifdef STCC_DREAMCAST
#include <dc/fmath.h>
#endif

/* Shared edges from the first corner. Compute in float before subtraction
 * so even large camera coordinates cannot overflow a signed word. */
static inline void edges(const StccModelVertex v[4], float a[3], float b[3], float c[3]) {
    a[0] = (float)v[1].x - v[0].x;
    a[1] = (float)v[1].y - v[0].y;
    a[2] = (float)v[1].z - v[0].z;
    b[0] = (float)v[2].x - v[0].x;
    b[1] = (float)v[2].y - v[0].y;
    b[2] = (float)v[2].z - v[0].z;
    c[0] = (float)v[3].x - v[0].x;
    c[1] = (float)v[3].y - v[0].y;
    c[2] = (float)v[3].z - v[0].z;
}

#ifndef STCC_DREAMCAST
/* The desktop can draw a planar, convex quad in one pass. Folded quads
 * and faces crossing the near plane still need individual child culling. */
static bool direct_quad_safe(const StccModelVertex v[4]) {
    float x[4], y[4];
    for (unsigned i = 0; i < 4; ++i) {
        if (v[i].z <= STCC_NEAR_PLANE)
            return false;
        x[i] = (float)v[i].x / v[i].z;
        y[i] = (float)v[i].y / v[i].z;
    }

    int sign = 0;
    for (unsigned i = 0; i < 4; ++i) {
        unsigned next = (i + 1) & 3;
        unsigned after = (i + 2) & 3;
        float cross =
            (x[next] - x[i]) * (y[after] - y[next]) - (y[next] - y[i]) * (x[after] - x[next]);
        if (cross == 0)
            continue;
        int current = cross > 0 ? 1 : -1;
        if (sign && current != sign)
            return false;
        sign = current;
    }
    if (!sign)
        return false;

    float a[3], b[3], c[3];
    edges(v, a, b, c);
    float nx = a[1] * b[2] - a[2] * b[1];
    float ny = a[2] * b[0] - a[0] * b[2];
    float nz = a[0] * b[1] - a[1] * b[0];
    float volume = nx * c[0] + ny * c[1] + nz * c[2];
    float normal2 = nx * nx + ny * ny + nz * nz;
    float edge2 = c[0] * c[0] + c[1] * c[1] + c[2] * c[2];
    return normal2 > 0 && edge2 > 0 && volume * volume <= normal2 * edge2 / 100000000.0f;
}
#endif

static void normalize3(float v[3]) {
#ifdef STCC_DREAMCAST
    float squared = fipr_magnitude_sqr(v[0], v[1], v[2], 0.0f);
#else
    float squared = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
#endif

    if (squared > 0.000000000001f) {
#ifdef STCC_DREAMCAST
        float reciprocal = frsqrt(squared);
#else
        float reciprocal = 1.0f / __builtin_sqrtf(squared);
#endif

        v[0] *= reciprocal;
        v[1] *= reciprocal;
        v[2] *= reciprocal;
    }
}

static void
camera_sun(const StccSceneEnvironment *environment, const int32_t matrix[12], float output[3]) {
    unsigned row;
    if (matrix)
        for (row = 0; row < 3; ++row) {
#ifdef STCC_DREAMCAST
            output[row] = fipr((float)matrix[row * 4],
                               (float)matrix[row * 4 + 1],
                               (float)matrix[row * 4 + 2],
                               0.0f,
                               environment->sun[0],
                               environment->sun[1],
                               environment->sun[2],
                               0.0f);
#else
            output[row] = (float)matrix[row * 4] * environment->sun[0] +
                          (float)matrix[row * 4 + 1] * environment->sun[1] +
                          (float)matrix[row * 4 + 2] * environment->sun[2];
#endif
        }
    else
        for (row = 0; row < 3; ++row)
            output[row] = environment->sun[row];
    normalize3(output);
}

typedef struct SceneLighting {
    const StccSceneEnvironment *environment;
    float sun[3], ground[3];
} SceneLighting;

/* Ground brightness is constant throughout a view. SH-4 uses its fast
 * reciprocal. Desktop keeps the final division for identical rounding. */
static void prepare_lighting(SceneLighting *lighting, const StccModelCollection *scene) {
    const StccSceneEnvironment *env = lighting->environment;
    camera_sun(env, scene->has_course_matrix ? scene->course_matrix : NULL, lighting->sun);

    float ground = fabsf(env->sun[1]);
    for (unsigned i = 0; i < 3; ++i) {
        float base = env->ambient + env->diffuse * ground * env->sun_color[i];
#ifdef STCC_DREAMCAST
        lighting->ground[i] = base > 0.0f ? frsqrt(base * base) : 1.0f;
#else
        lighting->ground[i] = base > 0.0f ? base : 1.0f;
#endif
    }
}

static void
face_light(const StccModelVertex quad[4], const SceneLighting *lighting, StccFaceLight *output) {
    const StccSceneEnvironment *environment = lighting->environment;
    const float *sun = lighting->sun;
    float a[3], b[3], c[3], normal[3], dot;
    edges(quad, a, b, c);
    normal[0] = (a[1] * b[2] - a[2] * b[1]) + (b[1] * c[2] - b[2] * c[1]);
    normal[1] = (a[2] * b[0] - a[0] * b[2]) + (b[2] * c[0] - b[0] * c[2]);
    normal[2] = (a[0] * b[1] - a[1] * b[0]) + (b[0] * c[1] - b[1] * c[0]);
    normalize3(normal);
#ifdef STCC_DREAMCAST
    dot = fipr(normal[0], normal[1], normal[2], 0.0f, sun[0], sun[1], sun[2], 0.0f);
#else
    dot = normal[0] * sun[0] + normal[1] * sun[1] + normal[2] * sun[2];
#endif
    dot = fabsf(dot);

    for (unsigned channel = 0; channel < 3; ++channel) {
        float value =
            environment->ambient + environment->diffuse * dot * environment->sun_color[channel];
#ifdef STCC_DREAMCAST
        value *= lighting->ground[channel];
#else
        value /= lighting->ground[channel];
#endif
        value = 1.0f + (value - 1.0f) * 1.65f;
        /* GL's fixed-function RGB scale restores this half-range to 1.0
         * while retaining headroom for sun-facing panels to brighten. */
        if (value < 0.40f)
            value = 0.40f;
        if (value > 1.30f)
            value = 1.30f;
        output->rgb[channel] = (uint8_t)(value * 127.5f + 0.5f);
    }
}

static StccDrawLayer mesh_layer(StccMeshKind kind) {
    switch (kind) {
    case STCC_MESH_COURSE:
    case STCC_MESH_SPLIT_COURSE:
        return STCC_LAYER_COURSE;
    case STCC_MESH_SHADOW:
        return STCC_LAYER_SHADOW;
    case STCC_MESH_CAR_BODY:
    case STCC_MESH_OBJECT:
        return STCC_LAYER_OBJECT;
    case STCC_MESH_FOREGROUND:
        return STCC_LAYER_FOREGROUND;
    }
    stcc_fatal("Unknown mesh kind");
}

static void project_mesh(StccModelCollection *scene,
                         const StccModelMesh *mesh,
                         const SceneLighting *lighting,
                         unsigned split_limit) {
    const StccModelPart *part = mesh->part;
    StccFaceProjection projection = {
        .frame = &scene->frame,
        .projection = &scene->view.projection,
        .layer = mesh_layer(mesh->kind),
    };
#ifdef STCC_DREAMCAST
    const bool cache = projection.layer == STCC_LAYER_COURSE;
    const unsigned key = stcc_scene.course + 1;
#endif

    for (size_t index = 0; index < part->face_count; ++index) {
        StccModelFace *face = &part->faces[index];
        StccModelVertex quad[4];
        for (unsigned i = 0; i < 4; ++i)
            quad[i] = scene->vertices[mesh->first_vertex + face->indices[i]];

        /* Keyed and checkerboard materials retain their distance splits.
         * PVR projects the opaque triangles directly. GL keeps splits for
         * folded quads and faces that cross the near plane. */
        bool opaque = stcc_face_opaque(&face->material);
        bool split = mesh->kind == STCC_MESH_SPLIT_COURSE;
        if (split && opaque) {
#ifdef STCC_DREAMCAST
            split = false;
#else
            split = !direct_quad_safe(quad);
#endif
        }

        projection.material = &face->material;
        StccFaceLight light;
        projection.light = NULL;
        if (lighting->environment->enabled && opaque) {
#ifdef STCC_DREAMCAST
            if (cache) {
                if (face->static_light_key != key) {
                    face_light(quad, lighting, &face->static_light);
                    face->static_light_key = key;
                }
                projection.light = &face->static_light;
            } else
#endif
            {
                face_light(quad, lighting, &light);
                projection.light = &light;
            }
        }

        stcc_project_face(&projection, quad, split ? split_limit : 0);
    }
}

void stcc_project_scene(StccModelCollection *scene) {
    StccModelFrame *frame = &scene->frame;
    frame->used = 0;
    if (!scene->ready || !scene->mesh_count)
        return;

    const StccGeometryView *view = &scene->view;
    unsigned limit = view->flip ? 1 : view->split ? 2 : stcc_scene.subdivision;
    SceneLighting lighting = {.environment = stcc_scene.environment};
    if (lighting.environment->enabled)
        prepare_lighting(&lighting, scene);

    for (size_t i = 0; i < scene->mesh_count; ++i)
        project_mesh(scene, &scene->meshes[i], &lighting, limit);
    stcc_sort_geometry(frame, stcc_scene.sort_limit);
}
