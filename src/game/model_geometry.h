#ifndef STCC_GAME_MODEL_GEOMETRY_H
#define STCC_GAME_MODEL_GEOMETRY_H
#include "model_resource.h"
#include "geometry_view.h"
#include <stdbool.h>

typedef enum StccMeshKind {
    STCC_MESH_FOREGROUND,
    STCC_MESH_OBJECT,
    STCC_MESH_CAR_BODY,
    STCC_MESH_SHADOW,
    STCC_MESH_COURSE,
    STCC_MESH_SPLIT_COURSE
} StccMeshKind;

typedef struct StccModelMesh {
    /* Meshes borrow the loaded part through presentation. The transformed
     * array can grow while collecting, so keep its index until projection. */
    const StccModelPart *part;
    size_t first_vertex;
    StccMeshKind kind;
} StccModelMesh;

typedef struct StccVehicleMarker {
    uint32_t camera_x;
    uint16_t outline, fill;
} StccVehicleMarker;

typedef struct StccGeometryView {
    bool flip, split;
    StccViewport bounds;
    uint32_t focal_length;
    StccProjection projection;
} StccGeometryView;

typedef struct StccModelCollection {
    StccGeometryView view;
    StccModelFrame frame;
    StccModelVertex *vertices;
    StccModelMesh *meshes;
    size_t vertex_count, vertex_capacity, vertex_limit;
    size_t mesh_count, mesh_capacity, mesh_limit;
    StccVehicleMarker markers[4];
    size_t marker_count;
    int32_t course_matrix[12];
    bool has_course_matrix, ready;
} StccModelCollection;

enum {
    STCC_MAIN_VIEW,
    STCC_SECOND_VIEW,
    STCC_VIEW_COUNT
};

extern StccModelCollection stcc_geometry[STCC_VIEW_COUNT];

void stcc_geometry_begin(void);
void stcc_geometry_begin_second_view(void);
void stcc_geometry_finish_view(void);
void stcc_geometry_set_focal_length(uint32_t length);
void stcc_add_marker(StccVehicleMarker marker);
void stcc_submit_model(const StccModelResource *model, size_t header, StccMeshKind kind);
void stcc_close_geometry(void);

#endif
