#ifndef STCC_TRACK_MATH_H
#define STCC_TRACK_MATH_H

#include "track_geometry.h"
#include "fixed_point.h"
#include "math_profile.h"
#include <stdbool.h>

typedef enum StccTrackShape {
    STCC_SEGMENT_QUAD,
    STCC_FACE_QUAD,
    STCC_FACE_TRIANGLE
} StccTrackShape;

/* A world position projected to the course file's single precision scale. */
typedef struct StccTrackPoint {
    float x, z;
} StccTrackPoint;

typedef struct StccEdgePlane {
    uint32_t x, z, offset, distance;
} StccEdgePlane;

#ifdef STCC_FLOAT_MATH

static inline StccTrackPoint stcc_project_track_point(const uint32_t position[3]) {
    StccTrackPoint point;
    point.x = stcc_float_signed(position[0]) * 0x1.333334p-19f;
    point.z = stcc_float_signed(position[2]) * 0x1.333334p-19f;
    return point;
}

static inline bool stcc_inside_track_face(const StccTrackCorners *corners,
                                          const StccTrackPoint *point,
                                          StccTrackShape kind) {
    const unsigned count = kind == STCC_FACE_TRIANGLE ? 3u : 4u;
    float x[4], z[4];
    unsigned i;

    for (i = 0; i < count; ++i) {
        x[i] = corners->xz[i][0] * 0x1p-8f - point->x;
        z[i] = corners->xz[i][1] * 0x1p-8f - point->z;
    }
    for (i = 0; i < count; ++i) {
        const unsigned next = i + 1 == count ? 0 : i + 1;
        if (x[i] * z[next] - x[next] * z[i] < 0.0f)
            return false;
    }
    return true;
}

static inline StccEdgePlane
stcc_edge_plane(const uint32_t a[2], const uint32_t b[2], const uint32_t previous[3]) {
    const uint32_t dx = a[0] - b[0], dz = b[1] - a[1];
    const float x = stcc_float_signed(dx), z = stcc_float_signed(dz);
    const uint32_t length = stcc_float_truncate(stcc_float_root(x * x + z * z));
    StccEdgePlane result = {0, 0, 0, 0};
    float inverse, offset, distance;
    if (!length)
        return result;
    inverse = stcc_float_reciprocal((float)length);
    offset = (stcc_float_signed(b[0]) * stcc_float_signed(a[1]) -
              stcc_float_signed(b[1]) * stcc_float_signed(a[0])) *
             inverse;
    distance = (stcc_float_signed(previous[0]) * z + stcc_float_signed(previous[2]) * x) * inverse +
               offset;
    result.x = stcc_float_truncate(z * inverse * 65536.0f);
    result.z = stcc_float_truncate(x * inverse * 65536.0f);
    result.offset = stcc_float_truncate(offset);
    result.distance = stcc_abs32(stcc_float_truncate(distance));
    return result;
}

#else
StccTrackPoint stcc_project_track_point(const uint32_t position[3]);
bool stcc_inside_track_face(const StccTrackCorners *corners,
                            const StccTrackPoint *point,
                            StccTrackShape kind);
StccEdgePlane stcc_edge_plane(const uint32_t a[2], const uint32_t b[2], const uint32_t previous[3]);
#endif

#endif
