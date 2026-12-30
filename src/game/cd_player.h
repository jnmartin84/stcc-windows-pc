#ifndef STCC_GAME_CD_PLAYER_H
#define STCC_GAME_CD_PLAYER_H

#include <stdbool.h>

void stcc_play_track(unsigned track, bool repeat);
void stcc_pause_track(void);
void stcc_resume_track(void);
void stcc_stop_track(void);
void stcc_repeat_track(void);
unsigned stcc_current_track(bool include_stopped);

#endif
