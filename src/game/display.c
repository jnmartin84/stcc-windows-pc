#include "scene_frame.h"
#include "display.h"
#include "fixed_point.h"
#include "frontend.h"
#include "game_error.h"
#include "game_settings.h"
#include "geometry_view.h"
#include "hardware_renderer.h"
#include "palette.h"
#include "platform.h"
#include <stdlib.h>
#include <string.h>

static const StccDisplayMode modes[] = {
    {640, 480, STCC_PIXELS_RGB565},
    {320, 240, STCC_PIXELS_RGB565},
    {640, 480, STCC_PIXELS_INDEXED},
    {320, 240, STCC_PIXELS_INDEXED},
};

StccDisplay stcc_display;
static uint32_t palette[256];

void stcc_reset_display(void) {
    /* Until startup selects a mode, the image loader assumes one byte per pixel. */
    stcc_display = (StccDisplay){.format = STCC_PIXELS_INDEXED};
}

bool stcc_display_mode_available(unsigned mode) {
#ifdef STCC_DREAMCAST
    return mode == 0;
#else
    return mode < sizeof modes / sizeof *modes;
#endif
}

void stcc_select_display_format(unsigned mode) {
    if (!stcc_display_mode_available(mode))
        stcc_fatal("Unsupported display mode");

    stcc_display.selected_mode = mode;
    stcc_display.format = modes[mode].pixel_bytes;
    stcc_display.transparent_key = stcc_display.format == STCC_PIXELS_INDEXED ? 0 : 0x07c0;

    /* Course 8 fills the horizon with a sixteen-band gradient. Its colors
     * depend only on pixel depth, so prepare it when selecting the mode. */
    for (unsigned band = 0; band < 16; ++band) {
        unsigned red = (45 - band * 3) / 15;
        unsigned green = (195 - band * 12) / 15;
        unsigned blue = (225 - band * 12) / 15;
        stcc_display.sky_gradient[band] =
            stcc_display_color(blue << 10 | green << 5 | red, stcc_display.format);
    }
}

static StccDisplayMode display_format(bool menu) {
    unsigned index = stcc_settings.display_mode;
    if (!stcc_display_mode_available(index))
        stcc_fatal("Invalid display mode in game settings");

    /* Menus and the pause view retain the active pixel depth. */
    StccDisplayMode mode = modes[index];
    if (!stcc_display.racing || menu) {
        mode.width = 640;
        mode.height = 480;
    }
    return mode;
}

StccDisplayMode stcc_display_format(void) {
    return display_format(stcc_display.menu_open);
}

StccDisplayMode stcc_gameplay_format(void) {
    return display_format(false);
}

static StccFrameSurface create_frame(StccDisplayMode mode) {
    uint32_t pitch = mode.width * mode.pixel_bytes;
    StccFrameSurface frame = {.width = mode.width,
                              .height = mode.height,
                              .bits = mode.pixel_bytes * 8,
                              .pitch = pitch,
                              .bytes = (size_t)pitch * mode.height};
#ifndef STCC_DREAMCAST
    if (frame.bits == 8 || !stcc_hardware_renderer_ready()) {
        frame.pixels = calloc(1, frame.bytes);
        if (!frame.pixels)
            stcc_fatal("Cannot allocate game frame");
    }
#endif
    return frame;
}

void stcc_close_display(void) {
    free(stcc_display.front.pixels);
    free(stcc_display.back.pixels);
    stcc_display.front = (StccFrameSurface){0};
    stcc_display.back = (StccFrameSurface){0};
}

void stcc_resize_display(StccDisplayMode mode) {
    if (stcc_display.back.width == (int)mode.width &&
        stcc_display.back.height == (int)mode.height &&
        stcc_display.back.bits == mode.pixel_bytes * 8)
        return;

    bool opening = !stcc_display.back.width;
    if (!opening) {
        stcc_clear_frames();
        stcc_close_display();
    }

    if (!stcc_platform_configure(mode.width, mode.height, stcc_display.fullscreen))
        stcc_fatal(stcc_platform_error());

    stcc_display.back = create_frame(mode);
#ifndef STCC_DREAMCAST
    if (stcc_display.fullscreen) {
        stcc_display.front = create_frame(mode);
        stcc_display.front.buffer = 1;
    }
#endif
    if (opening)
        stcc_clear_frames();

    if (mode.pixel_bytes == 1) {
        stcc_set_display_palette(stcc_requested_colors());
        stcc_request_palette(stcc_display.racing ? STCC_PALETTE_SKY : STCC_PALETTE_STANDARD);
    }
    stcc_select_color_filter(STCC_FILTER_FULL);
}

const StccFrameSurface *stcc_draw_surface(void) {
    return stcc_display.back.width && !stcc_frontend.window_inactive ? &stcc_display.back : NULL;
}

const StccFrameSurface *stcc_presented_surface(void) {
    const StccFrameSurface *draw = stcc_draw_surface();
    return draw && stcc_display.front.width ? &stcc_display.front : draw;
}

void stcc_present_frame(void) {
    if (!stcc_display.back.width)
        return;

#ifdef STCC_DREAMCAST
    if (!stcc_platform_present_existing())
        stcc_fatal(stcc_platform_error());
#else
    /* The windowed renderer presents its drawing surface directly. In
     * fullscreen snapshots must still see the last presented frame. */
    const StccFrameSurface *frame = &stcc_display.back;
    if (stcc_display.front.width) {
        StccFrameSurface old_front = stcc_display.front;
        stcc_display.front = stcc_display.back;
        stcc_display.back = old_front;
        frame = &stcc_display.front;
    }

    if (!stcc_platform_present_surface(
            frame, frame->bits == 8 ? palette : NULL, stcc_display.fullscreen))
        stcc_fatal(stcc_platform_error());
#endif
}

#ifndef STCC_DREAMCAST
static void clear_back(uint16_t color) {
    if (!stcc_display.back.pixels) {
        if (!stcc_hardware_renderer_clear(&stcc_display.back, color))
            stcc_fatal(stcc_hardware_renderer_error());
    } else if (stcc_display.back.bits == 8 || !color) {
        memset(stcc_display.back.pixels, color, stcc_display.back.bytes);
    } else {
        for (size_t i = 0; i < stcc_display.back.bytes; i += 2) {
            stcc_display.back.pixels[i] = (uint8_t)color;
            stcc_display.back.pixels[i + 1] = (uint8_t)(color >> 8);
        }
    }
}
#endif

void stcc_clear_frames(void) {
    if (!stcc_display.back.width)
        return;
    if (!stcc_platform_present_existing())
        stcc_fatal(stcc_platform_error());

    if (stcc_display.fullscreen) {
        for (unsigned i = 0; i < 2; ++i) {
#ifndef STCC_DREAMCAST
            clear_back(stcc_display.back.bits == 8 ? 220 : 0x0100);
#endif
            stcc_present_frame();
        }
    }
#ifndef STCC_DREAMCAST
    else
        clear_back(0);
#endif
}

#ifndef STCC_DREAMCAST
void stcc_prepare_view(void) {
    if (stcc_display.racing) {
        if (stcc_view_layout().width != stcc_display_format().width ||
            stcc_scene.view_mode == STCC_LAYOUT_DIAGONAL)
            clear_back(stcc_display.back.bits == 8 ? 220 : 0x0100);
    }
}
#endif

static uint32_t argb(uint32_t color) {
    return 0xff000000u | ((color & 255) << 16) | (color & 0xff00) | ((color >> 16) & 255);
}

void stcc_set_display_palette(const uint32_t colors[256]) {
    if (stcc_display.back.bits == 8)
        for (unsigned i = 0; i < 256; ++i)
            palette[i] = argb(colors[i]);
}

/* Indexed films temporarily show a subset of the applied palette. RGB565
 * films apply a single full-screen mask at the end of the next drawn frame. */
void stcc_select_color_filter(StccColorFilter filter) {
    stcc_display.filter = filter;
    stcc_display.filter_applied = false;
    if (stcc_display.back.bits != 8)
        return;

    static const uint32_t channels[] = {[STCC_FILTER_FULL] = 0xffffff,
                                        [STCC_FILTER_RED] = 0x0000ff,
                                        [STCC_FILTER_GREEN] = 0x00ff00,
                                        [STCC_FILTER_BLUE] = 0xff0000};
    const uint32_t *base = stcc_palette.colors;
    for (unsigned i = 0; i < 256; ++i)
        palette[i] = argb(base[i] & channels[filter]);
}

void stcc_fade_display_palette(uint32_t amount) {
    /* Fades are absolute, so leave the applied baseline untouched. */
    const uint32_t *base = stcc_palette.colors;
    if (stcc_i32(amount) > 255)
        amount = 255;

    for (unsigned i = 0; i < 256; ++i) {
        uint32_t color = 0;
        for (unsigned shift = 0; shift < 24; shift += 8) {
            uint32_t component = (base[i] >> shift) & 255;
            int32_t delta = stcc_i32((255u - component) * amount) / 255;
            color |= ((component + (uint32_t)delta) & 255) << shift;
        }
        palette[i] = argb(color);
    }
}
