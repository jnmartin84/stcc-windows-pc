#ifndef STCC_KEYBOARD_STATE_H
#define STCC_KEYBOARD_STATE_H
#include <stdint.h>
#include <stdbool.h>
/* These IDs are also stored in the player's keyboard profile. */
enum {
    STCC_KEY_ENTER = 0x0d,
    STCC_KEY_SHIFT = 0x10,
    STCC_KEY_CTRL = 0x11,
    STCC_KEY_ESCAPE = 0x1b,
    STCC_KEY_SPACE = 0x20,
    STCC_KEY_PAGE_UP = 0x21,
    STCC_KEY_PAGE_DOWN = 0x22,
    STCC_KEY_LEFT = 0x25,
    STCC_KEY_UP = 0x26,
    STCC_KEY_RIGHT = 0x27,
    STCC_KEY_DOWN = 0x28,
    STCC_KEY_ADD = 0x6b,
    STCC_KEY_SUBTRACT = 0x6d
};

typedef struct StccKeySample {
    bool held, pressed;
} StccKeySample;

typedef struct StccKeyboardState {
    StccKeySample keys[256];
} StccKeyboardState;

void stcc_keyboard_event(StccKeyboardState *state, uint32_t key, int down, int repeat);
int stcc_keyboard_held(const StccKeyboardState *state, uint32_t key);
/* Consume only this key's pressed bit; releases do not discard unobserved
 * presses. Event polling belongs to the caller, exactly once per observation. */
StccKeySample stcc_keyboard_sample(StccKeyboardState *state, uint32_t key);
#endif
