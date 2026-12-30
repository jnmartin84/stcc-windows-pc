#ifndef STCC_GAME_TRACK_GUIDE_H
#define STCC_GAME_TRACK_GUIDE_H

#include "track_geometry.h"
#include <stdbool.h>
#include <stdint.h>

enum {
    STCC_AUDIENCE_STRIDE = 5,
    STCC_TRACK_AUDIENCE_SECTORS = STCC_COURSE_SEGMENTS / STCC_AUDIENCE_STRIDE
};

typedef struct StccTrackCameraLine {
    uint32_t center[2], direction[2];
} StccTrackCameraLine;

typedef struct StccTrackGuideLine {
    uint32_t left_origin[2], left_normal[2], right_origin[2], right_normal[2];
    StccTrackCameraLine path;
} StccTrackGuideLine;

typedef struct StccTrackAudienceSector {
    uint32_t position[3], flags;
} StccTrackAudienceSector;

typedef struct StccOpponentProfile {
    uint32_t curve_factor, base_speed;
    const uint32_t *lane;
} StccOpponentProfile;

typedef struct StccTrackGuide {
    StccTrackGuideLine lines[STCC_COURSE_SEGMENTS];
    StccTrackAudienceSector audience[STCC_TRACK_AUDIENCE_SECTORS];
    StccOpponentProfile opponents[8];
    uint32_t lanes[2][STCC_COURSE_SEGMENTS / 4];
    bool active;
} StccTrackGuide;

/* A pylon challenge replaces the racing lines with marker placements. */
extern StccTrackGuide *stcc_track_guide;

void stcc_load_track_guide(unsigned course);
void stcc_load_pylons(unsigned course);
void stcc_release_track_guide(void);
const StccTrackAudienceSector *stcc_track_audience(void);
const StccTrackCameraLine *stcc_track_camera_line(unsigned section);

#endif
