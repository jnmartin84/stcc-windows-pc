#ifndef STCC_GAME_SKY_H
#define STCC_GAME_SKY_H
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "../platform/frame_surface.h"
void stcc_update_sky(unsigned view);
void stcc_reset_sky(void);
void stcc_center_backdrop(void);
void stcc_black_backdrop(int black);
void stcc_draw_backdrop(const StccFrameSurface *frame, bool has_models);
#endif
