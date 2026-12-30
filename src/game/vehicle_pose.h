#ifndef STCC_GAME_VEHICLE_POSE_H
#define STCC_GAME_VEHICLE_POSE_H
#include "wheel_surface.h"
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
/* Position, orientation and display attributes shared by simulation,
 * replay and rendering. Scene playback decodes file records separately. */
typedef struct StccVehiclePose {
    uint32_t position[3], velocity[3], rotation[3], display_turn, wheel_angle;
    uint32_t compression[4], height[4];
    uint8_t kind, brake_lamp, edge_mode, entity;
    uint8_t slot, stalled, display_kind;
    StccWheelSurfaces surfaces;
    uint32_t yaw_velocity;
    uint16_t section, progress;
} StccVehiclePose;

/* A car without a supporting face at any wheel is outside the course. */
static inline bool stcc_vehicle_disabled(const StccVehiclePose *car) {
    for (unsigned wheel = 0; wheel < 4; ++wheel)
        if (!(car->surfaces.wheel[wheel] & STCC_SURFACE_MISSING))
            return false;
    return true;
}

enum {
    STCC_MAX_CARS = 8
};

extern StccVehiclePose stcc_lead_car;
extern StccVehiclePose stcc_preview_car;

#endif
