#include "course_configuration.h"
#include "game_error.h"

/* Each row starts with the opening clock, then the extra time for entering
 * each subsequent lap. The finish line never grants another bonus. */
static const StccCourseStage normal[3][4] = {
    {
        {1,
         STCC_QUALIFYING_START,
         2,
         .by_difficulty = {{1440, 630}, {1440, 540}, {1350, 510}, {1350, 450}}},
        {2, 17, 2, .by_difficulty = {{960, 750}, {960, 690}, {960, 660}, {960, 540}}},
        {3, 13, 2, .by_difficulty = {{1200, 840}, {1200, 750}, {1140, 720}, {1140, 720}}},
        {7, 16, 2, .by_difficulty = {{1200, 1050}, {1050, 1050}, {1050, 960}, {960, 960}}},
    },
    {
        {1,
         STCC_QUALIFYING_START,
         3,
         .by_difficulty = {{1350, 750, 690}, {1350, 690, 690}, {1200, 690, 630}, {1200, 630, 570}}},
        {2,
         17,
         3,
         .by_difficulty = {{990, 960, 900}, {990, 900, 840}, {990, 840, 840}, {990, 840, 750}}},
        {3,
         13,
         3,
         .by_difficulty = {{1200, 960, 900}, {1200, 900, 840}, {1110, 930, 840}, {1110, 900, 750}}},
        {7,
         16,
         3,
         .by_difficulty =
             {{1200, 1050, 900}, {1050, 1050, 900}, {1050, 1050, 900}, {1050, 900, 900}}},
    },
    {
        {1,
         STCC_QUALIFYING_START,
         5,
         .by_difficulty = {{1440, 720, 720, 720, 900},
                           {1440, 720, 720, 720, 720},
                           {1200, 720, 720, 720, 600},
                           {1200, 690, 690, 690, 480}}},
        {2,
         17,
         5,
         .by_difficulty = {{1290, 930, 930, 930, 1080},
                           {1290, 900, 900, 900, 900},
                           {1140, 900, 900, 900, 900},
                           {1020, 900, 900, 900, 900}}},
        {3,
         13,
         5,
         .by_difficulty = {{1080, 930, 900, 900, 930},
                           {1080, 930, 900, 900, 780},
                           {990, 930, 900, 900, 780},
                           {990, 900, 870, 870, 750}}},
        {7,
         16,
         5,
         .by_difficulty = {{1200, 960, 960, 900, 900},
                           {1200, 960, 960, 900, 750},
                           {1050, 960, 960, 900, 900},
                           {1050, 960, 960, 900, 900}}},
    },
};

static const StccCourseStage alternate[3][4] = {
    {
        {4,
         STCC_QUALIFYING_START,
         2,
         .by_difficulty = {{1560, 630}, {1560, 540}, {1470, 510}, {1470, 450}}},
        {5, 17, 2, .by_difficulty = {{1080, 750}, {1080, 690}, {1080, 660}, {1080, 540}}},
        {6, 13, 2, .by_difficulty = {{1260, 840}, {1260, 750}, {1200, 720}, {1200, 720}}},
        {7, 16, 2, .by_difficulty = {{1320, 1050}, {1170, 1050}, {1170, 960}, {1020, 960}}},
    },
    {
        {4,
         STCC_QUALIFYING_START,
         3,
         .by_difficulty = {{1440, 750, 690}, {1440, 690, 690}, {1290, 690, 630}, {1290, 630, 570}}},
        {5,
         17,
         3,
         .by_difficulty = {{1050, 960, 900}, {1050, 900, 840}, {1050, 840, 840}, {1050, 840, 750}}},
        {6,
         13,
         3,
         .by_difficulty =
             {{1350, 1020, 900}, {1350, 960, 840}, {1260, 990, 840}, {1260, 990, 750}}},
        {7,
         16,
         3,
         .by_difficulty =
             {{1320, 1050, 960}, {1170, 1050, 960}, {1170, 1050, 960}, {1170, 1050, 900}}},
    },
    {
        {4,
         STCC_QUALIFYING_START,
         5,
         .by_difficulty = {{1500, 720, 720, 720, 900},
                           {1500, 720, 720, 720, 720},
                           {1260, 720, 720, 720, 720},
                           {1260, 690, 690, 690, 510}}},
        {5,
         17,
         5,
         .by_difficulty = {{1350, 930, 930, 930, 1050},
                           {1350, 900, 900, 900, 900},
                           {1200, 900, 900, 900, 900},
                           {1080, 900, 900, 900, 900}}},
        {6,
         13,
         5,
         .by_difficulty = {{1140, 990, 990, 990, 990},
                           {1140, 990, 990, 990, 840},
                           {1050, 990, 990, 990, 990},
                           {1050, 990, 990, 990, 900}}},
        {7,
         16,
         5,
         .by_difficulty = {{1200, 960, 960, 960, 960},
                           {1200, 960, 960, 960, 960},
                           {1200, 960, 960, 930, 930},
                           {1200, 960, 960, 930, 870}}},
    },
};

static const StccCourseStage special[3][1] = {
    {
        {8, 0, 2, .by_difficulty = {{1650, 1500}, {1650, 1350}, {1350, 1350}, {1350, 1200}}},
    },
    {
        {8,
         0,
         3,
         .by_difficulty =
             {{1650, 1260, 1260}, {1590, 1260, 1200}, {1590, 1200, 1200}, {1500, 1170, 1170}}},
    },
    {
        {8,
         0,
         5,
         .by_difficulty = {{1650, 1350, 1350, 1350, 1200},
                           {1650, 1260, 1260, 1260, 1050},
                           {1500, 1260, 1260, 1260, 1200},
                           {1500, 1200, 1200, 1200, 1200}}},
    },
};

static const StccCourseStage trial_courses[5] = {
    {.course = 1, .start = STCC_QUALIFYING_START},
    {.course = 2, .start = 17},
    {.course = 3, .start = 13},
    {.course = 7, .start = 16},
    {8, 0, 2, .by_difficulty = {{1800, 1500}, {1800, 1500}, {1800, 1500}, {1800, 1500}}},
};

static const StccCourseStage endurance_courses[5] = {
    {1, STCC_QUALIFYING_START, 20, .endurance = {2550, 810, 810, 810, 810, 720, 720,
                                                 720,  720, 720, 720, 720, 720, 720,
                                                 720,  510, 510, 510, 510, 510}},
    {2, 17, 20, .endurance = {2700, 1050, 1050, 1050, 1050, 960, 960, 960, 960, 960,
                              930,  930,  930,  930,  930,  780, 780, 780, 780, 780}},
    {3, 13, 20, .endurance = {2850, 1050, 1050, 1050, 1050, 1020, 1020, 1020, 1020, 1020,
                              1020, 1020, 1020, 1020, 1020, 870,  870,  870,  870,  750}},
    {7, 16, 20, .endurance = {2850, 1050, 1050, 1050, 1050, 1020, 1020, 1020, 1020, 1020,
                              1020, 1020, 1020, 1020, 1020, 870,  870,  870,  870,  750}},
    {8, 21, 2, .by_difficulty = {{1950, 1650}, {1950, 1650}, {1950, 1650}, {1950, 1650}}},
};

StccCourseSchedule stcc_schedule;

const StccCourseStage *
stcc_select_courses(StccCourseFamily family, unsigned layout, unsigned first) {
    const StccCourseStage *stages;
    unsigned count;

    if (layout > 3)
        stcc_fatal("Invalid race layout");

    /* The last two layout choices both use the five-lap schedule. */
    if (layout == 3)
        layout = 2;

    switch (family) {
    case STCC_COURSES_NORMAL:
        stages = normal[layout];
        count = 4;
        break;
    case STCC_COURSES_ALTERNATE:
        stages = alternate[layout];
        count = 4;
        break;
    case STCC_COURSES_SPECIAL:
        stages = special[layout];
        count = 1;
        break;
    case STCC_COURSES_TRIAL:
        stages = trial_courses;
        count = 5;
        break;
    case STCC_COURSES_ENDURANCE:
        stages = endurance_courses;
        count = 5;
        break;
    default:
        stcc_fatal("Invalid course order");
    }

    if (first >= count)
        stcc_fatal("Starting course is outside the selected order");

    stcc_schedule.stages = stages + first;
    stcc_schedule.count = count - first;
    return stcc_schedule.stages;
}

const StccCourseStage *stcc_course_stage(unsigned index) {
    if (index >= stcc_schedule.count)
        stcc_fatal("Race index exceeds the current course order");
    return &stcc_schedule.stages[index];
}

static const uint8_t sound_tracks[5][5] = {{35, 37, 36, 43, 124},
                                           {42, 38, 40, 39, 124},
                                           {41, 47, 44, 43, 124},
                                           {34, 34, 34, 34, 34},
                                           {35, 37, 36, 43, 34}};

void stcc_select_music(unsigned choice) {
    if (choice < 1 || choice > 5)
        stcc_fatal("Race music selection is outside its five choices");
    stcc_schedule.music = sound_tracks[choice - 1];
}

uint32_t stcc_course_music(unsigned index) {
    if (!stcc_schedule.music || index >= 5)
        stcc_fatal("Missing music for this course");
    return stcc_schedule.music[index];
}
