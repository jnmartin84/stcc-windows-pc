#include "installation.h"
#include "asset_path.h"
#include "file_path.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <sys/stat.h>

bool stcc_japanese;
static bool local_first;
static char local_directory[256];

static char *trim(char *text) {
    size_t n;
    while (*text == ' ' || *text == '\t')
        ++text;
    n = strlen(text);
    while (n && (text[n - 1] == ' ' || text[n - 1] == '\t'))
        text[--n] = 0;
    return text;
}

static int
ini_value(char *file, size_t bytes, const char *section, const char *key, char output[256]) {
    size_t offset = 0;
    int in_section = 0;
    output[0] = 0;
    while (offset < bytes) {
        char line[1024];
        char *text, *equal;
        size_t count = 0;
        while (offset < bytes && file[offset] != '\r' && file[offset] != '\n') {
            if (count + 1 == sizeof(line))
                return -1;
            line[count++] = file[offset++];
        }
        while (offset < bytes && (file[offset] == '\r' || file[offset] == '\n'))
            ++offset;
        line[count] = 0;
        text = trim(line);
        if (!*text || *text == ';')
            continue;
        if (*text == '[') {
            char *end = strchr(text + 1, ']');
            if (!end)
                return -1;
            *end = 0;
            in_section = stcc_ascii_equal(trim(text + 1), section);
            continue;
        }
        if (!in_section)
            continue;
        equal = strchr(text, '=');
        if (!equal)
            continue;
        *equal++ = 0;
        if (stcc_ascii_equal(trim(text), key)) {
            size_t n;
            equal = trim(equal);
            n = strlen(equal);
            if (n >= 2 && ((equal[0] == '"' && equal[n - 1] == '"') ||
                           (equal[0] == '\'' && equal[n - 1] == '\''))) {
                equal[n - 1] = 0;
                ++equal;
            }
            n = strlen(equal);
            if (n > 255)
                n = 255;
            memcpy(output, equal, n);
            output[n] = 0;
            return 1;
        }
    }
    return 0;
}

static const char *parse_profile(char *data, size_t bytes) {
    char value[256];
    size_t i;
    int type;
    if (bytes > 8192)
        return "Stcc.ini exceeds supported 8192-byte domain";
    for (i = 0; i < bytes; ++i)
        if (!data[i] || (uint8_t)data[i] >= 0x80)
            return "Stcc.ini encoding unsupported";
    type = ini_value(data, bytes, "InstallType", "Type", value);
    if (type < 0)
        return "Stcc.ini line format unsupported";
    if (!*value) {
        local_directory[0] = 0;
        local_first = true;
        stcc_japanese = true;
        return NULL;
    }

    local_first = !stcc_ascii_equal(value, "SELECT");
    if (ini_value(data, bytes, "InstallType", "Language", value) < 0)
        return "Stcc.ini line format unsupported";
    stcc_japanese = stcc_ascii_equal(value, "JAPANESE");
    if (ini_value(data, bytes, "Directory", "ExePath", local_directory) < 0 ||
        ini_value(data, bytes, "Directory", "DataPath", value) < 0)
        return "Stcc.ini line format unsupported";

    /* The standard PC install directory denotes the native save root.
     * Keep any subdirectory supplied by an existing full installation. */
    if (local_first && local_directory[0] && local_directory[1] == ':') {
        char *base = local_directory + 2;
        base += strspn(base, "/\\");
        size_t n = strcspn(base, "/\\");
        if (base[n])
            base[n++] = '\0';
        if ((local_directory[0] != 'C' && local_directory[0] != 'c') ||
            !stcc_ascii_equal(base, "STCC"))
            local_first = false;
        else
            memmove(local_directory, base + n, strlen(base + n) + 1);
    }
    return NULL;
}

/* The original installer wrote this file. Choose the language from the
 * available resources only on first run. A concurrent creator wins. */
static const char *create_profile(const char *path) {
    char *english = stcc_asset_path(STCC_DATA_DIR, "Res_Usa/EYECT_XE.MRG");
    char *japanese = stcc_asset_path(STCC_DATA_DIR, "Res_Jpn/EYECAT_X.MRG");
    struct stat info;
    bool has_english = english && stat(english, &info) == 0;
    bool has_japanese = japanese && stat(japanese, &info) == 0;
    free(english);
    free(japanese);
    if (!has_english && !has_japanese)
        return "Disc has no supported language resource set";

    FILE *file = stcc_create_file(path);
    if (!file)
        return errno == EEXIST ? NULL : "Cannot create native installation profile";

    int written = fprintf(file,
                          "[InstallType]\nType=Select\nLanguage=%s\n\n[Directory]\n"
                          "ExePath=C:\\STCC\\\nDataPath=C:\\STCC\\\n",
                          has_japanese ? "Japanese" : "English");
    if (fclose(file) || written < 0) {
        remove(path);
        return "Cannot write native installation profile";
    }
    return NULL;
}

const char *stcc_load_installation(void) {
    char *path = stcc_resolve_path(stcc_paths.saves, "Stcc.ini");
    if (!path)
        return "Installation profile path allocation failed";

    FILE *file = fopen(path, "rb");
    if (!file) {
        /* The case probe can change errno on some filesystems. Never replace
         * an existing profile merely because the open failed. */
        struct stat info;
        if (stat(path, &info) == 0 || errno != ENOENT) {
            free(path);
            return "Cannot read native installation profile";
        }
        const char *error = create_profile(path);
        if (error) {
            free(path);
            return error;
        }
        file = fopen(path, "rb");
    }
    free(path);
    if (!file)
        return "Cannot open new installation profile";

    char data[8193];
    size_t bytes = fread(data, 1, sizeof data, file);
    bool failed = ferror(file);
    fclose(file);
    return failed ? "Stcc.ini read failed" : parse_profile(data, bytes);
}

FILE *stcc_open_installed_asset(const char *name) {
    if (local_first) {
        char *directory = stcc_resolve_path(stcc_paths.saves, local_directory);
        char *path = stcc_resolve_path(directory, name);
        free(directory);
        FILE *file = path ? fopen(path, "rb") : NULL;
        free(path);
        if (file)
            return file;
    }

    char *path = stcc_asset_path(STCC_APP_DIR, name);
    FILE *file = path ? fopen(path, "rb") : NULL;
    free(path);
    return file;
}
