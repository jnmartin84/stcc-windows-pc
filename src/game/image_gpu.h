#ifndef STCC_GAME_IMAGE_GPU_H
#define STCC_GAME_IMAGE_GPU_H

#include "image_queue.h"
#include "images.h"
#include "../platform/frame_surface.h"

const StccSpriteTexture *stcc_prepare_sprite(StccImage *image);
void stcc_draw_sprite_list(const StccFrameSurface *surface,
                           const StccSpriteList *list,
                           bool alternate);
#ifdef STCC_DREAMCAST
/* Finish pause uploads before submitting commands that hold VRAM addresses. */
void stcc_prepare_pause_sprites(void);
#endif
void stcc_release_sprite_spans(void);

#endif
