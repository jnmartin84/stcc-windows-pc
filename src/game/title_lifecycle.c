#include "car_variants.h"
#include "sky.h"
#include "replay.h"
#include "replay_settings.h"
#include "race_options.h"
#include "display.h"
#include "sound_events.h"
#include "attract_controller.h"
#include "frontend.h"
#include "cd_player.h"
#include "player_input.h"
#include "menu.h"
#include "race_records.h"
#include "images.h"
#include "session_control.h"
#include "render.h"
#include "model_owners.h"
#include "title_lifecycle.h"
#include "title.h"
#include "title_assets.h"

static void prepare_title_cars(void) {
    if (stcc_session.title_cars_prepared)
        return;
    for (unsigned car = 0; car < STCC_TOURING_CARS; ++car)
        stcc_reload_car_model(car);
    stcc_session.title_cars_prepared = true;
}

/* Display changes and a forced title return share this order. */
void stcc_restart_title(void) {
    stcc_load_title_sheet();
    stcc_session.title_cars_prepared = false;
    stcc_restore_selection_models();
    prepare_title_cars();
    stcc_session.replay_mode = STCC_REPLAY_OFF;
    stcc_session.interactive = false;
    stcc_stop_track();
    stcc_run.pause_allowed = false;
    stcc_exit_to_title();
    stcc_run.title_returned = 1;
    stcc_menu.page = STCC_PAGE_ALTERNATE_START;
    stcc_restart_attract();
    stcc_frontend.title_active = false;
    stcc_session.paired_active = false;
    stcc_menu.title_skip = 1;
}

/* Save and restore replay settings before releasing the race display. */
void stcc_leave_race(void) {
    if (stcc_display.racing) {
        const StccRaceOptions *options = &stcc_options;
        stcc_run.pause_allowed = false;
        stcc_reset_sounds();
        if (options->game_mode == STCC_MODE_TIME_TRIAL && !options->trial_variant &&
            stcc_replaying())
            stcc_save_trial_ghost();
        stcc_restore_playback_settings();
        stcc_exit_to_title();
        stcc_run.title_returned = 1;
        stcc_session.return_to_menu = false;
        stcc_session.paired_active = false;
        stcc_leave_race_display();
        stcc_end_lead_animation();
    }
    stcc_restart_title();
}

static void initialize_title(void) {
    stcc_menu.page = STCC_PAGE_TITLE_INIT;
    stcc_menu.title_ticks = 0;
    stcc_menu.title_choice = 0;
    stcc_menu.mode_choice[STCC_SIDE_ARCADE] = 0;
    stcc_menu.mode_choice[STCC_SIDE_PC] = 0;
    stcc_menu.title_phase = STCC_TITLE_READY;
    stcc_menu.title_shade = -255;
    stcc_menu.mode_available[STCC_SIDE_PC][1] = 0;
    stcc_refresh_mode_unlocks();
    stcc_menu.mode_available[STCC_SIDE_PC][3] = 1;
    stcc_menu.mode_available[STCC_SIDE_PC][7] = (uint8_t)(stcc_menu.calendar_mode != 0);
}

void stcc_initialize_title(void) {
    stcc_menu.title_skip = 0;
    stcc_session.paired_active = false;
    prepare_title_cars();
    initialize_title();
    stcc_load_title_sheet();
    stcc_set_presentation(false);
    stcc_menu.choice_offset = 0;
    stcc_menu.choice_spacing = 0;
    if (stcc_session.return_to_menu) {
        stcc_session.return_to_menu = false;
        stcc_menu.page = STCC_PAGE_MODE_START;
        return;
    }
    if (stcc_run.title_returned == 1) {
        if (stcc_at_title_menu()) {
            stcc_menu.page = STCC_PAGE_TITLE_START;
            return;
        }
        if (stcc_current_demo() == STCC_DEMO_CYCLE_END)
            stcc_menu.title_shade = 0;
        stcc_menu.page = STCC_PAGE_PRIMARY_START;
        return;
    }
    stcc_run.title_returned = 1;
    stcc_menu.page = STCC_PAGE_ALTERNATE_START;
}

void stcc_begin_splash(bool primary) {
    if (!primary && stcc_menu.title_skip) {
        stcc_menu.title_skip = false;
        stcc_menu.page = STCC_PAGE_TITLE_START;
        return;
    }
    stcc_menu.title_countdown = 120;
    stcc_load_splash(primary);
    if (!primary)
        stcc_menu.title_shade = -255;
    stcc_set_presentation(true);
    stcc_menu.title_phase = STCC_TITLE_APPEAR;
    stcc_menu.page = primary ? STCC_PAGE_PRIMARY_SHOW : STCC_PAGE_ALTERNATE_SHOW;
}

void stcc_update_splash(bool primary) {
    switch (stcc_menu.title_phase) {
    case STCC_TITLE_APPEAR:
        stcc_title_fade_in();
        break;
    case STCC_TITLE_READY:
        if (--stcc_menu.title_countdown == 0)
            stcc_menu.title_phase = STCC_TITLE_LEAVE;
        break;
    case STCC_TITLE_LEAVE:
        stcc_menu.title_shade -= 24;
        if (stcc_menu.title_shade > -255)
            break;
        stcc_menu.title_shade = -255;
        stcc_menu.title_phase = STCC_TITLE_READY;
        stcc_menu.page = primary ? STCC_PAGE_ALTERNATE_START : STCC_PAGE_TITLE_START;
        stcc_release_splash(primary);
        break;
    }
}

void stcc_begin_title(void) {
    stcc_menu.title_countdown = 300;
    stcc_draw_start_prompt(false);
    stcc_draw_title_logo();

    /* Always start with the arcade background. PC Side switches on its first input tick. */
    stcc_menu.alternate_backdrop = false;
    stcc_select_backdrop(52, 640, 480);
    stcc_center_backdrop();
    stcc_set_presentation(true);
    stcc_menu.title_phase = STCC_TITLE_APPEAR;
    stcc_menu.page = STCC_PAGE_TITLE_INPUT;
}

void stcc_refresh_mode_unlocks(void) {
    stcc_menu.mode_available[STCC_SIDE_ARCADE][1] = stcc_progression.arcade_progress >= 2;
    stcc_menu.mode_available[STCC_SIDE_ARCADE][2] = stcc_progression.arcade_progress >= 1;
    /* Opening the mode menu can grant this unlock, but cannot revoke it. */
    if (stcc_progression.pc_progress >= 1)
        stcc_menu.mode_available[STCC_SIDE_PC][1] = 1;
}
