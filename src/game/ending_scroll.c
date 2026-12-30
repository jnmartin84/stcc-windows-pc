#include "fixed_point.h"
#include "game_settings.h"
#include "display.h"
#include "hardware_renderer.h"
#include "game_error.h"
#include "native_state.h"

#include "image_present.h"
#include "timer.h"
#include "ending_scroll.h"
#include "race_assets.h"
#include "session_control.h"
#include "render.h"
#include "image_queue.h"

enum {
    STAFF_HEIGHT = 4618,
    SCROLL_STEP = 4,
    FADE_MS = 1500
};

static struct {
    int screen_y, source_y;
    uint32_t fade_started;
} scroll;

void stcc_reset_credits(void) {
    scroll.screen_y = 480;
    scroll.source_y = 0;
    scroll.fade_started = 0;
}

void stcc_begin_credits(void) {
    stcc_session.scores_active = true;
    stcc_set_presentation(true);
    stcc_load_staff();
    stcc_reset_credits();
}

static void whiten_masks(uint16_t *masks, uint32_t rows, uint32_t amount, bool alternate) {
    uint32_t y, i;
    int32_t threshold;

    if (stcc_i32(amount) > 255)
        amount = 255;
    /* Multiply with 32-bit wrap before the signed division. */
    threshold = stcc_i32(amount * 32767u) / 255;
    for (y = 0; y < rows; ++y) {
        masks[y] = 0;
        if (alternate && (y & 1u))
            continue;
        if (stcc_i32(amount) >= 231)
            masks[y] = 65535;
        else
            for (i = 0; i < 16; ++i)
                if ((int32_t)stcc_random() < threshold)
                    masks[y] |= (uint16_t)(1u << i);
    }
}

static void capture_credits(void) {
    stcc_display.fading_credits = true;
    const StccFrameSurface *frame = stcc_presented_surface();
    if (!frame || frame->bits != 16)
        return;

    if (!stcc_hardware_renderer_frame_snapshot_capture(frame))
        stcc_fatal(stcc_hardware_renderer_error());
}

static void fade_credits(uint32_t amount) {
    const StccDisplayMode mode = stcc_display_format();
    if (mode.pixel_bytes == 1) {
        stcc_fade_display_palette(amount);
        return;
    }

    /* One random bit per column of a repeating 16-pixel strip. Calling
     * this even at zero intensity preserves the random sequence. */
    uint16_t masks[480];
    const bool alternate = stcc_display.racing && stcc_settings.half_height;
    whiten_masks(masks, mode.height, amount, alternate);

    const StccFrameSurface *frame = stcc_draw_surface();
    if (!frame)
        return;
    if (!stcc_hardware_renderer_frame_snapshot_transition(frame, masks))
        stcc_fatal(stcc_hardware_renderer_error());
    stcc_present_frame();
}

void stcc_release_credits_frame(void) {
    if (stcc_display.fading_credits) {
        stcc_hardware_renderer_frame_snapshot_close();
        stcc_display.fading_credits = false;
    }
}

bool stcc_update_credits(void) {
    if (scroll.source_y > STAFF_HEIGHT) {
        const uint32_t elapsed = stcc_elapsed_ms() - scroll.fade_started;
        const uint32_t amount = elapsed * 255u / FADE_MS;
        fade_credits(amount);
        return amount <= 255u;
    }

    /* Scroll the sheet onto the display before advancing its first row.
     * At the bottom, queue the remaining rows before capturing the fade. */
    const int remaining = STAFF_HEIGHT - scroll.source_y;
    const int height = remaining > 480 ? 480 - scroll.screen_y : remaining;
    stcc_queue_rows(0, 0, scroll.screen_y, scroll.source_y, height);
    if (scroll.screen_y)
        scroll.screen_y -= SCROLL_STEP;
    else
        scroll.source_y += SCROLL_STEP;

    if (scroll.source_y > STAFF_HEIGHT) {
        scroll.fade_started = stcc_elapsed_ms();
        capture_credits();
    }
    return true;
}

void stcc_leave_credits(void) {
    stcc_clear_frames();
    fade_credits(0);
    stcc_leave_race_display();
    stcc_show_loading_strip();
}
