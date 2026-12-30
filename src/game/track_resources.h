#ifndef STCC_GAME_TRACK_RESOURCES_H
#define STCC_GAME_TRACK_RESOURCES_H
#include <stddef.h>
#include <stdint.h>
#include "track_geometry.h"
/* Runtime geometry uses native pointers. The 24/36-byte file records are
 * decoded explicitly and are never cast to this host layout. */
typedef struct StccTrackSegment {
    StccTrackCorners corners;
    size_t face_count;
    const StccTrackFace *faces;
} StccTrackSegment;

/* Course loading stages the geometry. The race activates exactly one
 * validated lap of segments when it begins. */
extern const StccTrackSegment *stcc_active_segments;
void stcc_load_collision(const char *name);
void stcc_start_collision(void);
void stcc_release_collision(void);

#endif
