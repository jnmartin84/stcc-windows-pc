#include "car_variants.h"
#include "frontend.h"
#include "devices.h"
#include "platform.h"
#include "keyboard.h"
#include "menu.h"
#include "installation.h"
#include "control_settings.h"
#include "configuration.h"
#include "game_settings.h"
#include "sound_events.h"
#include "render.h"
#include "media.h"
#include "player_input.h"
#include "startup.h"
#include "race_options.h"
#include "replay.h"
#include "driving_input.h"
#include "matrix.h"
#include "geometry_view.h"
#include "game_error.h"
#include "scaled_image.h"
#include "display.h"
#include "palette.h"
#include "menu_assets.h"
#include "vehicle_learning.h"
#include "model_geometry.h"
#include "session_control.h"
#include "timer.h"
#include "track_scene.h"
#include <float.h>
#include <string.h>

_Static_assert(sizeof(float) == 4 && FLT_RADIX == 2 && FLT_MANT_DIG == 24 && FLT_MAX_EXP == 128,
               "STCC requires binary32 float storage");

static void initialize_scene(void) {
    stcc_initialize_palettes();
    stcc_track_scene = (StccTrackScene){0};
    stcc_reset_frame_timer();

    stcc_geometry[STCC_MAIN_VIEW] =
        (StccModelCollection){.mesh_limit = 200, .vertex_limit = 4000, .frame.limit = 20000};
    stcc_geometry[STCC_SECOND_VIEW] =
        (StccModelCollection){.mesh_limit = 100, .vertex_limit = 2000, .frame.limit = 10000};
    stcc_geometry_begin();
}

static void initialize_session(void) {
    stcc_session.music_choice = 1;
    stcc_session.restore_touring_car = STCC_CAR_COUNT;
    stcc_session.scene = STCC_SCENE_TITLE;
    stcc_session.phase = STCC_SESSION_BEGIN;
    stcc_session.pause_player = UINT8_MAX;

    stcc_begin_matrix_stack();
    stcc_geometry_set_focal_length(256u << 16);
    stcc_set_view_scale(STCC_DEFAULT_FOCAL_LENGTH);
    stcc_set_presentation(true);

    stcc_session.has_rally_profile = stcc_has_rally_profile();
    stcc_options.game_mode = STCC_MODE_CHAMPIONSHIP;
    stcc_options.preferred_car = 0;
    stcc_options.name_format = 3;
    stcc_load_sounds();

    /* Consume startup key edges before recording the first race packet. */
    StccControlAxes initial = {0};
    stcc_sample_buttons(0, &initial);
    stcc_sample_buttons(1, &initial);
    if (!stcc_open_recordings())
        stcc_fatal("Replay session allocation failed");

    stcc_reset_driving_inputs();
    stcc_reset_race_controls();
    stcc_reset_scaled_images();
    stcc_select_color_filter(STCC_FILTER_FULL);
}

static void parse_launch_options(const char *options) {
    stcc_settings.show_fps = false;
    stcc_menu.date_name[0] = 0;
    if (!options)
        return;

    while (*options) {
        if (*options++ != '/' || !*options)
            continue;

        char option = *options++;
        if (option == 'D' || option == 'd')
            stcc_settings.show_fps = true;
        else if (option == 'N' || option == 'n') {
            /* The date occupies eight bytes followed by a delimiter. */
            memset(stcc_menu.date_name, 0, 9);
            for (unsigned i = 0; i < 8 && *options; ++i)
                stcc_menu.date_name[i] = (uint8_t)*options++;
            if (*options)
                ++options;
        }
    }
}

void stcc_set_dialog_focus(bool dialog) {
    if (stcc_display.fullscreen) {
        /* This profile field records success of the cursor change, even
         * when the cursor was hidden. The console has no window cursor. */
#ifdef STCC_DREAMCAST
        bool changed = true;
#else
        bool changed = stcc_platform_cursor(dialog);
#endif
        stcc_record_cursor_change(changed);
        if (changed)
            (void)stcc_platform_present_existing();
    }
    if (!dialog) {
        StccControlAxes sample = {0};
        stcc_player_inputs[0].held = stcc_sample_buttons(0, &sample);
        stcc_player_inputs[1].held = stcc_sample_buttons(1, &sample);
    }
}

const char *stcc_game_startup(bool fullscreen, const char *options) {
    initialize_scene();
    const char *error = stcc_load_installation();
    if (!error)
        error = stcc_check_media();
    if (!error)
        error = stcc_load_profile();
    if (error)
        return error;

#ifdef STCC_DREAMCAST
    /* The native PVR path is RGB565 at the console's 640x480 output. Saved
     * PC settings must not select an indexed or low-resolution model format. */
    stcc_settings.display_mode = 0;
#endif
    stcc_display.fullscreen = fullscreen;
    stcc_reset_fps_counter();
    parse_launch_options(options);
    stcc_controls.viewport_key = STCC_VIEWPORT_IDLE;
    stcc_select_display_format(stcc_settings.display_mode);
    stcc_display.racing = false;
    stcc_resize_display(stcc_display_format());
    stcc_set_menu_open(false);
    stcc_load_loading_strip();
    stcc_reconnect_controllers();
    initialize_session();
#ifndef STCC_DREAMCAST
    /* On Dreamcast the profile already contains the active learning bank. */
    stcc_load_learning_file();
#endif
    if (stcc_display.fullscreen)
        stcc_set_dialog_focus(false);
    stcc_sound.testing = false;
    return NULL;
}
