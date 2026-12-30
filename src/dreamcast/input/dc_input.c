#include "platform/controller.h"
#include <dc/maple.h>
#include <dc/maple/controller.h>

static unsigned ports[2], count;

unsigned stcc_controllers_open(StccControllerInfo devices[2]) {
    for (int port = 0; port < 4 && count < 2; ++port) {
        if (!maple_enum_type(port, MAPLE_FUNC_CONTROLLER))
            continue;
        ports[count] = (unsigned)port;
        devices[count++] = (StccControllerInfo){
            .name = "SEGA SATURN PAD", .type = STCC_CONTROLLER_MAPLE, .has_hat = 1};
    }
    return count;
}

void stcc_controllers_close(void) {
    count = 0;
}

static uint32_t pov(const cont_state_t *state) {
    const uint32_t buttons = state->buttons;
    if ((buttons & CONT_DPAD_UP) && (buttons & CONT_DPAD_RIGHT))
        return 4500;
    if ((buttons & CONT_DPAD_RIGHT) && (buttons & CONT_DPAD_DOWN))
        return 13500;
    if ((buttons & CONT_DPAD_DOWN) && (buttons & CONT_DPAD_LEFT))
        return 22500;
    if ((buttons & CONT_DPAD_LEFT) && (buttons & CONT_DPAD_UP))
        return 31500;
    if (buttons & CONT_DPAD_UP)
        return 0;
    if (buttons & CONT_DPAD_RIGHT)
        return 9000;
    if (buttons & CONT_DPAD_DOWN)
        return 18000;
    if (buttons & CONT_DPAD_LEFT)
        return 27000;
    return UINT32_MAX;
}

int stcc_controller_read(unsigned index, StccControllerSample *sample) {
    if (index >= count)
        return 0;
    maple_device_t *device = maple_enum_type((int)ports[index], MAPLE_FUNC_CONTROLLER);
    const cont_state_t *state = device ? maple_dev_status(device) : NULL;
    if (!state)
        return 0;

    int horizontal = state->joyx * 256;
    if (!horizontal) {
        if (state->buttons & CONT_DPAD_LEFT)
            horizontal = -32768;
        else if (state->buttons & CONT_DPAD_RIGHT)
            horizontal = 32767;
    }
    sample->horizontal = stcc_controller_axis(horizontal, 48, 160);
    sample->vertical = stcc_controller_axis(state->joyy * 256, -160, 320);
    sample->throttle = stcc_controller_axis(state->ltrig * 257 - 32768, 48, 160);
    sample->hat = pov(state);

    /* Start has a dedicated slot independent of the configurable actions. */
    uint32_t buttons = 0;
    if (state->buttons & (CONT_C | CONT_Z | CONT_D))
        buttons |= stcc_controller_button(0);
    if (state->buttons & CONT_X)
        buttons |= stcc_controller_button(1);
    if (state->buttons & CONT_Y)
        buttons |= stcc_controller_button(2);
    if (state->ltrig >= 128)
        buttons |= stcc_controller_button(4);
    if (state->rtrig >= 128)
        buttons |= stcc_controller_button(5);
    if (state->buttons & CONT_B)
        buttons |= stcc_controller_button(6);
    if (state->buttons & CONT_A)
        buttons |= stcc_controller_button(7);
    if (state->buttons & CONT_START)
        buttons |= stcc_controller_button(8);
    sample->buttons = buttons;
    return 1;
}
