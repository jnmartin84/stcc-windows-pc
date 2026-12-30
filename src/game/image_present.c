#include "image_present.h"
#include "display.h"
#include "game_settings.h"
#include "image_gpu.h"
#include "images.h"
#include "render.h"
#include "session_control.h"

void stcc_present_sprites(const StccFrameSurface *surface, StccSpriteQueue *queue) {
    const int alternate = stcc_display.racing && stcc_settings.half_height;
    if (stcc_session.paused) {
        stcc_draw_sprite_list(surface, &queue->previous, alternate);
    } else if (!stcc_session.race_entered) {
        queue->previous.count = 0;
    }

    stcc_draw_sprite_list(surface, &queue->pending, alternate);

    if (!stcc_session.paused && stcc_session.race_entered) {
        StccSpriteList recycled = queue->previous;
        queue->previous = queue->pending;
        queue->pending = recycled;
    }
    queue->pending.count = 0;
}

/* Show the loading strip on both back buffers before changing screens.
 * An inactive display skips the swaps and discards both commands. */
void stcc_show_loading_strip(void) {
    stcc_clear_frames();
    for (unsigned pass = 0; pass < 2; ++pass) {
        stcc_queue_image(STCC_LOADING_STRIP, 0, 408);
        const StccFrameSurface *frame = stcc_draw_surface();
        if (frame) {
            stcc_present_sprites(frame, &stcc_sprites);
            stcc_present_frame();
        }
    }
    stcc_reset_sprites();
    stcc_set_presentation(false);
}
