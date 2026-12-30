#include "sky.h"
#include "installation.h"
#include "race_hud_draw.h"
#include "selection_assets.h"
#include "palette.h"
#include "images.h"
#include "image_queue.h"
#include "scaled_image.h"
#include "mrg.h"
#include "game_error.h"
#include "render.h"

static void clear_images(void) {
    /* Scaled commands borrow image allocations until frame presentation.
     * Resource transitions replace the whole regular image pool, so discard
     * those pending commands before releasing their backing pixels. */
    stcc_reset_scaled_images();
    stcc_clear_images();
}

static void load_selection(const char *name, unsigned count) {
    clear_images();
    stcc_reset_sprites();
    stcc_load_sheet(name, 0, 0, count);
}

void stcc_load_car_choices(void) {
    load_selection("Resource/SELCAR.MRG", 39);
}

void stcc_load_name_entry(void) {
    load_selection("Resource/NE.MRG", 34);
}

void stcc_load_course_choices(void) {
    load_selection("Resource/GP.MRG", 60);
    stcc_select_backdrop(55, 640, 480);
}

void stcc_release_selection(void) {
    clear_images();
    stcc_clear_backdrop();
    stcc_reset_sprites();
}

/* VSTA.MRG stores the language-specific paired mode and time trial menus. */
static const uint8_t paired_mode_slots[2][8] = {{46, 38, 39, 40, 41, 36, 37, 57},
                                                {46, 32, 33, 34, 35, 30, 31, 57}};
static const uint8_t paired_option_slots[] = {
    55, 0,  1,  2,  3,  42,  43, 44, 45,  23,  24,  56,  62,  64,  68,  69,  65, 66, 58, 59,
    60, 61, 63, 67, 70, 71,  72, 73, 74,  75,  76,  77,  78,  79,  80,  81,  82, 83, 84, 85,
    86, 87, 88, 89, 90, 91,  92, 93, 94,  95,  96,  97,  98,  99,  100, 101, 4,  5,  8,  10,
    6,  7,  9,  57, 52, 118, 47, 48, 49,  50,  51,  11,  12,  13,  14,  15,  16, 17, 18, 19,
    20, 21, 22, 25, 26, 27,  28, 29, 102, 103, 104, 105, 106, 107, 109, 117};

static void load_paired_art(const uint8_t *slots, size_t count) {
    stcc_reset_dynamic_palette();

    StccArchive archive;
    if (!stcc_archive_open_data(&archive, "Resource/VSTA.MRG"))
        stcc_fatal(stcc_archive_error());

    bool ok = true;
    for (size_t i = 0; i < count && ok; ++i)
        ok = stcc_load_images(&archive, slots[i], slots[i], 1);
    stcc_archive_close(&archive);
    if (!ok)
        stcc_fatal(stcc_image_error());
}

void stcc_load_paired_modes(void) {
    clear_images();
    stcc_reset_sprites();
    load_paired_art(paired_mode_slots[!stcc_japanese], 8);
    stcc_center_backdrop();
    stcc_select_backdrop(46, 640, 480);
    stcc_blit_image(46, 57, 0, 14);
}

void stcc_release_paired_modes(void) {
    stcc_clear_backdrop();
    for (unsigned i = 0; i < 8; ++i)
        stcc_release_images(paired_mode_slots[!stcc_japanese][i], 1);
    stcc_reset_sprites();
}

void stcc_load_paired_choices(void) {
    load_paired_art(paired_option_slots, sizeof paired_option_slots);
    stcc_select_backdrop(55, 640, 480);
    stcc_center_backdrop();
}

void stcc_load_selection_transition(void) {
    static const uint8_t slot = 108;
    clear_images();
    stcc_reset_sprites();
    load_paired_art(&slot, 1);
}

void stcc_release_paired_choices(void) {
    stcc_clear_backdrop();
    for (size_t i = 0; i < sizeof paired_option_slots / sizeof *paired_option_slots; ++i)
        stcc_release_images(paired_option_slots[i], 1);
    stcc_release_images(108, 1);
    stcc_reset_sprites();
}

void stcc_load_paired_results(void) {
    static const uint8_t slots[] = {55,  0,   1,   2,  3,  42, 43, 44,  45, 53,  54,  56,
                                    62,  64,  68,  69, 65, 66, 58, 59,  60, 61,  63,  67,
                                    4,   5,   8,   10, 6,  7,  9,  57,  52, 118, 110, 111,
                                    112, 113, 114, 70, 82, 80, 23, 115, 116};
    clear_images();
    load_paired_art(slots, sizeof slots);
    stcc_select_backdrop(55, 640, 480);
    stcc_center_backdrop();
}

void stcc_load_trophy(unsigned slot) {
    stcc_set_presentation(false);
    stcc_clear_backdrop();
    clear_images();
    stcc_reset_sprites();
    stcc_load_sheet("Resource/TROPHY.MRG", slot, slot, 1);
    stcc_set_presentation(true);
}

void stcc_load_rankings(void) {
    clear_images();
    stcc_reset_sprites();
    stcc_clear_backdrop();
    stcc_load_sheet("Resource/RANKING.MRG", 0, 0, 67);
}

void stcc_load_demo_rankings(void) {
    stcc_select_ranking_sheet();
    stcc_load_sheet("Resource/ADVRANK.MRG", 0, 0, 23);
}

void stcc_load_garage(void) {
    /* Preserve the clean panel at slot zero. Slot one receives the edits. */
    static const StccImageRun runs[] = {{0, 0, 1}, {0, 1, 52}};
    stcc_reset_dynamic_palette();
    stcc_load_sheet_runs("Resource/CSU_DATA.MRG", runs, 2);
    stcc_select_backdrop(1, 640, 480);
    stcc_center_backdrop();
}

void stcc_release_garage(void) {
    stcc_clear_backdrop();
    stcc_release_images(0, 53);
}
