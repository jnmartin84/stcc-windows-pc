#include "media.h"
#include "asset_path.h"
#include "game.h"
#include "game_error.h"
#include "platform.h"
#include <stdio.h>
#include <stdlib.h>

/* The sky is required for every course. Check availability here and let the
 * decoder validate the file contents when it loads the course. */
const char *stcc_check_media(void) {
    char *path = stcc_asset_path(STCC_DATA_DIR, "Bg/SKY.BMP");
    FILE *file = path ? fopen(path, "rb") : NULL;
    free(path);
    if (!file)
        return "Required standalone STCC asset Bg/SKY.BMP is unavailable";
    fclose(file);
    return NULL;
}

void stcc_require_race_media(void) {
    static const char *const choices[] = {"Retry", "Cancel"};
    while (stcc_check_media()) {
        int choice = stcc_platform_choice("SEGA Touring Car Championship for PC",
                                          "Please insert The SEGA Touring Car Championship CD.",
                                          choices,
                                          2,
                                          0,
                                          1);
        if (choice < 0)
            stcc_fatal(stcc_platform_error());
        if (choice == 1)
            stcc_host_exit(1);
    }
}
