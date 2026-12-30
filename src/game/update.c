#include "attract_controller.h"
#include "race_session.h"
#include "session_control.h"
#include "sound_events.h"
#include "update.h"
#include "game_error.h"
#include "render.h"
#include "player_input.h"
#include "matrix.h"
#include "model_owners.h"
#include "timer.h"
#include "scene_frame.h"

void stcc_game_update(void) {
    stcc_begin_matrix_stack();
    stcc_update_controls();

    /* A restart can release model packets. Resume the scene immediately so
     * the renderer never receives the retained frame after a restart. */
    if (!stcc_session.paused) {
        stcc_begin_scene_update();
        if (stcc_session.scene == STCC_SCENE_TITLE)
            stcc_set_frame_skip_limit(2);
        ++stcc_run.update_count;
        switch (stcc_session.scene) {
        case STCC_SCENE_TITLE:
            stcc_update_attract();
            break;
        case STCC_SCENE_RACE:
            stcc_update_race_session();
            break;
        case STCC_SCENE_NETWORK:
            stcc_fatal("Network scene is disabled in this build");
        default:
            stcc_fatal("Unknown main scene");
        }
    }
    stcc_update_music();
    stcc_render_frame();
    stcc_models_after_render();
}
