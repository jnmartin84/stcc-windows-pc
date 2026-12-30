#ifndef STCC_GAME_IMAGE_PRESENT_H
#define STCC_GAME_IMAGE_PRESENT_H

#include "image_queue.h"
#include "../platform/frame_surface.h"

void stcc_present_sprites(const StccFrameSurface *surface, StccSpriteQueue *queue);
void stcc_show_loading_strip(void);

#endif
