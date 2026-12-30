#ifndef STCC_GAME_CONFIGURATION_H
#define STCC_GAME_CONFIGURATION_H
#include <stdbool.h>
bool stcc_has_rally_profile(void);
const char *stcc_load_profile(void);
/* A failed open is silently ignored by the game. A write error is fatal. */
bool stcc_save_profile(void);
#endif
