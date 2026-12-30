#include "devices.h"
#include "control_settings.h"
#include "fixed_point.h"
#include "keyboard.h"
#include "session_control.h"
#include "simulation_math.h"
#include <string.h>

enum {
    NO_CONTROLLER = 2
};

static StccControllerInfo controllers[2];
static StccDeviceProduct products[2];
static unsigned count;
static unsigned assigned[2] = {NO_CONTROLLER, NO_CONTROLLER};

static StccDeviceProduct identify(const StccControllerInfo *device) {
    static const struct {
        const char *name;
        StccDeviceProduct product;
    } known[] = {{"Microsoft SideWinder game pad", STCC_DEVICE_SATURN_PAD},
                 {"Microsoft SideWinder 3D Pro", STCC_DEVICE_SIDEWINDER_3D},
                 {"Microsoft SideWinder Precision Pro", STCC_DEVICE_PRECISION_PRO},
                 {"Microsoft SideWinder Force Feedback Pro", STCC_DEVICE_FORCE_PRO},
                 {"DIforce2 Serial Joystick Device", STCC_DEVICE_DIFORCE},
                 {"Ultimate Per4mer", STCC_DEVICE_PER4MER}};

    if (device->type == STCC_CONTROLLER_MAPLE || strcmp(device->name, "SEGA SATURN PAD") == 0)
        return STCC_DEVICE_SATURN_PAD;
    for (unsigned i = 0; i < sizeof known / sizeof known[0]; ++i)
        if (!strncmp(device->name, known[i].name, strlen(known[i].name)))
            return known[i].product;
    if (device->type == STCC_CONTROLLER_PAD)
        return STCC_DEVICE_GAME_PAD;
    if (device->type == STCC_CONTROLLER_WHEEL)
        return STCC_DEVICE_WHEEL;
    return STCC_DEVICE_STICK;
}

StccDeviceProduct stcc_player_device(unsigned player) {
    unsigned port = assigned[stcc_local_player_index(player)];
    return port < count ? products[port] : STCC_DEVICE_NONE;
}

const StccControllerInfo *stcc_read_player_device(unsigned player, StccControllerSample *sample) {
    unsigned port = assigned[stcc_local_player_index(player)];
    if (port >= count || !stcc_controller_read(port, sample))
        return NULL;
    return &controllers[port];
}

void stcc_stop_steering_force(unsigned player) {
    unsigned port = assigned[stcc_local_player_index(player)];
    if (port < count && controllers[port].force)
        controllers[port].force(port, 0, 0);
}

void stcc_update_steering_force(unsigned player,
                                uint32_t side,
                                uint32_t speed,
                                uint32_t slip,
                                uint32_t lateral_force,
                                bool reversed) {
    unsigned port = assigned[stcc_local_player_index(player)];
    if (port >= count || !controllers[port].force)
        return;

    uint32_t torque = stcc_steering_feedback(side, speed, slip, lateral_force, reversed);
    controllers[port].force(port, 1, stcc_i32(torque * 400u));
}

static bool compatible(unsigned kind, StccDeviceProduct product) {
    switch (kind) {
    case STCC_SATURN_PAD:
        return product == STCC_DEVICE_SATURN_PAD;
    case STCC_SIDEWINDER:
        return product >= STCC_DEVICE_SIDEWINDER_3D && product <= STCC_DEVICE_FORCE_PRO;
    case STCC_JOYSTICK:
        return product == STCC_DEVICE_STICK;
    case STCC_GAME_PAD:
        return product == STCC_DEVICE_GAME_PAD;
    case STCC_WHEEL:
        return product == STCC_DEVICE_WHEEL;
    case STCC_FORCE_WHEEL:
        return product == STCC_DEVICE_DIFORCE || product == STCC_DEVICE_PER4MER;
    default:
        return false;
    }
}

/* A keyboard player leaves the next port available to the other player. */
void stcc_assign_controllers(void) {
    unsigned port = 0;
    for (unsigned player = 0; player < 2; ++player) {
        StccControlSettings *profile = &stcc_controls.player[player];
        if (port < count && compatible(profile->kind, products[port])) {
            assigned[player] = port++;
        } else {
            assigned[player] = NO_CONTROLLER;
            profile->kind = STCC_KEYBOARD;
        }
    }
}

void stcc_disconnect_controllers(void) {
    stcc_controllers_close();
    count = 0;
    assigned[0] = assigned[1] = NO_CONTROLLER;
}

void stcc_reconnect_controllers(void) {
    stcc_disconnect_controllers();
    count = stcc_controllers_open(controllers);
    for (unsigned i = 0; i < count; ++i) {
        products[i] = identify(&controllers[i]);
        /* A new PC profile defaults to keyboard. Give connected Maple pads
         * their driving controls immediately on first boot. */
        if (controllers[i].type == STCC_CONTROLLER_MAPLE &&
            stcc_controls.player[i].kind == STCC_KEYBOARD) {
            stcc_controls.player[i].kind = STCC_SATURN_PAD;
            stcc_reset_device_bindings(i, STCC_SATURN_PAD);
        }
    }

    unsigned requested[2] = {stcc_controls.player[0].kind, stcc_controls.player[1].kind};
    stcc_assign_controllers();
    for (unsigned player = 0; player < 2; ++player) {
        unsigned kind = stcc_controls.player[player].kind;
        if (kind == STCC_KEYBOARD)
            stcc_configure_keyboard(player, requested[player] != STCC_KEYBOARD);
        else
            stcc_apply_controller_preset(player, kind);
    }
}
