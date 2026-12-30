#include "track_math.h"
#include "fixed_point.h"
#include "track_geometry.h"
#include "game_error.h"
#include <stdbool.h>
#include "math3d.h"

static int side(const uint32_t a[2], const uint32_t b[2]) {
    const uint32_t cross = stcc_cross_high(a, b);
    return !cross ? 0 : stcc_i32(cross) < 0 ? -1 : 1;
}

/* A boundary with more than four corners uses the halfwords that
 * follow the corners in the track file, normally the three plane words. */
static uint32_t boundary_coordinate(const StccTrackFace *face, unsigned vertex, unsigned axis) {
    int32_t coordinate;
    if (vertex < 4)
        coordinate = face->corners.xz[vertex][axis];
    else
        coordinate = stcc_i16((uint16_t)(face->normal[vertex - 4] >> (axis * 16)));
    return stcc_q16_mul((uint32_t)coordinate << 8, 0x6aaaa);
}

static bool crosses_edge(const uint32_t a[2],
                         const uint32_t b[2],
                         const uint32_t current[3],
                         const uint32_t previous[3],
                         const uint32_t delta[2]) {
    uint32_t to_a[2] = {a[0] - previous[0], a[1] - previous[2]};
    uint32_t to_b[2] = {b[0] - previous[0], b[1] - previous[2]};
    if (side(delta, to_b) * side(to_a, delta) < 0)
        return false;

    uint32_t edge[2] = {b[0] - a[0], b[1] - a[1]};
    uint32_t from_a[2] = {current[0] - a[0], current[2] - a[1]};
    uint32_t previous_from_a[2] = {0u - to_a[0], 0u - to_a[1]};
    return side(edge, from_a) * side(previous_from_a, edge) >= 0;
}

void stcc_hit_track_edge(StccTrackContact *contact,
                         const StccTrackFace *face,
                         const uint32_t current[3],
                         const uint32_t previous[3]) {
    unsigned count = face->corner_count;
    if (!count)
        stcc_fatal("Track boundary has no corners");

    uint32_t points[7][2];
    for (unsigned i = 0; i < count; ++i) {
        points[i][0] = boundary_coordinate(face, i, 0);
        points[i][1] = boundary_coordinate(face, i, 1);
    }

    /* The nearest crossed edge takes precedence over all the others.
     * Keep the first edge at equal distance. */
    uint32_t delta[2] = {current[0] - previous[0], current[2] - previous[2]};
    unsigned skip = face->skipped_edges;
    StccEdgePlane best = {.distance = INT32_MAX};
    bool crossed = false;
    for (unsigned i = 0; i < count; ++i, skip >>= 1) {
        if (skip & 1u)
            continue;

        const uint32_t *a = points[i], *b = points[i + 1 == count ? 0 : i + 1];
        bool crosses = crosses_edge(a, b, current, previous, delta);
        if (crossed && !crosses)
            continue;

        StccEdgePlane candidate = stcc_edge_plane(a, b, previous);
        if ((crosses && !crossed) || stcc_i32(candidate.distance) < stcc_i32(best.distance)) {
            best = candidate;
            crossed = crosses;
        }
    }

    uint32_t depth =
        stcc_q16_mul(best.x, current[0]) + stcc_q16_mul(best.z, current[2]) + best.offset;
    bool behind = stcc_i32(depth) < 0;
    contact->normal[0] = behind ? best.x : 0u - best.x;
    contact->normal[1] = 0;
    contact->normal[2] = behind ? best.z : 0u - best.z;
    contact->depth = stcc_abs32(depth);
}
