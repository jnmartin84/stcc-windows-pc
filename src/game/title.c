#include "title.h"
#include "control_settings.h"
#include "image_present.h"
#include "image_queue.h"
#include "menu.h"
#include "player_input.h"
#include "race_options.h"
#include "sound_events.h"
#include "timer.h"
#include "title_assets.h"
#include "images.h"

void stcc_draw_start_prompt(bool corner) {
    bool pad = stcc_controls.player[0].kind == STCC_SATURN_PAD;
    int x = corner ? 32 : pad ? 200 : 240;
    stcc_queue_overlay(pad ? 55 : 54, x, corner ? 448 : 400);
}

void stcc_draw_title_logo(void) {
    stcc_queue_image(stcc_options.side == STCC_SIDE_PC ? 72 : 76, 0, 130);
    stcc_queue_image(73, 22, 418);
    stcc_queue_image(74, 164, 434);
}

static void draw_selected_title(void) {
    uint32_t now = stcc_elapsed_ms();
    int image = stcc_options.side == STCC_SIDE_PC ? 60 : 56;
    int x = stcc_options.side == STCC_SIDE_PC ? 192 : 140;
    stcc_queue_image(image + stcc_menu.title_frame, x, 360);

    if (now - stcc_menu.title_time >= 125) {
        stcc_menu.title_time = now;
        stcc_menu.title_frame = (stcc_menu.title_frame + 1) % 4;
    }
}

/* The two labels travel one screen width in opposite menu directions.
 * The four strips fan apart, then close up before the new label animates. */
static void slide_title(void) {
    int direction = stcc_menu.title_choice;
    if (direction * stcc_menu.choice_offset < 640) {
        stcc_menu.choice_offset += direction * 80;
        if (stcc_menu.choice_spacing * -direction < 40)
            stcc_menu.choice_spacing -= direction * 8;
    } else {
        stcc_menu.choice_spacing += direction * 8;
        if (!stcc_menu.choice_spacing) {
            stcc_menu.choice_offset = 0;
            stcc_menu.title_choice = 0;
            stcc_options.side =
                stcc_options.side == STCC_SIDE_ARCADE ? STCC_SIDE_PC : STCC_SIDE_ARCADE;
            return;
        }
    }

    for (int strip = 3; strip >= 0; --strip) {
        int outgoing = stcc_menu.choice_offset + (strip + 1) * stcc_menu.choice_spacing;
        int incoming = outgoing - direction * 640;
        int arcade = stcc_options.side == STCC_SIDE_PC ? incoming : outgoing;
        int pc = stcc_options.side == STCC_SIDE_PC ? outgoing : incoming;
        stcc_queue_image(64 + strip, arcade + 140, 360);
        stcc_queue_image(68 + strip, pc + 192, 360);
    }
}

static void update_title_choice(uint16_t pressed) {
    if (!stcc_menu.title_choice && stcc_menu.title_phase == STCC_TITLE_READY &&
        (pressed & (STCC_MENU_LEFT | STCC_MENU_RIGHT))) {
        stcc_send_sound(61);
        stcc_menu.title_choice = pressed & STCC_MENU_LEFT ? -1 : 1;
    }

    if (stcc_menu.title_choice)
        slide_title();
    if (!stcc_menu.title_choice)
        draw_selected_title();

    stcc_draw_title_logo();
    if (stcc_menu.alternate_backdrop != (stcc_options.side == STCC_SIDE_PC)) {
        stcc_menu.alternate_backdrop = stcc_options.side == STCC_SIDE_PC;
        stcc_select_backdrop(stcc_menu.alternate_backdrop ? 53 : 52, 640, 480);
    }
}

void stcc_title_input(void) {
    uint16_t pressed = stcc_player_inputs[0].pressed;
    if (pressed & (STCC_MENU_LEFT | STCC_MENU_RIGHT))
        stcc_menu.title_countdown = 300;

    switch (stcc_menu.title_phase) {
    case STCC_TITLE_APPEAR:
        stcc_title_fade_in();
        break;
    case STCC_TITLE_LEAVE:
        stcc_menu.title_shade += 24;
        if (stcc_menu.title_shade >= 255) {
            stcc_menu.title_shade = 255;
            stcc_menu.title_phase = STCC_TITLE_READY;
            stcc_menu.title_transition = true;
            stcc_menu.page = STCC_PAGE_PRIMARY_START;
        }
        break;
    case STCC_TITLE_READY:
        if (stcc_menu.title_ticks % 40 >= 10)
            stcc_draw_start_prompt(false);
        if (stcc_menu.title_choice)
            break;
        if (pressed & STCC_MENU_START) {
            stcc_trigger_sound(99);
            stcc_menu.page = STCC_PAGE_MODE_START;
            stcc_wait_menu_ticks(30);
        } else if (--stcc_menu.title_countdown == 0) {
            stcc_menu.title_phase = STCC_TITLE_LEAVE;
        }
        break;
    }

    update_title_choice(pressed);
    if (stcc_menu.page != STCC_PAGE_TITLE_INPUT) {
        stcc_release_title_sheet();
        stcc_show_loading_strip();
    }
}

void stcc_title_fade_in(void) {
    stcc_menu.title_shade += 24;
    if (stcc_menu.title_shade >= 0) {
        stcc_menu.title_shade = 0;
        stcc_menu.title_phase = STCC_TITLE_READY;
    }
}
