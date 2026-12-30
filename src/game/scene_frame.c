#include "scene_frame.h"
#include "model_geometry.h"
#include "model_scene.h"
#ifdef STCC_DREAMCAST
#include "dreamcast/gfx/dc_model_bank.h"
#endif
#include "geometry_draw.h"
#include "geometry_view.h"
#include "fixed_point.h"
#include "game_settings.h"
#include "track_scene.h"
#include "../platform/frame_surface.h"
#include <limits.h>
#include "display.h"
#include "session_control.h"

StccSceneSettings stcc_scene = {.subdivision = 1, .sort_limit = 0x100000};
static bool retained_scene;

static void configure_views(void) {
    const StccViewLayout layout = stcc_view_layout();

    for (unsigned i = 0; i < STCC_VIEW_COUNT; ++i) {
        StccGeometryView *view = &stcc_geometry[i].view;
        StccViewport bounds = i == STCC_MAIN_VIEW ? layout.first : layout.second;
        view->bounds = bounds;
        view->flip = stcc_scene.view_mode == STCC_LAYOUT_MIRROR && i == STCC_SECOND_VIEW;
        view->split = stcc_scene.view_mode == STCC_LAYOUT_DIAGONAL;
        view->projection.center_x = (bounds.left + bounds.right) / 2;
        view->projection.center_y = (bounds.top + bounds.bottom) / 2;

        /* Both projection axes use the horizontal focal length. Preserve
         * the fixed-point truncation before and after the viewport scaling. */
        uint32_t product = stcc_sar32(view->focal_length, 8) * layout.width;
        uint32_t unit = stcc_sar32((uint32_t)(stcc_i32(product) / 640) << 8, 16);
        if (stcc_scene.view_mode == STCC_LAYOUT_RIGHT)
            unit <<= 1;
        view->projection.scale_x = stcc_i32(stcc_scene.view_flip ? 0u - unit : unit);
        view->projection.scale_y = stcc_i32(0u - unit);
    }
}

void stcc_prepare_scene(void) {
    /* Keep using the last submitted views while the pause menu is open. */
    if (retained_scene && stcc_session.paused)
        return;
    stcc_geometry_finish_view();
    configure_views();

    /* Sunlight and fog belong to the same retained frame, including
     * split views and the paused scene. */
    unsigned course = stcc_active_course();
    if (!stcc_scene.environment || stcc_scene.course != course) {
        stcc_scene.course = course;
        stcc_scene.environment = stcc_course_environment(course);
    }

#ifdef STCC_DREAMCAST
    /* All loading for this update is complete. Bind once before frame packets
     * capture material handles, including late car/driver/variant batches. */
    stcc_dc_bind_model_textures();
#endif
    for (unsigned i = 0; i < STCC_VIEW_COUNT; ++i) {
        stcc_project_scene(&stcc_geometry[i]);
    }
}

static void begin_next(void) {
    stcc_scene.view_mode = STCC_LAYOUT_SINGLE;
    stcc_scene.subdivision = 2;
    stcc_scene.sort_limit = 0x100000;
    stcc_geometry_begin();
    retained_scene = false;
}

void stcc_begin_scene_update(void) {
    if (retained_scene)
        begin_next();
}

void stcc_draw_scene(const StccFrameSurface *frame) {
    const bool half = stcc_display.racing && stcc_settings.half_height;
    const StccFrameSurface target = stcc_frame_rows(frame, half);

    for (unsigned i = 0; i < STCC_VIEW_COUNT; ++i) {
        stcc_draw_view(&stcc_geometry[i], &target, half);
    }
    retained_scene = true;
}

void stcc_discard_scene(void) {
    if (retained_scene && stcc_session.paused)
        return;
    begin_next();
}

void stcc_close_scene(void) {
    retained_scene = false;
    stcc_scene = (StccSceneSettings){.subdivision = 1, .sort_limit = 0x100000};
}
