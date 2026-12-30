#include "car_variants.h"
#include "session_control.h"
#include "geometry_view.h"
#include "fixed_point.h"
#include "saved_car.h"
#include "vehicle_tuning.h"
#include "images.h"
#include "selection_assets.h"
#include "race_options.h"
#include "race_records.h"
#include "menu.h"
#include "menu_lifecycle.h"
#include "player_input.h"
#include "render.h"
#include "model_geometry.h"
#include "model_owners.h"
#include "vehicle_draw.h"
#include "scene_frame.h"
#include "matrix.h"
#include "math3d.h"
#include "sound_events.h"
#include "game_error.h"

enum {
    ROW_CREATE = 0,
    ROW_EXIT = STCC_GARAGE_SLOTS + 1
};

typedef enum GarageAction {
    GARAGE_NONE,
    GARAGE_ACCEPT,
    GARAGE_CANCEL
} GarageAction;

typedef struct GarageInput {
    int horizontal, vertical;
    GarageAction action;
} GarageInput;

typedef struct SavedCarEditor {
    StccCarSetup working;
    StccVehiclePose preview;
    StccGaragePhase phase;
    int selected, count, line;
    int cursor, last_model;
    bool alternate_paint, confirming_save, back_to_tuning;
    unsigned ticks, blink_ticks;
    bool highlighted;
} SavedCarEditor;

static const StccCarSetup new_setup;
static SavedCarEditor editor;

static const int16_t button_xy[8][2] = {
    {296, 424}, {256, 424}, {352, 424}, {352, 424}, {352, 424}, {352, 424}, {488, 424}, {568, 424}};
static const int16_t line_xy[6][2] = {
    {368, 152}, {408, 192}, {432, 232}, {392, 272}, {392, 312}, {424, 352}};

/* Garage artwork is indexed by setup number, which distinguishes
 * the first three paint choices but shares a Supra model. */
typedef struct GarageCar {
    uint8_t name, picture, model, column;
} GarageCar;

static const GarageCar garage_cars[] = {
    [STCC_KIND_ALFA] = {18, 41, STCC_CAR_ALFA, 0},
    [STCC_KIND_ALFA_ALT] = {18, 40, STCC_CAR_ALFA_ALT, 0},
    [STCC_KIND_MERCEDES] = {19, 43, STCC_CAR_MERCEDES, 1},
    [STCC_KIND_MERCEDES_ALT] = {19, 42, STCC_CAR_MERCEDES_ALT, 1},
    [STCC_KIND_OPEL] = {22, 47, STCC_CAR_OPEL, 2},
    [STCC_KIND_OPEL_ALT] = {22, 46, STCC_CAR_OPEL_ALT, 2},
    [STCC_KIND_SUPRA] = {24, 48, STCC_CAR_SUPRA, 3},
    [STCC_KIND_SUPRA_ALT] = {24, 48, STCC_CAR_SUPRA, 3},
    [STCC_KIND_LEAD] = {18, 41, STCC_CAR_ALFA, 7},
    [STCC_KIND_CELICA] = {20, 44, STCC_CAR_CELICA, 4},
    [STCC_KIND_DELTA] = {21, 45, STCC_CAR_DELTA, 5},
    [STCC_KIND_PROTO] = {23, 37, STCC_CAR_PROTO, 6}};

static GarageInput read_garage_input(void) {
    const uint16_t keys = stcc_player_inputs[0].pressed;
    return (GarageInput){.horizontal = keys & STCC_MENU_LEFT    ? -1
                                       : keys & STCC_MENU_RIGHT ? 1
                                                                : 0,
                         .vertical = keys & STCC_MENU_UP     ? -1
                                     : keys & STCC_MENU_DOWN ? 1
                                                             : 0,
                         .action = keys & STCC_MENU_CONFIRM  ? GARAGE_ACCEPT
                                   : keys & STCC_MENU_CANCEL ? GARAGE_CANCEL
                                                             : GARAGE_NONE};
}

static int clamp_choice(int value, int first, int last) {
    return value < first ? first : value > last ? last : value;
}

static void clear(int x, int y, int w, int h) {
    stcc_restore_image_rect(1, 0, x, y, w, h);
}

static void grid(int x, int y, int w, int h) {
    clear(x * 8, y * 8, w * 8, h * 8);
}

typedef enum GarageStyle {
    STYLE_CLEAR,
    STYLE_NORMAL,
    STYLE_SELECTED,
    STYLE_DISABLED
} GarageStyle;

static void draw_button(int index, GarageStyle style) {
    if (index < 0 || index >= 8)
        stcc_fatal("Garage button outside image sheet");

    int x = button_xy[index][0], y = button_xy[index][1];
    if (style == STYLE_CLEAR)
        clear(x, y, 88, 32);
    else
        stcc_blit_rows(1, style == STYLE_SELECTED ? 26 : 25, x, y, index * 32, 32);
}

static void draw_row(int row, GarageStyle style) {
    if (row == ROW_EXIT) {
        draw_button(0, style);
        return;
    }

    int image = style == STYLE_SELECTED ? 4 : style == STYLE_DISABLED ? 2 : 3;
    stcc_blit_rows(1, image, 80, row * 40 + 184, row * 32, 32);
}

static void draw_gear(int gear, bool selected, int x, int y) {
    if (gear == 0 || gear == 1)
        stcc_blit_image(1, 14 + gear * 2 + !selected, x * 8, y * 8);
    else
        clear(x * 8, y * 8, 56, 24);
}

static void draw_gear_choices(const StccCarSetup *setup) {
    draw_gear(0, !setup->transmission, 46, 36);
    draw_gear(1, setup->transmission != 0, 56, 36);
}

static void name_at(int car, int x, int y) {
    clear(x * 8, y * 8, 200, 32);
    if (car >= 0 && car <= STCC_KIND_PROTO)
        stcc_blit_image(1, garage_cars[car].name, x * 8, y * 8);
}

static void picture_at(int car, int x, int y) {
    if (car >= 0 && car <= STCC_KIND_PROTO) {
        clear(x * 8, y * 8, 232, 72);
        stcc_blit_image(1, garage_cars[car].picture, x * 8, y * 8);
    }
}

static void car_picture(const StccCarSetup *data) {
    int car = stcc_i8(data->vehicle);
    name_at(car, 44, 31);
    picture_at(car, 40, 22);
}

static void draw_tuning_label(int index, GarageStyle style) {
    if (index < 0 || index >= STCC_TUNING_COUNT)
        stcc_fatal("Garage tuning label outside image sheet");

    int x = line_xy[index][0], y = line_xy[index][1];
    if (style == STYLE_CLEAR)
        clear(x, y, 184, 16);
    else
        stcc_blit_rows(1, style == STYLE_NORMAL ? 28 : 29, x, y, index * 16, 16);
}

static void line_marks(int index) {
    static const uint8_t marks[6] = {0, 4, 2, 2, 2, 2};
    int x = index < 2 ? 38 : 40, y = (index * 5 + 21) * 8;
    stcc_blit_rows(1, 30, x * 8, y, marks[index] * 16, 16);
    stcc_blit_rows(1, 30, (x + 30 + (index < 2 ? 2 : 0)) * 8, y, marks[index] * 16 + 16, 16);
}

static void draw_slider(int line, int value, bool update) {
    int i, x = 47, y = line * 5 + 21;
    if (!update) {
        draw_tuning_label(line, STYLE_NORMAL);
        line_marks(line);
    }
    for (i = 0; i < 11; ++i, x += 2) {
        int glyph = i == value + 5 ? i + 3 : i == 0 ? 1 : i == 10 ? 2 : 0;
        clear(x * 8, y * 8, 16, 16);
        stcc_blit_rows(1, 33, x * 8, y * 8, glyph * 16, 16);
    }
}

static void panel(int index) {
    static const int images[6] = {8, 9, 11, 7, 10, 6};
    if (index < 0)
        clear(16, 152, 256, 224);
    else if (index < 6)
        stcc_blit_image(1, images[index], 16, 152);
    else
        stcc_fatal("Saved-car panel outside table");
}

static void arrows(bool visible, bool highlighted) {
    if (visible) {
        stcc_blit_image(1, 51 + highlighted, 288, 200);
        stcc_blit_image(1, 49 + highlighted, 552, 200);
    } else {
        clear(288, 200, 24, 21);
        clear(552, 200, 24, 21);
    }
}

static void digit(int value, int *x, int y) {
    clear(*x * 8, y * 8, 16, 24);
    stcc_blit_rows(1, 34, *x * 8, y * 8, value * 24, 24);
    *x += 2;
}

static void packed(uint8_t value, int *x, int trailing) {
    if (value & 0xf0)
        digit(value >> 4, x, 46);
    else if (!trailing) {
        grid(*x, 46, 2, 3);
        *x += 2;
    }
    digit(value & 15, x, 46);
    if (!(value & 0xf0) && trailing) {
        grid(*x, 46, 16, 3);
        *x += 2;
    }
}

static void draw_setup_date(const StccCarSetup *data) {
    int x = 39, i;
    if (data->saved.century) {
        digit(data->saved.century >> 4, &x, 46);
        digit(data->saved.century & 15, &x, 46);
        digit(data->saved.year >> 4, &x, 46);
        digit(data->saved.year & 15, &x, 46);
        x += 2;
        packed(data->saved.month, &x, 0);
        x += 2;
        packed(data->saved.day, &x, 1);
        x += 2;
        packed(data->saved.hour, &x, 0);
        digit(10, &x, 46);
        packed(data->saved.minute, &x, 1);
    } else {
        for (i = 0; i < 4; ++i)
            digit(11, &x, 46);
        for (i = 0; i < 3; ++i) {
            x += 2;
            digit(11, &x, 46);
            digit(11, &x, 46);
        }
        digit(10, &x, 46);
        digit(11, &x, 46);
        digit(11, &x, 46);
    }
}

static StccCarSetup *selected_slot(void) {
    if (editor.selected < 1 || editor.selected > STCC_GARAGE_SLOTS)
        stcc_fatal("Garage selection outside four slots");
    return &stcc_garage[editor.selected - 1].setup;
}

static bool slot_used(unsigned slot) {
    return stcc_garage[slot].setup.vehicle != UINT8_MAX;
}

static void draw_slot_list(void) {
    int i, count = 0;
    for (i = 0; i < STCC_GARAGE_SLOTS; ++i) {
        int used = slot_used(i);
        count += used;
        draw_row(i + 1, used ? STYLE_NORMAL : STYLE_DISABLED);
    }
    draw_row(ROW_CREATE, count < STCC_GARAGE_SLOTS ? STYLE_NORMAL : STYLE_DISABLED);
    draw_button(0, STYLE_NORMAL);
}

static void draw_initial_panel(void) {
    stcc_blit_image(1, 36, 224, 112);
    draw_slot_list();
    car_picture(&new_setup);
    draw_gear_choices(&new_setup);
    draw_setup_date(&new_setup);
    draw_row(editor.selected, STYLE_SELECTED);
    stcc_blit_rows(1, 32, 336, 328, 0, 24);
}

static void replace_row(int row, GarageStyle old_style) {
    draw_row(editor.selected, old_style);
    editor.selected = row;
    draw_row(row, STYLE_SELECTED);
}

/* Only the current choice blinks. Draw the highlighted image for four
 * updates and its alternate for five, then repeat. */
static void start_blink(void) {
    editor.blink_ticks = 0;
    editor.highlighted = true;
}

static bool update_blink(bool leaving) {
    bool previous = editor.highlighted;
    if (leaving) {
        editor.highlighted = false;
    } else {
        if (++editor.blink_ticks == 9)
            editor.blink_ticks = 0;
        editor.highlighted = editor.blink_ticks < 4;
    }
    return previous != editor.highlighted;
}

static void draw_confirmation(GarageStyle label) {
    draw_button(1, label);
    draw_button(editor.selected + 1, label);
    draw_button(6, STYLE_NORMAL);
    draw_button(7, STYLE_NORMAL);
}

static void draw_reset(void) {
    editor.ticks = 0;
    draw_button(1, STYLE_CLEAR);
    draw_button(2, STYLE_CLEAR);
    draw_button(6, STYLE_CLEAR);
    draw_button(7, STYLE_CLEAR);
}

static bool list_transition(void) {
    int ticks = (int32_t)editor.ticks;
    if (ticks >= 2 && ticks <= 7) {
        int x = ticks > 5 ? 38 : 40;
        draw_tuning_label(7 - ticks, STYLE_CLEAR);
        grid(x, (7 - ticks) * 5 + 21, 80 - x, 4);
    } else if (ticks == 9)
        grid(0, 0, 80, 60);
    else if (ticks == 10) {
        car_picture(&editor.working);
        draw_gear_choices(&editor.working);
    } else if (ticks == 11) {
        stcc_blit_image(1, 36, 224, 112);
        stcc_blit_rows(1, 32, 336, 328, 0, 24);
    } else if (ticks == 12) {
        draw_slot_list();
        draw_row(editor.selected, STYLE_SELECTED);
        draw_setup_date(&editor.working);
    }
    return ticks > 13;
}

static void list_start(void) {
    if (!list_transition())
        return;

    editor.cursor = editor.selected;
    if (editor.selected != ROW_EXIT) {
        for (int slot = 0; slot < editor.selected - 1; ++slot)
            if (!slot_used(slot))
                --editor.cursor;
    }

    draw_row(editor.selected, STYLE_SELECTED);
    start_blink();
    editor.phase = STCC_GARAGE_LIST;
}

/* The cursor skips empty slots between the create and exit rows. */
static int list_rank(int index) {
    if (index == 0)
        return ROW_CREATE;
    if (index > editor.count)
        return ROW_EXIT;

    for (int i = 0; i < STCC_GARAGE_SLOTS; ++i) {
        if (slot_used(i) && --index == 0)
            return i + 1;
    }
    stcc_fatal("Garage cursor exceeds the occupied slots");
}

static void list_step(GarageInput input) {
    const int first = editor.count == STCC_GARAGE_SLOTS ? 1 : ROW_CREATE;
    editor.cursor = clamp_choice(editor.cursor + input.vertical, first, editor.count + 1);
    int row = list_rank(editor.cursor);
    StccGaragePhase old = editor.phase;
    if (editor.selected != row) {
        stcc_trigger_sound(121);
        replace_row(row, STYLE_NORMAL);
        if (row != ROW_EXIT) {
            const StccCarSetup *p = row == ROW_CREATE ? &new_setup : selected_slot();
            car_picture(p);
            draw_gear_choices(p);
            draw_setup_date(p);
        }
    } else if (input.action == GARAGE_ACCEPT) {
        if (!row) {
            if (editor.count < STCC_GARAGE_SLOTS) {
                editor.phase = STCC_GARAGE_OPEN_CARS;
                ++editor.count;
                editor.working = new_setup;
                unsigned i = 0;
                while (i < STCC_GARAGE_SLOTS && slot_used(i))
                    ++i;
                if (i == STCC_GARAGE_SLOTS)
                    stcc_fatal("No free garage slot");
                replace_row(i + 1, STYLE_NORMAL);
            }
            stcc_trigger_sound(100);
        } else if (row == ROW_EXIT) {
            editor.phase = STCC_GARAGE_EXIT;
            editor.ticks = 0;
            stcc_trigger_sound(98);
        } else {
            editor.phase = STCC_GARAGE_OPEN_CARS;
            editor.working = *selected_slot();
            stcc_trigger_sound(100);
        }
    } else if (input.action == GARAGE_CANCEL) {
        stcc_trigger_sound(98);
        editor.phase = STCC_GARAGE_EXIT;
        editor.ticks = 0;
    }
    if (update_blink(old != editor.phase))
        draw_row(editor.selected, editor.highlighted ? STYLE_NORMAL : STYLE_SELECTED);
}

static void car_start(void) {
    unsigned kind = editor.working.vehicle;
    if (kind > STCC_KIND_PROTO)
        stcc_fatal("Saved-car model choice outside table");

    /* The prototype follows the four standard cars until the Celica and
     * Delta are both unlocked. The original cursor wraps on the last car,
     * before the unused erase marker at the end of each list. */
    int progress = stcc_progression.pc_progress;
    bool rally = stcc_completed_both_sides();
    editor.last_model = rally ? 6 : progress >= 2 ? 4 : 3;
    editor.cursor = garage_cars[kind].column;
    if (kind == STCC_KIND_PROTO && editor.last_model == 4)
        editor.cursor = 4;
    editor.alternate_paint = kind < STCC_KIND_SUPRA && (kind & 1);
    start_blink();
    arrows(true, false);
    editor.phase = STCC_GARAGE_CARS;
}

static void car_step(GarageInput input) {
    static const uint8_t kinds[] = {STCC_KIND_ALFA,
                                    STCC_KIND_MERCEDES,
                                    STCC_KIND_OPEL,
                                    STCC_KIND_SUPRA,
                                    STCC_KIND_CELICA,
                                    STCC_KIND_DELTA,
                                    STCC_KIND_PROTO};

    editor.cursor += input.horizontal;
    if (editor.cursor < 0)
        editor.cursor = editor.last_model;
    else if (editor.cursor > editor.last_model)
        editor.cursor = 0;
    if (input.vertical)
        editor.alternate_paint = !editor.alternate_paint;

    unsigned kind = kinds[editor.cursor];
    if (editor.cursor == 4 && editor.last_model == 4)
        kind = STCC_KIND_PROTO;
    if (kind < STCC_KIND_SUPRA && editor.alternate_paint)
        ++kind;

    if (editor.working.vehicle != kind) {
        editor.working.vehicle = (uint8_t)kind;
        car_picture(&editor.working);
        stcc_trigger_sound(121);
    } else if (input.action == GARAGE_ACCEPT) {
        stcc_trigger_sound(100);
        editor.phase = STCC_GARAGE_OPEN_TRANSMISSION;
        editor.ticks = 15;
    } else if (input.action == GARAGE_CANCEL) {
        stcc_trigger_sound(98);
        if (!editor.working.saved.century) {
            replace_row(ROW_CREATE, STYLE_DISABLED);
            car_picture(&new_setup);
            --editor.count;
        } else {
            car_picture(selected_slot());
        }
        editor.phase = STCC_GARAGE_OPEN_LIST;
    }

    bool leaving = editor.phase != STCC_GARAGE_CARS;
    update_blink(leaving);
    arrows(!leaving, editor.highlighted);
}

static void transmission_start(void) {
    if (list_transition()) {
        editor.phase = STCC_GARAGE_TRANSMISSION;
        start_blink();
    }
}

static void model_select(void) {
    unsigned car = editor.working.vehicle;
    if (car != STCC_KIND_LEAD && car <= STCC_KIND_PROTO) {
        editor.preview.kind = (uint8_t)car;
        stcc_load_selected_car(garage_cars[car].model);
    }
    editor.ticks = 0;
}

static void transmission_step(GarageInput input) {
    StccGaragePhase old = editor.phase;
    int gear = stcc_i8(editor.working.transmission);
    int next = clamp_choice(gear + input.horizontal, 0, 1);
    if (gear != next) {
        stcc_trigger_sound(121);
        editor.working.transmission = (uint8_t)next;
        draw_gear_choices(&editor.working);
    } else if (input.action == GARAGE_ACCEPT) {
        stcc_trigger_sound(100);
        editor.phase = STCC_GARAGE_OPEN_TUNING;
        editor.line = STCC_TUNE_GEAR;
        draw_button(0, STYLE_CLEAR);
        model_select();
    } else if (input.action == GARAGE_CANCEL) {
        stcc_trigger_sound(98);
        editor.phase = STCC_GARAGE_OPEN_CARS;
    }
    bool leaving = old != editor.phase;
    if (update_blink(leaving) || !leaving) {
        draw_gear(next, !editor.highlighted, next ? 56 : 46, 36);
    }
}

static bool tuning_transition(void) {
    int t = (int32_t)editor.ticks;
    if (t == 2)
        grid(39, 46, 35, 5);
    else if (t == 3)
        grid(42, 41, 30, 5);
    else if (t == 5)
        grid(0, 0, 80, 60);
    else if (t == 6) {
        int car = stcc_i8(editor.working.vehicle), gear = stcc_i8(editor.working.transmission);
        picture_at(car, 47, 1);
        name_at(car, 47, 10);
        draw_gear(gear, true, 71, 10);
    } else if (t > 8 && t < 15)
        draw_slider(t - 9, editor.working.adjustment[t - 9], false);
    return t > 15;
}

static void tuning_start(void) {
    if (tuning_transition()) {
        editor.cursor = editor.line;
        editor.phase = STCC_GARAGE_TUNING;
        draw_confirmation(STYLE_NORMAL);
        panel(editor.line);
        start_blink();
    }
}

static void tuning_step(GarageInput input) {
    /* When both axes move together, apply the value first. The cursor
     * remembers the new line until its label can be drawn. */
    int index = editor.line;
    editor.cursor = clamp_choice(editor.cursor + input.vertical, 0, STCC_TUNING_COUNT);
    int value = editor.working.adjustment[index];
    int next = clamp_choice(value + input.horizontal, -5, 5);

    draw_tuning_label(index, STYLE_SELECTED);
    if (value != next) {
        stcc_trigger_sound(122);
        editor.working.adjustment[index] = (int8_t)next;
        draw_slider(index, next, true);
    } else if (index != editor.cursor) {
        draw_tuning_label(index, STYLE_NORMAL);
        if (editor.cursor == STCC_TUNING_COUNT) {
            panel(-1);
            editor.phase = STCC_GARAGE_OPEN_CONFIRM;
        } else {
            stcc_trigger_sound(121);
            editor.line = editor.cursor;
            panel(editor.line);
        }
    } else if (input.action == GARAGE_CANCEL) {
        stcc_trigger_sound(98);
        editor.phase = STCC_GARAGE_OPEN_TRANSMISSION;
        draw_reset();
    }

    if (update_blink(editor.phase != STCC_GARAGE_TUNING))
        draw_tuning_label(editor.line, editor.highlighted ? STYLE_SELECTED : STYLE_NORMAL);
}

static void draw_preview(void) {
    static const uint32_t translation[3] = {0, 0xfffe0000, 0x68000};
    stcc_scene.view_mode = STCC_LAYOUT_LEFT;
    StccVehiclePose *car = &editor.preview;
    car->rotation[1] = stcc_wrap_angle(car->rotation[1] - 0xccc);
    car->wheel_angle = stcc_wrap_angle(car->wheel_angle + 0x9999);

    stcc_push_matrix();
    stcc_scene_identity();
    stcc_scene_translate(translation);
    stcc_draw_vehicle(car, true);
    stcc_pop_matrix();
}

static void confirm_start(void) {
    draw_preview();
    editor.phase = STCC_GARAGE_CONFIRM;
    editor.confirming_save = true;
    editor.back_to_tuning = false;
    draw_confirmation(STYLE_SELECTED);
    start_blink();
}

static void save_setup(void) {
    StccMenuDate now = stcc_menu_date();
    uint8_t month = now.month <= 9 ? now.month : now.month + 6;
    editor.working.saved =
        (StccSetupDate){now.century, now.year, month, now.day, now.hour, now.minute};

    /* Leave the slot's two reserved bytes intact. */
    *selected_slot() = editor.working;
}

static void confirm_step(GarageInput input) {
    draw_preview();
    bool save_selected = input.horizontal == 0 ? editor.confirming_save : input.horizontal < 0;
    if (input.vertical)
        editor.back_to_tuning = input.vertical < 0;

    if (save_selected != editor.confirming_save) {
        stcc_trigger_sound(122);
        editor.confirming_save = save_selected;
        draw_button(6, save_selected ? STYLE_SELECTED : STYLE_NORMAL);
        draw_button(7, save_selected ? STYLE_NORMAL : STYLE_SELECTED);
    } else if (input.action == GARAGE_ACCEPT && save_selected) {
        stcc_trigger_sound(100);
        save_setup();
        draw_reset();
        editor.phase = STCC_GARAGE_OPEN_LIST;
    } else if (input.action != GARAGE_NONE || editor.back_to_tuning) {
        stcc_trigger_sound(122);
        editor.ticks = 20;
        editor.confirming_save = true;
        draw_confirmation(STYLE_NORMAL);
        editor.phase = STCC_GARAGE_OPEN_TUNING;
    }

    if (update_blink(editor.phase != STCC_GARAGE_CONFIRM))
        draw_button(editor.confirming_save ? 6 : 7,
                    editor.highlighted ? STYLE_NORMAL : STYLE_SELECTED);
}

void stcc_reset_garage_editor(void) {
    editor = (SavedCarEditor){.preview.display_kind = STCC_DISPLAY_PLAYER};
}

void stcc_open_garage(void) {
    stcc_options.game_mode = STCC_MODE_CHAMPIONSHIP;
    stcc_set_view_scale(STCC_DEFAULT_FOCAL_LENGTH);
    stcc_apply_view_scale();
    stcc_load_garage();
    stcc_blit_image(0, 5, 0, 13);
    stcc_blit_image(0, 35, 230, 424);
    grid(0, 0, 80, 60);
    editor.selected = 0;
    editor.count = 0;
    for (unsigned i = 0; i < STCC_GARAGE_SLOTS; ++i)
        if (slot_used(i))
            ++editor.count;
    editor.phase = STCC_GARAGE_OPEN_LIST;
    editor.line = STCC_TUNE_GEAR;
    editor.ticks = 15;
    draw_initial_panel();
    stcc_set_presentation(true);
    stcc_menu.page = STCC_PAGE_GARAGE_EDIT;
}

void stcc_update_garage_editor(void) {
    if (editor.phase == STCC_GARAGE_EXIT) {
        stcc_set_presentation(false);
        stcc_menu.page = STCC_PAGE_GARAGE_EXIT;
    } else {
        GarageInput input = read_garage_input();
        stcc_geometry_begin_second_view();
        stcc_geometry_set_focal_length(stcc_session.view_scale.horizontal);
        switch (editor.phase) {
        case STCC_GARAGE_OPEN_LIST:
            list_start();
            break;
        case STCC_GARAGE_LIST:
            list_step(input);
            break;
        case STCC_GARAGE_OPEN_CARS:
            car_start();
            break;
        case STCC_GARAGE_CARS:
            car_step(input);
            break;
        case STCC_GARAGE_OPEN_TRANSMISSION:
            transmission_start();
            break;
        case STCC_GARAGE_TRANSMISSION:
            transmission_step(input);
            break;
        case STCC_GARAGE_OPEN_TUNING:
            tuning_start();
            break;
        case STCC_GARAGE_TUNING:
            tuning_step(input);
            break;
        case STCC_GARAGE_OPEN_CONFIRM:
            confirm_start();
            break;
        case STCC_GARAGE_CONFIRM:
            confirm_step(input);
            break;
        default:
            stcc_fatal("Invalid garage phase");
        }
    }
    ++editor.ticks;
}
