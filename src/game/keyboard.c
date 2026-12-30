#include "option_form.h"
#include "display.h"
#include "session_control.h"
#include "control_settings.h"
#include "keyboard.h"
#include "player_input.h"
#include "controller_input.h"
#include "game_error.h"
#include "platform.h"
#include "keyboard_keys.inc"

/* File order, editor labels, game buttons and Type 1/2 keys for each player. */
typedef enum KeyAction {
    KEY_SHIFT_UP,
    KEY_SHIFT_DOWN,
    KEY_LEFT,
    KEY_RIGHT,
    KEY_ACCELERATOR,
    KEY_BRAKE,
    KEY_CHANGE_VIEW,
    KEY_CONFIRM,
    KEY_CANCEL,
    KEY_HALF_ACCELERATOR,
    KEY_HALF_BRAKE,
    KEY_START,
    KEY_UP,
    KEY_DOWN
} KeyAction;

static const struct {
    const char *label;
    uint16_t button;
    uint8_t preset[2][2];
} keys[STCC_KEY_ACTIONS] = {
    [KEY_SHIFT_UP] = {"Shift UP", STCC_DRIVE_SHIFT_UP, {{STCC_KEY_DOWN, STCC_KEY_DOWN}, {0, 'W'}}},
    [KEY_SHIFT_DOWN] = {"Shift DOWN",
                        STCC_DRIVE_SHIFT_DOWN,
                        {{STCC_KEY_UP, STCC_KEY_UP}, {0, 'S'}}},
    [KEY_LEFT] = {"Left Turn", STCC_MENU_LEFT, {{STCC_KEY_LEFT, STCC_KEY_LEFT}, {0, 'A'}}},
    [KEY_RIGHT] = {"Right Turn", STCC_MENU_RIGHT, {{STCC_KEY_RIGHT, STCC_KEY_RIGHT}, {0, 'D'}}},
    [KEY_ACCELERATOR] = {"Accel", STCC_DRIVE_ACCELERATOR, {{'X', 0x60}, {0, 'N'}}},
    [KEY_BRAKE] = {"Brake", STCC_DRIVE_BRAKE, {{'Z', 0x61}, {0, 'B'}}},
    [KEY_CHANGE_VIEW] = {"Change View", STCC_DRIVE_CHANGE_VIEW, {{'V', 0x64}, {0, 'V'}}},
    [KEY_CONFIRM] = {"Confirm", STCC_MENU_SELECT, {{STCC_KEY_ENTER, STCC_KEY_ENTER}, {0, 'B'}}},
    [KEY_CANCEL] = {"Cancel", STCC_MENU_CANCEL, {{STCC_KEY_ESCAPE, STCC_KEY_ESCAPE}, {0, 'N'}}},
    [KEY_HALF_ACCELERATOR] = {"Half Accel", STCC_DRIVE_HALF_ACCELERATOR, {{'D', 0x62}, {0, 'J'}}},
    [KEY_HALF_BRAKE] = {"Half Brake", STCC_DRIVE_HALF_BRAKE, {{'S', 0x65}, {0, 'H'}}},
    [KEY_START] = {"Start",
                   STCC_MENU_START,
                   {{STCC_KEY_ENTER, STCC_KEY_ENTER}, {0, STCC_KEY_SPACE}}},
    [KEY_UP] = {"Up", STCC_MENU_UP, {{STCC_KEY_UP, STCC_KEY_UP}, {0, 'W'}}},
    [KEY_DOWN] = {"Down", STCC_MENU_DOWN, {{STCC_KEY_DOWN, STCC_KEY_DOWN}, {0, 'S'}}},
};

void stcc_configure_keyboard(unsigned player, bool reset) {
    StccControlKeyboardMap *map = &stcc_controls.player[stcc_local_player_index(player)].keyboard;
    if (reset || map->layout > 2)
        map->layout = 0;
    if (map->layout == 2)
        return;

    for (unsigned i = 0; i < STCC_KEY_ACTIONS; ++i)
        map->buttons[i] = keys[i].preset[player][map->layout];
}

/* Reads consume pending key presses. Retain observation order even if
 * two actions share a physical key. */
static uint16_t keyboard_buttons(unsigned player) {
    static const KeyAction common[] = {KEY_START, KEY_LEFT, KEY_RIGHT};
    static const KeyAction race[] = {KEY_SHIFT_UP,
                                     KEY_SHIFT_DOWN,
                                     KEY_ACCELERATOR,
                                     KEY_BRAKE,
                                     KEY_CHANGE_VIEW,
                                     KEY_HALF_ACCELERATOR,
                                     KEY_HALF_BRAKE};
    static const KeyAction menu[] = {KEY_DOWN, KEY_UP, KEY_CONFIRM, KEY_CANCEL};
    const uint32_t *bindings = stcc_controls.player[player].keyboard.buttons;
    uint16_t buttons = 0;

    for (unsigned i = 0; i < sizeof common / sizeof *common; ++i) {
        KeyAction key = common[i];
        if (stcc_sample_key(bindings[key]).held)
            buttons |= keys[key].button;
    }

    const KeyAction *actions = stcc_display.racing ? race : menu;
    unsigned count = stcc_display.racing ? sizeof race / sizeof *race : sizeof menu / sizeof *menu;
    for (unsigned i = 0; i < count; ++i) {
        KeyAction key = actions[i];
        if (stcc_sample_key(bindings[key]).held)
            buttons |= keys[key].button;
    }
    return buttons;
}

uint16_t stcc_sample_buttons(unsigned player, StccControlAxes *axes) {
    unsigned kind = stcc_controls.player[player].kind;
    uint16_t buttons =
        kind == STCC_KEYBOARD ? keyboard_buttons(player) : stcc_read_controller(player, axes);

    /* Supplemental keys are observed after the selected device. */
    if (player == 0) {
        if (stcc_sample_key(STCC_KEY_ENTER).held)
            buttons |= STCC_MENU_START;
        if (!stcc_display.racing && stcc_sample_key(STCC_KEY_ESCAPE).held)
            buttons |= STCC_MENU_CANCEL;
        if (stcc_sample_key(STCC_KEY_UP).held)
            buttons |= STCC_MENU_UP;
        if (stcc_sample_key(STCC_KEY_DOWN).held)
            buttons |= STCC_MENU_DOWN;
        if (stcc_sample_key(STCC_KEY_LEFT).held)
            buttons |= STCC_MENU_LEFT;
        if (stcc_sample_key(STCC_KEY_RIGHT).held)
            buttons |= STCC_MENU_RIGHT;
    } else if (stcc_sample_key(STCC_KEY_SPACE).held) {
        buttons |= STCC_MENU_START;
    }
    return buttons;
}

static unsigned key_choice(uint32_t code) {
    for (unsigned i = 0; i < sizeof key_choices / sizeof key_choices[0]; ++i)
        if (key_choices[i].code == code)
            return i;
    return 0;
}

/* Presets and custom layouts share the key IDs stored in STCC.DAT. */
void stcc_edit_keyboard(unsigned player) {
    static const char *const types[] = {"Type 1", "Type 2", "Custom"};
    const char *names[sizeof key_choices / sizeof key_choices[0]];
    for (unsigned i = 0; i < sizeof key_choices / sizeof key_choices[0]; ++i)
        names[i] = key_choices[i].name;

    StccControlKeyboardMap *map = &stcc_controls.player[stcc_local_player_index(player)].keyboard;
    StccOptionField fields[STCC_KEY_ACTIONS + 1];
    StccPresetChoices presets[STCC_KEY_ACTIONS];
    fields[0] = (StccOptionField){"Layout", types, 3, map->layout};
    for (unsigned i = 0; i < STCC_KEY_ACTIONS; ++i) {
        for (unsigned type = 0; type < 2; ++type)
            presets[i].type[type] = key_choice(keys[i].preset[player][type]);
        fields[i + 1] = (StccOptionField){keys[i].label,
                                          names,
                                          sizeof key_choices / sizeof key_choices[0],
                                          key_choice(map->buttons[i])};
    }

    int result = stcc_edit_options(player ? "Keyboard - Player 2" : "Keyboard - Player 1",
                                   "Changing an action selects Custom",
                                   fields,
                                   STCC_KEY_ACTIONS + 1,
                                   presets);
    if (result < 0)
        stcc_fatal(stcc_platform_error());
    if (result == 1) {
        map->layout = fields[0].selected;
        if (fields[0].selected == 2)
            for (unsigned i = 0; i < STCC_KEY_ACTIONS; ++i)
                map->buttons[i] = key_choices[fields[i + 1].selected].code;
        else
            stcc_configure_keyboard(player, false);
    }
}
