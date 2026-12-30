#ifndef STCC_GAME_VEHICLE_LEARNING_BANK_H
#define STCC_GAME_VEHICLE_LEARNING_BANK_H

#include "configuration_file.h"
#include "vehicle_learning.h"
#include <stdio.h>

enum {
    STCC_LEARNING_BANK_BYTES = 3104
};

void stcc_profile_learning(StccProfile *file, StccLearningBank *bank);
bool stcc_read_learning_bank(FILE *file, StccLearningBank *bank, size_t *read_bytes);
bool stcc_write_learning_bank(FILE *file, StccLearningBank *bank);

#endif
