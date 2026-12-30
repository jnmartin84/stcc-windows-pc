#include "vehicle_learning.h"

#include "game_error.h"
#include "math3d.h"
#include "matrix.h"
#include "race_options.h"
#include "session_control.h"
#include "simulation_math.h"
#include "track_guide.h"
#include "track_scene.h"
#include "vehicle_body.h"
#include <stdlib.h>
#include <string.h>

typedef struct LearningSample {
    uint32_t count, offset, peak;
} LearningSample;

StccLearning stcc_learning;
static LearningSample samples[STCC_COURSE_SEGMENTS];
static unsigned lap;

_Static_assert(STCC_COURSE_SEGMENTS == STCC_LEARNING_SECTORS * 4,
               "Four track sections form each learned sector");

void stcc_reset_learning(void) {
    free(stcc_learning.last_import);
    memset(&stcc_learning, 0, sizeof stcc_learning);
    memset(samples, 0, sizeof samples);
    lap = 0;
}

void stcc_default_learning_bank(StccLearningBank *bank) {
    memset(bank, 0, sizeof *bank);
    for (unsigned i = 0; i < STCC_LEARNING_COURSES; ++i)
        bank->course[i].passes[0] = bank->course[i].passes[1] = 1;
}

unsigned stcc_learning_course(void) {
    static const uint8_t courses[] = {0, 0, 1, 2, 0, 1, 2, 3, 4};
    unsigned track = stcc_active_course();
    if (track >= sizeof courses / sizeof *courses)
        stcc_fatal("Invalid track for AI learning");
    return courses[track];
}

void stcc_init_learned_driver(unsigned participant, unsigned course) {
    if (participant >= 8 || course >= STCC_LEARNING_COURSES)
        stcc_fatal("Invalid driver or course for AI learning");

    StccLearnedDriver *driver = &stcc_learning.driver[participant];
    driver->bank = participant ? &stcc_learning.rival : &stcc_learning.primary;
    driver->course = course;
    const StccLearnedCourse *line = &driver->bank->course[course];
    memcpy(driver->mean, line->mean, sizeof driver->mean);
    memcpy(driver->passes, line->passes, sizeof driver->passes);
}

uint32_t stcc_learned_lane(const StccLearnedDriver *driver, unsigned sector) {
    /* The AI looks one sector ahead in the file's contiguous offset table.
     * The last entry of the last course runs into two 16-bit speed samples. */
    const StccLearnedCourse *lines = driver->bank->course;
    if (sector + 1 < STCC_LEARNING_SECTORS)
        return lines[driver->course].offset[sector + 1];
    if (driver->course + 1 < STCC_LEARNING_COURSES)
        return lines[driver->course + 1].offset[0];
    return lines[0].peak[0][0] | ((uint32_t)lines[0].peak[0][1] << 16);
}

void stcc_begin_learning(void) {
    stcc_init_learned_driver(0, stcc_learning_course());
    memset(samples, 0, sizeof samples);
    lap = 0;
}

void stcc_learn_driving_line(const StccVehicleBody *body, const uint32_t direction[3]) {
    const StccVehiclePose *car = &body->pose;
    if (body->role != STCC_BODY_PLAYER)
        stcc_fatal("Missing car or course direction for AI learning");

    uint32_t heading[3];
    stcc_heading_vector(heading, car->rotation[1]);
    if (stcc_i32(stcc_q16_dot(direction, heading)) < 0 || car->section >= STCC_COURSE_SEGMENTS)
        return;

    LearningSample *sample = &samples[car->section];
    if (sample->count >= 3000)
        return;
    const StccTrackCameraLine *line = stcc_track_camera_line(car->section);
    if (!line)
        stcc_fatal("Missing track line for AI learning");

    uint32_t lateral = stcc_q16_mul(line->direction[1], car->position[0] - line->center[0]) -
                       stcc_q16_mul(line->direction[0], car->position[2] - line->center[1]);
    uint32_t sum = stcc_q16_mul(sample->offset, sample->count << 16) + lateral;
    ++sample->count;
    sample->offset = stcc_q16_quotient(sum, sample->count << 16);

    uint32_t speed = body->motion.player.forward_speed;
    if (stcc_options.boost == 1)
        speed = stcc_q16_mul(speed, 0xf5c2);
    if (stcc_i32(speed) > stcc_i32(sample->peak))
        sample->peak = speed;
}

static uint32_t sector_average(uint32_t previous, uint32_t sum, uint32_t passes) {
    uint32_t numerator = stcc_q16_mul(previous, passes << 16) + stcc_sar32(sum, 2);
    return stcc_q16_ratio(numerator, (passes + 1u) << 16);
}

static uint32_t capped_passes(uint32_t passes) {
    return stcc_i32(passes) >= 600 ? 600 : passes;
}

void stcc_finish_learning_lap(unsigned player) {
    if (stcc_replaying())
        return;
    if (player >= 2)
        stcc_fatal("Invalid player for AI learning");

    StccLearningBank *bank = player ? &stcc_learning.rival : &stcc_learning.primary;
    StccLearnedCourse *course = &bank->course[stcc_learning_course()];
    uint32_t passes = capped_passes(course->passes[lap]);
    uint32_t combined = capped_passes(course->passes[0] + course->passes[1]);
    uint32_t total = 0;

    /* Lane position averages all laps. Speed has separate first-lap
     * and subsequent-lap histories, stored with eight fractional bits. */
    for (unsigned i = 0; i < STCC_LEARNING_SECTORS; ++i) {
        uint32_t offset = 0, peak = 0;
        for (unsigned j = 0; j < 4; ++j) {
            offset += samples[i * 4 + j].offset;
            peak += samples[i * 4 + j].peak;
        }

        course->offset[i] = sector_average(course->offset[i], offset, combined);
        uint32_t previous = stcc_extend16(course->peak[lap][i]) << 8;
        uint32_t average = sector_average(previous, peak, passes);
        course->peak[lap][i] = (uint16_t)stcc_sar32(average, 8);
        total += stcc_extend16(course->peak[lap][i]);
    }

    course->mean[lap] = stcc_scale_float(total, 1.0f / STCC_LEARNING_SECTORS) << 8;
    course->passes[lap] = capped_passes(course->passes[lap] + 1);
    lap = 1;
    memset(samples, 0, sizeof samples);
}
