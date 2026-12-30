#include "track_math.h"
#include "track_geometry.h"
#include "track_resources.h"
#include "math3d.h"
#include "game_error.h"
#include <stdbool.h>
#include <string.h>

/* Extra road triangles checked after the ordinary faces of segments
 * 281, 284 and 285. */
static const StccTrackFace special_faces[2] = {
    {.corners = {.xz = {{-2078, -11687}, {-2081, -11490}, {-2111, -11687}, {0, 0}}},
     .normal = {0, 0x10000, 0},
     .offset = 0xfffdcfbcu,
     .corner_count = 3},
    {.corners = {.xz = {{-2090, -10701}, {-2092, -10504}, {-2109, -10701}, {0, 0}}},
     .normal = {0xffffffe7u, 0xffcdu, 0xa15u},
     .offset = 0x92d3du,
     .corner_count = 3,
     .surface = 4}};

static void no_plane(StccTrackContact *hit) {
    hit->surface = STCC_SURFACE_MISSING;
    hit->wall = false;
    hit->depth = 0;
    hit->normal[0] = hit->normal[2] = 0;
    hit->normal[1] = 0x10000;
}

static const StccTrackFace *
find_surface(const StccTrackSegment *segment, unsigned index, const StccTrackPoint *point) {
    for (size_t i = 0; i < segment->face_count; ++i) {
        const StccTrackFace *face = &segment->faces[i];
        StccTrackShape shape = (face->corner_count & 1u) ? STCC_FACE_TRIANGLE : STCC_FACE_QUAD;
        if (stcc_inside_track_face(&face->corners, point, shape))
            return face;
    }

    const StccTrackFace *extra = NULL;
    if (index == 281)
        extra = &special_faces[0];
    else if (index == 284 || index == 285)
        extra = &special_faces[1];
    return extra && stcc_inside_track_face(&extra->corners, point, STCC_FACE_TRIANGLE) ? extra
                                                                                       : NULL;
}

/* Probe the last segment first, then alternate behind and ahead. The
 * search stops where both directions meet, before the antipodal segment.
 * A complete miss keeps the index of the last segment actually tested. */
static const StccTrackSegment *
locate_segment(const StccTrackSegment *segments, const StccTrackPoint *point, uint32_t *index) {
    unsigned ahead = *index, behind = *index;

    if (stcc_inside_track_face(&segments[ahead].corners, point, STCC_SEGMENT_QUAD))
        return &segments[ahead];

    for (unsigned distance = 1; distance < STCC_COURSE_SEGMENTS / 2; ++distance) {
        behind = behind ? behind - 1 : STCC_COURSE_SEGMENTS - 1;
        if (stcc_inside_track_face(&segments[behind].corners, point, STCC_SEGMENT_QUAD)) {
            *index = behind;
            return &segments[behind];
        }

        if (++ahead == STCC_COURSE_SEGMENTS)
            ahead = 0;
        if (stcc_inside_track_face(&segments[ahead].corners, point, STCC_SEGMENT_QUAD)) {
            *index = ahead;
            return &segments[ahead];
        }
    }

    *index = ahead;
    return NULL;
}

void stcc_sample_track(StccTrackContact *hit,
                       const uint32_t current[3],
                       const uint32_t previous[3],
                       uint32_t start) {
    if (!stcc_active_segments || start >= STCC_COURSE_SEGMENTS)
        stcc_fatal("Track contact requires a loaded course and a valid segment");

    hit->segment = start;
    StccTrackPoint point = stcc_project_track_point(current);
    const StccTrackSegment *segment = locate_segment(stcc_active_segments, &point, &hit->segment);
    const StccTrackFace *face =
        segment && segment->face_count ? find_surface(segment, hit->segment, &point) : NULL;
    if (!face) {
        no_plane(hit);
        return;
    }

    hit->surface = face->surface;
    hit->wall = face->wall;
    if (hit->wall) {
        stcc_hit_track_edge(hit, face, current, previous);
    } else {
        memcpy(hit->normal, face->normal, sizeof hit->normal);
        hit->depth = 0u - (stcc_q16_dot(face->normal, current) + face->offset);
    }
}
