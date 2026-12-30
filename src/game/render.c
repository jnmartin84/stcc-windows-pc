#include "control_settings.h"
#include "render.h"
#include "game_settings.h"
#include "platform.h"
#include <stdio.h>
#include "display.h"
#include "timer.h"
#include "sky.h"
#include "palette.h"
#include "hardware_renderer.h"
#include "game_error.h"
#include "image_present.h"
#include "image_queue.h"
#include "scene_frame.h"
#include "model_geometry.h"
#include "scaled_image.h"
#include "geometry_view.h"
#include "image_gpu.h"
#include "session_control.h"
#include <stddef.h>
#include <string.h>

void stcc_set_presentation(bool enable) {
    stcc_display.present = enable;
    if (!stcc_display.present)
        stcc_reset_scaled_images();
}

static struct {
    uint32_t frames, time;
    char text[32];
} frame_rate;

void stcc_reset_fps_counter(void) {
    memset(&frame_rate, 0, sizeof frame_rate);
    stcc_platform_debug_text(NULL);
}

static void show_frame_rate(void) {
    if (!stcc_settings.show_fps) {
        stcc_platform_debug_text(NULL);
        return;
    }
    ++frame_rate.frames;
    const uint32_t now = stcc_elapsed_ms();
    if (now - frame_rate.time >= 1000u) {
        frame_rate.time = now;
        snprintf(frame_rate.text, sizeof frame_rate.text, "%ufps", (unsigned)frame_rate.frames);
        frame_rate.frames = 0;
    }
    stcc_platform_debug_text(frame_rate.text);
}

static void apply_color_filter(const StccFrameSurface *frame) {
    if (frame->bits != 16 || stcc_display.filter == STCC_FILTER_FULL)
        return;

    /* Keep the tinted frame on screen until the next color cue. */
    if (stcc_display.filter_applied) {
        stcc_hold_frame();
        return;
    }

    static const uint16_t masks[] = {
        [STCC_FILTER_RED] = 0xf800, [STCC_FILTER_GREEN] = 0x07e0, [STCC_FILTER_BLUE] = 0x001f};
    const StccFrameSurface target = stcc_frame_rows(frame, stcc_settings.half_height);
    if (!stcc_hardware_renderer_begin(&target))
        stcc_fatal(stcc_hardware_renderer_error());

    bool applied = stcc_hardware_renderer_mask(masks[stcc_display.filter]);
    if (!stcc_hardware_renderer_end() || !applied)
        stcc_fatal(stcc_hardware_renderer_error());
    stcc_display.filter_applied = true;
}

static void draw_layers(const StccFrameSurface *frame) {
#ifdef STCC_DREAMCAST
    stcc_hardware_renderer_frame_begin();
    if (stcc_session.paused)
        stcc_prepare_pause_sprites();
#endif
    stcc_draw_backdrop(frame, stcc_geometry[STCC_MAIN_VIEW].mesh_count != 0);
    stcc_draw_scene(frame);
    stcc_present_scaled_images(frame);
    stcc_present_sprites(frame, &stcc_sprites);
    apply_color_filter(frame);
    stcc_present_sprites(frame, &stcc_overlay);
}

static void finish_presentation(void) {
    show_frame_rate();
    if (stcc_frame_due()) {
        stcc_wait_for_presentation();
        stcc_apply_pending_palette();
        stcc_present_frame();
    }

    if (stcc_display.racing) {
        if (stcc_controls.viewport_key == STCC_VIEWPORT_GROW)
            stcc_resize_view(16);
        else if (stcc_controls.viewport_key == STCC_VIEWPORT_SHRINK)
            stcc_resize_view(-16);
    }
}

static void discard_frame(void) {
    stcc_reset_sprites();
    stcc_reset_scaled_images();
    stcc_discard_scene();
    stcc_record_frame_time();
}

void stcc_render_frame(void) {
    if (!stcc_begin_render() || stcc_display.fading_credits) {
        discard_frame();
        return;
    }

    stcc_prepare_scene();
#ifndef STCC_DREAMCAST
    stcc_prepare_view();
#endif

    const StccFrameSurface *frame = stcc_draw_surface();
    if (!frame) {
        /* Inactive surfaces contribute an extra sample before the discard. */
        stcc_record_frame_time();
        discard_frame();
        return;
    }

    draw_layers(frame);
    if (stcc_display.present)
        finish_presentation();

    stcc_record_frame_time();
}
