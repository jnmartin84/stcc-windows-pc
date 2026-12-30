#ifndef STCC_GAME_VEHICLE_MOTION_H
#define STCC_GAME_VEHICLE_MOTION_H
#include <stdint.h>
#include "vehicle_body.h"

/* The rolling-start car and opponents use the same sprung chassis. */
typedef struct StccChassis {
    uint32_t center[3], matrix[12], column_scale[3];
    uint32_t torque[3], force[3];
} StccChassis;

void stcc_chassis_predict(StccChassis *chassis,
                          const StccVehiclePose *car,
                          const uint32_t angular_velocity[3],
                          uint32_t forward[3]);
void stcc_chassis_load_wheel(StccChassis *chassis,
                             unsigned wheel,
                             uint32_t compression,
                             const uint32_t force[3]);
void stcc_chassis_apply_inertia(StccChassis *chassis, const uint32_t acceleration[3]);

typedef struct StccWheelMotion {
    uint32_t position[4][3];
    uint32_t delta[4][3];
    uint32_t steered[3];
    uint32_t suspension_force[4];
    uint32_t rotation[12];
    uint32_t contact_force[4][3], torque[3], force[3];
    uint32_t velocity[3], angular_velocity[3], forward[3];
    uint32_t predicted_center[3];
    uint32_t contact_segment;
    const uint32_t *track_direction;
    const StccVehicleBody *body;
} StccWheelMotion;

uint32_t stcc_vehicle_damp_tilt(uint32_t angle, uint32_t angular_velocity);
extern const uint32_t stcc_wheel_mounts[4][3];

void stcc_begin_wheel_motion(StccWheelMotion *frame,
                             const StccVehicleBody *body,
                             const uint32_t direction[3]);
void stcc_vehicle_predict_wheels(StccWheelMotion *frame, uint32_t angle);
void stcc_apply_wheel_forces(StccWheelMotion *frame, uint32_t inverse_mass);
void stcc_vehicle_sum_wheel_forces(StccWheelMotion *frame);
#endif
