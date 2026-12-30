#include "asset_path.h"
#include "file_path.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

StccPaths stcc_paths;

char *stcc_asset_path(StccAssetFolder folder, const char *name) {
    static const char *const directories[] = {
        [STCC_DISC_DIR] = "/",
        [STCC_APP_DIR] = "/Stcc/",
        [STCC_DATA_DIR] = "/Stcc/Data/",
        [STCC_BIN_DIR] = "/Stcc/Data/Bin/",
        [STCC_WAVE_DIR] = "/Stcc/Data/Wave/",
        [STCC_DC_DIR] = "/Stcc/Data/DC/",
    };
    if (!stcc_paths.disc || !name || (unsigned)folder >= sizeof directories / sizeof *directories)
        return NULL;

    /* Some tables store full PC paths, others only a filename. */
    bool uppercase = folder == STCC_BIN_DIR || folder == STCC_WAVE_DIR;
    if (uppercase)
        name = stcc_file_name(name);

    const char *directory = directories[folder];
    size_t root = strlen(stcc_paths.disc), prefix = strlen(directory), length = strlen(name);
    if (root > SIZE_MAX - prefix - 1 || length > SIZE_MAX - root - prefix - 1)
        return NULL;

    char *path = malloc(root + prefix + length + 1);
    if (!path)
        return NULL;

    memcpy(path, stcc_paths.disc, root);
    memcpy(path + root, directory, prefix);
    char *base = path + root + prefix;
    memcpy(base, name, length + 1);
    if (uppercase) {
        for (char *p = base; *p; ++p)
            if (*p >= 'a' && *p <= 'z')
                *p -= 'a' - 'A';
    }
    return path;
}

FILE *stcc_open_binary(const char *name) {
    char *path = stcc_asset_path(STCC_BIN_DIR, name);
    if (!path)
        return NULL;

    FILE *file = fopen(path, "rb");
    free(path);
    return file;
}

bool stcc_read_binary(const char *name, void *data, size_t bytes) {
    FILE *file = stcc_open_binary(name);
    if (!file)
        return false;

    bool ok = fread(data, 1, bytes, file) == bytes && fgetc(file) == EOF && !ferror(file);
    fclose(file);
    return ok;
}
