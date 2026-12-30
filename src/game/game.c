#include "effect_nodes.h"
#include "configuration.h"
#include "replay_settings.h"
#include "vehicle_learning.h"
#include "sound_bank.h"
#include "track_objects.h"
#include "images.h"
#include "starting_path.h"
#include "sky.h"
#include "scene_frame.h"
#include "scaled_image.h"
#include "replay.h"
#include "race_resources.h"
#include "player_input.h"
#include "platform.h"
#include "model_resource.h"
#include "model_geometry.h"
#include "matrix.h"
#include "image_gpu.h"
#include "geometry_view.h"
#include "ending_scroll.h"
#include "display.h"
#include "devices.h"
#include "game.h"
#include "startup.h"
#include "update.h"
#include "frontend.h"
#include <stdio.h>

static bool quit_requested;

void stcc_request_quit(void) {
    quit_requested = true;
}

int stcc_game_run(uint64_t duration_ms, bool fullscreen, const char *options) {
    quit_requested = false;
    stcc_frontend_initialize();

    const char *error = stcc_game_startup(fullscreen, options);
    if (error) {
        fprintf(stderr, "STCC startup: %s\n", error);
        return 1;
    }

    uint64_t begin = stcc_host_ticks();
    while (!quit_requested) {
        stcc_host_pump();
        if (duration_ms && stcc_host_ticks() - begin >= duration_ms)
            break;
        stcc_run_pending_dialog();
        if (!stcc_display.menu_open && !stcc_frontend.window_inactive) {
            stcc_sample_viewport_keys();
            stcc_game_update();
        }
    }
    /* A timed capture and a canceled media request must leave the profile
     * untouched. Only an explicit quit persists the current player state. */
    if (quit_requested) {
        stcc_restore_playback_settings();
        stcc_save_learning_file();
        stcc_save_profile();
    }
    return 0;
}

/* Hosts may capture the last frame before releasing the display. Close
 * geometry and all loaded models before their backing track and motion data. */
void stcc_game_close(void) {
    stcc_frontend_close();
    stcc_release_sounds();
    stcc_release_track_objects();
    stcc_effects_clear();
    stcc_close_geometry();
    stcc_close_models();
    stcc_close_starting_paths();
    stcc_release_race_resources();
    stcc_clear_backdrop();
    stcc_reset_sky();
    stcc_clear_player_inputs();
    stcc_close_recordings();
    stcc_release_sprite_spans();
    stcc_close_sprites();
    stcc_close_images();
    stcc_disconnect_controllers();
    stcc_close_display();
    stcc_release_credits_frame();
    stcc_close_scene();
    stcc_close_scaled_images();
    stcc_reset_view_size();
    stcc_release_matrix_stack();
    stcc_reset_learning();
    stcc_platform_close();
}
