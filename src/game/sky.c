#include "sky.h"
#include "display.h"
#include "fixed_point.h"
#include "fixed_trig.h"
#include "game_error.h"
#include "game_settings.h"
#include "hardware_renderer.h"
#include "math_profile.h"
#include "race_rules.h"
#include "scene_frame.h"
#include "images.h"
#include "track_scene.h"

typedef struct SkyOffset {
    int x, y;
} SkyOffset;

typedef struct Backdrop {
    StccHardwareTexture texture;
    const uint16_t *gradient;
    int width, height;
    int row_step;
    uint16_t ground;
} Backdrop;

static SkyOffset scroll[2];
static int black_backdrop;

static int smaller(int a, int b) {
    return a < b ? a : b;
}

void stcc_reset_sky(void) {
    scroll[0] = scroll[1] = (SkyOffset){0};
    black_backdrop = 0;
}

void stcc_center_backdrop(void) {
    scroll[0] = (SkyOffset){0};
}

void stcc_black_backdrop(int black) {
    black_backdrop = black;
}

void stcc_update_sky(unsigned view) {
    const uint32_t *forward = stcc_track_scene.camera_forward;
    const unsigned course = stcc_active_course();
    uint32_t column = stcc_panorama_column(forward[0], forward[2]);
    uint32_t elevation = (0xf000u - forward[1]) << 8;

    if (stcc_timing.flipped)
        column = 1023 - column;

    if (course == 3 || course == 6)
        elevation += 15 << 16;

    int row = stcc_i32(stcc_sar32(elevation, 16));

    /* The renderer only uses the integral part of the two offsets. */
    if (view >= 2)
        stcc_fatal("Invalid sky viewport");
    scroll[view].x = column < 1024 ? (int)column : 0;
    scroll[view].y = row < 0 ? 0 : smaller(row, 511);
}

static void fill(int left, int top, int right, int bottom, uint16_t color) {
    if (top >= bottom || left >= right)
        return;

    StccRect rect = {left, top, right - left, bottom - top};
    if (!stcc_fill_rect(rect, color))
        stcc_fatal(stcc_hardware_renderer_error());
}

/* Row bounds are exclusive. In half-height mode the render target itself
 * has double pitch, so a single rectangle draws every other row. */
static int target_row(const Backdrop *sky, int row) {
    return (row + sky->row_step - 1) / sky->row_step;
}

static void ground(const Backdrop *sky, int x, int y, int width, int bottom) {
    if (y >= bottom)
        return;

    if (!sky->gradient) {
        /* In a diagonal split the clear runs for a physical line from the
         * view's left edge, continuing on the next row at the left margin. */
        fill(x, target_row(sky, y), sky->width, target_row(sky, bottom), sky->ground);
        if (x)
            fill(0, target_row(sky, y + 1), x, target_row(sky, bottom + 1), sky->ground);
        return;
    }

    const int band_height = sky->height / 60;
    for (int band = 0; band < 16 && y < bottom; ++band) {
        int end = band == 15 ? bottom : smaller(y + band_height, bottom);
        fill(x, target_row(sky, y), x + width, target_row(sky, end), sky->gradient[band]);
        y = end;
    }
}

/* A panorama wraps horizontally. Each uninterrupted part is a GPU quad,
 * including when a small source image spans more than one viewport. */
static void panorama(const Backdrop *sky,
                     int x,
                     int y,
                     int width,
                     int height,
                     SkyOffset start,
                     int columns,
                     int rows) {
    int drawn = 0;
    const int top = target_row(sky, y);
    const int count = target_row(sky, y + height) - top;
    if (count <= 0)
        return;

    /* For a 1:1 source scaled to half-height, mapping [0,2n-1) onto
     * n pixels samples source rows 0,2,...,2n-2 at the pixel centers. */
    if (sky->row_step == 2 && rows == height)
        rows = 2 * count - 1;

    while (columns > 0) {
        int span = smaller(columns, sky->texture.width - start.x);
        int pixels = width == columns  ? span
                     : span == columns ? width
                                       : (span * width + columns - 1) / columns;
        if (pixels > 0) {
            StccTexRect source = stcc_texels(start.x, start.y, span, rows);
            StccRect target = {x + drawn, top, pixels, count};
            if (!stcc_draw_region(&sky->texture, source, target))
                stcc_fatal(stcc_hardware_renderer_error());
        }

        drawn += pixels;
        width -= pixels;
        columns -= span;
        start.x = 0;
    }
}

static int horizon(int height) {
#ifdef STCC_FLOAT_MATH
    return (int)(height * 0.7f);
#else
    /* The binary64 constant is just below 7/10. The extended product
     * truncates to 335 at 480 lines. Startup rounds it back to 336. */
    return (height * 7 - (stcc_precision == STCC_GAME_PRECISION)) / 10;
#endif
}

static SkyOffset origin(const Backdrop *sky, unsigned player, int split) {
    SkyOffset start = scroll[player];
    start.x %= sky->texture.width;
    if (split)
        start.y += 128;
    else if (sky->texture.width == 1024 || sky->texture.width == 512)
        start.y += 20;

    if (sky->width == 320) {
        if (split)
            start.x /= 2;
        start.y /= 2;
    }
    start.y %= sky->texture.height;
    return start;
}

static void full_backdrop(const Backdrop *sky) {
    SkyOffset start = origin(sky, 0, 0);
    const int columns = sky->width;
    int rows = sky->width == sky->texture.width ? sky->height : horizon(sky->height);
    rows = smaller(rows, sky->texture.height - start.y);
    panorama(sky, 0, 0, columns, rows, start, columns, rows);
    ground(sky, 0, rows, columns, sky->height);
}

#ifdef STCC_DREAMCAST
/* Course images are downsampled before upload to fit in PowerVR memory. */
static void compact_backdrop(const Backdrop *sky) {
    SkyOffset start = {scroll[0].x % 512, ((scroll[0].y + 20) / 2) % 256};
    int rows = smaller(168, 256 - start.y);
    panorama(sky, 0, 0, 640, rows * 2, start, 320, rows);
    ground(sky, 0, rows * 2, 640, 480);
}
#endif

static int split_limit(StccViewport box) {
    /* The original cutoff scales the top coordinate, not the height. */
    return (box.bottom * 10 - box.top * 7) / 10;
}

static void split_backdrop(const Backdrop *sky, StccViewport box, unsigned player) {
    SkyOffset start = origin(sky, player, 1);
    int rows = smaller(split_limit(box), sky->texture.height - start.y);
    int width = box.right - box.left + 1;

    rows = smaller(rows, sky->height - box.top);
    /* The wrap path leaves the final column untouched. */
    if (width > sky->texture.width - start.x)
        --width;
    panorama(sky, box.left, box.top, width, rows, start, width, rows);
    ground(sky, box.left, box.top + rows, box.right - box.left + 1, box.bottom);
}

static void scaled_backdrop(
    const Backdrop *sky, StccViewport current, StccViewport box, int split, unsigned player) {
    SkyOffset start = origin(sky, player, split);
    int width = box.right - box.left + 1;
    int available = sky->texture.height - start.y;
    int dx = current.right - current.left;
    int dy = current.bottom - current.top;
    int height =
        split ? smaller(split_limit(box), available) + 1 : horizon(box.bottom) - box.top + 1;
    height = smaller(height, sky->height - box.top);
    height = smaller(height, (available * dy + sky->height - 1) / sky->height);

    /* Keep the original endpoint differences for the sampling rate. The
     * GPU handles fractional steps and clipping to the final source row. */
    if (height > 0) {
        int columns = (width * sky->width + dx / 2) / dx;
        int rows = smaller(available, (height * sky->height + dy / 2) / dy);
        panorama(sky, box.left, box.top, width, height, start, columns, rows);
    }

    if (sky->gradient)
        ground(sky, box.left, box.top + height, width, box.bottom);
}

void stcc_draw_backdrop(const StccFrameSurface *frame, bool has_models) {
    const StccBackdropImage *image = &stcc_backdrop;
    if (!stcc_display.present || (!black_backdrop && !image->pixels && !image->texture_handle))
        return;
    if (!has_models && image->width != 640 && image->width != 320)
        return;

    const StccViewLayout view = stcc_view_layout();
    const int indexed = frame->bits == 8;
    const int split =
        stcc_scene.view_mode == STCC_LAYOUT_STACKED || stcc_scene.view_mode == STCC_LAYOUT_DIAGONAL;
    const int scaled = (int)view.width != frame->width && (split || image->width != frame->width);
    const int alternate = !black_backdrop && stcc_display.racing && stcc_settings.half_height;
    Backdrop sky = {.width = frame->width,
                    .height = frame->height,
                    .row_step = alternate ? 2 : 1,
                    .ground = indexed ? 220 : 0};
    if (!black_backdrop) {
        if (image->width <= 0 || image->height <= 0 || image->pixel_bytes != frame->bits / 8)
            stcc_fatal("Background image and display formats disagree");

        sky.texture = (StccHardwareTexture){.pixels = image->pixels,
                                            .bytes = image->bytes,
                                            .width = image->width,
                                            .height = image->height,
                                            .pitch = image->width * (int)image->pixel_bytes,
                                            .handle = image->texture_handle};
        if (stcc_active_course() == 8)
            sky.gradient = stcc_display.sky_gradient;
    }

    const StccFrameSurface surface = stcc_frame_rows(frame, alternate);
    if (!stcc_hardware_renderer_begin(&surface))
        stcc_fatal(stcc_hardware_renderer_error());

    if (black_backdrop) {
        fill(0, 0, sky.width, view.current.bottom - view.current.top + 1, 0);
    } else if (scaled) {
        scaled_backdrop(&sky, view.current, split ? view.first : view.current, split, 0);
        if (split)
            scaled_backdrop(&sky, view.current, view.second, 1, 1);
    } else if (split) {
        split_backdrop(&sky, view.first, 0);
        fill(0,
             target_row(&sky, view.first.bottom),
             sky.width,
             target_row(&sky, view.second.top + 1),
             0);
        split_backdrop(&sky, view.second, 1);
#ifdef STCC_DREAMCAST
    } else if (sky.width == 640 && sky.height == 480 && image->width == 512 &&
               image->height == 256) {
        compact_backdrop(&sky);
#endif
    } else {
        full_backdrop(&sky);
    }

    if (!stcc_hardware_renderer_end())
        stcc_fatal(stcc_hardware_renderer_error());
}
