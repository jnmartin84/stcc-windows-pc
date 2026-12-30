#ifndef STCC_GAME_STARTUP_H
#define STCC_GAME_STARTUP_H
#include <stdint.h>
#include <stdbool.h>

/* Returns a diagnostic on failure. Options belong to the host. */
const char *stcc_game_startup(bool fullscreen, const char *options);
void stcc_set_dialog_focus(bool dialog);
#endif
