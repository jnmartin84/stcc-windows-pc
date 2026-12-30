#include "keyboard_state.h"

void stcc_keyboard_event(StccKeyboardState *state, uint32_t key, int down, int repeat) {
    if (key >= 256)
        return;
    state->keys[key].held = down != 0;
    if (down && !repeat)
        state->keys[key].pressed = true;
}

int stcc_keyboard_held(const StccKeyboardState *state, uint32_t key) {
    return key < 256 && state->keys[key].held;
}

StccKeySample stcc_keyboard_sample(StccKeyboardState *state, uint32_t key) {
    if (key >= 256)
        return (StccKeySample){0};

    StccKeySample sample = state->keys[key];
    state->keys[key].pressed = false;
    return sample;
}
