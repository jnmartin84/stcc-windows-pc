#include "vehicle_learning_bank.h"

#include "save_record.h"

/* STCC.DAT and AICAR files share the same 3,104-byte record. All five
 * lanes are contiguous, followed by each course's two speed profiles. */
void stcc_profile_learning(StccProfile *file, StccLearningBank *bank) {
    for (unsigned c = 0; c < STCC_LEARNING_COURSES; ++c)
        for (unsigned i = 0; i < STCC_LEARNING_SECTORS; ++i)
            profile_u32(file, &bank->course[c].offset[i]);

    for (unsigned c = 0; c < STCC_LEARNING_COURSES; ++c) {
        StccLearnedCourse *course = &bank->course[c];
        for (unsigned lap = 0; lap < 2; ++lap)
            for (unsigned i = 0; i < STCC_LEARNING_SECTORS; ++i)
                profile_u16(file, &course->peak[lap][i]);
        for (unsigned lap = 0; lap < 2; ++lap)
            profile_u32(file, &course->mean[lap]);
    }

    profile_u32(file, &bank->reserved);
    for (unsigned c = 0; c < STCC_LEARNING_COURSES; ++c)
        for (unsigned lap = 0; lap < 2; ++lap)
            profile_u32(file, &bank->course[c].passes[lap]);
    for (unsigned c = 0; c < STCC_LEARNING_COURSES; ++c)
        profile_u32(file, &bank->tail[c]);
}

bool stcc_read_learning_bank(FILE *file, StccLearningBank *bank, size_t *read_bytes) {
    if (!stcc_validate_save(file, STCC_SAVE_LEARNING))
        return false;

    /* A short but valid read changes the prefix even on a rejected import. */
    uint8_t bytes[STCC_LEARNING_BANK_BYTES];
    size_t count = fread(bytes, 1, sizeof bytes, file);
    StccProfile record = {bytes, count, 0, true};
    stcc_profile_learning(&record, bank);
    if (read_bytes)
        *read_bytes = count;
    return true;
}

bool stcc_write_learning_bank(FILE *file, StccLearningBank *bank) {
    uint8_t header[STCC_SAVE_HEADER], bytes[STCC_LEARNING_BANK_BYTES];
    StccProfile record = {bytes, sizeof bytes, 0, false};
    stcc_profile_learning(&record, bank);
    stcc_save_header(header, STCC_SAVE_LEARNING, 0, bytes, sizeof bytes);

    /* Attempt the payload write even if the header write fails. */
    size_t written = fwrite(header, 1, sizeof header, file);
    return fwrite(bytes, 1, sizeof bytes, file) == sizeof bytes && written == sizeof header;
}
