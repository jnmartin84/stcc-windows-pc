#ifndef STCC_GAME_TRACK_SCENE_H
#define STCC_GAME_TRACK_SCENE_H
#include "vehicle_pose.h"

typedef struct StccTrackCenter {
    uint32_t origin[3], direction[3];
} StccTrackCenter;

typedef struct StccTrackScene {
    unsigned course;
    bool active;
    uint32_t camera_forward[3];
} StccTrackScene;

extern StccTrackScene stcc_track_scene;

/* The camera and recovery car can still use the loaded course while
 * the race controls have disabled course drawing. */
static inline unsigned stcc_active_course(void) {
    return stcc_track_scene.active && stcc_track_scene.course <= 8 ? stcc_track_scene.course : 0;
}

typedef enum StccCourseView {
    STCC_COURSE_DRIVING,
    STCC_COURSE_CINEMATIC
} StccCourseView;

/* Bit 3 in any of the four wheel contact bytes selects the alternate
 * close-up model, also used for garage and recovery shots. */
static inline StccCourseView stcc_course_view(const StccVehiclePose *car) {
    for (unsigned wheel = 0; wheel < 4; ++wheel)
        if (car->surfaces.wheel[wheel] & STCC_SURFACE_CLOSEUP)
            return STCC_COURSE_CINEMATIC;
    return STCC_COURSE_DRIVING;
}

void stcc_load_track_layout(const char *area_file, const char *center_file);
void stcc_release_track_layout(void);
const StccTrackCenter *stcc_track_center(uint32_t section);
void stcc_begin_course(unsigned course);
void stcc_draw_course(StccCourseView view);
bool stcc_track_visible(uint32_t section);
void stcc_draw_mirror(StccCourseView view);
void stcc_draw_rear_markers(void);

#endif
