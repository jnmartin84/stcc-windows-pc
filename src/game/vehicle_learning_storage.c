#include "asset_path.h"
#include "session_control.h"
#include "game_settings.h"
#include "race_records.h"
#include "vehicle_learning_bank.h"
#include "file_path.h"
#include "platform.h"
#include "startup.h"
#include "frontend.h"
#include "display.h"
#include "game_error.h"
#include "save_browser.h"
#include <stdlib.h>
#include <string.h>

static const char *active_file_name(void) {
    const char *name = stcc_learning_filename();
    if (!stcc_paths.saves || !name || !stcc_valid_filename(name))
        stcc_fatal("Invalid AI filename");
    return name;
}

void stcc_load_learning_file(void) {
    if (stcc_progression.pc_progress < 2)
        return;

    const char *name = active_file_name();
    char *directory = stcc_prepare_save_directory(STCC_SAVE_LEARNING);
    if (!directory)
        return;
    if (!*name) {
        free(directory);
        stcc_set_learning_filename("AICAR00.DAT");
        stcc_default_learning_bank(&stcc_learning.primary);
        return;
    }

    char *path = stcc_resolve_path(directory, name);
    free(directory);
    FILE *file = path ? fopen(path, "rb") : NULL;
    free(path);
    if (!file)
        return;

    if (!stcc_read_learning_bank(file, &stcc_learning.primary, NULL)) {
        stcc_show_message("Error", "AI file is broken.");
        stcc_default_learning_bank(&stcc_learning.primary);
    }
    fclose(file);
}

void stcc_save_learning_file(void) {
    if (stcc_progression.pc_progress < 2)
        return;

    const char *name = active_file_name();
    char *directory = stcc_prepare_save_directory(STCC_SAVE_LEARNING);
    if (!directory)
        return;

    FILE *file = NULL;
    if (!*name) {
        /* The automatic writer falls back to slot zero when all are in use. */
        StccSaveSlot slot = stcc_create_numbered_save(STCC_SAVE_LEARNING, directory);
        file = slot.reserved;
        if (file)
            stcc_set_learning_filename(stcc_file_name(slot.path));
        else {
            name = "AICAR00.DAT";
            stcc_set_learning_filename(name);
        }
        free(slot.path);
    }

    if (!file) {
        char *path = stcc_resolve_path(directory, name);
        file = path ? fopen(path, "wb") : NULL;
        free(path);
    }
    free(directory);
    if (file) {
        (void)stcc_write_learning_bank(file, &stcc_learning.primary);
        fclose(file);
    }
}

static bool is_own_recording(const char *selected) {
    const char *name = stcc_learning_filename();
    if (!name || !stcc_valid_filename(name))
        return false;

    char *directory = stcc_resolve_path(stcc_paths.saves, "AIFILE");
    char *path = stcc_resolve_path(directory, name);
    free(directory);

    char *absolute = path ? stcc_platform_absolute_path(path) : NULL;
    free(path);
    bool own = absolute && stcc_ascii_equal(selected, absolute);
    free(absolute);
    return own;
}

static const char *import_rival_file(const char *selected) {
    char *absolute = selected ? stcc_platform_absolute_path(selected) : NULL;
    if (!absolute)
        return "Cannot open AI file.";

    free(stcc_learning.last_import);
    stcc_learning.last_import = absolute;
    FILE *file = fopen(absolute, "rb");
    if (!file)
        return "Cannot open AI file.";

    size_t bytes = 0;
    bool valid = stcc_read_learning_bank(file, &stcc_learning.rival, &bytes);
    fclose(file);
    if (!valid || bytes != STCC_LEARNING_BANK_BYTES)
        return "AI file is broken.";

    stcc_session.rival_is_own = is_own_recording(absolute);
    return NULL;
}

bool stcc_import_rival(void) {
    char *selected = NULL;
    char *directory = NULL;
    const char *initial = stcc_learning.last_import;
    if (!initial) {
        directory = stcc_resolve_path(stcc_paths.saves, "AIFILE");
        initial = directory ? directory : stcc_paths.saves;
    }

    stcc_set_dialog_focus(true);
    stcc_load_pause_background();
    stcc_enter_menu_display();
    int choice = stcc_platform_choose_file("AI Data (*.DAT)", initial, ".DAT", &selected);
    free(directory);
    stcc_leave_menu_display();
    stcc_set_dialog_focus(false);

    if (choice <= 0) {
        free(selected);
        if (choice < 0)
            stcc_fatal(stcc_platform_error());
        return false;
    }

    const char *error = import_rival_file(selected);
    free(selected);
    if (error)
        stcc_show_message("Error", error);
    return !error;
}

/* Changes in the manager are immediate. Switching files saves the
 * previous bank before loading the selected bank. */
void stcc_manage_learning_files(void) {
    enum {
        AI_SELECT_FILE,
        AI_NEW_FILE,
        AI_IMPORT_FILE,
        AI_EXPORT_FILE,
        AI_DELETE_FILE,
        AI_ACCEPT,
        AI_CANCEL
    };

    const char *actions[] = {
        "Select", "New", "Upload Data", "Download Data", "Delete", "OK", "Cancel"};
    char selected[STCC_LEARNING_NAME_BYTES];
    char *directory = stcc_prepare_save_directory(STCC_SAVE_LEARNING);
    if (!directory)
        return;
    const char *current = stcc_learning_filename();
    if (!current) {
        free(directory);
        stcc_fatal("Unterminated AI filename");
    }

    memcpy(selected, current, sizeof selected);
    for (;;) {
        int action = stcc_platform_choice(
            "AI File", selected[0] ? selected : "AI File", actions, 7, AI_ACCEPT, AI_CANCEL);
        if (action < 0) {
            free(directory);
            stcc_fatal(stcc_platform_error());
        }
        if (action == AI_CANCEL)
            break;
        if (action == AI_ACCEPT) {
            stcc_save_learning_file();
            stcc_set_learning_filename(selected);
            stcc_load_learning_file();
            break;
        }
        if (action == AI_NEW_FILE) {
            StccSaveSlot slot = stcc_create_numbered_save(STCC_SAVE_LEARNING, directory);
            FILE *file = slot.reserved;
            StccLearningBank bank;
            if (file) {
                stcc_default_learning_bank(&bank);
                if (!stcc_write_learning_bank(file, &bank))
                    stcc_show_message("AI File", "Cannot write AI file.");
                fclose(file);
            } else
                stcc_show_message("AI File", "Cannot create an AI file.");
            free(slot.path);
        } else if (action == AI_IMPORT_FILE) {
            char *target = stcc_import_numbered_save(STCC_SAVE_LEARNING, directory);
            if (target) {
                snprintf(selected, sizeof selected, "%s", stcc_file_name(target));
                stcc_set_learning_filename(selected);
                stcc_load_learning_file();
            }
            free(target);
        } else {
            char *source_path = stcc_choose_local_save(STCC_SAVE_LEARNING, directory);
            if (!source_path)
                continue;
            char message[256];
            const char *name = stcc_file_name(source_path);
            if (action == AI_SELECT_FILE) {
                if (strlen(name) >= sizeof selected)
                    stcc_show_message("AI File", "AI filename is too long.");
                else
                    snprintf(selected, sizeof selected, "%s", name);
            } else if (action == AI_EXPORT_FILE) {
                stcc_export_save(STCC_SAVE_LEARNING, source_path);
            } else if (action == AI_DELETE_FILE) {
                snprintf(message, sizeof message, "Delete %s?", name);
                if (stcc_confirm("AI File", message)) {
                    if (remove(source_path))
                        stcc_show_message("AI File", "Cannot delete AI file.");
                    if (!strcmp(selected, name))
                        selected[0] = 0;
                    if (!strcmp(current, name))
                        stcc_set_learning_filename("");
                }
            }
            free(source_path);
        }
    }
    free(directory);
}
