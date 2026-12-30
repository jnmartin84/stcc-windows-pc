#include "car_variants.h"
#include "fixed_point.h"
#include "sky.h"
#include "menu_scores.h"
#include "session_control.h"
#include "race_rules.h"
#include "race_text.h"
#include "image_queue.h"
#include "display.h"
#include "game_settings.h"
#include "control_settings.h"
#include "race_options.h"
#include "player_input.h"
#include "platform.h"
#include "installation.h"
#include "mrg.h"
#include "images.h"
#include "sound_events.h"
#include "render.h"
#include "timer.h"
#include <stdlib.h>
#include "game_error.h"

/* Heights in source pixels for each tile in the two result archives. */
static const uint16_t normal_heights[] = {480, 52, 52, 4,  8,  48, 32, 32, 48, 160, 32, 32,
                                          24,  52, 30, 30, 30, 30, 30, 30, 30, 30,  30, 30,
                                          30,  30, 30, 24, 24, 24, 24, 20, 16, 48};
static const uint16_t standings_heights[] = {30, 24, 24, 24, 30, 30, 30, 30, 30, 30, 30, 30, 30,
                                             30, 30, 30, 72, 32, 32, 24, 24, 24, 24, 24, 24, 24,
                                             30, 24, 32, 32, 40, 24, 32, 72, 32, 32, 48};
static const uint32_t large_items[] = {19, 20, 21, 22, 23, 24, 19, 20, 21, 22, 25, 25};
static const uint32_t small_rows[] = {0, 1, 2, 3, 3, 4, 0, 1, 2, 3, 5, 5};
static const uint32_t player_x[] = {24, 32, 32, 40, 40, 48, 48, 56};
static const uint32_t name_limits[] = {3, 3, 7, 7};

typedef struct MenuFiles {
    const char *file[2];
} MenuFiles;

static const MenuFiles japanese_files = {{"Data/Res_Jpn/RESULT_X.MRG", "Data/Res_Jpn/RESULT.MRG"}};
static const MenuFiles english_files = {{"Data/Res_Usa/RSLT_XE.MRG", "Data/Res_Usa/RSLT_E.MRG"}};
static const MenuFiles special_files = {{"Data/Resource/FSRSLT_X.MRG", "Data/Resource/FSRSLT.MRG"}};

enum ScorePhase {
    SCORE_LOAD,
    SCORE_STANDINGS_TITLE,
    SCORE_STANDINGS_ENTRY,
    SCORE_RESULTS_TITLE,
    SCORE_RESULTS_ENTRY,
    SCORE_WAIT_FOR_RACE,
    SCORE_SLIDE_IN,
    SCORE_SHOW,
    SCORE_CLOSED
};

enum {
    MUSIC_CHOICES = 4,
    ACCEPT_SCORE = 0xf70
};

static struct {
    enum ScorePhase phase;
    uint32_t page, slide_y, cursor_y, blink, score_item, ticks;
    const uint16_t *heights;
    unsigned sprite_count, name_format, input_mode, selected;
    uint32_t packed_times[8];
    bool standings, half_height, open;
} menu;

void stcc_begin_scores(uint32_t page) {
    if (stcc_i32(page) < 0)
        page = 0;
    else if (page > 7)
        page = 7;
    if (stcc_session.race_layout == STCC_RACE_LAYOUT_PAIRED)
        page = 3;

    menu.phase = SCORE_LOAD;
    menu.page = page;
    menu.standings = page == 3 || page == 6;
    stcc_session.score_status = STCC_SCORES_LOADING;
}

static void draw_sprite(uint32_t x, uint32_t y, unsigned item, uint32_t row) {
    if (item >= menu.sprite_count)
        stcc_fatal("Unknown result sprite");
    stcc_queue_tile(x, y, (uint16_t)item, row, menu.heights[item]);
}

static void draw_letters(uint32_t x,
                         uint32_t y,
                         unsigned item,
                         const uint8_t *text,
                         unsigned spacing,
                         unsigned maximum) {
    for (unsigned i = 0; i < maximum && text[i]; ++i) {
        unsigned glyph = text[i] - 'A';
        if (text[i] == ' ')
            glyph = 27;
        else if (text[i] == '.')
            glyph = 26;
        else if (glyph > 28)
            glyph = 0;
        draw_sprite(x, y, item, glyph);
        x += spacing;
    }
}

/* Packed times store their leftmost digit in the second nibble. The two
 * separators advance by six and ten pixels regardless of the digit sheet's advance. */
static uint32_t
draw_time(uint32_t x, uint32_t y, uint32_t spacing, uint32_t packed, unsigned item) {
    for (unsigned digit = 1; digit <= 7; ++digit) {
        if (digit == 3 || digit == 5) {
            draw_sprite(x, y, item, digit == 3 ? 10 : 11);
            x += digit == 3 ? 6 : 10;
        }
        unsigned value = (packed >> (digit * 4)) & 15;
        if (digit != 1 || value)
            draw_sprite(x, y, item, value);
        x += spacing;
    }
    return x;
}

static void draw_cursor(void) {
    if (stcc_i32(menu.blink) % 16 >= 8)
        return;
    unsigned offset =
        !menu.standings && stcc_settings.half_height && stcc_display_format().width == 320 ? 2 : 0;
    unsigned item = menu.standings ? (menu.selected == 0 ? 33 : 35) : 2;
    draw_sprite(16, menu.cursor_y + offset, item, 0);
}

/* The race owns names, cars and finishing order. Only the packed time and
 * cursor need to be prepared once after the final order is known. */
static void prepare_rows(void) {
    menu.selected = stcc_session.positions[0] & 7;
    for (unsigned i = 0; i < 8; ++i) {
        const StccChampionshipRecord *entry = &stcc_race.championship[i];
        if (entry->entity >= 8)
            stcc_fatal("Invalid entity in the championship standings");
        bool unfinished = entry->entity == 0 && stcc_race.drivers[0].result == STCC_DID_NOT_FINISH;
        menu.packed_times[i] = unfinished ? 0 : stcc_pack_race_time(entry->time);
    }
}

static unsigned display_vehicle(const StccChampionshipRecord *entry) {
    return entry->vehicle < STCC_CAR_COUNT ? entry->vehicle : STCC_CAR_PROTO_ALT;
}

static void draw_standings(void) {
    uint32_t y = menu.slide_y - 34u, name_y, player, x, packed, mode;
    const StccChampionshipRecord *row;
    draw_sprite(32, y, 36, 0);
    draw_sprite(16, y + 52, 1, 0);
    draw_sprite(16, y + 156, 2, 0);
    y += 84;
    name_y = y + 8;
    row = &stcc_race.championship[0];
    if (!menu.selected) {
        menu.cursor_y = y;
        draw_cursor();
    }
    draw_sprite(16, name_y, 3, 0);
    draw_sprite(28, name_y + 32, display_vehicle(row) + 4, 0);
    draw_sprite(168, y, 16, row->entity);
    x = stcc_session.race_layout == STCC_RACE_LAYOUT_PAIRED ? 272 : 240;
    mode = menu.name_format;
    if (mode < 2) {
        x += 8;
        draw_letters(x, name_y, menu.score_item, row->name, 33, name_limits[mode]);
        x += 128;
    } else {
        draw_letters(x, name_y, menu.score_item, row->name, 16, name_limits[mode]);
        x += 112;
    }
    x += 48;
    if (stcc_session.race_layout != STCC_RACE_LAYOUT_PAIRED) {
        packed = menu.packed_times[0];
        if (packed)
            draw_time(x, y, 24, packed, 30);
        else
            draw_sprite(x, y, 32, 0);
    }
    draw_sprite(232, name_y + 38, large_items[display_vehicle(row)], 0);
    draw_sprite(568, name_y + 38, 27, (row->transmission & 1));
    y += 104;
    name_y = y + 4;
    for (player = 1; player < 8; ++player) {
        row = &stcc_race.championship[player];
        if (player == menu.selected) {
            menu.cursor_y = y;
            draw_cursor();
        }
        draw_sprite(16, name_y + 4, 3, player);
        x = stcc_session.race_layout == STCC_RACE_LAYOUT_PAIRED ? 80 : 72;
        draw_sprite(x, y, 26, row->entity);
        x += 40;
        if (stcc_session.race_layout == STCC_RACE_LAYOUT_PAIRED)
            x += 48;
        mode = menu.name_format;
        if (mode < 2) {
            x += 8;
            draw_letters(x, y, menu.score_item, row->name, 33, name_limits[mode]);
            x += 107;
        } else {
            draw_letters(x, y, menu.score_item, row->name, 16, name_limits[mode]);
            x += 112;
        }
        x += 16;
        if (stcc_session.race_layout == STCC_RACE_LAYOUT_PAIRED)
            x += 2;
        else {
            packed = menu.packed_times[player];
            if (packed)
                x = draw_time(x, y, 16, packed, 29);
            else {
                x += 48;
                draw_sprite(x, y, 32, 0);
                x += 14;
            }
        }
        draw_sprite(x, y, display_vehicle(row) + 4, 0);
        x += 140;
        if (stcc_session.race_layout == STCC_RACE_LAYOUT_PAIRED)
            x += 2;
        draw_sprite(x, name_y, 31, small_rows[display_vehicle(row)]);
        x += 80;
        draw_sprite(x, y, 28, (row->transmission & 1));
        y += 40;
        name_y += 40;
    }
}

static void draw_results(void) {
    uint32_t y = menu.slide_y;
    uint32_t name_y = y + 1, icon_y = y + 22, heading_y = y + 14, x, step;
    unsigned mode = menu.name_format;
    for (unsigned i = 0; i < 8; ++i) {
        const StccChampionshipRecord *row = &stcc_race.championship[i];
        x = player_x[i];
        draw_sprite(x, heading_y, 12, i);
        x += 16;
        draw_sprite(x, y, 13, 0);
        x += 16;
        draw_sprite(x, icon_y, 14, row->entity);
        draw_sprite(x + 42, icon_y, display_vehicle(row) + 15, 0);
        draw_letters(x, name_y, menu.score_item, row->name, mode < 2 ? 16 : 8, name_limits[mode]);
        x += (mode < 2 ? 14 : 7) + 48;
        if (menu.packed_times[i])
            draw_time(x, name_y, 16, menu.packed_times[i], 30);
        else
            draw_sprite(x + 8, name_y, 27, 0);
        if (i == menu.selected)
            menu.cursor_y = y;
        step = i & 1 ? 56 : 52;
        y += step;
        heading_y += step;
        icon_y += step;
        name_y += step;
    }
}

static void load_images(void) {
    const MenuFiles *files = menu.standings  ? &special_files
                             : stcc_japanese ? &japanese_files
                                             : &english_files;
    StccArchive archive = {0};
    menu.heights = menu.standings ? standings_heights : normal_heights;
    menu.sprite_count = menu.standings ? sizeof standings_heights / sizeof standings_heights[0]
                                       : sizeof normal_heights / sizeof normal_heights[0];
    stcc_clear_images();
    stcc_reset_sprites();
    const StccDisplayMode mode = stcc_display_format();
    if (mode.width != 320 && mode.width != 640)
        stcc_fatal("Result images require a 320 or 640 pixel display");

    const char *name = files->file[mode.width == 640];
    if (!stcc_archive_open(&archive, stcc_open_installed_asset(name), name))
        stcc_fatal(stcc_archive_error());

    bool loaded = stcc_load_images(&archive, 0, 0, menu.sprite_count);
    stcc_archive_close(&archive);
    if (!loaded)
        stcc_fatal(stcc_image_error());

    if (menu.page) {
        stcc_select_backdrop(0, mode.width, mode.height);
        stcc_center_backdrop();
    }
}

static void load_page(void) {
    stcc_set_presentation(true);
    menu.input_mode = stcc_controls.player[0].kind;
    menu.blink = 0;
    menu.open = false;
    menu.name_format = stcc_options.name_format & 3;
    menu.half_height = stcc_settings.half_height;
    stcc_reset_sounds();
    load_images();
    stcc_trigger_sound(40);
    menu.phase = menu.standings ? SCORE_STANDINGS_TITLE : SCORE_RESULTS_TITLE;
    stcc_hold_frame();
}

static void begin_slide(void) {
    prepare_rows();
    menu.slide_y = 490;
    menu.phase = SCORE_SLIDE_IN;
}

static void draw_music_choice(uint32_t choice) {
    if (stcc_i32(choice) < 0)
        choice = 0;
    else if (stcc_i32(choice) > MUSIC_CHOICES)
        choice = MUSIC_CHOICES;
    if (choice == 1)
        draw_sprite(472, 384, 31, 0);
    else if (choice)
        draw_sprite(496, 388, 32, choice - 2u);
}

static void choose_music(void) {
    uint32_t choice;
    if (menu.page)
        return;
    int pad = menu.input_mode == STCC_SATURN_PAD;
    uint16_t pressed = stcc_player_inputs[0].pressed;
    int poll_keyboard = !pad && (stcc_run.update_count & 1u);
    choice = stcc_session.music_choice;
    if ((pressed & (pad ? 8 : STCC_MENU_LEFT)) || (poll_keyboard && stcc_sample_key('L').held)) {
        --choice;
        stcc_session.music_choice = stcc_i32(choice) < 1 ? MUSIC_CHOICES : choice;
    } else if ((pressed & (pad ? 128 : STCC_MENU_RIGHT)) ||
               (poll_keyboard && stcc_sample_key('R').held)) {
        ++choice;
        stcc_session.music_choice = stcc_i32(choice) > MUSIC_CHOICES ? 1 : choice;
    }
    draw_music_choice(stcc_session.music_choice);
}

static void background_rows(void) {
    static const uint32_t rows[] = {0, 42, 94, 150, 202, 258, 310, 366, 418, 470, 0};
    unsigned i;
    if (!menu.half_height)
        for (i = 0; i < sizeof rows / sizeof rows[0]; ++i)
            draw_sprite(16, rows[i], 1, 0);
    draw_sprite(0, 146, 3, 0);
    draw_sprite(0, 254, 3, 0);
    draw_sprite(0, 362, 3, 0);
}

static void draw_frame(void) {
    uint32_t page, item, x;
    background_rows();
    draw_sprite(296, 420, 4, 0);
    draw_sprite(0, 10, 6, 0);
    draw_sprite(16, 10, 7, 0);
    if (!menu.page) {
        x = 472;
        item = menu.input_mode == STCC_SATURN_PAD ? 33 : 8;
    } else {
        x = 480;
        item = 5;
    }
    draw_sprite(x, 428, item, 0);
    if (!stcc_options.alternate_layout)
        draw_sprite(315, 96, 9, 0);
    page = menu.page;
    if (page != 2 && page != 5 && page != 7)
        draw_sprite(416, 46, 10, page);
    else
        draw_sprite(352, 46, 11, 0);
}

static void release_page(void) {
    stcc_set_presentation(false);
    stcc_release_images(0, menu.sprite_count);
    stcc_reset_sprites();
    stcc_clear_backdrop();
    stcc_session.scores_active = false;
    stcc_session.score_status = STCC_SCORES_FINISHED;
    menu.phase = SCORE_CLOSED;
}

static void draw_panel(void) {
    if (!menu.standings)
        draw_frame();

    /* The first frame at rest may be dismissed. Start its display timer
     * on the following tick, as in the original score screen. */
    if (menu.phase == SCORE_SLIDE_IN) {
        if (menu.open) {
            menu.phase = SCORE_SHOW;
            menu.ticks = 240;
        } else {
            menu.slide_y = menu.slide_y <= 42 ? 42 : menu.slide_y - 16;
            menu.open = menu.slide_y == 42;
        }
    } else {
        if (!menu.standings)
            draw_cursor();
        --menu.ticks;
    }

    if (menu.standings)
        draw_standings();
    else
        draw_results();
    choose_music();

    if ((menu.open && (stcc_player_inputs[0].pressed & ACCEPT_SCORE)) ||
        (menu.phase == SCORE_SHOW && stcc_i32(menu.ticks) < 0))
        release_page();
}

void stcc_update_scores(void) {
    stcc_session.scores_active = menu.phase != SCORE_CLOSED;
    menu.blink += 2;

    switch (menu.phase) {
    case SCORE_LOAD:
        load_page();
        break;

    case SCORE_STANDINGS_TITLE:
        menu.score_item = 17 + (menu.name_format >= 2);
        menu.phase = SCORE_STANDINGS_ENTRY;
        break;

    case SCORE_RESULTS_TITLE:
        if (!menu.page)
            stcc_session.music_choice = 1;
        menu.score_item = 28 + (menu.name_format >= 2);
        menu.phase = SCORE_RESULTS_ENTRY;
        break;

    case SCORE_STANDINGS_ENTRY:
    case SCORE_RESULTS_ENTRY:
        if (stcc_session.score_status == STCC_SCORES_LOADING) {
            if (menu.standings)
                stcc_set_presentation(true);
            else
                background_rows();
            stcc_session.score_status = STCC_SCORES_WAITING;
            menu.phase = SCORE_WAIT_FOR_RACE;
        } else {
            begin_slide();
        }
        if (!menu.standings) {
            draw_frame();
            choose_music();
        }
        break;

    case SCORE_WAIT_FOR_RACE:
        if (!menu.standings)
            draw_frame();
        if (stcc_session.score_status == STCC_SCORES_READY)
            menu.phase = menu.standings ? SCORE_STANDINGS_ENTRY : SCORE_RESULTS_ENTRY;
        choose_music();
        break;

    case SCORE_SLIDE_IN:
    case SCORE_SHOW:
        draw_panel();
        break;

    case SCORE_CLOSED:
        break;
    }
}
