#include "asset_path.h"
#include "option_form.h"
#include "file_bytes.h"
#include "file_path.h"
#include "save_record.h"
#include "game_settings.h"
#include "ghost_files.h"
#include "platform.h"
#include "game_error.h"
#include "replay.h"
#include "save_browser.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <io.h>
#else
#include <dirent.h>
#endif

/* Keep the course prefixes on disk, including the spelling of CONTRY. */
static const char *const prefixes[STCC_GHOST_COURSES] = {
    "CONTRY", "GRUNWL", "BRCKWL", "URBAN", "BOOM"};

static unsigned fold(unsigned c) {
    return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
}

enum {
    MAX_GHOST_FILES = 100
};

typedef struct GhostEntry {
    char filename[STCC_GHOST_NAME_BYTES];
    uint32_t time;
} GhostEntry;

typedef struct Listing {
    GhostEntry entries[MAX_GHOST_FILES];
    unsigned count;
} Listing;

static FILE *open_ghost(const char *directory, const char *name) {
    if (strlen(name) >= STCC_GHOST_NAME_BYTES || !stcc_valid_filename(name))
        stcc_fatal("Invalid ghost car filename");
    char *path = stcc_resolve_path(directory, name);
    FILE *file = path ? fopen(path, "rb") : NULL;
    free(path);
    return file;
}

static void collect(Listing *list, const char *directory, const char *prefix, const char *name) {
    size_t length = strlen(name);
    size_t start = strlen(prefix);
    if (length < start + 4 || length >= STCC_GHOST_NAME_BYTES ||
        !stcc_ascii_equal(name + length - 4, ".DAT"))
        return;
    for (size_t i = 0; i < start; ++i)
        if (fold((unsigned char)name[i]) != (unsigned char)prefix[i])
            return;

    FILE *file = open_ghost(directory, name);
    GhostEntry *entry = &list->entries[list->count++];
    memcpy(entry->filename, name, length + 1);
    entry->time = 0;
    if (!file)
        return;

    if (stcc_validate_save(file, STCC_SAVE_GHOST)) {
        uint8_t info[12] = {0};
        (void)fread(info, 1, sizeof info, file);
        entry->time = stcc_read_le32(info + 8);
    }
    fclose(file);
}

static void list_files(Listing *list, const char *directory, unsigned course) {
    if (course >= STCC_GHOST_COURSES)
        stcc_fatal("Ghost course exceeds five slots");

    list->count = 0;
#ifdef _WIN32
    struct _finddata_t entry;
    char *pattern = stcc_resolve_path(directory, "*");
    if (!pattern)
        return;
    intptr_t handle = _findfirst(pattern, &entry);
    free(pattern);
    if (handle == -1)
        return;
    do {
        collect(list, directory, prefixes[course], entry.name);
    } while (list->count < MAX_GHOST_FILES && _findnext(handle, &entry) == 0);
    _findclose(handle);
#else
    DIR *stream = opendir(directory);
    if (!stream)
        return;
    struct dirent *entry;
    while (list->count < MAX_GHOST_FILES && (entry = readdir(stream)))
        collect(list, directory, prefixes[course], entry->d_name);
    closedir(stream);
#endif
}

static bool qualifies(const Listing *list, uint32_t time) {
    /* An equal time never beats an existing ghost. */
    unsigned faster = 0;
    for (unsigned i = 0; i < list->count; ++i)
        if (list->entries[i].time <= time && ++faster == 5)
            return false;
    return true;
}

static StccSaveSlot reserve_ghost(const Listing *list, const char *directory, unsigned course) {
    char *path = NULL;
    if (list->count < MAX_GHOST_FILES) {
        for (unsigned i = 0; i < MAX_GHOST_FILES; ++i) {
            char name[32];
            snprintf(name, sizeof name, "%s%u.DAT", prefixes[course], i);
            free(path);
            path = stcc_resolve_path(directory, name);
            if (!path)
                return (StccSaveSlot){0};

            FILE *file = stcc_create_file(path);
            if (file)
                return (StccSaveSlot){path, file};
        }
        /* With fewer than 100 listed records but no free name, the PC game
         * retries the last name in overwrite mode. */
    } else {
        unsigned worst = 0;
        for (unsigned i = 1; i < list->count; ++i)
            if (list->entries[worst].time < list->entries[i].time)
                worst = i;
        path = stcc_resolve_path(directory, list->entries[worst].filename);
    }

    /* An import must confirm before replacing an existing record. */
    return (StccSaveSlot){.path = path};
}

StccGhostSave
stcc_save_ghost(unsigned course, uint32_t time, const uint8_t name[8], uint32_t vehicle) {
    char *directory = stcc_prepare_save_directory(STCC_SAVE_GHOST);
    if (!directory)
        return STCC_GHOST_SKIPPED;

    Listing list;
    list_files(&list, directory, course);
    if (!qualifies(&list, time)) {
        free(directory);
        return STCC_GHOST_SKIPPED;
    }

    uint32_t bytes;
    const uint8_t *data = stcc_clone_ghost(&bytes);
    StccSaveSlot save = reserve_ghost(&list, directory, course);
    free(directory);
    FILE *file = save.reserved;
    if (!file && save.path)
        file = fopen(save.path, "wb");
    free(save.path);
    if (!file)
        return STCC_GHOST_SAVE_FAILED;

    uint8_t header[STCC_SAVE_HEADER], info[16];
    stcc_save_header(header, STCC_SAVE_GHOST, sizeof info, data, bytes);
    memcpy(info, name, 8);
    stcc_write_le32(info + 8, time);
    stcc_write_le32(info + 12, vehicle);

    /* Opening the file determines the original course availability flags. */
    (void)fwrite(header, 1, sizeof header, file);
    (void)fwrite(info, 1, sizeof info, file);
    (void)fwrite(data, 1, bytes, file);
    fclose(file);
    return STCC_GHOST_SAVED;
}

static FILE *select_ghost(const char *directory, unsigned course) {
    StccGhostPreferences *ghosts = &stcc_settings.ghosts;
    if (course >= STCC_GHOST_COURSES)
        stcc_fatal("Ghost course exceeds five slots");
    char *preferred = ghosts->selected[course];
    if (ghosts->manual && preferred[0]) {
        if (!memchr(preferred, 0, sizeof ghosts->selected[course]))
            stcc_fatal("Unterminated ghost selection");
        FILE *file = open_ghost(directory, preferred);
        if (file)
            return file;
    }

    Listing list;
    list_files(&list, directory, course);
    if (!list.count)
        return NULL;

    unsigned best = 0;
    for (unsigned i = 1; i < list.count; ++i)
        if (list.entries[i].time < list.entries[best].time)
            best = i;

    const char *name = list.entries[best].filename;
    FILE *file = open_ghost(directory, name);
    /* Keep a manual fallback selection even when validation later fails. */
    if (file && ghosts->manual)
        memcpy(preferred, name, strlen(name) + 1);
    return file;
}

bool stcc_load_ghost(StccRecordingSlot slot, unsigned course) {
    char *directory = stcc_resolve_path(stcc_paths.saves, "GHOST");
    FILE *file = directory ? select_ghost(directory, course) : NULL;
    free(directory);
    if (!file)
        return false;

    long size = fseek(file, 0, SEEK_END) ? -1 : ftell(file);
    if (size < 0 || (uint64_t)size > STCC_GHOST_BYTES) {
        fclose(file);
        return false;
    }

    /* The 16-byte metadata holds the driver's name, time and vehicle. */
    const size_t prefix = STCC_SAVE_HEADER + 16;
    rewind(file);
    bool loaded = stcc_validate_save(file, STCC_SAVE_GHOST) && (size_t)size >= prefix &&
                  !fseek(file, (long)prefix, SEEK_SET) &&
                  stcc_read_ghost_recording(file, slot, (size_t)size - prefix);
    fclose(file);
    if (!loaded)
        stcc_show_message("Error", "Ghost data broken.");
    return loaded;
}

typedef enum {
    GHOST_SELECT,
    GHOST_UPLOAD,
    GHOST_DOWNLOAD,
    GHOST_DELETE,
    GHOST_ACCEPT,
    GHOST_CANCEL
} GhostAction;

static void manager_upload(const char *directory, unsigned course) {
    char *source = NULL, *target;
    char name[STCC_GHOST_NAME_BYTES], message[256];
    struct stat info;
    int result = stcc_platform_choose_file("Upload Data", directory, ".DAT", &source);
    size_t i, n;
    if (result < 0) {
        stcc_fatal(stcc_platform_error());
        return;
    }
    if (!result)
        return;
    const char *base = stcc_file_name(source);
    n = strlen(base);
    if (n >= sizeof name) {
        stcc_show_message("Ghost Car File", "Ghost filename exceeds the supported 8.3 name.");
        free(source);
        return;
    }
    for (i = 0; i <= n; ++i)
        name[i] = (char)fold((unsigned char)base[i]);
    target = stcc_resolve_path(directory, name);
    if (target && !stat(target, &info)) {
        Listing list;
        list_files(&list, directory, course);
        free(target);
        StccSaveSlot save = reserve_ghost(&list, directory, course);
        bool reserved = save.reserved != NULL;
        if (reserved)
            fclose(save.reserved);
        target = save.path;
        if (target) {
            snprintf(
                message, sizeof message, "%s is exist. Save as %s?", name, stcc_file_name(target));
            if (!stcc_confirm("Ghost Car File", message)) {
                if (reserved)
                    remove(target);
                free(source);
                free(target);
                return;
            }
        }
    }
    stcc_copy_save(STCC_SAVE_GHOST, source, target);
    free(source);
    free(target);
}

static void manager_file_action(const char *directory, GhostAction action) {
    char *selected = stcc_choose_local_save(STCC_SAVE_GHOST, directory);
    if (!selected)
        return;

    if (action == GHOST_DELETE) {
        char message[256];
        snprintf(message, sizeof message, "Delete %s?", stcc_file_name(selected));
        if (stcc_confirm("Ghost Car File", message) && remove(selected))
            stcc_show_message("Ghost Car File", "Cannot delete ghost file.");
    } else {
        stcc_export_save(STCC_SAVE_GHOST, selected);
    }
    free(selected);
}

static const char *const courses[STCC_GHOST_COURSES] = {
    "Country Circuit", "Grunwald Circuit", "Brickwall Town", "Urban Circuit", "Boom Town Circuit"};

typedef struct GhostChoices {
    Listing files;
    /* Best time, existing files and possibly an absent saved selection. */
    const char *names[MAX_GHOST_FILES + 2];
} GhostChoices;

static StccOptionField course_choices(GhostChoices *choices,
                                      const char *directory,
                                      unsigned course,
                                      const char *preferred) {
    Listing *list = &choices->files;
    list_files(list, directory, course);

    /* Keep directory order when times tie. */
    for (unsigned i = 1; i < list->count; ++i) {
        GhostEntry entry = list->entries[i];
        unsigned index = i;
        while (index && list->entries[index - 1].time > entry.time) {
            list->entries[index] = list->entries[index - 1];
            --index;
        }
        list->entries[index] = entry;
    }

    choices->names[0] = "Best time";
    unsigned index = 0;
    for (unsigned i = 0; i < list->count; ++i) {
        choices->names[i + 1] = list->entries[i].filename;
        if (stcc_ascii_equal(preferred, choices->names[i + 1]))
            index = i + 1;
    }
    unsigned count = list->count + 1;
    if (!index && preferred[0]) {
        choices->names[count] = preferred;
        index = count++;
    }
    return (StccOptionField){courses[course], choices->names, count, index};
}

static void
edit_ghost_choices(const char *directory, StccGhostPreferences *pending, unsigned *course) {
    static const char *const mode[] = {"Always use best time data.", "Use selected data."};
    GhostChoices *choices = malloc(STCC_GHOST_COURSES * sizeof *choices);
    if (!choices)
        stcc_fatal("Ghost choices allocation failed");

    StccOptionField fields[2 + STCC_GHOST_COURSES] = {
        {"Selection", mode, 2, pending->manual != 0},
        {"Course", courses, STCC_GHOST_COURSES, *course}};
    for (unsigned row = 0; row < STCC_GHOST_COURSES; ++row)
        fields[row + 2] = course_choices(&choices[row], directory, row, pending->selected[row]);

    int result = stcc_edit_options("Ghost Car File", NULL, fields, 2 + STCC_GHOST_COURSES, NULL);
    if (result == 1) {
        pending->manual = fields[0].selected;
        *course = fields[1].selected;
        for (unsigned row = 0; row < STCC_GHOST_COURSES; ++row) {
            unsigned index = fields[row + 2].selected;
            const char *name = index ? choices[row].names[index] : "";
            memmove(pending->selected[row], name, strlen(name) + 1);
        }
    }
    free(choices);
    if (result < 0)
        stcc_fatal(stcc_platform_error());
}

/* File operations are immediate. Only OK commits the selection edits. */
void stcc_manage_ghosts(void) {
    const char *actions[] = {"Select", "Upload Data", "Download Data", "Delete", "OK", "Cancel"};
    char *directory = stcc_prepare_save_directory(STCC_SAVE_GHOST);
    if (!directory)
        return;

    StccGhostPreferences pending = stcc_settings.ghosts;
    for (unsigned i = 0; i < STCC_GHOST_COURSES; ++i)
        if (!memchr(pending.selected[i], 0, STCC_GHOST_NAME_BYTES))
            stcc_fatal("Unterminated ghost selection");

    unsigned course = 0;
    for (;;) {
        int choice = stcc_platform_choice(
            "Ghost Car File", courses[course], actions, 6, GHOST_ACCEPT, GHOST_CANCEL);
        if (choice < 0) {
            free(directory);
            stcc_fatal(stcc_platform_error());
        }
        if (choice == GHOST_CANCEL)
            break;
        if (choice == GHOST_ACCEPT) {
            stcc_settings.ghosts = pending;
            break;
        }
        if (choice == GHOST_SELECT)
            edit_ghost_choices(directory, &pending, &course);
        else if (choice == GHOST_UPLOAD)
            manager_upload(directory, course);
        else
            manager_file_action(directory, (GhostAction)choice);
    }
    free(directory);
}
