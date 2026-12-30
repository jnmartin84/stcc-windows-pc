#ifndef STCC_PLATFORM_CONTROLLER_H
#define STCC_PLATFORM_CONTROLLER_H

#include <stdint.h>

/* Physical button order is shared by the PC presets and Maple pad mapping.
 * The hat uses hundredths of a degree, clockwise from up. */
typedef struct StccControllerSample {
    int32_t horizontal, vertical, throttle;
    uint32_t buttons, hat;
} StccControllerSample;

typedef enum StccControllerType {
    STCC_CONTROLLER_STICK,
    STCC_CONTROLLER_PAD,
    STCC_CONTROLLER_WHEEL,
    STCC_CONTROLLER_MAPLE
} StccControllerType;

typedef struct StccControllerInfo {
    const char *name;
    StccControllerType type;
    int has_hat;
    void (*force)(unsigned index, int enabled, int32_t magnitude);
} StccControllerInfo;

/* Raw is signed 16-bit. The largest span is 320, so the rounded numerator
 * fits comfortably in 32 bits even on SH-4. */
static inline int32_t stcc_controller_axis(int32_t raw, int32_t low, int32_t span) {
    return low + ((raw + 32768) * span + 32767) / 65535;
}

static inline uint32_t stcc_controller_button(unsigned button) {
    static const uint32_t bits[10] = {
        0x400, 0x100, 0x200, 0x40, 0x20, 0x10, 0x80, 0x8, 0x10000, 0x20000};
    return bits[button];
}

unsigned stcc_controllers_open(StccControllerInfo devices[2]);
void stcc_controllers_close(void);
int stcc_controller_read(unsigned index, StccControllerSample *sample);

#endif
