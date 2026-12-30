#include "fixed_point.h"
#include "session_control.h"
#include "scaled_image.h"
#include "car_selection.h"
#include "race_result.h"
#include "image_queue.h"
#include "hardware_renderer.h"
#include "display.h"
#include "platform.h"
#include "game_error.h"
#include <stdlib.h>
#include "images.h"

/* Portrait pieces and banners reference stable slots until the frame ends. */
typedef struct ScaledImage {
    const StccImage *image;
    const uint8_t *pixels;
    int16_t x, y;
    uint16_t width, height, source_width, source_height;
} ScaledImage;

static ScaledImage *commands;
static size_t count, capacity;

void stcc_reset_scaled_images(void) {
    count = 0;
}

void stcc_close_scaled_images(void) {
    free(commands);
    commands = NULL;
    capacity = 0;
    count = 0;
}

static void append(uint32_t x,
                   uint32_t y,
                   uint32_t width,
                   uint32_t height,
                   uint16_t sw,
                   uint16_t sh,
                   uint16_t item) {
    const StccImage *image = stcc_find_image(item);
    if (!image || !image->pixels)
        return;
    if (count == capacity) {
        size_t room = capacity ? 2 * capacity : 4;
        ScaledImage *grown = realloc(commands, room * sizeof *commands);
        if (!grown)
            stcc_fatal("Scaled image queue allocation failed");
        commands = grown;
        capacity = room;
    }

    commands[count++] = (ScaledImage){
        image, image->pixels, stcc_i16(x), stcc_i16(y), (uint16_t)width, (uint16_t)height, sw, sh};
}

typedef struct Clip {
    int32_t width, height;
    uint16_t x, y;
} Clip;

static Clip clip(const ScaledImage *c) {
    Clip result = {c->width, c->height, 0, 0};
    if (c->x < 0) {
        result.x = (uint16_t)(-(int32_t)c->x);
        result.width -= result.x;
        if (result.width >= 640)
            result.width = 640;
    } else if (result.width + c->x >= 640)
        result.width = 640 - c->x;
    if (c->y < 0) {
        result.y = (uint16_t)(-(int32_t)c->y);
        result.height -= result.y;
        if (result.height >= 480)
            result.height = 480;
    } else if (result.height + c->y >= 480)
        result.height = 480 - c->y;
    return result;
}

void stcc_present_scaled_images(const StccFrameSurface *surface) {
    if (!count)
        return;
    const uint32_t bytes = surface->bits / 8;
    const uint16_t key = stcc_display.transparent_key;
    int open = 0;

    for (size_t i = 0; i < count; ++i) {
        const ScaledImage *c = &commands[i];
        const StccImage *image = c->image;
        if (image->pixels != c->pixels)
            stcc_fatal("Scaled image was released before presentation");

        /* The last banner frame can reach zero width. */
        Clip visible = clip(c);
        if (visible.width <= 0 || visible.height <= 0)
            continue;
        const int32_t x = c->x + visible.x, y = c->y + visible.y;
        if (x + visible.width > surface->width || y + visible.height > surface->height)
            stcc_fatal("Scaled image exceeds the frame surface");
        if (!c->source_width || !c->source_height ||
            image->encoding != (bytes == 1 ? STCC_IMAGE_INDEXED : STCC_IMAGE_RGB565) ||
            (uint64_t)c->source_width * c->source_height * bytes > image->bytes)
            stcc_fatal("Scaled image exceeds its source sheet");

        if (!open) {
            if (!stcc_hardware_renderer_begin(surface))
                stcc_fatal(stcc_hardware_renderer_error());
            open = 1;
        }
        const StccHardwareTexture texture = {.pixels = image->pixels,
                                             .bytes = image->bytes,
                                             .width = c->source_width,
                                             .height = c->source_height,
                                             .pitch = (int32_t)(c->source_width * bytes),
                                             .keyed = true,
                                             .color_key = key};
        const float step_x = (float)c->source_width / c->width;
        const float step_y = (float)c->source_height / c->height;
        float left = visible.x * step_x;
        float top = visible.y * step_y;
        StccTexRect source = {
            left, top, left + visible.width * step_x, top + visible.height * step_y};
        StccRect target = {x, y, visible.width, visible.height};
        if (!stcc_draw_region(&texture, source, target))
            stcc_fatal(stcc_hardware_renderer_error());
    }
    if (open && !stcc_hardware_renderer_end())
        stcc_fatal(stcc_hardware_renderer_error());
    count = 0;
}

static void draw_panel_details(uint32_t slide) {
    stcc_queue_tile(0x29, slide + 400, 5, stcc_result_ui.motion[0], 0x3b);
    stcc_queue_tile(0x129, slide + 0x183, 4, stcc_result_ui.motion[1], 0x3b);
}

static void banner(uint32_t slide, uint16_t width) {
    int32_t eighth = stcc_i32(slide) / 8;
    if (40 - eighth >= 0) {
        append((uint32_t)(40 - eighth), 16, (uint32_t)width - slide, 64, width, 64, 3);
    }
}

void stcc_draw_selection_panel(uint32_t slide) {
    stcc_queue_tile(30, slide + 0x120, 15, 0, 72);
    stcc_queue_tile(94, slide + 0x150, stcc_selection.car_label, 0, 24);
    if (stcc_selection.special[0] != 1 || stcc_selection.variant != 1) {
        stcc_queue_tile(0x1d0, slide + 0x120, 14, 0, 20);
        stcc_queue_tile(0x1d0, slide + 0x136, stcc_selection.transmission_label, 0, 50);
    }
    if (stcc_selection.step < STCC_SELECT_SLIDE || slide != 96) {
        stcc_queue_tile(0, slide + 0x16f, stcc_result_ui.prompt, 0, 112);
        draw_panel_details(slide);
        stcc_queue_tile(480,
                        slide + 0x18a,
                        6,
                        (uint32_t)((stcc_i32(stcc_result_ui.display_timer) / 90 % 60) % 10) & 15u,
                        56);
    }
    if (stcc_selection.step >= STCC_SELECT_GEARBOX)
        slide *= 4u;
    banner(slide, 560);
}

void stcc_draw_name_panel(uint32_t slide) {
    if (stcc_result.name_phase < STCC_NAME_REPOSITION) {
        stcc_queue_tile(0, slide + 0x16f, stcc_result_ui.prompt, 0, 112);
        draw_panel_details(slide);
        stcc_queue_tile(480,
                        slide + 0x18a,
                        6,
                        (uint32_t)((stcc_i32(stcc_result_ui.display_timer) / 150 % 120) % 10) & 15u,
                        56);
    }
    banner(slide, 480);
}

void stcc_draw_portrait(uint32_t item, uint16_t scale) {
    if (scale > 1) {
        uint16_t shift = (uint16_t)(scale * 10u - 20u), shrink = (uint16_t)(scale * 8u - 16u);
        uint16_t x = (uint16_t)(32u + shift), y = (uint16_t)(104u + shift);
        uint16_t w = (uint16_t)(112u - shrink), h = (uint16_t)(104u - shrink),
                 right = (uint16_t)(168u - shrink);
        append(x, y, w, h, 112, 104, 12);
        append((uint16_t)(x + w), y, right, h, 168, 104, (uint16_t)item);
        append(x,
               (uint16_t)(y + h),
               (uint16_t)(w + right),
               (uint16_t)(64u - shrink),
               280,
               64,
               stcc_name_entry.name_label);
    } else {
        stcc_queue_tile(32, 104, 12, 0, 104);
        stcc_queue_tile(144, 104, (uint16_t)item, 0, 104);
        stcc_queue_tile(32, 208, stcc_name_entry.name_label, 0, 64);
    }
}
