#ifndef STCC_GAME_PODIUM_H
#define STCC_GAME_PODIUM_H

#include <stdbool.h>

void stcc_begin_podium(void);
bool stcc_update_podium(void); /* True after the final visible frame. */

#endif
