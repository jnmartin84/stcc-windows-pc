#include "session_control.h"
#include "race_options.h"
#include "motion_resource.h"
#include "scene_playback.h"
#include "sound_events.h"
#include "race_resources.h"
#include "track_guide.h"
#include "timer.h"
#include "game_error.h"
#include "model_owners.h"
#include "track_resources.h"
#include "track_scene.h"
#ifdef STCC_DREAMCAST
#include "dreamcast/gfx/dc_model_bank.h"
#include <stdio.h>
#endif
#include <stdlib.h>
#include <string.h>

/* Qualifying shares the first circuit. Reversed layouts share their
 * forward circuit's files. The two final layouts have their own files. */
static unsigned circuit_for_stage(uint32_t stage) {
    static const uint8_t circuits[] = {0, 1, 2, 3, 1, 2, 3, 4};
    return stage < sizeof circuits ? circuits[stage] : 5;
}

void stcc_release_race_resources(void) {
    stcc_release_track_layout();
    stcc_release_collision();
    stcc_release_track_guide();
    stcc_release_recording();
    stcc_release_motion();
    stcc_track_scene = (StccTrackScene){0};
}

static void scene_load(const StccCourseFiles *files, unsigned model, unsigned pair) {
    stcc_load_course_models(files, model, pair);
    stcc_load_track_layout(files->area, files->center);
    stcc_load_collision(files->collision);
}

static void load_course_scene(uint32_t course, uint32_t model, uint32_t pair) {
    if (course >= STCC_COURSE_FILES || model >= STCC_STAGE_VARIANTS ||
        pair >= STCC_STAGE_PALETTES) {
        stcc_fatal("Track selection exceeds the native resource table");
    }
#ifdef STCC_DREAMCAST
    char filename[48];
    snprintf(filename,
             sizeof filename,
             "course-%u-%u-%u.sttb",
             (unsigned)course,
             (unsigned)model,
             (unsigned)pair);
    stcc_dc_open_model_bank(filename);
#endif
    scene_load(&stcc_courses[course], model, pair);
}

static void load_special_scene(void) {
#ifdef STCC_DREAMCAST
    stcc_dc_open_model_bank("special.sttb");
#endif
    scene_load(&stcc_special_course, 0, 0);
}

void stcc_load_race_resources(uint32_t stage) {
    static const char *const pit_files[] = {
        "PITDT0.DAT", "PITDT0.DAT", "PITDT1.DAT", "PITDT2.DAT", "PITDT2.DAT", NULL};
    unsigned course = circuit_for_stage(stage);
    stcc_hold_frame();
    if (!stcc_session.championship_ending) {
        stcc_reset_sounds();
        stcc_load_track_guide(course);
    }

    if (!stage) {
        stcc_load_garage_recording();
    } else if (stcc_session.interactive && pit_files[course]) {
        stcc_load_pit(pit_files[course]);
        if (stcc_options.game_mode != STCC_MODE_PYLON_CHALLENGE)
            stcc_load_motion(STCC_MOTION_PIT);
    } else {
        stcc_release_recording();
    }

    if (stcc_session.paired_active) {
        load_course_scene(course, 2, 0);
    } else if (stcc_options.game_mode == STCC_MODE_MIRROR_CHALLENGE) {
        load_special_scene();
    } else if (!stcc_session.championship_ending) {
        unsigned variant = stcc_session.race_modifier ? 1 : 0;
        load_course_scene(course, variant, variant);
    }
}
