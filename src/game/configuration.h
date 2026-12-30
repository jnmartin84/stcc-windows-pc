#ifndef STCC_GAME_CONFIGURATION_H
#define STCC_GAME_CONFIGURATION_H
#include <stdbool.h>
bool stcc_has_rally_profile(void);
const char *stcc_load_profile(void);
/* The desktop file and Dreamcast VMU use the same profile sections. */
bool stcc_save_profile(void);
#endif
