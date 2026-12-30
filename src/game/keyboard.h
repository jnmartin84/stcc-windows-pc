#ifndef STCC_GAME_KEYBOARD_H
#define STCC_GAME_KEYBOARD_H

#include <stdint.h>
#include "controller_input.h"

uint16_t stcc_sample_buttons(unsigned player, StccControlAxes *axes);
void stcc_edit_keyboard(unsigned player);
void stcc_configure_keyboard(unsigned player, bool reset);

#endif
