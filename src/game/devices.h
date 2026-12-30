#ifndef STCC_GAME_DEVICES_H
#define STCC_GAME_DEVICES_H
#include "../platform/controller.h"
#include <stdbool.h>

typedef enum StccDeviceProduct {
    STCC_DEVICE_NONE,
    STCC_DEVICE_SIDEWINDER_3D,
    STCC_DEVICE_PRECISION_PRO,
    STCC_DEVICE_FORCE_PRO,
    STCC_DEVICE_SATURN_PAD,
    STCC_DEVICE_STICK,
    STCC_DEVICE_GAME_PAD,
    STCC_DEVICE_WHEEL,
    STCC_DEVICE_DIFORCE,
    STCC_DEVICE_PER4MER
} StccDeviceProduct;

void stcc_reconnect_controllers(void);
void stcc_disconnect_controllers(void);
void stcc_assign_controllers(void);
StccDeviceProduct stcc_player_device(unsigned player);
const StccControllerInfo *stcc_read_player_device(unsigned player, StccControllerSample *sample);
void stcc_stop_steering_force(unsigned player);
void stcc_update_steering_force(unsigned player,
                                uint32_t side,
                                uint32_t speed,
                                uint32_t slip,
                                uint32_t lateral_force,
                                bool reversed);

#endif
