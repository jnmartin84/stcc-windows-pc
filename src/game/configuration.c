#include "file_path.h"
#include "save_record.h"
#include "race_options.h"
#include "control_settings.h"
#include "configuration.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "asset_path.h"
#include "game_error.h"
#include "configuration_file.h"
#include "game_settings.h"
#include "race_records.h"
#include "vehicle_learning_bank.h"
#include "display.h"

/* Either Rally settings file selects the alternate exhibition music. */
bool stcc_has_rally_profile(void) {
    static const char *const names[] = {"Rally.ini", "Srally.ini"};
    for (unsigned i = 0; i < 2; ++i) {
        size_t bytes = strlen(stcc_paths.saves) + strlen(names[i]) + 2;
        char *path = malloc(bytes);
        if (!path)
            stcc_fatal("Legacy configuration path allocation failed");

        snprintf(path, bytes, "%s/%s", stcc_paths.saves, names[i]);
        FILE *file = fopen(path, "rb");
        free(path);
        if (file) {
            fclose(file);
            return true;
        }
    }
    return false;
}

void stcc_default_profile(void) {
    stcc_load_default_records();
    stcc_race_options_defaults();
    stcc_reset_controls();
    stcc_default_settings();
    stcc_default_learning_bank(&stcc_learning.primary);
}

enum { LEARNING_OFFSET = 0x2b10 };
static const size_t section_sizes[] = {STCC_RECORD_BYTES, STCC_CONTROL_BYTES, STCC_SETTINGS_BYTES};

static void transfer_section(unsigned section, uint8_t *data, size_t bytes, bool loading) {
    StccProfile file = {data, bytes, 0, loading};
    switch (section) {
    case 0:
        stcc_profile_records(&file);
        stcc_profile_options(&file);
        file.offset = LEARNING_OFFSET;
        stcc_profile_learning(&file, &stcc_learning.primary);
        break;
    case 1:
        stcc_profile_controls(&file);
        break;
    case 2:
        if (!loading)
            stcc_settings.display_mode = stcc_display.selected_mode;
        stcc_profile_settings(&file);
        break;
    }
}

#ifdef STCC_DREAMCAST
/* The VMU package supplies its own version and CRC. Use the same three
 * section layouts as STCC.DAT without the PC file framing. */
void stcc_transfer_profile(uint8_t *data, bool loading) {
    if (!loading)
        memset(data, 0, STCC_PROFILE_BYTES);
    for (unsigned section = 0; section < 3; ++section) {
        transfer_section(section, data, section_sizes[section], loading);
        data += section_sizes[section];
    }
}
#else
/* Version 1.00 stores records, controls and display settings, each with
 * its own checksum. A damaged section still supplies its available data
 * and does not prevent the game from reading later sections. */
static bool read_configuration(FILE *file) {
    uint8_t data[STCC_RECORD_BYTES], version[2];
    if (fread(version, 1, 2, file) != 2 || version[0] != 0 || version[1] != 1)
        return 0;

    int valid = 1;
    for (unsigned section = 0; section < 3; ++section) {
        uint8_t expected;
        if (fread(&expected, 1, 1, file) != 1) {
            valid = 0;
            continue;
        }

        size_t count = fread(data, 1, section_sizes[section], file);
        if (count != section_sizes[section] || stcc_byte_sum(data, count) != expected)
            valid = 0;
        if (!count)
            continue;

        transfer_section(section, data, count, true);
    }
    return valid && !ferror(file);
}

static bool write_configuration(FILE *file) {
    uint8_t data[STCC_RECORD_BYTES], version[2] = {0, 1};
    if (fwrite(version, 1, 2, file) != 2)
        return 0;

    for (unsigned section = 0; section < 3; ++section) {
        size_t bytes = section_sizes[section];
        memset(data, 0, bytes);
        transfer_section(section, data, bytes, false);
        uint8_t sum = stcc_byte_sum(data, bytes);
        if (fwrite(&sum, 1, 1, file) != 1 || fwrite(data, 1, bytes, file) != bytes)
            return 0;
    }
    return !ferror(file);
}

const char *stcc_load_profile(void) {
    char *path = stcc_resolve_path(stcc_paths.saves, "STCC.DAT");
    if (!path)
        return "Configuration path allocation failed";
    FILE *file = fopen(path, "rb");
    free(path);

    if (file) {
        bool valid = read_configuration(file);
        fclose(file);
        return valid ? NULL : "STCC.DAT is broken";
    }

    /* The PC game uses defaults on any open failure. */
    stcc_default_profile();
    return NULL;
}

bool stcc_save_profile(void) {
    char *path = stcc_resolve_path(stcc_paths.saves, "STCC.DAT");
    if (!path)
        stcc_fatal("Configuration path allocation failed");
    FILE *file = fopen(path, "wb");
    free(path);
    if (!file)
        return false;

    bool valid = write_configuration(file);
    if (fclose(file) || !valid)
        stcc_fatal("STCC.DAT write failed");
    return true;
}
#endif
