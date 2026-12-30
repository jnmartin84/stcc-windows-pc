#ifndef STCC_GAME_VEHICLE_LEARNING_H
#define STCC_GAME_VEHICLE_LEARNING_H

#include <stdbool.h>
#include <stdint.h>

enum {
    STCC_LEARNING_COURSES = 5,
    STCC_LEARNING_SECTORS = 75
};

typedef struct StccLearnedCourse {
    uint32_t offset[STCC_LEARNING_SECTORS];
    uint16_t peak[2][STCC_LEARNING_SECTORS];
    uint32_t mean[2], passes[2];
} StccLearnedCourse;

typedef struct StccLearningBank {
    StccLearnedCourse course[STCC_LEARNING_COURSES];
    /* Six words in the file have no known simulation writer. */
    uint32_t reserved, tail[STCC_LEARNING_COURSES];
} StccLearningBank;

/* Sector values follow the live bank. Lap statistics stay as they were
 * when each competitor joined, even across a rival bank reset. */
typedef struct StccLearnedDriver {
    const StccLearningBank *bank;
    unsigned course;
    uint32_t mean[2], passes[2];
} StccLearnedDriver;

typedef struct StccLearning {
    StccLearningBank primary, rival;
    StccLearnedDriver driver[8];
    char *last_import;
} StccLearning;

extern StccLearning stcc_learning;

struct StccVehicleBody;
void stcc_reset_learning(void);
void stcc_default_learning_bank(StccLearningBank *bank);
void stcc_init_learned_driver(unsigned participant, unsigned course);
unsigned stcc_learning_course(void);
uint32_t stcc_learned_lane(const StccLearnedDriver *driver, unsigned sector);
void stcc_begin_learning(void);
void stcc_learn_driving_line(const struct StccVehicleBody *body, const uint32_t direction[3]);
void stcc_finish_learning_lap(unsigned player);

void stcc_manage_learning_files(void);
void stcc_load_learning_file(void);
void stcc_save_learning_file(void);
bool stcc_import_rival(void);

#endif
