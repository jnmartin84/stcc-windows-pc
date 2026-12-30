#include "game_settings.h"
#include "configuration_file.h"

StccGameSettings stcc_settings;

/* A long AI filename overlaps three words at the end of the original
 * settings section. Preserve those bytes when writing a shorter name. */
enum {
    DIALOG_RESPONSE = 15,
    CURSOR_RESULT = DIALOG_RESPONSE + 4,
};

void stcc_default_settings(void) {
    stcc_settings.display_mode = 1;
    stcc_settings.half_height = 0;
    stcc_settings.texture_quality = 1;
    stcc_settings.speed_units = 0;
    stcc_write_le32(stcc_settings.learning_name + DIALOG_RESPONSE, 4);
    stcc_settings.ghosts.manual = 0;
    for (unsigned i = 0; i < STCC_GHOST_COURSES; ++i)
        stcc_settings.ghosts.selected[i][0] = 0;
    stcc_settings.learning_name[0] = 0;
}

const char *stcc_learning_filename(void) {
    const char *name = (const char *)stcc_settings.learning_name;
    return memchr(name, 0, STCC_LEARNING_NAME_BYTES) ? name : NULL;
}

void stcc_set_learning_filename(const char *name) {
    size_t bytes = strlen(name) + 1;
    if (bytes > STCC_LEARNING_NAME_BYTES)
        bytes = STCC_LEARNING_NAME_BYTES;
    memmove(stcc_settings.learning_name, name, bytes);
}

void stcc_record_cursor_change(bool value) {
    stcc_write_le32(stcc_settings.learning_name + CURSOR_RESULT, value);
}

void stcc_profile_settings(StccProfile *file) {
    profile_u32(file, &stcc_settings.display_mode);
    profile_u32(file, &stcc_settings.half_height);
    profile_u32(file, &stcc_settings.texture_quality);
    profile_u32(file, &stcc_settings.speed_units);
    profile_u32(file, &stcc_settings.ghosts.manual);
    profile_bytes(file, stcc_settings.ghosts.selected, sizeof stcc_settings.ghosts.selected);
    profile_bytes(file, stcc_settings.learning_name, STCC_LEARNING_NAME_BYTES);
}
