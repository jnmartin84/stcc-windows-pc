#include "car_variants.h"
#include "geometry_view.h"
#include "car_selection.h"
#include "control_settings.h"
#include "fixed_point.h"
#include "game_error.h"
#include "image_queue.h"
#include "math3d.h"
#include "matrix.h"
#include "menu_preview.h"
#include "model_owners.h"
#include "name_draw.h"
#include "platform.h"
#include "player_input.h"
#include "race_options.h"
#include "race_records.h"
#include "race_result.h"
#include "race_rules.h"
#include "render.h"
#include "scaled_image.h"
#include "scene_frame.h"
#include "selection_assets.h"
#include "session_control.h"
#include "simulation_math.h"
#include "sky.h"
#include "sound_events.h"
#include "timer.h"
#include "images.h"
#include "vehicle_draw.h"
#include "vehicle_pose.h"
#include "vehicle_tuning.h"
#include <string.h>

StccSelectionMenu stcc_selection;

typedef struct SelectionCarousel {
    uint32_t angle, highlight[4], lift[4], spin[4];
    int rotation_left;
    unsigned focus, initial;
    uint32_t slide, exit_spin, previous_transmission, controller_kind;
    bool control_keys, shift_keys;
    bool allow_alternate, alternate_model, previous_special;
} SelectionCarousel;

static SelectionCarousel carousel;

typedef struct CourseSelection {
    uint8_t course, course_count;
    bool select_vehicle, confirm, cancel;
} CourseSelection;

static CourseSelection course_menu;

static bool pressed(uint16_t mask) {
    return (mask & stcc_player_inputs[0].pressed) != 0;
}

static void set_countdown(int ticks) {
    stcc_selection.ticks = ticks;
    stcc_result_ui.display_timer = (uint32_t)ticks;
}

static void selection_initialize(void) {
    StccGameMode mode = stcc_options.game_mode;
    stcc_session.selection[0].flags &= 7u;
    carousel.slide = 0;
    carousel.allow_alternate = stcc_options.side == STCC_SIDE_PC &&
                               (mode == STCC_MODE_CHAMPIONSHIP || mode == STCC_MODE_EXHIBITION) &&
                               stcc_completed_both_sides();
    carousel.alternate_model = false;
    stcc_selection.alternate[0] = false;
    stcc_selection.variant = false;
    stcc_selection.allow_special = !stcc_is_challenge(mode) && stcc_options.side == STCC_SIDE_PC &&
                                   stcc_progression.pc_progress >= 2;
    stcc_selection.special[0] = false;
    carousel.previous_special = false;
    stcc_selection.setup_prompt[0] = STCC_SETUP_HIDDEN;
    stcc_selection.saved_choice[0] = false;
    stcc_session.saved_selection[0] = 0xff;
    stcc_timing.flipped = false;
    stcc_scene.view_flip = 0;
    stcc_race.setup.reversed = 0;
    carousel.control_keys = false;
    carousel.shift_keys = false;
    carousel.controller_kind = stcc_controls.player[0].kind;
}

static void show_transmission(bool enabled, bool highlighted) {
    unsigned transmission = stcc_session.selection[0].transmission & 1u;
    stcc_selection.transmission_label = enabled ? (highlighted ? 19 : 17) + transmission : 16;
}

static void select_initial_car(void) {
    unsigned configured = stcc_options.preferred_car;
    set_countdown(850);
    stcc_session.selection[0].transmission = 0;
    carousel.previous_transmission = 0;
    unsigned index = (configured ? configured - 1u : stcc_run.update_count >> 1) & 3u;
    carousel.initial = index;
    stcc_session.selection[0].vehicle = index;
    stcc_session.selection[0].course = UINT32_MAX;
    carousel.slide = 320;

    stcc_select_backdrop(36, 640, 480);
    stcc_center_backdrop();
    show_transmission(false, false);
    stcc_select_prompt(false);
    stcc_selection.car_label = index + 7;
    stcc_reset_preview_car();
    for (unsigned i = 0; i != 4; ++i) {
        carousel.highlight[i] = i == stcc_session.selection[0].vehicle ? 0x13332 : 0;
        carousel.lift[i] = 0xfffe0000;
        carousel.spin[i] = 0;
    }
    carousel.angle = 0;
    carousel.rotation_left = 0;
    carousel.focus = stcc_session.selection[0].vehicle;
    stcc_reset_panel_animation();
    stcc_selection.step = STCC_SELECT_REVEAL;
}

static void draw_setup_prompt(void) {
    if (stcc_selection.setup_prompt[0] == STCC_SETUP_OFFER) {
        stcc_queue_rows(stcc_selection.saved_choice[0] ? 24 : 23, 520, 172, 0, 40);
        return;
    }
    if (stcc_selection.setup_prompt[0] != STCC_SETUP_CHOOSE)
        return;

    int y = 172;
    for (unsigned slot = 0; slot < STCC_GARAGE_SLOTS; ++slot) {
        if (!stcc_selection.garage[0].available[slot])
            continue;
        bool selected = stcc_session.saved_selection[0] == slot;
        int height = selected ? 24 : 16;
        stcc_queue_rows(slot + (selected ? 25 : 29), 520, y, 0, height);
        y += height;
    }
}

static unsigned carousel_vehicle(void) {
    unsigned selected = stcc_session.selection[0].vehicle;
    if (carousel.alternate_model) {
        if (selected == STCC_CAR_ALFA)
            return STCC_CAR_DELTA;
        if (selected == STCC_CAR_SUPRA)
            return STCC_CAR_CELICA;
    }
    return selected;
}

/* Turn two degrees each tick. Focus changes halfway to the next car. */
static void turn_carousel(unsigned selected, uint32_t full_turn) {
    int step = carousel.rotation_left > 0 ? 2 : -2;
    carousel.rotation_left -= step;
    if (carousel.rotation_left >= -45 && carousel.rotation_left <= 45)
        carousel.focus = selected;

    carousel.angle = stcc_wrap_angle(carousel.angle + stcc_q16_mul((uint32_t)step << 16, 0x477));
    if (stcc_i32(carousel.angle) >= stcc_i32(full_turn))
        carousel.angle -= full_turn;
}

static void animate_preview(unsigned car, bool special, uint32_t spin_step, uint32_t full_turn) {
    if (!special && car != carousel.focus) {
        if (stcc_i32(carousel.highlight[car]) > 0) {
            carousel.highlight[car] -= 0xccc;
            if (stcc_i32(carousel.highlight[car]) < 0)
                carousel.highlight[car] = 0;
        }
        if (stcc_i32(carousel.spin[car]) > 0) {
            carousel.spin[car] -= 0x28f;
            if (stcc_i32(carousel.spin[car]) < 0)
                carousel.spin[car] = 0;
        }
        return;
    }

    if (!special) {
        carousel.highlight[car] += 0xccc;
        if (stcc_i32(carousel.highlight[car]) <= 0x13332)
            return;
        carousel.highlight[car] = 0x13332;
    }
    carousel.spin[car] += spin_step;
    if (stcc_i32(carousel.spin[car]) >= stcc_i32(full_turn))
        carousel.spin[car] = 0;
}

/* The carousel reuses a single vehicle for its four preview poses. */
static void draw_car_models(bool visible, uint32_t spin_step, bool special) {
    const uint32_t selected = stcc_session.selection[0].vehicle,
                   turn = stcc_q16_mul(0x1680000, 0x477);
    StccVehiclePose *vehicle = &stcc_preview_car;
    if (selected >= 4)
        stcc_fatal("Invalid carousel vehicle");
    if (!special && carousel.rotation_left)
        turn_carousel(selected, turn);

    unsigned first = special ? selected : 0;
    unsigned end = special ? selected + 1 : 4;
    for (unsigned i = first; i < end; ++i) {
        uint32_t position[3], height, rotation;
        stcc_push_matrix();
        stcc_scene_rotate(STCC_X, stcc_q16_mul(0xffec0000, 0x477));
        rotation = stcc_q16_mul((i - carousel.initial) * 0x5a0000u, 0x477) - carousel.angle;
        stcc_scene_rotate(STCC_Y, rotation);
        animate_preview(i, special, spin_step, turn);

        position[0] = 0;
        position[1] = 0x20000;
        position[2] = carousel.highlight[i] + carousel.lift[i] + 0x3c51e;
        stcc_scene_translate(position);
        rotation = stcc_wrap_angle(stcc_q16_mul(0xffd80000, 0x477) - carousel.spin[i]);
        vehicle->rotation[1] = rotation;
        unsigned model = i == selected ? carousel_vehicle() : i;
        vehicle->kind = special ? STCC_KIND_PROTO : stcc_car_variants[model].body;
        vehicle->display_kind = special ? STCC_DISPLAY_LEAD : vehicle->kind;
        vehicle->slot = (uint8_t)i;
        height = !visible && i == selected ? 0xa0000 : 0;
        if (stcc_i32(carousel.lift[i]) > (special ? 0x1e0000 : 0xa0000))
            height = 0x3e80000;
        vehicle->position[1] = height;
        if (!special || carousel.previous_special)
            stcc_draw_vehicle(vehicle, true);
        vehicle->position[1] = 0;
        stcc_pop_matrix();
    }
}

static void draw_carousel(bool visible, uint32_t slide, uint32_t rise, uint32_t spin_step) {
    const uint32_t transform[3] = {0, rise - 0x5999u, 0xa8000};
    stcc_apply_view_scale();
    stcc_menu_projection(0xc000);
    stcc_scene_identity();
    stcc_scene_translate(transform);
    stcc_scene_rotate(STCC_Y, 0x33111);
    draw_car_models(visible, spin_step, stcc_selection.special[0]);
    carousel.previous_special = stcc_selection.special[0];
    stcc_draw_selection_panel(slide);
}

static void draw_selection_state(void) {
    bool special = stcc_selection.special[0];
    stcc_selection.car_label = (special ? 6 : carousel_vehicle()) + 7;

    bool highlighted = stcc_selection.step > STCC_SELECT_GEARBOX || (stcc_run.update_count & 16u);
    stcc_select_prompt(highlighted);
    show_transmission(stcc_selection.step >= STCC_SELECT_SETUP, highlighted);

    if (special)
        stcc_queue_rows(stcc_selection.variant ? 21 : 22, 16, 168, 0, 48);
    draw_setup_prompt();

    if (stcc_selection.allow_special && !special && stcc_selection.step < STCC_SELECT_CHECK_GARAGE)
        stcc_queue_rows(carousel.controller_kind == STCC_SATURN_PAD ? 34 : 33, 196, 84, 0, 24);
}

/* Resolve the menu columns once for both the setup lookup and the entry
 * handed to the race. The carousel has a separate prototype selector. */
unsigned stcc_selected_model(unsigned player, bool carousel_mode) {
    bool alternate = stcc_selection.alternate[player];
    if (stcc_selection.special[player]) {
        bool variant = carousel_mode ? stcc_selection.variant : alternate;
        return variant ? STCC_CAR_PROTO_ALT : STCC_CAR_PROTO;
    }

    unsigned model = carousel_mode ? carousel_vehicle() : stcc_session.selection[player].vehicle;
    if (model >= STCC_CAR_COUNT)
        stcc_fatal("Vehicle selection outside the model list");
    if (alternate && model <= STCC_CAR_SUPRA)
        model += STCC_CAR_ALFA_ALT;
    return model;
}

void stcc_find_saved_setups(unsigned player, bool carousel_mode) {
    StccGarageChoices *choices = &stcc_selection.garage[player];
    unsigned model = stcc_selected_model(player, carousel_mode);
    unsigned vehicle = stcc_car_variants[model].garage;
    *choices = (StccGarageChoices){.first = UINT8_MAX};

    for (unsigned slot = 0; slot < STCC_GARAGE_SLOTS; ++slot) {
        const StccCarSetup *setup = &stcc_garage[slot].setup;
        if (setup->vehicle != vehicle || setup->transmission > 1)
            continue;
        choices->available[slot] = true;
        if (!choices->count)
            choices->first = slot;
        ++choices->count;
    }
}

void stcc_select_saved_setup(unsigned player, int direction) {
    const StccGarageChoices *choices = &stcc_selection.garage[player];
    unsigned slot = stcc_session.saved_selection[player];
    if (slot >= STCC_GARAGE_SLOTS)
        stcc_fatal("Saved car index exceeds the four garage slots");

    for (unsigned attempt = 0; attempt < STCC_GARAGE_SLOTS; ++attempt) {
        slot = (slot + direction) & 3;
        if (choices->available[slot]) {
            stcc_session.saved_selection[player] = slot;
            stcc_session.selection[player].transmission = stcc_garage[slot].setup.transmission;
            return;
        }
    }
    stcc_fatal("Selection has no matching garage slot");
}

static void offer_saved_setups(void) {
    StccGameMode mode = stcc_options.game_mode;
    stcc_session.saved_selection[0] = UINT8_MAX;
    if (stcc_options.side == STCC_SIDE_PC && !stcc_is_challenge(mode))
        stcc_find_saved_setups(0, true);
    else {
        stcc_selection.garage[0] = (StccGarageChoices){.first = UINT8_MAX};
    }
    draw_selection_state();
    draw_carousel(true, carousel.slide, 0, 0);
    stcc_selection.step =
        stcc_selection.garage[0].count ? STCC_SELECT_USE_SETUP : STCC_SELECT_GEARBOX;
}

static void update_car_timeout(void) {
    set_countdown(stcc_selection.ticks - 3);
    if (!pressed(STCC_MENU_CONFIRM) && stcc_selection.ticks >= 0) {
        if (pressed(STCC_MENU_CANCEL)) {
            stcc_trigger_sound(0x62);
            stcc_wait_menu_ticks(20);
            stcc_release_selection();
            stcc_reset_sounds();
            if (!stcc_session.paired_active && stcc_options.game_mode != STCC_MODE_TIME_TRIAL) {
                stcc_restore_selection_models();
            }
            stcc_session.return_to_menu = true;
            stcc_session.phase = STCC_SESSION_BEGIN;
            stcc_session.scene = STCC_SCENE_TITLE;
        }
        return;
    }

    if (stcc_options.game_mode == STCC_MODE_GRAND_PRIX) {
        stcc_session.race_layout = STCC_RACE_LAYOUT_GRAND_PRIX;
        stcc_selection.step = STCC_SELECT_CHECK_GARAGE;
        stcc_selection.ticks = 850;
        stcc_session.selection[0].course = 0;
        if (stcc_selection.special[0] && stcc_selection.variant) {
            stcc_selection.ticks = 30;
            stcc_selection.step = STCC_SELECT_BLINK;
            stcc_send_sound(81);
        }
        stcc_result_ui.display_timer = stcc_selection.ticks;
    } else if (stcc_options.alternate_layout == 1) {
        stcc_session.race_layout = STCC_RACE_LAYOUT_PAIRED;
        stcc_selection.step = STCC_SELECT_CHECK_GARAGE;
        set_countdown(60);
    } else {
        stcc_session.race_layout = STCC_RACE_LAYOUT_STANDARD;
        stcc_selection.step = STCC_SELECT_CHECK_GARAGE;
        stcc_selection.ticks = 850;
        if (stcc_selection.special[0] && stcc_selection.variant) {
            stcc_selection.ticks = 30;
            stcc_selection.step = STCC_SELECT_BLINK;
            stcc_send_sound(81);
        } else
            stcc_result_ui.display_timer = 850;
    }
}

static void read_car_input(void) {
    StccPlayerSelection *selection = &stcc_session.selection[0];
    bool was_special = stcc_selection.special[0];
    StccKeySample shift = stcc_sample_key(STCC_KEY_SHIFT);
    if (carousel.allow_alternate && !was_special &&
        (selection->vehicle == 0 || selection->vehicle == 3) && !carousel.shift_keys && shift.held)
        carousel.alternate_model = !carousel.alternate_model;
    carousel.shift_keys = shift.held || shift.pressed;

    StccKeySample control = stcc_sample_key(STCC_KEY_CTRL);
    bool toggle = carousel.controller_kind == STCC_SATURN_PAD
                      ? pressed(STCC_MENU_PAGE_UP)
                      : !carousel.control_keys && control.held;
    carousel.control_keys = control.held || control.pressed;
    bool switch_livery = pressed(STCC_MENU_DOWN | STCC_MENU_UP);
    if (was_special) {
        if (toggle) {
            stcc_selection.special[0] = false;
            stcc_set_special_preview(false, false);
        }
        if (switch_livery)
            stcc_selection.variant = !stcc_selection.variant;
    } else {
        if (!carousel.rotation_left) {
            if (toggle) {
                if (stcc_selection.allow_special) {
                    stcc_selection.special[0] = true;
                    stcc_set_special_preview(true, stcc_selection.variant);
                }
            } else if (pressed(STCC_MENU_LEFT | STCC_MENU_RIGHT)) {
                int step = pressed(STCC_MENU_LEFT) ? 1 : -1;
                selection->vehicle = (selection->vehicle + step) & 3u;
                carousel.rotation_left = step * 90;
                carousel.focus = UINT32_MAX;
                stcc_send_sound(61);
            }
        }
        stcc_selection.alternate[0] = stcc_player_inputs[0].held & (STCC_MENU_DOWN | STCC_MENU_UP);
    }

    /* Extra cars use two dedicated slots. Otherwise the special model
     * persists until a new livery or model is explicitly selected. */
    if (carousel.alternate_model)
        stcc_set_carousel_models(stcc_selection.alternate[0], true);
    else if (!was_special || switch_livery) {
        if (stcc_selection.special[0]) {
            if (was_special)
                stcc_set_special_preview(true, stcc_selection.variant);
        } else {
            stcc_set_carousel_models(
                was_special ? stcc_selection.variant : stcc_selection.alternate[0], false);
        }
    }

    draw_selection_state();
    stcc_animate_panel();

    draw_carousel(true, carousel.slide, 0, 0x83);
    update_car_timeout();
}

static void enter_animation(void) {
    uint32_t i, value;
    draw_carousel(true, carousel.slide, 0, 0);
    StccCheckerWipe result = stcc_update_checker_wipe(0);
    if (result == STCC_WIPE_FINISHED)
        stcc_selection.step = STCC_SELECT_CAR;
    if (result == STCC_WIPE_REVEALING) {
        for (i = 0; i < 4; ++i) {
            value = carousel.lift[i] + 0x1998u;
            carousel.lift[i] = stcc_i32(value) > 0 ? 0 : value;
        }
        if (carousel.slide)
            carousel.slide = carousel.slide - 32u;
    }
    stcc_set_presentation(true);
}

static void choice_update(void) {
    int t;
    stcc_selection.setup_prompt[0] = STCC_SETUP_OFFER;
    stcc_session.saved_selection[0] = 0xff;
    if ((STCC_MENU_DOWN | STCC_MENU_UP) & stcc_player_inputs[0].pressed)
        stcc_selection.saved_choice[0] = stcc_selection.saved_choice[0] == 0;
    draw_selection_state();
    stcc_animate_panel();
    draw_carousel(true, carousel.slide, 0, 0x41);
    t = stcc_selection.ticks - 1;
    set_countdown(t);
    if (!pressed(STCC_MENU_CONFIRM) && t >= 0) {
        if (pressed(STCC_MENU_CANCEL)) {
            stcc_selection.setup_prompt[0] = STCC_SETUP_HIDDEN;
            set_countdown(850);
            stcc_selection.step = STCC_SELECT_CAR;
        }
        return;
    }
    stcc_selection.setup_prompt[0] = STCC_SETUP_HIDDEN;
    draw_selection_state();
    set_countdown(850);
    if (stcc_selection.saved_choice[0]) {
        stcc_selection.step = STCC_SELECT_SETUP;
        stcc_session.saved_selection[0] = stcc_selection.garage[0].first;
    } else
        stcc_selection.step = STCC_SELECT_GEARBOX;
}

static void saved_choice_update(void) {
    int direction = pressed(STCC_MENU_UP) ? -1 : pressed(STCC_MENU_DOWN) ? 1 : 0;
    int t;
    stcc_selection.setup_prompt[0] = STCC_SETUP_CHOOSE;
    stcc_select_saved_setup(0, direction);
    carousel.previous_transmission = stcc_session.selection[0].transmission;
    draw_selection_state();
    stcc_animate_panel();
    draw_carousel(true, carousel.slide, 0, 0x41);
    t = stcc_selection.ticks - 1;
    set_countdown(t);
    if (!pressed(STCC_MENU_CONFIRM) && t >= 0) {
        if (pressed(STCC_MENU_CANCEL)) {
            stcc_selection.setup_prompt[0] = STCC_SETUP_HIDDEN;
            draw_selection_state();
            stcc_selection.step = STCC_SELECT_CHECK_GARAGE;
        }
    } else {
        stcc_send_sound(81);
        show_transmission(true, true);
        stcc_selection.ticks = 30;
        stcc_selection.step = STCC_SELECT_BLINK;
    }
}

static void transmission_update(void) {
    int t;
    if (pressed(STCC_MENU_LEFT))
        stcc_session.selection[0].transmission = 1;
    else if (pressed(STCC_MENU_RIGHT))
        stcc_session.selection[0].transmission = 0;
    if (stcc_session.selection[0].transmission != carousel.previous_transmission)
        stcc_send_sound(60);
    carousel.previous_transmission = stcc_session.selection[0].transmission;
    draw_selection_state();
    draw_carousel(true, carousel.slide, 0, 0x41);
    stcc_animate_panel();
    t = stcc_selection.ticks - 3;
    stcc_selection.ticks = t;
    if (t > 0)
        stcc_result_ui.display_timer = t;
    if (!pressed(STCC_MENU_CONFIRM) && t >= 0) {
        if (pressed(STCC_MENU_CANCEL)) {
            stcc_selection.ticks = 850;
            stcc_selection.step =
                stcc_selection.garage[0].count ? STCC_SELECT_CHECK_GARAGE : STCC_SELECT_CAR;
        }
    } else {
        stcc_send_sound(81);
        stcc_select_prompt(1);
        show_transmission(true, true);
        stcc_selection.step = STCC_SELECT_BLINK;
        stcc_selection.ticks = 30;
    }
}

static void blink_wait(void) {
    draw_carousel(!(stcc_run.update_count & 8u), carousel.slide, 0, 0x51e);
    if (--stcc_selection.ticks < 0) {
        stcc_selection.ticks = 30;
        carousel.slide = 0;
        carousel.exit_spin = 0;
        stcc_selection.step = STCC_SELECT_SLIDE;
    }
}

static void slide_wait(void) {
    uint32_t slide = carousel.slide - 8u, v, i;
    if (stcc_i32(slide) <= -96)
        slide = (uint32_t)-96;
    carousel.slide = slide;
    for (i = 0; i < 4; ++i) {
        v = carousel.lift[i] + (i == stcc_session.selection[0].vehicle ? 0xcccu : 0x10000u);
        if (i == stcc_session.selection[0].vehicle && stcc_i32(v) > 0x10000)
            v = 0x10000;
        carousel.lift[i] = v;
    }
    carousel.exit_spin = carousel.exit_spin + 0x147u;
    draw_carousel(true, 0u - slide, carousel.exit_spin, 0xfffffae2);
    if (--stcc_selection.ticks < 0) {
        stcc_selection.ticks = 30;
        stcc_selection.step = STCC_SELECT_EXIT;
    }
}

static void apply_selection(void) {
    stcc_set_presentation(false);
    stcc_session.selection[0].vehicle = stcc_selected_model(0, true);
}

static void finish_transition(void) {
    draw_carousel(true, 0u - carousel.slide, carousel.exit_spin, 0xfffffae2);
    if (--stcc_selection.ticks >= 0)
        return;
    if (stcc_options.game_mode == STCC_MODE_GRAND_PRIX)
        stcc_selection.step = STCC_SELECT_LOAD_COURSE;
    else {
        apply_selection();
        stcc_selection.step = STCC_SELECT_FINISHED;
    }
    stcc_release_selection();
    stcc_set_presentation(false);
}

/* GP.MRG has four course slots. Show the locked fourth card in place. */
static void draw_course_cards(void) {
    stcc_queue_rows(56, 0, 16, 0, 80);
    for (unsigned i = 0; i < course_menu.course_count; ++i) {
        unsigned x = 56 + i * 128;
        unsigned base = i + (course_menu.course == i ? 0 : 5);
        stcc_queue_rows(base, x + 12, 136, 0, 40);
        stcc_queue_rows(base + 44, x + 16, 188, 0, 208);
    }
    if (course_menu.course_count == 3) {
        stcc_queue_rows(9, 456, 136, 0, 40);
        stcc_queue_rows(53, 456, 188, 0, 208);
    }
    stcc_queue_rows(
        course_menu.select_vehicle ? 11 : 10, 70 + course_menu.course * 128, 186, 0, 208);
}

static void course_vehicle_label(void) {
    static const uint8_t labels[12][2] = {{13, 14},
                                          {13, 15},
                                          {13, 16},
                                          {17, 18},
                                          {17, 19},
                                          {17, 20},
                                          {17, 21},
                                          {22, 23},
                                          {22, 24},
                                          {22, 25},
                                          {22, 26},
                                          {27, 27}};
    unsigned vehicle = stcc_options.selected_car;
    uint16_t offset = course_menu.select_vehicle ? 0 : 16;
    if (vehicle >= STCC_CAR_COUNT)
        stcc_fatal("Course menu vehicle label is outside the shipped table");
    stcc_queue_rows((uint16_t)(offset + 12), 72, 404, 0, 32);
    stcc_queue_rows((uint16_t)(offset + labels[vehicle][0]), 184, 404, 0, 32);
    if (labels[vehicle][0] != 27)
        stcc_queue_rows((uint16_t)(offset + labels[vehicle][1]), 384, 404, 0, 32);
}

static void course_initialize(void) {
    course_menu = (CourseSelection){
        .course_count = 3 + (stcc_progression.course_unlock[STCC_SIDE_ARCADE] == 1)};
    stcc_selection.ticks = 850;
    stcc_set_presentation(false);
    stcc_load_course_choices();
    stcc_set_presentation(true);
    stcc_selection.step = STCC_SELECT_COURSE;
}

static void navigate_course_menu(uint16_t held) {
    bool select_vehicle = course_menu.select_vehicle;
    if (held & (STCC_MENU_LEFT | STCC_MENU_RIGHT)) {
        uint8_t *value = select_vehicle ? &stcc_options.selected_car : &course_menu.course;
        unsigned count = select_vehicle ? STCC_CAR_COUNT : course_menu.course_count;
        stcc_trigger_sound(97);
        if (held & STCC_MENU_LEFT)
            *value = *value ? *value - 1u : count - 1u;
        else
            *value = *value + 1u < count ? *value + 1u : 0;
    }

    if (held & STCC_MENU_UP) {
        course_menu.select_vehicle = false;
    } else if (held & STCC_MENU_DOWN) {
        course_menu.select_vehicle = true;
    } else if (course_menu.confirm) {
        stcc_trigger_sound(99);
        stcc_session.selection[0].course = course_menu.course;
        stcc_session.selection[1].course = course_menu.course;
        apply_selection();
        stcc_release_selection();
        stcc_selection.step = STCC_SELECT_FINISHED;
    } else if (course_menu.cancel) {
        stcc_trigger_sound(98);
        stcc_wait_menu_ticks(20);
        stcc_release_selection();
        stcc_selection.step = STCC_SELECT_BEGIN;
    }

    if (course_menu.select_vehicle != select_vehicle)
        stcc_trigger_sound(97);
    course_menu.confirm = false;
    course_menu.cancel = false;
}

static void course_step(void) {
    /* Latch choices every update and consume them only on odd ticks. */
    if (pressed(STCC_MENU_CONFIRM))
        course_menu.confirm = true;
    else if (pressed(STCC_MENU_CANCEL))
        course_menu.cancel = true;
    if (stcc_run.update_count & 1)
        navigate_course_menu(stcc_player_inputs[0].held);
    draw_course_cards();
    course_vehicle_label();
}

void stcc_update_car_selection(void) {
    if (stcc_selection.step != STCC_SELECT_BEGIN)
        stcc_run.update_count += 2;
    stcc_scene.view_mode = STCC_LAYOUT_FULL;

    switch (stcc_selection.step) {
    case STCC_SELECT_BEGIN:
        stcc_session.race_layout = STCC_RACE_LAYOUT_STANDARD;
        stcc_set_presentation(true);
        stcc_set_view_scale(STCC_DEFAULT_FOCAL_LENGTH);
        selection_initialize();
        stcc_load_car_choices();
        stcc_start_checker_wipe();
        stcc_send_sound(77);
        stcc_wait_menu_ticks(20);
        stcc_selection.step = STCC_SELECT_COVER;
        return;
    case STCC_SELECT_COVER:
        if (stcc_update_checker_wipe(0) == STCC_WIPE_REVEALING)
            stcc_selection.step = STCC_SELECT_SOUND;
        return;
    case STCC_SELECT_SOUND:
        stcc_trigger_sound(45);
        stcc_selection.step = STCC_SELECT_LOAD;
        stcc_set_presentation(false);
        return;
    case STCC_SELECT_LOAD:
        select_initial_car();
        return;
    case STCC_SELECT_REVEAL:
        enter_animation();
        return;
    case STCC_SELECT_CAR:
        read_car_input();
        return;
    case STCC_SELECT_CHECK_GARAGE:
        offer_saved_setups();
        return;
    case STCC_SELECT_USE_SETUP:
        choice_update();
        return;
    case STCC_SELECT_SETUP:
        saved_choice_update();
        return;
    case STCC_SELECT_GEARBOX:
        transmission_update();
        return;
    case STCC_SELECT_BLINK:
        blink_wait();
        return;
    case STCC_SELECT_SLIDE:
        slide_wait();
        return;
    case STCC_SELECT_EXIT:
        finish_transition();
        return;
    case STCC_SELECT_LOAD_COURSE:
        course_initialize();
        return;
    case STCC_SELECT_COURSE:
        course_step();
        return;
    default:
        stcc_fatal("Invalid car selection step");
    }
}

void stcc_reset_car_selection(void) {
    memset(&stcc_selection, 0, sizeof stcc_selection);
    memset(&carousel, 0, sizeof carousel);
    memset(&course_menu, 0, sizeof course_menu);
}
