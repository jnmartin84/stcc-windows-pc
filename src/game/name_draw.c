#include "car_variants.h"
#include "fixed_point.h"
#include "geometry_view.h"
#include "vehicle_draw.h"
#include "vehicle_pose.h"
#include "matrix.h"
#include "sky.h"
#include "session_control.h"
#include "name_draw.h"
#include "menu_preview.h"
#include "race_result.h"
#include "image_queue.h"
#include "images.h"
#include "scaled_image.h"
#include "game_error.h"
#include <stddef.h>

/* The selection screen and name entry share a two-pass diagonal wipe.
 * Covering ends on the tenth tick, with the surface fully covered. */
void stcc_start_checker_wipe(void) {
    stcc_result_ui.checker_tick = 0;
}

StccCheckerWipe stcc_update_checker_wipe(unsigned image) {
    int progress = stcc_result_ui.checker_tick += 7;
    bool reveal = progress > 70;
    int remaining = reveal ? progress - 70 : progress;
    if (remaining > 69)
        remaining = 69;

    int feather = 16;
    for (int row = 0; row < 30; ++row, --remaining) {
        int edge = remaining > 40 ? 40 : remaining < 0 ? 0 : remaining;
        for (int column = 0; column < 40; ++column) {
            bool covered = column < edge || (column < feather + edge && ((row + column) & 1));
            if (covered != reveal) {
                int x = column * 16, y = row * 16;
                stcc_queue_rectangle(image, x, y, x, y, x + 15, y + 15);
            }
        }
        if (!edge && feather > 0)
            --feather;
    }

    if (progress > 140)
        return STCC_WIPE_FINISHED;
    return progress < 70 ? STCC_WIPE_COVERING : STCC_WIPE_REVEALING;
}

void stcc_select_prompt(bool highlighted) {
    stcc_result_ui.prompt = highlighted ? 1 : 2;
}

void stcc_reset_panel_animation(void) {
    for (unsigned i = 0; i < 2; ++i) {
        stcc_result_ui.motion[i] = 0;
        stcc_result_ui.direction[i] = 1;
    }
}

void stcc_animate_panel(void) {
    static const int last_frame[2] = {15, 9};
    for (unsigned i = 0; i < 2; ++i) {
        stcc_result_ui.motion[i] += stcc_result_ui.direction[i];
        if (!stcc_result_ui.motion[i] || stcc_result_ui.motion[i] == last_frame[i])
            stcc_result_ui.direction[i] = -stcc_result_ui.direction[i];
    }
}

void stcc_prepare_name_backdrop(uint32_t vehicle) {
    static const uint16_t portrait[STCC_CAR_COUNT] = {
        17, 18, 19, 20, 20, 21, 17, 18, 19, 20, 22, 22};
    static const uint16_t label[STCC_CAR_COUNT] = {23, 24, 25, 26, 26, 28, 23, 24, 25, 26, 29, 29};
    stcc_select_backdrop(33, 640, 480);
    stcc_center_backdrop();
    stcc_result_ui.prompt = 2;
    if (vehicle < STCC_CAR_COUNT) {
        stcc_name_entry.name_label = portrait[vehicle];
        stcc_name_entry.vehicle_label = label[vehicle];
    }
    stcc_name_entry.transmission_label = (uint16_t)(stcc_session.selection[0].transmission + 30u);
}

void stcc_draw_alphabet(void) {
    enum {
        VISIBLE_LETTERS = 27
    };

    StccNameEntry *entry = &stcc_name_entry;
    unsigned current = entry->character;
    if (current > 24)
        entry->scroll = 2;
    else if (current < 4)
        entry->scroll = 0;
    else if ((current == 24 && entry->previous_character == 23 && !entry->scroll) ||
             (current == 4 && entry->previous_character == 5 && entry->scroll == 2))
        entry->scroll = 1;

    entry->previous_character = current;
    for (unsigned i = 0; i < VISIBLE_LETTERS; ++i) {
        unsigned letter = entry->scroll + i;
        unsigned x = 40 + i * 21;
        bool selected = current == letter;
        stcc_queue_tile(x, 288, selected ? 13 : 14, letter, 40);
        if (selected)
            stcc_queue_tile(x, 256, stcc_run.update_count & 8 ? 16 : 15, 0, 32);
    }
}

static void draw_letters(unsigned blink_mask, int y) {
    bool small = stcc_result.name_format < 2;
    uint32_t x = small ? 164 : 152;
    uint32_t step = small ? 48 : 22;
    bool visible = y || (stcc_run.update_count & 8);
    for (unsigned i = 0; i < 8; ++i, x += step) {
        uint8_t character = stcc_result.name[i];
        if (!character)
            return;
        if (visible || !(blink_mask & (1u << i))) {
            uint32_t index = character == '.' ? 26 : stcc_extend8(character) - 'A';
            stcc_queue_tile(x, 124 + y, small ? 7 : 8, index, 36);
        }
    }
    stcc_fatal("Name text has no terminator in eight bytes");
}

static void draw_name_selection(void) {
    stcc_menu_projection(0x10000);
    bool accepted = stcc_result.name_phase == STCC_NAME_ACCEPT;
    bool flash = accepted && (stcc_run.update_count & 8);
    stcc_draw_portrait(flash ? 10 : 9, (uint16_t)stcc_name_entry.reveal);
    if (stcc_result.name_phase < STCC_NAME_EDIT)
        return;

    unsigned blink_mask = 0;
    if (accepted)
        blink_mask = 0xff;
    else if (stcc_result.name_phase == STCC_NAME_EDIT)
        blink_mask = 1u << stcc_name_entry.cursor;

    draw_letters(blink_mask, 0);
}

static void draw_name_summary(unsigned slide) {
    int shift = (int)(slide * 6 / 16);
    stcc_queue_tile(32, shift + 44, 12, 0, 104);
    stcc_queue_tile(144, shift + 44, 9, 0, 104);
    stcc_queue_tile(32, shift + 148, stcc_name_entry.name_label, 0, 64);
    draw_letters(1, shift - 60);
    stcc_queue_tile(30, slide + 288, 11, 0, 72);
    stcc_queue_tile(464, slide + 310, stcc_name_entry.transmission_label, 0, 50);
    stcc_queue_tile(94, slide + 336, stcc_name_entry.vehicle_label, 0, 24);
}

void stcc_draw_name_frame(void) {
    stcc_apply_view_scale();
    stcc_scene_identity();
    if (stcc_i32(stcc_name_entry.model_depth) < 0x2d0000) {
        uint32_t vector[3] = {0, 0xffff8000, stcc_name_entry.model_depth};
        stcc_scene_translate(vector);
        stcc_scene_rotate(STCC_X, 0x7333);
        StccVehiclePose *preview = &stcc_preview_car;
        stcc_draw_vehicle(preview, 1);
        preview->rotation[1] += 0x28fu;
    }

    if (stcc_result.name_phase < STCC_NAME_CONTRACT) {
        draw_name_selection();
        stcc_draw_name_panel(stcc_name_entry.position);
    } else {
        draw_name_summary(stcc_name_entry.position);
    }
    if (stcc_name_entry.selection_blink)
        stcc_queue_tile(330, 100, 32, 0, 160);
}
