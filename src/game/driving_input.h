#ifndef STCC_GAME_DRIVING_INPUT_H
#define STCC_GAME_DRIVING_INPUT_H
#include "controller_input.h"
#include <stdint.h>
typedef struct StccDrivingInput {
    uint8_t steering, accelerator, brake;
    uint16_t held, pressed;
} StccDrivingInput;

extern StccDrivingInput stcc_driving[2];
void stcc_reset_driving_inputs(void);
void stcc_map_driving(unsigned player, unsigned kind, const StccControlSample *sample);
#endif
