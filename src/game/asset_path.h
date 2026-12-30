#ifndef STCC_ASSET_PATH_H
#define STCC_ASSET_PATH_H

#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

typedef enum StccAssetFolder {
    STCC_DISC_DIR,
    STCC_APP_DIR,
    STCC_DATA_DIR,
    STCC_BIN_DIR,
    STCC_WAVE_DIR,
    STCC_DC_DIR
} StccAssetFolder;

/* Both roots are borrowed from the host for the whole session. */
typedef struct StccPaths {
    const char *disc;
    const char *saves;
} StccPaths;

extern StccPaths stcc_paths;

/* The caller frees the path. Bin and Wave use uppercase disc basenames. */
char *stcc_asset_path(StccAssetFolder folder, const char *name);

FILE *stcc_open_binary(const char *name);
bool stcc_read_binary(const char *name, void *data, size_t bytes);

#endif
