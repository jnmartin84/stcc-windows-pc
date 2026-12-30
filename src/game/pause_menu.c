#include "pause_menu.h"
#include "cd_player.h"
#include "display.h"
#include "model_owners.h"
#include "player_input.h"
#include "race_hud_draw.h"
#include "race_options.h"
#include "race_records.h"
#include "race_view.h"
#include "replay.h"
#include "replay_settings.h"
#include "session_control.h"
#include "sound_bank.h"
#include "sound_events.h"
#include "vehicle_sound.h"

typedef enum PauseAction {
    PAUSE_RESUME,
    PAUSE_RESELECT,
    PAUSE_RESTART,
    PAUSE_EXIT,
    PAUSE_COUNT
} PauseAction;

static struct {
    PauseAction selection;
    int offset;
    unsigned blink;
    bool visible;
} menu;

static void open_menu(unsigned player) {
    stcc_session.pause_player = player;
    stcc_session.paused = true;
    menu.offset = 288;
    menu.selection = PAUSE_RESUME;
    menu.visible = true;

    stcc_stop_tire_sounds();
    stcc_save_vehicle_volumes(stcc_session.paired_active);
    stcc_stop_all_sounds();
    stcc_pause_track();
    stcc_quiet_menu_sounds();
}

static void draw_menu(void) {
    ++menu.blink;
    stcc_hud_sprite(192, 144, 86, 0);
    if (stcc_session.paired_active) {
        bool second = stcc_session.pause_player != 0;
        stcc_hud_sprite(second ? 400 : 200, 152, second ? 88 : 87, 0);
    }
    stcc_hud_sprite(228, 160, 81, 0);

    for (unsigned i = 0; i < PAUSE_COUNT; ++i) {
        bool highlighted = menu.selection == i && menu.blink % 32 < 24;
        stcc_hud_sprite(248, 200 + 32 * i, 82 + i, highlighted ? 0 : 1);
    }
    stcc_hud_sprite(16, 404, 80, 0);
}

static void select_action(PauseAction action) {
    stcc_session.paused = false;
    stcc_session.pause_player = UINT8_MAX;

    if (action == PAUSE_RESUME) {
        stcc_resume_music();
        if (!stcc_run.special_player) {
            stcc_start_vehicle_sounds(stcc_session.paired_active);
            stcc_restore_vehicle_volumes(stcc_session.paired_active);
        }
        return;
    }

    stcc_reset_sounds();
    stcc_race_stats.hud[0].phase = STCC_HUD_BEGIN;
    stcc_race_stats.hud[1].phase = STCC_HUD_BEGIN;

    if (action == PAUSE_RESTART) {
        stcc_start_replay_scene();
    } else {
        stcc_end_lead_animation();
        stcc_run.pause_allowed = false;
        if (action == PAUSE_RESELECT)
            stcc_hide_race_views();

        bool trial = stcc_options.game_mode == STCC_MODE_TIME_TRIAL;
        bool replay = stcc_replaying();
        if (trial && !stcc_options.trial_variant && replay)
            stcc_save_trial_ghost();

        if (action == PAUSE_EXIT) {
            stcc_restore_playback_settings();
            stcc_exit_to_title();
            stcc_run.title_returned = 1;
            stcc_session.return_to_menu = true;
            stcc_session.paired_active = false;
        } else {
            /* Preserve the opportunity to enter a new best time. */
            stcc_session.phase = trial && stcc_race_stats.best_changed && !replay
                                     ? STCC_SESSION_RESULTS_START
                                     : STCC_SESSION_BEGIN;
            stcc_restore_playback_settings();
            stcc_session.replay_mode = STCC_REPLAY_OFF;
        }
    }
    stcc_leave_race_display();
}

void stcc_handle_pause(unsigned player) {
    uint16_t pressed = stcc_player_inputs[player].pressed;
    if (!stcc_session.paused) {
        if (!stcc_run.pause_allowed || !(pressed & STCC_MENU_START))
            return;
        open_menu(player);
    }

    if (player != stcc_session.pause_player)
        return;

    /* The first nine ticks bring in the label. A held Start cannot also
     * select Resume on the tick that opens the menu. */
    if (menu.offset) {
        menu.offset -= 32;
        stcc_hud_sprite(16 - menu.offset, 404, 80, 0);
        return;
    }

    const uint16_t hide_panel = 0x70;
    bool confirm = pressed & STCC_MENU_START;
    if (!confirm) {
        if (pressed & STCC_MENU_UP) {
            if (menu.selection > PAUSE_RESUME)
                --menu.selection;
        } else if (pressed & STCC_MENU_DOWN) {
            if (menu.selection < PAUSE_EXIT)
                ++menu.selection;
        } else if ((pressed & hide_panel) == hide_panel) {
            menu.visible = !menu.visible;
        }
    }

    if (menu.visible)
        draw_menu();
    if (confirm)
        select_action(menu.selection);
}
