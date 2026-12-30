#if defined(__linux__) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L
#endif
#include "asset_path.h"
#include "save_browser.h"
#include "game_settings.h"
#include "file_path.h"
#include "game_error.h"
#include "platform.h"
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

void stcc_show_message(const char *title, const char *message) {
    if (!stcc_platform_message((StccMessage){.title = title, .text = message}))
        stcc_fatal(stcc_platform_error());
}

bool stcc_confirm(const char *title, const char *message) {
    const char *labels[] = {"Yes", "No"};
    int answer = stcc_platform_choice(title, message, labels, 2, 0, 1);
    if (answer < 0)
        stcc_fatal(stcc_platform_error());
    return answer == 0;
}

static const char *title(StccSaveKind kind) {
    switch (kind) {
    case STCC_SAVE_LEARNING:
        return "AI File";
    case STCC_SAVE_GHOST:
        return "Ghost Car File";
    case STCC_SAVE_REPLAY:
        return "Record File";
    }
    stcc_fatal("Unknown save file type");
}

char *stcc_prepare_save_directory(StccSaveKind kind) {
    const char *name, *error;
    switch (kind) {
    case STCC_SAVE_LEARNING:
        name = "AIFILE";
        error = "Cannot create an AI File directory.";
        break;
    case STCC_SAVE_GHOST:
        name = "GHOST";
        error = "Cannot create a Ghost File directory.";
        break;
    case STCC_SAVE_REPLAY:
        name = "REPLAY";
        error = "Cannot create a record file directory.";
        break;
    default:
        stcc_fatal("Unknown save directory");
    }

    char *directory = stcc_resolve_path(stcc_paths.saves, name);
    if (directory && stcc_ensure_directory(directory))
        return directory;
    free(directory);
    stcc_show_message("Error", error);
    return NULL;
}

enum {
    NUMBERED_SLOTS = 100
};

static char *numbered_path(StccSaveKind kind, const char *directory, unsigned slot) {
    char name[16];
    const char *prefix = kind == STCC_SAVE_LEARNING ? "AICAR" : "REPLAY";
    snprintf(name, sizeof name, "%s%02u.DAT", prefix, slot);
    return stcc_resolve_path(directory, name);
}

StccSaveSlot stcc_create_numbered_save(StccSaveKind kind, const char *directory) {
    for (unsigned i = 0; i < NUMBERED_SLOTS; ++i) {
        char *path = numbered_path(kind, directory, i);
        if (!path)
            stcc_fatal("Save path allocation failed");

        FILE *file = stcc_create_file(path);
        if (file)
            return (StccSaveSlot){path, file};
        free(path);
    }
    return (StccSaveSlot){0};
}

/* A full replay directory uses creation time. AI files use last write.
 * Preserve the lower slot on a tie and never guess an unsupported time. */
static char *oldest_slot(StccSaveKind kind, const char *directory) {
    char *oldest = NULL;
    int64_t first = 0;
    long first_ns = 0;
    for (unsigned i = 0; i < NUMBERED_SLOTS; ++i) {
        char *path = numbered_path(kind, directory, i);
        if (!path) {
            free(oldest);
            return NULL;
        }
        struct stat info;
        if (stat(path, &info)) {
            free(path);
            continue;
        }

        int64_t seconds = info.st_mtime;
        long nanos = 0;
        if (kind == STCC_SAVE_REPLAY) {
#if defined(__APPLE__)
            seconds = info.st_birthtimespec.tv_sec;
            nanos = info.st_birthtimespec.tv_nsec;
#elif defined(_WIN32)
            seconds = info.st_ctime;
#else
            free(path);
            free(oldest);
            return NULL;
#endif
        } else {
#if defined(__APPLE__)
            nanos = info.st_mtimespec.tv_nsec;
#elif defined(__linux__)
            nanos = info.st_mtim.tv_nsec;
#elif defined(_WIN32)
            free(path);
            free(oldest);
            return NULL;
#endif
        }

        if (!oldest || seconds < first || (seconds == first && nanos < first_ns)) {
            free(oldest);
            oldest = path;
            first = seconds;
            first_ns = nanos;
        } else {
            free(path);
        }
    }
    return oldest;
}

static bool same_path(const char *left, const char *right) {
#ifdef _WIN32
    return stcc_ascii_equal(left, right);
#else
    return strcmp(left, right) == 0;
#endif
}

/* Only direct children of the selected save directory can be managed.
 * Importing from outside is a separate action. */
static bool inside_directory(const char *directory, const char *selected) {
    char *root = stcc_platform_absolute_path(directory);
    char *path = stcc_platform_absolute_path(selected);
    bool inside = false;

    if (root && path) {
        size_t prefix = strlen(root);
        if (strlen(path) > prefix && (path[prefix] == '/' || path[prefix] == '\\') &&
            !strpbrk(path + prefix + 1, "/\\")) {
            path[prefix] = '\0';
            inside = same_path(root, path);
        }
    }

    free(root);
    free(path);
    return inside;
}

char *stcc_choose_local_save(StccSaveKind kind, const char *directory) {
    char *path = NULL;
    int result = stcc_platform_choose_file(title(kind), directory, ".DAT", &path);
    if (result < 0)
        stcc_fatal(stcc_platform_error());
    if (!result)
        return NULL;
    if (inside_directory(directory, path))
        return path;

    free(path);
    stcc_show_message(title(kind),
                      kind == STCC_SAVE_LEARNING ? "Select a file in the AIFILE directory."
                                                 : "Select a file in the GHOST directory.");
    return NULL;
}

static bool same_file(const char *from, const char *to) {
    struct stat a, b;
    if (!stat(from, &a) && !stat(to, &b) && a.st_ino && a.st_dev == b.st_dev &&
        a.st_ino == b.st_ino)
        return true;

    char *source = stcc_platform_absolute_path(from);
    char *destination = stcc_platform_absolute_path(to);
    bool same = source && destination && same_path(source, destination);
    free(source);
    free(destination);
    return same;
}

static const char *copy_file(const char *from, const char *to) {
    if (!to)
        return "Cannot create replay file.";
    if (same_file(from, to))
        return "Source and destination are the same replay file.";

    FILE *input = fopen(from, "rb");
    if (!input)
        return "Cannot open replay file.";
    FILE *output = fopen(to, "wb");
    if (!output) {
        fclose(input);
        return "Cannot create replay file.";
    }

    uint8_t bytes[8192];
    size_t count;
    bool okay = true;
    while ((count = fread(bytes, 1, sizeof bytes, input)) != 0) {
        if (fwrite(bytes, 1, count, output) != count) {
            okay = false;
            break;
        }
    }
    if (ferror(input))
        okay = false;
    fclose(input);
    if (fclose(output))
        okay = false;
    return okay ? NULL : "Replay file copy failed.";
}

bool stcc_copy_save(StccSaveKind kind, const char *source, const char *destination) {
    const char *error = copy_file(source, destination);
    if (!error)
        return true;

    if (kind == STCC_SAVE_REPLAY)
        stcc_show_message("Error", error);
    else
        stcc_show_message(title(kind),
                          kind == STCC_SAVE_GHOST ? "Cannot copy ghost file."
                                                  : "Cannot copy AI file.");
    return false;
}

/* The caller takes ownership of the installed path on success. */
char *stcc_import_numbered_save(StccSaveKind kind, const char *directory) {
    char *source = NULL;
    int choice = stcc_platform_choose_file("Upload Data", directory, ".DAT", &source);
    if (choice <= 0) {
        free(source);
        if (choice < 0) {
            if (kind == STCC_SAVE_REPLAY)
                stcc_show_message("Error", stcc_platform_error());
            else
                stcc_fatal(stcc_platform_error());
        }
        return NULL;
    }

    const char *name = stcc_file_name(source);
    if (!*name || !stcc_valid_filename(name)) {
        stcc_show_message(title(kind), "Invalid save filename.");
        free(source);
        return NULL;
    }
    if (kind == STCC_SAVE_LEARNING && strlen(name) >= STCC_LEARNING_NAME_BYTES) {
        stcc_show_message("AI File", "AI filename is too long.");
        free(source);
        return NULL;
    }

    char *target = stcc_resolve_path(directory, name);
    if (!target) {
        free(source);
        stcc_fatal("Save import path allocation failed");
    }
    struct stat info;
    bool collision = !stat(target, &info);
    bool reserved = false;
    if (collision) {
        free(target);
        StccSaveSlot slot = stcc_create_numbered_save(kind, directory);
        if (slot.reserved) {
            fclose(slot.reserved);
            target = slot.path;
            reserved = true;
        } else {
            target = oldest_slot(kind, directory);
        }

        if (!target) {
            if (kind == STCC_SAVE_LEARNING)
                stcc_show_message("AI File", "Cannot copy AI file.");
            else
                stcc_show_message("Error", "No writable replay slot with a known creation time.");
            free(source);
            return NULL;
        }
    } else if (kind == STCC_SAVE_REPLAY) {
        /* The PC writes imported replay basenames in uppercase. */
        for (char *p = target + strlen(target) - strlen(name); *p; ++p)
            if (*p >= 'a' && *p <= 'z')
                *p -= 'a' - 'A';
    }

    bool confirmed = true;
    if (collision) {
        char message[1024];
        snprintf(message, sizeof message, "%s is exist. Save as %s?", name, stcc_file_name(target));
        confirmed = stcc_confirm(title(kind), message);
    }
    bool copied = confirmed && stcc_copy_save(kind, source, target);
    free(source);
    if (copied)
        return target;

    if (reserved)
        remove(target);
    free(target);
    return NULL;
}

void stcc_export_save(StccSaveKind kind, const char *source) {
    char *destination = NULL;
    int save = stcc_platform_save_file("Download Data", source, &destination);
    if (save < 0) {
        if (kind == STCC_SAVE_REPLAY)
            stcc_show_message("Error", stcc_platform_error());
        else
            stcc_fatal(stcc_platform_error());
        return;
    }

    struct stat info;
    if (save &&
        (stat(destination, &info) || stcc_confirm(title(kind), "Replace the existing file?")))
        stcc_copy_save(kind, source, destination);
    free(destination);
}
