#include "ending_scroll.h"
#include "game_error.h"
#include "title_lifecycle.h"
#include "game_settings.h"
#include "cd_player.h"
#include "display.h"
#include "frontend.h"
#include "platform.h"
#include "menu_assets.h"
#include "image_present.h"
#include "palette.h"
#include "sky.h"

/* The loading strip is decoded at the active pixel depth. */
static void resize_with_strip(StccDisplayMode mode) {
    stcc_resize_display(mode);
    stcc_load_loading_strip();
}

void stcc_change_display_mode(unsigned mode) {
    if (mode == stcc_display.selected_mode)
        return;
    stcc_set_menu_open(false);
    stcc_settings.display_mode = mode;
    stcc_display.racing = false;
    stcc_select_display_format(mode);
    stcc_black_backdrop(false);
    stcc_resize_display(stcc_display_format());
    stcc_load_loading_strip();
    stcc_stop_track();
    stcc_restart_title();
}

void stcc_enter_race_display(bool attract) {
    stcc_clear_frames();
    stcc_display.racing = true;
    if (attract) {
        stcc_clear_frames();
        stcc_show_loading_strip();
    }

    unsigned mode = stcc_settings.display_mode;
    stcc_display.saved_race_mode = mode;
    if (!attract)
        stcc_platform_release_pause();
    else if (mode == 1 || mode == 3) {
        /* Play the demo at full width while retaining the selected color depth. */
        stcc_settings.display_mode = mode - 1;
        stcc_select_display_format(mode - 1);
    }
    resize_with_strip(stcc_display_format());
    stcc_request_palette(STCC_PALETTE_SKY);
}

void stcc_leave_race_display(void) {
    /* Credits can finish during the replay or while showing results.
     * Both paths must release the fade before resizing the back buffers. */
    stcc_release_credits_frame();
    stcc_settings.display_mode = stcc_display.saved_race_mode;
    stcc_select_display_format(stcc_display.saved_race_mode);
    stcc_display.racing = false;
    resize_with_strip(stcc_display_format());
    stcc_request_palette(STCC_PALETTE_STANDARD);
}

void stcc_enter_menu_display(void) {
    if (stcc_display.menu_depth++)
        return;
    stcc_display.saved_menu_mode = stcc_settings.display_mode;
    stcc_settings.display_mode = 0;
    resize_with_strip(stcc_display_format());
    stcc_request_palette(STCC_PALETTE_STANDARD);
}

void stcc_leave_menu_display(void) {
    if (!stcc_display.menu_depth)
        stcc_fatal("Unpaired menu display exit");
    if (--stcc_display.menu_depth)
        return;

    stcc_settings.display_mode = stcc_display.saved_menu_mode;
    stcc_platform_release_pause();
    resize_with_strip(stcc_gameplay_format());
    stcc_request_palette(STCC_PALETTE_SKY);
    stcc_clear_frames();
}
