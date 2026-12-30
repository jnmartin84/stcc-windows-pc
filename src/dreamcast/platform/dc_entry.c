#include "platform/music.h"
#include <dc/sound/sound.h>
/* Dreamcast/KallistiOS entry for the complete standalone offline game. */
#include "game/game.h"
#include "game/asset_path.h"
#include "game/native_state.h"
#include "game/platform.h"
#include "dc_platform.h"

#include <arch/arch.h>

#include <stdio.h>
#include <sys/stat.h>

static const char *asset_root(void) {
    struct stat info;
    if (stat("/pc/Stcc/Data", &info) == 0)
        return "/pc";
    if (stat("/cd/Stcc/Data", &info) == 0)
        return "/cd";
    return "/pc";
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;
    stcc_paths = (StccPaths){.disc = asset_root(), .saves = "/ram"};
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
