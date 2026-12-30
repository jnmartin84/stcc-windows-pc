#ifndef STCC_GAME_COURSE_CONFIGURATION_H
#define STCC_GAME_COURSE_CONFIGURATION_H
#include <stdint.h>
#include <stdbool.h>

enum {
    STCC_QUALIFYING_START = 28,
    STCC_ENDURANCE_LAPS = 20
};

typedef struct StccCourseStage {
    uint16_t course, start, laps;

    union {
        uint16_t by_difficulty[4][5];
        uint16_t endurance[STCC_ENDURANCE_LAPS];
    };
} StccCourseStage;

typedef enum StccCourseFamily {
    STCC_COURSES_NORMAL,
    STCC_COURSES_ALTERNATE,
    STCC_COURSES_SPECIAL,
    STCC_COURSES_TRIAL,
    STCC_COURSES_ENDURANCE
} StccCourseFamily;

typedef struct StccCourseSchedule {
    const StccCourseStage *stages;
    unsigned count;
    const uint8_t *music;
    unsigned pylon_stage;
    bool changing;
} StccCourseSchedule;

/* The active schedule survives restoring a saved replay. */
extern StccCourseSchedule stcc_schedule;

const StccCourseStage *
stcc_select_courses(StccCourseFamily family, unsigned layout, unsigned first);
const StccCourseStage *stcc_course_stage(unsigned index);
void stcc_select_music(unsigned choice);
uint32_t stcc_course_music(unsigned index);
void stcc_configure_timing(const StccCourseStage *stage);

#endif
