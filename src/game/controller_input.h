#ifndef STCC_GAME_CONTROLLER_INPUT_H
#define STCC_GAME_CONTROLLER_INPUT_H
#include <stdbool.h>
#include <stdint.h>

/* Race buttons have the same bit positions in live input and saved packets.
 * The menu assigns different actions to the same physical controls. */
enum StccDriveButton {
    STCC_DRIVE_SHIFT_DOWN = 0x0008,
    STCC_DRIVE_CHANGE_VIEW = 0x0010,
    STCC_DRIVE_HALF_BRAKE = 0x0020,
    STCC_DRIVE_HALF_ACCELERATOR = 0x0040,
    STCC_DRIVE_SHIFT_UP = 0x0080,
    STCC_DRIVE_ACCELERATOR = 0x0100,
    STCC_DRIVE_BRAKE = 0x0200,
    STCC_DRIVE_LEFT = 0x4000,
    STCC_DRIVE_RIGHT = 0x8000
};

/* A digital pedal can leave the analog reading from a previous device
 * untouched. Zero is itself a valid reading. */
typedef struct StccAxisReading {
    uint8_t value;
    bool present;
} StccAxisReading;

typedef struct StccControlAxes {
    StccAxisReading steering, accelerator, brake;
    uint8_t auxiliary;
} StccControlAxes;

typedef struct StccControlSample {
    uint16_t held;
    StccControlAxes axes;
} StccControlSample;

uint16_t stcc_read_controller(unsigned player, StccControlAxes *axes);

#endif
