#include "display.h"
#include "controller_input.h"
#include "control_settings.h"
#include "devices.h"
#include "game_error.h"
#include "player_input.h"

static uint8_t axis_negative(int32_t value) {
    return value < 0 ? (uint8_t)(0x30u - (uint32_t)value) : 0;
}

static uint8_t axis_positive(int32_t value) {
    return value > 0 ? (uint8_t)((uint32_t)value + 0x30u) : 0;
}

static uint32_t physical_buttons(const StccControllerSample *sample) {
    uint32_t buttons = sample->buttons;
    /* Up and right share one preset bit. Diagonals never set a hat bit. */
    if (sample->hat == 0 || sample->hat == 9000)
        buttons |= 0x10000000;
    if (sample->hat == 18000)
        buttons |= 0x40000000;
    if (sample->hat == 27000)
        buttons |= 0x80000000;
    return buttons;
}

static uint16_t directions(const StccControllerInfo *device,
                           const StccControllerSample *sample,
                           bool horizontal_only) {
    uint16_t result = 0;
    if (sample->horizontal > 148)
        result |= STCC_MENU_RIGHT;
    if (sample->horizontal < 108)
        result |= STCC_MENU_LEFT;
    if (horizontal_only || device->type == STCC_CONTROLLER_WHEEL)
        return result;

    if (device->has_hat) {
        if (sample->hat == 18000)
            result |= STCC_MENU_DOWN;
        if (sample->hat == 0)
            result |= STCC_MENU_UP;
    } else {
        if (sample->vertical > 20)
            result |= STCC_MENU_DOWN;
        if (sample->vertical < -20)
            result |= STCC_MENU_UP;
    }
    return result;
}

static uint16_t shift_and_view(const uint32_t *map, unsigned view, uint32_t buttons) {
    uint16_t result = 0;
    if (map[0] & buttons)
        result |= STCC_DRIVE_SHIFT_UP;
    if (map[1] & buttons)
        result |= STCC_DRIVE_SHIFT_DOWN;
    if (map[view] & buttons)
        result |= STCC_DRIVE_CHANGE_VIEW;
    return result;
}

static uint16_t wheel_input(StccControlAxes *axes,
                            const StccControllerSample *sample,
                            const uint32_t *map,
                            uint32_t buttons,
                            bool force_wheel,
                            bool racing) {
    uint16_t result = 0;
    if (buttons & map[3])
        result |= STCC_MENU_START;
    if (buttons & (force_wheel ? map[4] : 0x0400))
        result |= STCC_MENU_UP;
    if (buttons & (force_wheel ? map[5] : 0x0100))
        result |= STCC_MENU_DOWN;

    int32_t axis = sample->vertical;
    if (racing) {
        axes->steering = (StccAxisReading){(uint8_t)sample->horizontal, true};
        axes->accelerator = (StccAxisReading){axis_negative(axis), true};
        /* Wheels rest at brake value 48. A stick at center sends zero. */
        axes->brake = (StccAxisReading){axis >= 0 ? (uint8_t)(axis + 48) : 0, true};
        result |= shift_and_view(map, 2, buttons);
    } else if (axis > 20) {
        result |= STCC_MENU_CANCEL;
    } else if (axis < -20) {
        result |= STCC_MENU_SELECT;
    }
    return result;
}

static uint16_t stick_pedals(StccControlAxes *axes,
                             const StccControllerSample *sample,
                             const uint32_t *map,
                             uint32_t buttons,
                             bool sidewinder) {
    uint16_t result = 0;
    switch (map[2]) {
    case STCC_BIND_THROTTLE:
        axes->accelerator = (StccAxisReading){(uint8_t)-sample->throttle, true};
        break;
    case STCC_BIND_STICK_UP:
        axes->accelerator = (StccAxisReading){axis_negative(sample->vertical), true};
        break;
    case STCC_BIND_STICK_DOWN:
        axes->accelerator = (StccAxisReading){axis_positive(sample->vertical), true};
        break;
    default:
        /* Generic digital throttle preserves the previous axis byte. */
        if (sidewinder)
            axes->accelerator = (StccAxisReading){0, true};
        if (map[2] & buttons)
            result |= STCC_DRIVE_ACCELERATOR;
        break;
    }

    if (map[3] == STCC_BIND_STICK_UP)
        axes->brake = (StccAxisReading){axis_negative(sample->vertical), true};
    else if (map[3] == STCC_BIND_STICK_DOWN)
        axes->brake = (StccAxisReading){axis_positive(sample->vertical), true};
    else {
        axes->brake = (StccAxisReading){0, true};
        if (map[3] & buttons)
            result |= STCC_DRIVE_BRAKE;
    }
    return result;
}

uint16_t stcc_read_controller(unsigned player, StccControlAxes *axes) {
    StccControllerSample sample;
    const StccControllerInfo *device = stcc_read_player_device(player, &sample);
    if (!device)
        return 0;

    const StccControlSettings *settings = &stcc_controls.player[player];
    unsigned kind = settings->kind;
    bool racing = stcc_display.racing;
    bool force_wheel = kind == STCC_FORCE_WHEEL;
    uint16_t result = directions(device, &sample, force_wheel);
    uint32_t buttons = physical_buttons(&sample);
    if (!force_wheel)
        buttons |= result;

    if (kind == STCC_WHEEL || force_wheel) {
        const uint32_t *wheel = force_wheel ? settings->force.buttons : settings->wheel.buttons;
        return result | wheel_input(axes, &sample, wheel, buttons, force_wheel, racing);
    }

    const uint32_t *map;
    switch (kind) {
    case STCC_SATURN_PAD:
        map = settings->pad.buttons;
        break;
    case STCC_SIDEWINDER:
        map = settings->sidewinder.buttons;
        break;
    case STCC_JOYSTICK:
        map = settings->joystick.buttons;
        break;
    case STCC_GAME_PAD:
        map = settings->game_pad.buttons;
        break;
    default:
        stcc_fatal("Invalid controller selection");
    }

    if (kind != STCC_GAME_PAD)
        axes->steering = (StccAxisReading){(uint8_t)sample.horizontal, true};
    if (buttons & (kind == STCC_SATURN_PAD ? 0x10000 : map[7]))
        result |= STCC_MENU_START;

    if (!racing) {
        if (buttons & map[4])
            result |= STCC_MENU_SELECT;
        if (buttons & map[5])
            result |= STCC_MENU_CANCEL;
        if (kind == STCC_SATURN_PAD)
            result |= buttons & (STCC_MENU_PAGE_UP | STCC_MENU_PAGE_DOWN);
        return result;
    }

    result |= shift_and_view(map, 6, buttons);
    if (kind == STCC_SIDEWINDER || kind == STCC_JOYSTICK)
        return result | stick_pedals(axes, &sample, map, buttons, kind == STCC_SIDEWINDER);

    if (map[2] & buttons)
        result |= STCC_DRIVE_ACCELERATOR;
    if (map[3] & buttons)
        result |= STCC_DRIVE_BRAKE;
    if (kind == STCC_SATURN_PAD) {
        if (map[7] & buttons)
            result |= STCC_DRIVE_HALF_ACCELERATOR;
        if (map[8] & buttons)
            result |= STCC_DRIVE_HALF_BRAKE;
    }
    return result;
}
