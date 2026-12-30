#include "car_variants.h"
#include "render.h"
#include "race_options.h"
#include "sky.h"
#include "vehicle_pose.h"
#include "player_input.h"
#include "session_control.h"
#include "sound_events.h"
#include "name_entry.h"
#include "name_draw.h"
#include "menu_preview.h"
#include "race_result.h"
#include "selection_assets.h"
#include "images.h"
#include "scene_frame.h"
#include "game_error.h"
#include <stdint.h>
#include <string.h>

enum {
    LETTER_ERASE = 27,
    LETTER_DONE,
    LETTER_COUNT
};

static const uint8_t alphabet[LETTER_COUNT] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ...";
static const uint8_t short_names[5][8] = {"SEX", "XXX", "XX.", "X.X", "KKK"};
static const uint8_t long_names[13][8] = {"SEX....",
                                          ".SEX...",
                                          "..SEX..",
                                          "...SEX.",
                                          "....SEX",
                                          "XXX....",
                                          "XX.....",
                                          "X.X....",
                                          "KKK....",
                                          ".KKK...",
                                          "..KKK..",
                                          "...KKK.",
                                          "....KKK"};

static unsigned name_length(void) {
    return stcc_result.name_format < 2 ? 3 : 7;
}

void stcc_begin_name_entry(void) {
    stcc_reset_sounds();
    stcc_result.name_format = stcc_options.name_format;
    stcc_result.course = stcc_session.selection[0].flags;
    stcc_run.update_count = 0;

    stcc_set_presentation(false);
    stcc_reset_sounds();
    stcc_set_presentation(true);
    stcc_name_entry = (StccNameEntry){0};
    stcc_load_name_entry();
    stcc_start_checker_wipe();
    stcc_select_backdrop(33, 640, 480);
    stcc_center_backdrop();
    stcc_send_sound(77);
    stcc_result.name_phase = STCC_NAME_COVER;
}

static void prepare_preview(void) {
    unsigned vehicle = stcc_session.selection[0].vehicle;
    if (vehicle >= STCC_CAR_COUNT)
        stcc_fatal("Name entry has no preview color for this vehicle");

    stcc_result.vehicle = vehicle;
    stcc_result.transmission = stcc_session.selection[0].transmission & 1u;
    stcc_result.course &= 7u;
    stcc_result.name_format &= 3u;
    memset(stcc_result.name, 0, sizeof stcc_result.name);
    memset(stcc_result.name, '.', name_length());

    stcc_reset_preview_car();
    /* Both prototypes use the first body's preview. */
    stcc_preview_car.kind =
        vehicle == STCC_CAR_PROTO_ALT ? STCC_KIND_PROTO : stcc_car_variants[vehicle].body;
    stcc_preview_car.display_kind = STCC_DISPLAY_PLAYER;
    stcc_name_entry.model_depth = 0x2d0000;
    stcc_name_entry.reveal = 10;
    stcc_name_entry.position = 320;
    stcc_result.name_timer = 1470;
    stcc_result_ui.display_timer = stcc_result.name_timer;

    stcc_reset_panel_animation();
    stcc_prepare_name_backdrop(vehicle);
    stcc_trigger_sound(45);
    stcc_result.name_phase = STCC_NAME_REVEAL;
    stcc_set_presentation(false);
}

static void reveal_preview(void) {
    stcc_set_presentation(true);
    stcc_draw_name_frame();

    StccCheckerWipe progress = stcc_update_checker_wipe(0);
    if (progress == STCC_WIPE_REVEALING) {
        if (stcc_name_entry.position)
            stcc_name_entry.position -= 32;
        if (stcc_name_entry.reveal)
            --stcc_name_entry.reveal;
    } else if (progress == STCC_WIPE_FINISHED) {
        stcc_name_entry.selection_blink = true;
        stcc_name_entry.reveal = 0;
        stcc_result.name_phase = STCC_NAME_EDIT;
    }
}

/* With a full name the only choices are erase and finish. While typing,
 * the selected letter is already visible in the current character cell. */
static void edit_name(StccNameEntry *entry, StccPlayerInput input) {
    bool full = entry->mode == NAME_FULL;
    if (input.held & STCC_MENU_RIGHT) {
        entry->character = full ? LETTER_DONE : (entry->character + 1) % LETTER_COUNT;
        stcc_send_sound(62);
    } else if (input.held & STCC_MENU_LEFT) {
        entry->character = full               ? LETTER_ERASE
                           : entry->character ? entry->character - 1
                                              : LETTER_DONE;
        stcc_send_sound(62);
    }

    bool accept = input.pressed & STCC_MENU_ACCEPT;
    bool cancel = input.pressed & STCC_MENU_CANCEL;
    if (full) {
        if (accept && entry->character == LETTER_DONE) {
            entry->mode = NAME_CONFIRMED;
        } else if (accept || cancel) {
            stcc_result.name[--entry->cursor] = '.';
            entry->mode = NAME_TYPING;
            stcc_send_sound(63);
        }
        return;
    }

    stcc_result.name[entry->cursor] = alphabet[entry->character];
    if (accept && entry->character != LETTER_ERASE) {
        ++entry->cursor;
        stcc_send_sound(64);
        if (entry->character == LETTER_DONE)
            entry->mode = NAME_CONFIRMED;
        else if (entry->cursor == name_length()) {
            entry->mode = NAME_FULL;
            entry->character = LETTER_DONE;
        }
    } else if (accept || cancel) {
        stcc_result.name[entry->cursor] = '.';
        if (entry->cursor)
            --entry->cursor;
        stcc_send_sound(63);
    }
}

static void update_editor(void) {
    edit_name(&stcc_name_entry, stcc_player_inputs[0]);
    stcc_draw_name_frame();
    stcc_select_prompt((stcc_run.update_count & 16u) != 0);
    stcc_draw_alphabet();
    stcc_animate_panel();

    stcc_result.name_timer -= 3;
    stcc_result_ui.display_timer = (uint32_t)stcc_result.name_timer;
    if (stcc_name_entry.mode == NAME_CONFIRMED || stcc_result.name_timer < 0) {
        stcc_send_sound(65);
        stcc_result.name_phase = STCC_NAME_FILTER;
    }
}

static void filter_name(void) {
    unsigned length = name_length();
    size_t count = length == 3 ? sizeof short_names / sizeof *short_names
                               : sizeof long_names / sizeof *long_names;
    const uint8_t (*names)[8] = length == 3 ? short_names : long_names;
    const char *replacement = length == 3 ? "STC" : "..STC..";
    for (size_t i = 0; i < count; ++i) {
        if (!memcmp(stcc_result.name, names[i], length)) {
            memcpy(stcc_result.name, replacement, length);
            break;
        }
    }

    stcc_draw_name_frame();
    stcc_result.name_timer = 30;
    stcc_result.name_phase = STCC_NAME_ACCEPT;
}

static void contract_depth(void) {
    if (stcc_name_entry.model_depth > 0xb0000)
        stcc_name_entry.model_depth -= 0x20000;
    else
        stcc_name_entry.model_depth = 0x90000;
}

static bool summary_frame(void) {
    stcc_draw_name_frame();
    stcc_result.name_timer -= 3;
    return stcc_result.name_timer < 0;
}

bool stcc_update_name_entry(void) {
    stcc_run.update_count += 2;
    if (stcc_result.name_phase >= STCC_NAME_ACCEPT)
        stcc_scene.view_mode = STCC_LAYOUT_RIGHT;

    switch (stcc_result.name_phase) {
    case STCC_NAME_COVER:
        if (stcc_update_checker_wipe(0) == STCC_WIPE_REVEALING)
            stcc_result.name_phase = STCC_NAME_PREVIEW;
        break;
    case STCC_NAME_PREVIEW:
        prepare_preview();
        break;
    case STCC_NAME_REVEAL:
        reveal_preview();
        break;
    case STCC_NAME_EDIT:
        update_editor();
        break;
    case STCC_NAME_FILTER:
        filter_name();
        break;

    case STCC_NAME_ACCEPT:
        if (summary_frame()) {
            stcc_result.name_timer = 30;
            stcc_send_sound(78);
            stcc_result.name_phase = STCC_NAME_SLIDE;
        }
        break;
    case STCC_NAME_SLIDE:
        stcc_name_entry.position += 32;
        if (stcc_name_entry.position >= 320)
            stcc_name_entry.selection_blink = false;

        contract_depth();
        if (summary_frame()) {
            stcc_result.name_timer = 30;
            stcc_result.name_phase = STCC_NAME_REPOSITION;
        }
        break;
    case STCC_NAME_REPOSITION:
        stcc_draw_name_frame();
        stcc_name_entry.position = 176;
        stcc_result.name_phase = STCC_NAME_CONTRACT;
        break;
    case STCC_NAME_CONTRACT:
        contract_depth();
        if (stcc_name_entry.position > 48)
            stcc_name_entry.position -= 16;
        if (summary_frame()) {
            stcc_name_entry.model_depth = 0x90000;
            stcc_result.name_timer = 60;
            stcc_result.name_phase = STCC_NAME_FINISH;
        }
        break;
    case STCC_NAME_FINISH:
        if (summary_frame()) {
            stcc_set_presentation(false);
            stcc_result.name[7] = 0;
            stcc_result.name_phase = STCC_NAME_DONE;
        }
        break;
    case STCC_NAME_DONE:
        return true;
    case STCC_NAME_BEGIN:
        stcc_fatal("Name entry updated before setup");
    }
    return stcc_result.name_phase == STCC_NAME_DONE;
}
