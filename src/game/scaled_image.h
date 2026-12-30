#ifndef STCC_GAME_SCALED_IMAGE_H
#define STCC_GAME_SCALED_IMAGE_H
#include "images.h"
#include "render.h"
#include "../platform/frame_surface.h"
void stcc_reset_scaled_images(void);
void stcc_close_scaled_images(void);
void stcc_present_scaled_images(const StccFrameSurface *surface);
void stcc_draw_selection_panel(uint32_t slide);
void stcc_draw_name_panel(uint32_t slide);
void stcc_draw_portrait(uint32_t item, uint16_t scale);
#endif
