#ifndef STCC_GAME_RENDER_H
#define STCC_GAME_RENDER_H

#include <stdbool.h>

void stcc_set_presentation(bool enable);
void stcc_reset_fps_counter(void);
void stcc_render_frame(void);

#endif
