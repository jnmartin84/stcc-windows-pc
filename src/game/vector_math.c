#include "math3d.h"
#include "simulation_math.h"

#ifndef STCC_FLOAT_MATH
static uint64_t squared_length(const uint32_t vector[3]) {
    uint64_t sum = 0;
    for (unsigned axis = 0; axis < 3; ++axis) {
        const int64_t value = stcc_i32(vector[axis]);
        sum += (uint64_t)(value * value);
    }
    return sum;
}
#endif

uint32_t stcc_vector_length(const uint32_t vector[3]) {
    /* Scale very large squared lengths before taking the root and restore
     * the scale after truncation. These shifts affect low bits of the result. */
#ifdef STCC_FLOAT_MATH
    float sum = stcc_float_length_squared(
        stcc_float_signed(vector[0]), stcc_float_signed(vector[1]), stcc_float_signed(vector[2]));
    unsigned shift = sum >= 0x1p55f ? 8 : sum >= 0x1p47f ? 4 : 0;
    if (shift)
        sum *= shift == 8 ? 0x1p-16f : 0x1p-8f;
    uint32_t length = stcc_float_truncate(stcc_float_root(sum));
#else
    uint64_t sum = squared_length(vector);
    unsigned shift = sum >= (UINT64_C(1) << 55) ? 8 : sum >= (UINT64_C(1) << 47) ? 4 : 0;
    uint32_t length = stcc_isqrt64(sum >> (2 * shift));
#endif
    if (length > ((uint32_t)INT32_MAX >> shift))
        return INT32_MAX;
    return length << shift;
}

bool stcc_vector_shorter_than(const uint32_t vector[3], uint32_t limit) {
#ifndef STCC_FLOAT_MATH
    /* Below 2^23 the integer length is the unscaled floor of the root.
     * Larger reduced lengths cannot fall below that cutoff. */
    if (limit <= (1u << 23))
        return squared_length(vector) < (uint64_t)limit * limit;
#endif
    /* Keep SH-4 reciprocal-root rounding at the threshold. */
    return stcc_vector_length(vector) < limit;
}

/* Scaling preserves the full product before division. Rounding it to Q16
 * first would lose small displacements on contact and steering vectors. */
static void scale(uint32_t out[3], const uint32_t in[3], uint32_t length, uint32_t target) {
    if (!length) {
        out[0] = out[1] = out[2] = 0;
        return;
    }

#ifdef STCC_FLOAT_MATH
    float reciprocal = stcc_float_reciprocal((float)length);
    float factor = stcc_float_signed(target);
    for (unsigned i = 0; i < 3; ++i)
        out[i] = stcc_float_truncate(stcc_float_signed(in[i]) * factor * reciprocal);
#else
    for (unsigned i = 0; i < 3; ++i)
        out[i] = stcc_product_ratio(in[i], target, length);
#endif
}

uint32_t stcc_vector_normalize(uint32_t out[3], const uint32_t in[3]) {
    uint32_t length = stcc_vector_length(in);
    scale(out, in, length, 0x10000);
    return length;
}

void stcc_vector_scale_to(uint32_t out[3], const uint32_t in[3], uint32_t length) {
    scale(out, in, stcc_vector_length(in), length);
}

static uint32_t component(const uint32_t axis[3], const uint32_t velocity[3], uint32_t length) {
    return length ? stcc_q16_ratio(stcc_q16_dot(axis, velocity), length) : 0;
}

uint32_t stcc_vector_component(const uint32_t axis[3], const uint32_t velocity[3]) {
    return component(axis, velocity, stcc_vector_length(axis));
}

uint32_t stcc_vector_project(uint32_t out[3], const uint32_t axis[3], const uint32_t velocity[3]) {
    uint32_t length = stcc_vector_length(axis);
    uint32_t scalar = component(axis, velocity, length);
    scale(out, axis, length, scalar);
    return scalar;
}
