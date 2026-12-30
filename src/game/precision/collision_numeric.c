#include "binary.h"
#include "../collision_numeric.h"

/* One reciprocal feeds the impulse. Only the X component used the full
 * quotient on desktop. The other two read it back at float precision. */
void stcc_collision_inverse_mass(uint32_t mass, uint32_t *retained, uint32_t *stored) {
    if (!mass) {
        *retained = *stored = 0;
        return;
    }
    StccBinary reciprocal =
        stcc_binary_divide(stcc_binary_integer(0x10000), stcc_binary_integer(mass));
    reciprocal = stcc_binary_scale(reciprocal, 16);
    *retained = stcc_binary_truncate(reciprocal);
    *stored = stcc_binary_truncate(stcc_binary_store_float(reciprocal));
}

uint32_t stcc_collision_factor(uint32_t lever, uint32_t stiffness, uint32_t mass) {
    StccBinary arm, inertia, body, numerator, denominator, result;
    arm = stcc_binary_scale(stcc_binary_integer(lever), -16);
    inertia = stcc_binary_scale(stcc_binary_integer(mass), -16);
    body = stcc_binary_scale(stcc_binary_integer(stiffness), -16);
    numerator = stcc_binary_multiply(body, inertia);
    numerator = stcc_binary_scale(numerator, -1);
    denominator = stcc_binary_multiply(inertia, arm);
    denominator = stcc_binary_multiply(denominator, arm);
    denominator = stcc_binary_add(denominator, body);
    result = stcc_binary_divide(numerator, denominator);
    result = stcc_binary_scale(result, 16);
    return stcc_binary_truncate(result);
}

uint32_t stcc_contact_distance(uint32_t x, uint32_t z) {
    int64_t dx = stcc_i32(x), dz = stcc_i32(z);
    uint64_t square = (uint64_t)(dx * dx) + (uint64_t)(dz * dz);
    if (square > INT64_MAX)
        return 0x80000000u;

    uint32_t length = stcc_binary_integer_root(square);
    return length > INT32_MAX ? 0x80000000u : length;
}

static StccBinary rounded_distance(uint32_t value) {
    return stcc_binary_store_float(stcc_binary_integer(value));
}

static uint32_t product_ratio(uint32_t a, StccBinary b, StccBinary divisor) {
    StccBinary product = stcc_binary_multiply(stcc_binary_integer(a), b);
    return stcc_binary_truncate(stcc_binary_divide(product, divisor));
}

uint32_t stcc_contact_interpolate(uint32_t gap, uint32_t value, uint32_t delta) {
    return product_ratio(gap, stcc_binary_integer(value), rounded_distance(delta));
}

uint32_t stcc_contact_penetration(uint32_t gap, uint32_t distance, uint32_t delta) {
    return product_ratio(gap, rounded_distance(distance), rounded_distance(delta));
}

uint32_t stcc_contact_normal(uint32_t delta, uint32_t distance) {
    StccBinary ratio = stcc_binary_divide(stcc_binary_integer(delta), rounded_distance(distance));
    return stcc_binary_truncate(stcc_binary_scale(ratio, 16));
}
