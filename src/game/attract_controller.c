#include "geometry_view.h"
#include "fixed_point.h"
#include "timer.h"
#include "player_input.h"
#include "race_rules.h"
#include "race_records.h"
#include "model_owners.h"
#include "menu.h"
#include "session_control.h"
#include "race_options.h"
#include "sound_events.h"
#include "render.h"
#include "attract_controller.h"
#include "menu_playback.h"
#include "menu_lifecycle.h"
#include "title.h"
#include "title_assets.h"
#include "effect_nodes.h"
#include "vehicle_effects.h"
#include "scene_frame.h"
#include "display.h"

/* One stage runs per update. The transition locks input until the title
 * assets and all cameras for the next demonstration are ready. */
typedef enum AttractStage {
    ATTRACT_INIT,
    ATTRACT_START,
    ATTRACT_TRANSITION,
    ATTRACT_RACE_START,
    ATTRACT_WAIT,
    ATTRACT_PLAY,
    ATTRACT_RETURN,
    ATTRACT_MENU
} AttractStage;

static struct {
    AttractStage stage;
    StccDemo selection;
    int remaining, delay;
    bool menu_pending;
} attract;

StccDemo stcc_current_demo(void) {
    return attract.selection;
}

bool stcc_at_title_menu(void) {
    return attract.stage == ATTRACT_MENU;
}

void stcc_restart_attract(void) {
    attract.stage = ATTRACT_INIT;
}

static void initialize(void) {
    stcc_session.interactive = false;
    stcc_set_view_scale(STCC_DEFAULT_FOCAL_LENGTH);
    stcc_reset_sounds();
    stcc_effects_reset();
    attract.menu_pending = false;
    attract.selection = STCC_DEMO_FIRST;
    attract.stage = ATTRACT_START;
}

static void enter_demo(void) {
    stcc_options.game_mode = STCC_MODE_CHAMPIONSHIP;
    stcc_session.race_modifier = 0;
    stcc_timing.flipped = false;
    stcc_scene.view_flip = 0;
    stcc_race.setup.reversed = 0;
    stcc_race_stats.hud[0].phase = STCC_HUD_FIRST;
    stcc_enter_race_display(true);
    stcc_load_attract_model();
    if (attract.selection == STCC_DEMO_RANKINGS)
        stcc_begin_ranking_demo();
    else {
        if (attract.selection == STCC_DEMO_CYCLE_END)
            attract.selection = STCC_DEMO_FIRST;
        stcc_begin_recorded_demo(attract.selection);
    }
    stcc_load_demo_overlay();
    attract.stage = ATTRACT_RACE_START;
}

static void start_race(void) {
    static const uint32_t sounds[] = {0x23, 0x24, 0x25, 0x24};
    attract.stage = ATTRACT_WAIT;
    attract.remaining = 210;
    attract.delay = 2;
    stcc_trigger_sound(sounds[attract.selection]);
}

static void fade_in(void) {
    if (stcc_menu.title_shade > 0) {
        stcc_menu.title_shade -= 24;
        if (stcc_menu.title_shade < 0)
            stcc_menu.title_shade = 0;
    }
}

static void play(void) {
    if (attract.delay)
        --attract.delay;

    bool ranking = attract.selection == STCC_DEMO_RANKINGS;
    if (attract.remaining < 10) {
        if (ranking && stcc_menu.title_shade < 255) {
            stcc_menu.title_shade += 24;
            if (stcc_menu.title_shade >= 255)
                stcc_menu.title_shade = 255;
        }
    } else if (!ranking || !attract.delay) {
        fade_in();
    }

    StccDemoFrame frame = ranking ? stcc_update_ranking_demo() : stcc_update_recorded_demo();
    if (frame.reveal)
        --attract.remaining;
    if (stcc_i32(stcc_menu.title_ticks) % 40 >= 10)
        stcc_draw_start_prompt(ranking);
    stcc_effects_update();

    if (!frame.finished || stcc_session.interactive)
        return;
    stcc_menu.page = STCC_PAGE_TITLE_INIT;
    ++attract.selection;
    if (attract.selection == STCC_DEMO_CYCLE_END) {
        attract.stage = ATTRACT_START;
    } else {
        if (attract.selection == STCC_DEMO_THIRD)
            stcc_set_presentation(false);
        attract.stage = ATTRACT_RETURN;
    }
    stcc_release_demo_overlay();
}

/* Start takes effect after the next demo update. On the transition tick
 * the title and cameras are still loading and Start is ignored. */
void stcc_update_attract(void) {
    if (attract.stage == ATTRACT_INIT)
        stcc_begin_menu_repeat(&stcc_menu.repeat);

    ++stcc_menu.title_ticks;
    if (!attract.menu_pending && attract.stage != ATTRACT_MENU)
        stcc_draw_demo_logo();

    bool accept_start = attract.stage != ATTRACT_TRANSITION;
    switch (attract.stage) {
    case ATTRACT_MENU:
        stcc_set_frame_skip_limit(0);
        if (stcc_update_menu()) {
            stcc_session.interactive = false;
            enter_demo();
        }
        return;
    case ATTRACT_INIT:
        initialize();
        break;
    case ATTRACT_START:
        stcc_effects_reset();
        stcc_reset_vehicle_effects();
        attract.stage = ATTRACT_TRANSITION;
        break;
    case ATTRACT_TRANSITION:
        if (stcc_update_menu())
            enter_demo();
        break;
    case ATTRACT_RACE_START:
        start_race();
        break;
    case ATTRACT_WAIT:
        stcc_set_presentation(true);
        attract.stage = ATTRACT_PLAY;
        break;
    case ATTRACT_PLAY:
        play();
        break;
    case ATTRACT_RETURN:
        if (stcc_menu.title_shade > 0)
            fade_in();
        else
            attract.stage = ATTRACT_START;
        break;
    }

    if (attract.menu_pending) {
        stcc_reset_sounds();
        stcc_trigger_sound(0x43);
        stcc_menu.page = STCC_PAGE_TITLE_INIT;
        attract.menu_pending = false;
        attract.stage = ATTRACT_MENU;
        stcc_release_demo_overlay();
    } else if (accept_start && (stcc_player_inputs[0].pressed & STCC_MENU_START)) {
        attract.menu_pending = true;
        stcc_session.interactive = true;
        stcc_clear_frames();
    }
}
