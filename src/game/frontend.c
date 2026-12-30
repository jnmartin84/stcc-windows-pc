/* Window focus, application menus and modal dialogs. In-race pausing is
 * separate and continues drawing the race without advancing simulation. */
#include "frontend.h"
#include "asset_path.h"
#include "cd_player.h"
#include "devices.h"
#include "display.h"
#include "game_error.h"
#include "game_settings.h"
#include "session_control.h"
#include "palette.h"
#include "platform.h"
#include "sound_bank.h"
#include "sound_events.h"
#include "startup.h"

#include <stdlib.h>

StccFrontend stcc_frontend;
static void (*pending_dialog)(void);

void stcc_frontend_initialize(void) {
    stcc_frontend = (StccFrontend){.saved_music_track = -1};
    pending_dialog = NULL;
}

void stcc_frontend_close(void) {
    stcc_platform_release_pause();
    pending_dialog = NULL;
}

static void suspend_music(void) {
    if (stcc_frontend.saved_music_track < 1) {
        uint32_t track = stcc_current_track(stcc_session.paused);
        stcc_sound.restart_track = track;
        stcc_frontend.saved_music_track = (int32_t)track;
    }

    stcc_pause_track();
}

static void resume_music(void) {
    if (stcc_frontend.saved_music_track > 1) {
        stcc_play_track((uint8_t)stcc_frontend.saved_music_track, true);
        stcc_sound.restart_track = 0;
        stcc_frontend.saved_music_track = -1;
    }
}

void stcc_load_pause_background(void) {
    char *path = stcc_asset_path(STCC_APP_DIR, "PAUSE_BG.BMP");
    if (!path)
        stcc_fatal("Cannot allocate pause background path");

    const char *failure = stcc_platform_load_pause(path);
    free(path);
    if (failure)
        stcc_fatal(failure);
}

static void draw_pause_background(void) {
    const char *failure = stcc_platform_draw_pause();
    if (failure)
        stcc_fatal(failure);
}

static void suspend_game(bool modal_dialog) {
    /* A dialog over an existing options screen leaves its audio alone. */
    if (!modal_dialog || !stcc_display.racing || !stcc_session.paused) {
        suspend_music();
        if (stcc_display.racing) {
            if (!stcc_frontend.title_active)
                stcc_save_vehicle_volumes(stcc_session.paired_active);

            stcc_stop_all_sounds();
        }
    }

    if (stcc_display.racing)
        stcc_apply_palette();
}

static void resume_game(void) {
    if (!stcc_display.racing) {
        resume_music();
        return;
    }

    if (!stcc_session.paused) {
        resume_music();
        if (!stcc_frontend.title_active && !stcc_session.scores_active &&
            !stcc_run.special_player) {
            stcc_start_vehicle_sounds(stcc_session.paired_active);
            stcc_restore_vehicle_volumes(stcc_session.paired_active);
        }
    }

    if (stcc_settings.half_height == 1)
        stcc_clear_frames();
    stcc_apply_palette();
}

void stcc_set_menu_open(bool open) {
    if (open == stcc_display.menu_open)
        return;

    if (open) {
        stcc_enter_menu_display();
        suspend_game(false);
        stcc_load_pause_background();
    } else {
        stcc_leave_menu_display();
        resume_game();
    }

    stcc_display.menu_open = open;
    stcc_set_dialog_focus(open);
    if (open)
        draw_pause_background();
}

#ifndef STCC_DREAMCAST
void stcc_frontend_focus(bool active) {
    if (!active) {
        if (!stcc_frontend.window_inactive) {
            stcc_record_cursor_change(true);
            suspend_music();
            stcc_frontend.window_inactive = true;
        }
        stcc_platform_release_pause();
        return;
    }

    if (stcc_frontend.window_inactive) {
        stcc_frontend.window_inactive = false;
        if (stcc_display.menu_open) {
            stcc_load_pause_background();
            draw_pause_background();
        } else {
            stcc_record_cursor_change(false);
        }
    }

    /* The original refreshes devices even on duplicate focus events. */
    stcc_apply_palette();
    stcc_reconnect_controllers();
    if (!stcc_session.paused && !stcc_display.menu_open)
        resume_music();
}
#endif

void stcc_schedule_dialog(void (*action)(void)) {
    if (stcc_display.menu_open) {
        action();
        return;
    }
    if (pending_dialog)
        return;

    suspend_game(true);
    if (stcc_session.scene != STCC_SCENE_NETWORK) {
        stcc_load_pause_background();
        draw_pause_background();
    }
    stcc_enter_menu_display();

    pending_dialog = action;
}

void stcc_run_pending_dialog(void) {
    if (!pending_dialog)
        return;

    pending_dialog();
    stcc_clear_frames();
    pending_dialog = NULL;

    stcc_leave_menu_display();
}
