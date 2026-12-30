#include "sky.h"
#include "installation.h"
#include "menu.h"
#include "cd_player.h"
#include "title_assets.h"
#include "menu_playback.h"
#include "images.h"
#include "palette.h"
#include "game_error.h"
#include "image_queue.h"
#include "display.h"
#include "frontend.h"
#include "timer.h"
#include "model_owners.h"
#include <string.h>

static const char title_sheet[] = "Resource/TITLE.MRG";

void stcc_load_splash(bool primary) {
    unsigned slot = primary ? 50 : 51;
    stcc_reset_dynamic_palette();
    stcc_load_sheet(title_sheet, primary ? 0 : 1, slot, 1);
    stcc_select_backdrop(slot, 640, 480);
    stcc_center_backdrop();
}

void stcc_release_splash(bool primary) {
    stcc_release_images(primary ? 50 : 51, 1);
    stcc_clear_backdrop();
}

void stcc_load_title_sheet(void) {
    stcc_clear_images();
    stcc_reset_dynamic_palette();
    stcc_load_sheet(title_sheet, 2, 52, 25);
    stcc_menu.title_frame = 0;
}

/* Keep images 75 and 76 for the transition out of the title screen. */
void stcc_release_title_sheet(void) {
    stcc_clear_backdrop();
    stcc_release_images(52, 23);
    stcc_reset_sprites();
}

void stcc_load_demo_overlay(void) {
    /* Keep the original palette update order across the four runs. */
    static const StccImageRun runs[] = {{4, 54, 2}, {25, 75, 36}, {2, 52, 1}, {81, 131, 1}};
    stcc_reset_dynamic_palette();
    stcc_load_sheet_runs(title_sheet, runs, 4);
    stcc_frontend.title_active = true;
}

void stcc_release_demo_overlay(void) {
    stcc_stop_demo_logo();
    stcc_select_color_filter(STCC_FILTER_FULL);
    stcc_clear_images();
    stcc_clear_backdrop();
    stcc_reset_sprites();
    stcc_leave_race_display();
    stcc_frontend.title_active = false;
    stcc_hold_frame();
    stcc_stop_track();
    stcc_end_lead_animation();
}

/* The event notice is composed from real TITLE.MRG artwork.
 * Both language variants use the original page and glyph coordinates. */
void stcc_load_calendar(uint32_t page, int32_t day, int32_t hour) {
    static const int16_t positions[2][6] = {{176, 392, 338, 392, 360, 392},
                                            {272, 392, 362, 392, 384, 392}};
    if (page >= 8)
        stcc_fatal("Calendar notice page is outside the artwork table");

    unsigned language = stcc_japanese;
    const int16_t *p = positions[language];
    const StccImageRun runs[] = {
        {65 + page * 2 + language, 0, 1}, {61 + language, 1, 1}, {63 + language, 2, 1}};
    stcc_reset_dynamic_palette();
    stcc_load_sheet_runs(title_sheet, runs, 3);
    stcc_select_backdrop(0, 640, 480);
    stcc_center_backdrop();
    stcc_blit_rows(0, 1, p[0], p[1], day * 32, 32);
    stcc_blit_rows(0, 2, p[2], p[3], (hour / 10) * 32, 32);
    stcc_blit_rows(0, 2, p[4], p[5], (hour % 10) * 32, 32);
    stcc_release_images(1, 2);
}

void stcc_release_calendar(void) {
    stcc_clear_backdrop();
    stcc_release_images(0, 1);
}
