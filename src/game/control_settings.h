#ifndef STCC_GAME_CONTROL_SETTINGS_H
#define STCC_GAME_CONTROL_SETTINGS_H
#include <stdint.h>
#include <stdbool.h>
#include "game_error.h"
#include <stddef.h>
enum {
    STCC_KEYBOARD,
    STCC_SATURN_PAD,
    STCC_SIDEWINDER,
    STCC_JOYSTICK,
    STCC_GAME_PAD,
    STCC_WHEEL,
    STCC_FORCE_WHEEL,
    STCC_CONTROL_KIND_COUNT
};

/* Values stored in the profile alongside button masks. */
enum {
    STCC_BIND_THROTTLE = 0x02000000,
    STCC_BIND_STICK_UP = 0x04000000,
    STCC_BIND_STICK_DOWN = 0x08000000
};

static inline bool stcc_analog_selector(uint32_t value) {
    return value == STCC_BIND_THROTTLE || value == STCC_BIND_STICK_UP ||
           value == STCC_BIND_STICK_DOWN;
}

typedef struct StccControlAxis {
    uint32_t response, sensitivity;
} StccControlAxis;

enum {
    STCC_KEY_ACTIONS = 14
};

typedef struct StccControlKeyboardMap {
    uint32_t layout, buttons[STCC_KEY_ACTIONS];
} StccControlKeyboardMap;

typedef struct StccControlPadMap {
    uint32_t layout, buttons[9];
} StccControlPadMap;

typedef struct StccControlAnalogMap {
    uint32_t layout, buttons[8];
    StccControlAxis axis[3];
} StccControlAnalogMap;

typedef struct StccControlGamePadMap {
    uint32_t layout, buttons[8];
} StccControlGamePadMap;

typedef struct StccControlWheelMap {
    uint32_t layout, buttons[4];
    StccControlAxis axis[3];
} StccControlWheelMap;

typedef struct StccControlForceMap {
    uint32_t layout, buttons[6];
    StccControlAxis axis[3];
} StccControlForceMap;

typedef struct StccControlSettings {
    uint32_t kind;
    StccControlKeyboardMap keyboard;
    StccControlPadMap pad;
    StccControlAnalogMap sidewinder, joystick;
    StccControlGamePadMap game_pad;
    StccControlWheelMap wheel;
    StccControlForceMap force;
} StccControlSettings;

/* These three values occupy the last word of the STCC.DAT controls section. */
typedef enum StccViewportKey {
    STCC_VIEWPORT_IDLE,
    STCC_VIEWPORT_GROW,
    STCC_VIEWPORT_SHRINK
} StccViewportKey;

typedef struct StccControls {
    StccControlSettings player[8];
    StccViewportKey viewport_key;
} StccControls;

extern StccControls stcc_controls;

/* Editors and STCC.DAT iterate maps of different sizes. The driving
 * path reads the selected device's fields directly. */
typedef struct StccDeviceBindings {
    uint32_t *layout;
    uint32_t *buttons;
    unsigned count;
    StccControlAxis *axis;
} StccDeviceBindings;

StccDeviceBindings stcc_device_bindings(unsigned player, unsigned kind);

void stcc_edit_controller(unsigned player, unsigned kind);
void stcc_reset_controls(void);
void stcc_reset_device_bindings(unsigned player, unsigned kind);
void stcc_apply_controller_preset(unsigned player, unsigned kind);
#endif
