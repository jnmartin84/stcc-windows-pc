#include "sky.h"
#include "race_options.h"
#include "menu_assets.h"
#include "images.h"
#include "palette.h"
#include "image_queue.h"

void stcc_load_loading_strip(void) {
    stcc_release_images(STCC_LOADING_STRIP, 1);
    stcc_load_sheet("Resource/MENU.MRG", 24, STCC_LOADING_STRIP, 1);
}

static void load_menu(const char *sheet, unsigned background, unsigned last) {
    stcc_reset_dynamic_palette();
    const StccImageRun runs[] = {{background, background, 1}, {2, 2, last - 1}};
    stcc_load_sheet_runs(sheet, runs, 2);
    stcc_select_backdrop(background, 640, 480);
    stcc_center_backdrop();
}

void stcc_load_mode_menu(void) {
    stcc_clear_images();
    stcc_reset_sprites();
    load_menu("Resource/MENU.MRG", stcc_active_side(), 24);
}

void stcc_release_mode_menu(void) {
    stcc_clear_backdrop();
    stcc_release_images(stcc_active_side(), 1);
    stcc_release_images(2, 23);
    stcc_reset_sprites();
}

void stcc_load_records_menu(void) {
    load_menu("Resource/RECORD.MRG", 0, 42);
}

void stcc_release_records_menu(void) {
    stcc_clear_backdrop();
    stcc_release_images(0, 1);
    stcc_release_images(2, 41);
    stcc_reset_sprites();
}
