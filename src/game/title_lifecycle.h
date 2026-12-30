#ifndef STCC_GAME_TITLE_LIFECYCLE_H
#define STCC_GAME_TITLE_LIFECYCLE_H
#include <stdbool.h>

void stcc_leave_race(void);
void stcc_restart_title(void);
void stcc_initialize_title(void);
void stcc_begin_splash(bool primary);
void stcc_update_splash(bool primary);
void stcc_begin_title(void);
void stcc_refresh_mode_unlocks(void);

#endif
