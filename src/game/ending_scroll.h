#ifndef STCC_GAME_ENDING_SCROLL_H
#define STCC_GAME_ENDING_SCROLL_H
#include <stdbool.h>
void stcc_reset_credits(void);
void stcc_begin_credits(void);
bool stcc_update_credits(void);
void stcc_leave_credits(void);
void stcc_release_credits_frame(void);
#endif
