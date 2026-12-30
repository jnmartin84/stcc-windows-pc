#include "control_settings.h"
#include "configuration_file.h"
#include "keyboard.h"

StccControls stcc_controls;

/* STCC.DAT stores eight full profiles. Preserve the six unused ones
 * and partially read words without depending on native struct padding. */
void stcc_profile_controls(StccProfile *file) {
    for (unsigned player = 0; player < 8; ++player) {
        profile_u32(file, &stcc_controls.player[player].kind);
        for (unsigned kind = STCC_KEYBOARD; kind < STCC_CONTROL_KIND_COUNT; ++kind) {
            StccDeviceBindings bindings = stcc_device_bindings(player, kind);
            profile_u32(file, bindings.layout);
            for (unsigned i = 0; i < bindings.count; ++i)
                profile_u32(file, &bindings.buttons[i]);
            if (bindings.axis) {
                for (unsigned i = 0; i < 3; ++i) {
                    profile_u32(file, &bindings.axis[i].response);
                    profile_u32(file, &bindings.axis[i].sensitivity);
                }
            }
        }
    }

    uint32_t key = stcc_controls.viewport_key;
    profile_u32(file, &key);
    if (file->loading)
        stcc_controls.viewport_key = (StccViewportKey)key;
}

StccDeviceBindings stcc_device_bindings(unsigned player, unsigned kind) {
    if (player >= 8)
        stcc_fatal("Unknown control profile");

    StccControlSettings *profile = &stcc_controls.player[player];
    switch (kind) {
    case STCC_KEYBOARD:
        return (StccDeviceBindings){
            &profile->keyboard.layout, profile->keyboard.buttons, STCC_KEY_ACTIONS, NULL};
    case STCC_SATURN_PAD:
        return (StccDeviceBindings){&profile->pad.layout, profile->pad.buttons, 9, NULL};
    case STCC_SIDEWINDER:
        return (StccDeviceBindings){
            &profile->sidewinder.layout, profile->sidewinder.buttons, 8, profile->sidewinder.axis};
    case STCC_JOYSTICK:
        return (StccDeviceBindings){
            &profile->joystick.layout, profile->joystick.buttons, 8, profile->joystick.axis};
    case STCC_GAME_PAD:
        return (StccDeviceBindings){&profile->game_pad.layout, profile->game_pad.buttons, 8, NULL};
    case STCC_WHEEL:
        return (StccDeviceBindings){
            &profile->wheel.layout, profile->wheel.buttons, 4, profile->wheel.axis};
    case STCC_FORCE_WHEEL:
        return (StccDeviceBindings){
            &profile->force.layout, profile->force.buttons, 6, profile->force.axis};
    default:
        stcc_fatal("Controller kind out of range");
    }
}

void stcc_reset_controls(void) {
    for (unsigned player = 0; player < 2; ++player) {
        stcc_controls.player[player].kind = STCC_KEYBOARD;
        stcc_configure_keyboard(player, true);
        for (unsigned kind = STCC_SATURN_PAD; kind < STCC_CONTROL_KIND_COUNT; ++kind)
            stcc_reset_device_bindings(player, kind);
    }
}
