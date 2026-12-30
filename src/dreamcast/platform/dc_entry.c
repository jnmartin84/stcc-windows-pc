/* Dreamcast/KallistiOS entry for the complete standalone offline game. */
#include "dc_platform.h"
#include "game/asset_path.h"
#include "game/game.h"
#include "game/native_state.h"
#include "game/platform.h"
#include "platform/music.h"

#include <arch/arch.h>
#include <dc/sound/sound.h>

#include <stdio.h>
#include <stdlib.h>

/* KOS initializes the ISO volume on the first open. A directory stat
 * alone can miss a freshly booted disc. Check for the Dreamcast bank too,
 * so an incomplete desktop tree on /pc doesn't mask the disc. */
static bool select_game_data(const char *root) {
    stcc_paths.disc = root;
    FILE *records = stcc_open_binary("RECORDS.BIN");
    if (!records)
        return false;
    fclose(records);

    char *path = stcc_asset_path(STCC_DC_DIR, "course-0-0-0.sttb");
    FILE *bank = path ? fopen(path, "rb") : NULL;
    free(path);
    if (!bank)
        return false;
    fclose(bank);
    return true;
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;
    stcc_paths.saves = "/ram";
    if (!select_game_data("/pc") && !select_game_data("/cd")) {
        fprintf(stderr, "STCC: missing prepared Dreamcast data under /pc or /cd\n");
        return 1;
    }
    printf("STCC: loading game data from %s\n", stcc_paths.disc);
    stcc_initialize_state();

    if (!stcc_dc_open_display()) {
        fprintf(stderr, "STCC: %s\n", stcc_platform_error());
        arch_exit();
        return 1;
    }

    stcc_dc_music_open();
    if (snd_init() < 0) {
        stcc_music_close();
        fprintf(stderr, "STCC: AICA initialization failed\n");
        arch_exit();
        return 1;
    }
    stcc_host_exit(stcc_game_run(0, true, NULL));
}
