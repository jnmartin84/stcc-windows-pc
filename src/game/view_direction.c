#include "math_profile.h"
#include "fixed_point.h"
#include "view_direction.h"
#include "matrix.h"
#include "game_error.h"

/* Camera directions scale by the largest component before taking the
 * length. This differs from the range reduction used for car velocities. */
static uint32_t direction_length(const uint32_t *values, unsigned count) {
    uint32_t maximum = 0;
    for (unsigned axis = 0; axis < count; ++axis) {
        uint32_t size = stcc_abs32(values[axis]);
        if (size == 0x80000000u)
            stcc_fatal("Camera direction exceeds the signed coordinate range");
        if (size > maximum)
            maximum = size;
    }

    const uint32_t scale = maximum > 0x10000u ? (uint32_t)(UINT64_C(0x100000000) / maximum) : 0;
#ifdef STCC_FLOAT_MATH
    float sum = 0.0f;
#else
    uint64_t sum = 0;
#endif
    for (unsigned axis = 0; axis < count; ++axis) {
        uint32_t magnitude = stcc_abs32(values[axis]);
        if (scale)
            magnitude = stcc_q16_mul(magnitude, scale);
#ifdef STCC_FLOAT_MATH
        float value = stcc_float_signed(magnitude);
        sum += value * value;
#else
        sum += (uint64_t)magnitude * magnitude;
#endif
    }

#ifdef STCC_FLOAT_MATH
    uint32_t root = stcc_float_truncate(stcc_float_root(sum));
#else
    /* The reduced sum is at most 3 * 65536 squared. Neither desktop
     * precision can round its square root over the next integer. */
    uint32_t root = stcc_isqrt64(sum);
#endif
    return scale ? stcc_q16_mul(root, maximum) : root;
}

typedef struct Direction {
    uint32_t pitch_sine, pitch_cosine, yaw_sine, yaw_cosine;
} Direction;

static Direction direction_angles(const uint32_t vector[3]) {
    /* Keep both measurements independent. The XZ and full vectors may
     * have different largest components and different scale factors. */
    const uint32_t horizontal = direction_length((uint32_t[]){vector[0], vector[2]}, 2);
    const uint32_t full = direction_length(vector, 3);
    uint32_t full_inverse, horizontal_inverse;
    if (!stcc_q16_divide(&full_inverse, 0x10000, full) ||
        !stcc_q16_divide(&horizontal_inverse, 0x10000, horizontal))
        stcc_fatal("Cannot orient a view along a degenerate direction");

    return (Direction){.pitch_sine = stcc_q16_mul(vector[1], full_inverse),
                       .pitch_cosine = stcc_q16_mul(horizontal, full_inverse),
                       .yaw_sine = stcc_q16_mul(vector[0], horizontal_inverse),
                       .yaw_cosine = stcc_q16_mul(vector[2], horizontal_inverse)};
}

void stcc_aim_camera(const uint32_t vector[3]) {
    Direction angle = direction_angles(vector);
    stcc_scene_rotate_sincos(STCC_X, 0u - angle.pitch_sine, angle.pitch_cosine);
    stcc_scene_rotate_sincos(STCC_Y, angle.yaw_sine, angle.yaw_cosine);
}

void stcc_aim_model(const uint32_t vector[3]) {
    Direction angle = direction_angles(vector);
    stcc_scene_rotate_sincos(STCC_Y, 0u - angle.yaw_sine, angle.yaw_cosine);
    stcc_scene_rotate_sincos(STCC_X, angle.pitch_sine, angle.pitch_cosine);
}

void stcc_orbit_vehicle(const StccVehiclePose *car, const uint32_t offset[3]) {
    stcc_aim_camera(offset);
    stcc_scene_translate(offset);
    stcc_scene_rotate(STCC_Z, 0u - car->rotation[2]);
    stcc_scene_rotate(STCC_X, 0u - car->rotation[0]);
    stcc_scene_rotate(STCC_Y, 0u - car->rotation[1]);
    stcc_scene_translate(
        (uint32_t[]){0u - car->position[0], 0u - car->position[1], 0u - car->position[2]});
}
