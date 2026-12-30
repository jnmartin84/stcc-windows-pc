#include "matrix.h"
#include "fixed_trig.h"
#include "math3d.h"
#include "fixed_point.h"
#include "game_error.h"
#include <stdlib.h>
#include <string.h>

const uint32_t stcc_identity_matrix[12] = {0x10000, 0, 0, 0, 0, 0x10000, 0, 0, 0, 0, 0x10000, 0};

static void rotate_pair(uint32_t *first, uint32_t *second, uint32_t sine, uint32_t cosine) {
    const uint32_t a = *first, b = *second;
    const uint32_t next_first = stcc_q16_sum_products(a, cosine, b, 0u - sine);
    const uint32_t next_second = stcc_q16_sum_products(a, sine, b, cosine);
    *second = next_second;
    *first = next_first;
}

static void rotate_matrix(uint32_t matrix[12], StccAxis axis, uint32_t sine, uint32_t cosine) {
    /* Rotate the two remaining columns in cyclic order. For a yaw,
     * the first column of the pair is Z and the second is X. */
    if ((unsigned)axis > STCC_Z)
        stcc_fatal("Invalid matrix rotation axis");
    unsigned first = axis == STCC_Z ? STCC_X : axis + 1;
    unsigned second = axis == STCC_X ? STCC_Z : axis - 1;

    for (unsigned row = 0; row < 3; ++row)
        rotate_pair(&matrix[row * 4 + first], &matrix[row * 4 + second], sine, cosine);
}

static void angle_coefficients(uint32_t radians, uint32_t *sine, uint32_t *cosine) {
    const uint32_t turns = stcc_sar32(stcc_q16_mul(radians, 0x517c), 1);
    stcc_turn_sincos(turns, sine, cosine);
}

void stcc_heading_vector(uint32_t out[3], uint32_t yaw) {
    uint32_t sine, cosine;
    angle_coefficients(yaw, &sine, &cosine);
    out[0] = 0u - sine;
    out[1] = 0;
    out[2] = cosine;
}

void stcc_rotate_horizontal(uint32_t out[3], const uint32_t point[3], uint32_t yaw) {
    uint32_t sine, cosine;
    angle_coefficients(yaw, &sine, &cosine);
    const uint32_t x = point[0], z = point[2];
    out[0] = stcc_q16_sum_products(x, cosine, z, 0u - sine);
    out[1] = point[1];
    out[2] = stcc_q16_sum_products(x, sine, z, cosine);
}

/* Only the depth changes between updates. Preserve the root transform. */
typedef uint32_t Affine[12];
static Affine *levels;
static size_t depth, capacity;

void stcc_release_matrix_stack(void) {
    free(levels);
    levels = NULL;
    depth = capacity = 0;
}

void stcc_begin_matrix_stack(void) {
    if (!levels) {
        levels = calloc(8, sizeof *levels);
        if (!levels)
            stcc_fatal("Cannot create the scene matrix stack");
        capacity = 8;
    }
    depth = 0;
}

static uint32_t *current(void) {
    if (!levels)
        stcc_fatal("Scene matrix stack is not initialized");
    return levels[depth];
}

void stcc_load_matrix(const uint32_t source[12]) {
    memmove(current(), source, sizeof(Affine));
}

const uint32_t *stcc_current_matrix(void) {
    return current();
}

void stcc_scene_identity(void) {
    stcc_load_matrix(stcc_identity_matrix);
}

void stcc_push_matrix(void) {
    if (depth + 1 >= capacity) {
        if (!capacity || capacity > SIZE_MAX / (2 * sizeof *levels))
            stcc_fatal("Invalid scene matrix stack capacity");
        Affine *grown = realloc(levels, capacity * 2 * sizeof *levels);
        if (!grown)
            stcc_fatal("Cannot grow the scene matrix stack");
        levels = grown;
        capacity *= 2;
    }
    memcpy(levels[depth + 1], levels[depth], sizeof *levels);
    ++depth;
}

void stcc_pop_matrix(void) {
    if (!depth)
        stcc_fatal("Scene matrix stack underflow");
    --depth;
}

/* In camera space the mirror changes only the Z row of the transform. */
void stcc_reflect_depth(uint32_t offset) {
    uint32_t *z = current() + 8;
    for (unsigned i = 0; i < 3; ++i)
        z[i] = 0u - z[i];
    z[3] = offset - z[3];
}

void stcc_scene_compose(const uint32_t source[12]) {
    uint32_t *matrix = current();
    uint32_t composed[12];

    for (unsigned col = 0; col < 4; ++col) {
        const uint32_t column[] = {source[col], source[col + 4], source[col + 8]};
        for (unsigned row = 0; row < 3; ++row) {
            uint32_t value = stcc_q16_dot(matrix + row * 4, column);
            if (col == 3)
                value += matrix[row * 4 + 3];
            composed[row * 4 + col] = value;
        }
    }
    memcpy(matrix, composed, sizeof composed);
}

void stcc_scene_translate(const uint32_t source[3]) {
    uint32_t *matrix = current();
    for (unsigned row = 0; row < 3; ++row)
        matrix[row * 4 + 3] += stcc_q16_dot(matrix + row * 4, source);
}

void stcc_scene_scale(uint32_t x, uint32_t y, uint32_t z) {
    uint32_t *matrix = current();
    for (unsigned row = 0; row < 3; ++row, matrix += 4) {
        matrix[0] = stcc_q16_mul(matrix[0], x);
        matrix[1] = stcc_q16_mul(matrix[1], y);
        matrix[2] = stcc_q16_mul(matrix[2], z);
    }
}

void stcc_scene_rotate_sincos(StccAxis axis, uint32_t sine, uint32_t cosine) {
    rotate_matrix(current(), axis, sine, cosine);
}

void stcc_scene_rotate_turns(StccAxis axis, uint32_t angle) {
    uint32_t sine, cosine;
    stcc_turn_sincos(angle, &sine, &cosine);
    rotate_matrix(current(), axis, sine, cosine);
}

void stcc_matrix_rotate(uint32_t matrix[12], StccAxis axis, uint32_t radians) {
    uint32_t sine, cosine;
    angle_coefficients(radians, &sine, &cosine);
    rotate_matrix(matrix, axis, sine, cosine);
}

static void rotate_euler(uint32_t matrix[12], const uint32_t rotation[3]) {
    stcc_matrix_rotate(matrix, STCC_Y, rotation[1]);
    stcc_matrix_rotate(matrix, STCC_X, rotation[0]);
    stcc_matrix_rotate(matrix, STCC_Z, rotation[2]);
}

void stcc_matrix_from_rotation(uint32_t matrix[12], const uint32_t rotation[3]) {
    memcpy(matrix, stcc_identity_matrix, sizeof(Affine));
    rotate_euler(matrix, rotation);
}

void stcc_scene_rotate(StccAxis axis, uint32_t radians) {
    stcc_matrix_rotate(current(), axis, radians);
}

void stcc_scene_rotate_euler(const uint32_t rotation[3]) {
    rotate_euler(current(), rotation);
}
