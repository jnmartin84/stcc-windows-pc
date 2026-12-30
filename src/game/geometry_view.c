#include "geometry_view.h"
#include "display.h"
#include "game_settings.h"
#include "scene_frame.h"
#include "session_control.h"
#include "model_geometry.h"

static int view_width = 640;

void stcc_set_view_scale(uint32_t focal_length) {
    stcc_session.view_scale = (StccViewScale){focal_length, focal_length};
}

/* A secondary view can change its own focal length without changing the
 * scale used for car visibility and ranking in the main view. */
void stcc_apply_view_scale(void) {
    stcc_geometry_set_focal_length(stcc_session.view_scale.horizontal);
    stcc_run.vehicle_scale = stcc_session.view_scale;
}

void stcc_reset_view_size(void) {
    view_width = 640;
}

void stcc_resize_view(int delta) {
    view_width += delta;
    if (view_width < 320)
        view_width = 320;
    if (view_width > 640)
        view_width = 640;
}

StccViewLayout stcc_view_layout(void) {
    const int half =
        stcc_display.racing && (stcc_settings.display_mode == 1 || stcc_settings.display_mode == 3);
    const int scale = half ? 2 : 1;
    const int cx = 320 / scale, cy = 240 / scale;
    const int width = view_width / scale;
    const int half_width = width / 2;

    /* The selectable viewport retains a 4:3 aspect ratio. Its height is
     * rounded down to a multiple of four before centering. */
    const int half_height = ((width * 3 / 4) & ~3) / 2;
    StccViewport bounds = {
        cx - half_width, cy - half_height, cx + half_width - 1, cy + half_height - 1};
    StccViewLayout layout = {width, bounds, bounds, bounds};

    switch (stcc_scene.view_mode) {
    case STCC_LAYOUT_SINGLE:
        break;

    case STCC_LAYOUT_MIRROR:
        layout.second.left = cx - half_width / 2;
        layout.second.right = cx + half_width / 2 - 1;
        layout.second.top = bounds.top + half_height / 32;
        layout.second.bottom = layout.second.top + half_height / 4;
        break;

    case STCC_LAYOUT_STACKED:
        /* The four-row gutter is independent of viewport size. */
        layout.first.bottom = cy - 3;
        layout.second.top = cy + 2;
        break;

    case STCC_LAYOUT_DIAGONAL:
        layout.first.right = cx - 1;
        layout.first.bottom = cy - 1;
        layout.second.left = cx;
        layout.second.top = cy;
        break;

    case STCC_LAYOUT_LEFT:
    case STCC_LAYOUT_RIGHT:
    case STCC_LAYOUT_FULL:
        /* Car selection, setup and name entry use fixed preview areas. */
        bounds.left = stcc_scene.view_mode == STCC_LAYOUT_RIGHT ? 320 : 0;
        bounds.top = 0;
        bounds.right = stcc_scene.view_mode == STCC_LAYOUT_LEFT ? 319 : 639;
        bounds.bottom = 479;
        layout = (StccViewLayout){640 / scale, bounds, bounds, bounds};
        break;
    }

    return layout;
}
