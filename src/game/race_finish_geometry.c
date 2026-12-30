#include "race_rules.h"
#include "fixed_point.h"
#include "math3d.h"
#include "matrix.h"
#include "track_scene.h"
#include "vehicle_pose.h"
#include <string.h>

/* Interpolate the instant the left front of the car crossed the finish line.
 * Ignore height on banked course sections. */
uint32_t stcc_finish_line_time(const StccVehiclePose *car, uint32_t base, uint32_t section) {
    const uint32_t left_front[3] = {0xffff4ccdu, 0, 0x14cccu};
    uint32_t point[3];
    const StccTrackCenter *center = stcc_track_center(section);

    stcc_rotate_horizontal(point, left_front, car->rotation[1]);

    uint32_t direction[3] = {center->direction[0], 0, center->direction[2]};
    stcc_vector_normalize(direction, direction);

    uint32_t velocity[3] = {car->velocity[0], 0, car->velocity[2]};
    uint32_t speed = stcc_q16_dot(direction, velocity);
    if (stcc_i32(stcc_abs32(speed)) <= 16)
        return base;

    uint32_t delta[3] = {car->position[0] + point[0] - center->origin[0],
                         0,
                         car->position[2] + point[2] - center->origin[2]};
    uint32_t fraction = stcc_q16_quotient(stcc_q16_dot(direction, delta), speed);

    return base - stcc_q16_mul(fraction, STCC_RACE_CLOCK_STEP);
}
