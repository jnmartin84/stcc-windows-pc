#include "platform/music.h"
#include "game/file_path.h"
/* Dreamcast/KallistiOS host services for the standalone game. */
#include "game/game.h"
#include "game/game_error.h"
#include "game/platform.h"
#include "dc_platform.h"
#include "platform/effects_audio.h"
#include <dc/sound/sound.h>

#include <arch/arch.h>
#include <arch/timer.h>
#include <dc/maple.h>
#include <dc/maple/controller.h>
#include <kos/thread.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

_Noreturn void stcc_host_exit(int code) {
    stcc_game_close();
    stcc_music_close();
    snd_shutdown();
    if (code)
        fprintf(stderr, "STCC exited with code %d\n", code);
    arch_exit();
    for (;;) {}
}

_Noreturn void stcc_fatal(const char *message) {
    /* A fatal error may interrupt an ownership change. Let KOS reclaim the
     * process instead of attempting teardown with partially loaded state. */
    fprintf(stderr, "STCC: %s\n", message ? message : "Game failure");
    arch_exit();
    for (;;) {}
}

uint64_t stcc_host_ticks(void) {
    return timer_ms_gettime64();
}

void stcc_host_pump(void) {
    maple_device_t *controller;
    const cont_state_t *state;

    /* Maple polling is owned by the input backend. Yield so KOS can service
     * Maple, sound and filesystem work between game iterations. */
    controller = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
    state = controller ? maple_dev_status(controller) : NULL;
    if (state && (state->buttons & (CONT_A | CONT_B | CONT_X | CONT_Y | CONT_START)) ==
                     (CONT_A | CONT_B | CONT_X | CONT_Y | CONT_START))
        stcc_request_quit();
    stcc_dc_poll_voices();
    thd_pass();
}

char *stcc_platform_absolute_path(const char *path) {
    if (!path)
        return NULL;
    return stcc_resolve_path(path[0] == '/' ? "" : "/ram", path);
}
