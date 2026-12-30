#include "model_geometry.h"
#include "game_error.h"
#include "fixed_point.h"
#include "matrix.h"
#include "timer.h"
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#ifdef STCC_DREAMCAST
#include <dc/matrix.h>
#endif

/* Each viewport owns its work buffers for the whole session. The original
 * mesh, vertex and projected packet limits apply separately to each view. */
StccModelCollection stcc_geometry[STCC_VIEW_COUNT];
static StccModelCollection *current;

static void reset_view(StccModelCollection *scene) {
    scene->mesh_count = 0;
    scene->vertex_count = 0;
    scene->marker_count = 0;
    scene->has_course_matrix = false;
    scene->ready = false;
}

void stcc_geometry_begin(void) {
    current = &stcc_geometry[STCC_MAIN_VIEW];
    reset_view(current);
    reset_view(&stcc_geometry[STCC_SECOND_VIEW]);
}

void stcc_geometry_begin_second_view(void) {
    stcc_geometry[STCC_MAIN_VIEW].ready = true;
    current = &stcc_geometry[STCC_SECOND_VIEW];
    reset_view(current);
}

void stcc_geometry_finish_view(void) {
    current->ready = true;
    current = &stcc_geometry[STCC_MAIN_VIEW];
}

void stcc_geometry_set_focal_length(uint32_t length) {
    current->view.focal_length = length;
}

void stcc_add_marker(StccVehicleMarker marker) {
    if (!stcc_frame_due())
        return;
    if (current->ready)
        stcc_fatal("Marker submitted after viewport completion");

    /* Each of the four markers uses two of the eight original overlay slots. */
    if (current->marker_count < sizeof current->markers / sizeof *current->markers)
        current->markers[current->marker_count++] = marker;
}

static void transform_vertices(const uint32_t matrix[12],
                               const StccModelPoint *points,
                               size_t count,
                               StccModelVertex *output) {
    size_t i;

#ifdef STCC_DREAMCAST
    {
        matrix_t transform __attribute__((aligned(32)));
        unsigned row;

        /* KOS stores the output components in matrix columns.  Transpose the
         * row-major 3x4 Q16 matrix while converting it once. */
        transform[0][3] = transform[1][3] = transform[2][3] = 0.0f;
        for (row = 0; row < 3; ++row) {
            transform[0][row] = (float)stcc_i32(matrix[row * 4]) * (1.0f / 65536.0f);
            transform[1][row] = (float)stcc_i32(matrix[row * 4 + 1]) * (1.0f / 65536.0f);
            transform[2][row] = (float)stcc_i32(matrix[row * 4 + 2]) * (1.0f / 65536.0f);
            transform[3][row] = (float)stcc_i32(matrix[row * 4 + 3]);
        }
        transform[3][3] = 1.0f;
        mat_load((const matrix_t *)&transform);
        for (i = 0; i < count; ++i) {
            float x = (float)points[i].xyz[0] * 256.0f;
            float y = (float)points[i].xyz[1] * 256.0f;
            float z = (float)points[i].xyz[2] * 256.0f;

            mat_trans_single3_nodiv(x, y, z);
            output[i].x = x;
            output[i].y = y;
            output[i].z = z;
        }
    }
#else
    for (i = 0; i < count; i++) {
        const int32_t x = points[i].xyz[0] * 256;
        const int32_t y = points[i].xyz[1] * 256;
        const int32_t z = points[i].xyz[2] * 256;
        int32_t coordinates[3];
        unsigned row;
        for (row = 0; row < 3; row++) {
            const uint32_t *m = matrix + row * 4;
            /* Signed 16-bit Q8 inputs bound this sum within int64 even for the
             * full int32 matrix domain. Retain the low 32 bits after the Q16 shift. */
            const int64_t sum = (int64_t)stcc_i32(m[0]) * x + (int64_t)stcc_i32(m[1]) * y +
                                (int64_t)stcc_i32(m[2]) * z;
            coordinates[row] = stcc_i32((uint32_t)((uint64_t)sum >> 16) + (uint32_t)m[3]);
        }
        output[i].x = coordinates[0];
        output[i].y = coordinates[1];
        output[i].z = coordinates[2];
    }
#endif
}

static size_t grow_capacity(size_t capacity, size_t required, size_t limit) {
    while (capacity < required)
        capacity = capacity > limit / 2 ? limit : capacity * 2;
    return capacity > limit ? limit : capacity;
}

static void reserve_mesh(StccModelCollection *scene, size_t count) {
    if (scene->mesh_count >= scene->mesh_limit || count > scene->vertex_limit - scene->vertex_count)
        stcc_fatal("Model exceeds viewport geometry limits");

    size_t vertices = scene->vertex_count + count;
    if (vertices > scene->vertex_capacity) {
        size_t capacity = grow_capacity(
            scene->vertex_capacity ? scene->vertex_capacity : 256, vertices, scene->vertex_limit);
        StccModelVertex *next = realloc(scene->vertices, capacity * sizeof *next);
        if (!next)
            stcc_fatal("Cannot grow transformed vertex buffer");
        scene->vertices = next;
        scene->vertex_capacity = capacity;
    }

    if (scene->mesh_count == scene->mesh_capacity) {
        size_t capacity = grow_capacity(scene->mesh_capacity ? scene->mesh_capacity : 16,
                                        scene->mesh_count + 1,
                                        scene->mesh_limit);
        StccModelMesh *next = realloc(scene->meshes, capacity * sizeof *next);
        if (!next)
            stcc_fatal("Cannot grow mesh buffer");
        scene->meshes = next;
        scene->mesh_capacity = capacity;
    }
}

void stcc_submit_model(const StccModelResource *model, size_t header, StccMeshKind kind) {
    if (!stcc_frame_due())
        return;
    if (current->ready)
        stcc_fatal("Model submitted after viewport completion");

    const StccModelPart *part = stcc_model_part(model, header);
    if (!part)
        stcc_fatal("Model header does not contain a mesh");

    reserve_mesh(current, part->vertex_count);

    StccModelMesh *mesh = &current->meshes[current->mesh_count++];
    mesh->part = part;
    mesh->kind = kind;
    mesh->first_vertex = current->vertex_count;

    /* Static lighting needs the first course transform for each view.
     * The other meshes consume the current transform immediately. */
    const uint32_t *matrix = stcc_current_matrix();
    if (!current->has_course_matrix &&
        (kind == STCC_MESH_COURSE || kind == STCC_MESH_SPLIT_COURSE)) {
        for (unsigned i = 0; i < 12; ++i)
            current->course_matrix[i] = stcc_i32(matrix[i]);
        current->has_course_matrix = true;
    }

    if (part->vertex_count) {
        transform_vertices(
            matrix, part->vertices, part->vertex_count, current->vertices + mesh->first_vertex);
        current->vertex_count += part->vertex_count;
    }
}

void stcc_close_geometry(void) {
    for (unsigned i = 0; i < STCC_VIEW_COUNT; ++i) {
        StccModelCollection *scene = &stcc_geometry[i];
        free(scene->vertices);
        free(scene->meshes);
        free(scene->frame.order);
        free(scene->frame.packets);
        *scene = (StccModelCollection){0};
    }
    current = NULL;
}
