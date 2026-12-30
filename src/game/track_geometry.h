#ifndef STCC_GAME_TRACK_GEOMETRY_H
#define STCC_GAME_TRACK_GEOMETRY_H
#include "wheel_surface.h"
#include <stdbool.h>
#include <stdint.h>

typedef struct StccPathPoint {
    uint32_t x, z;
} StccPathPoint;

typedef struct StccTrackCorners {
    int16_t xz[4][2];
} StccTrackCorners;

typedef struct StccTrackFace {
    StccTrackCorners corners;
    uint32_t normal[3], offset;
    uint8_t corner_count, skipped_edges, surface;
    bool wall;
} StccTrackFace;

typedef struct StccTrackContact {
    uint8_t surface;
    bool wall;
    uint32_t segment, depth;
    uint32_t normal[3];
} StccTrackContact;

enum {
    STCC_COURSE_SEGMENTS = 300
};

/* A miss still supplies a segment and a level normal. */
void stcc_sample_track(StccTrackContact *contact,
                       const uint32_t current[3],
                       const uint32_t previous[3],
                       uint32_t segment);
void stcc_hit_track_edge(StccTrackContact *contact,
                         const StccTrackFace *face,
                         const uint32_t current[3],
                         const uint32_t previous[3]);

#endif
