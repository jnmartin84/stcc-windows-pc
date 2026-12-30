#include "math3d.h"
#include "fixed_point.h"

/* Cross products truncate each term. Dot products truncate only the
 * complete wrapped sum. The game uses a reversed cross-product order. */
static inline uint32_t dot3(uint32_t x, uint32_t y, uint32_t z, const uint32_t v[3]) {
    uint64_t sum = (uint64_t)((int64_t)stcc_i32(x) * stcc_i32(v[0]));
    sum += (uint64_t)((int64_t)stcc_i32(y) * stcc_i32(v[1]));
    sum += (uint64_t)((int64_t)stcc_i32(z) * stcc_i32(v[2]));
    return (uint32_t)(sum >> 16);
}

uint32_t stcc_q16_dot(const uint32_t a[3], const uint32_t b[3]) {
    return dot3(a[0], a[1], a[2], b);
}

static uint64_t sum_products(uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    uint64_t first = (uint64_t)((int64_t)stcc_i32(a) * stcc_i32(b));
    uint64_t second = (uint64_t)((int64_t)stcc_i32(c) * stcc_i32(d));
    return first + second;
}

uint32_t stcc_q16_sum_products(uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    return (uint32_t)(sum_products(a, b, c, d) >> 16);
}

/* Negate the 32-bit operand before multiplying. This preserves INT32_MIN. */
static uint64_t determinant(const uint32_t a[2], const uint32_t b[2]) {
    return sum_products(a[0], b[1], 0u - a[1], b[0]);
}

uint32_t stcc_q16_cross_2d(const uint32_t a[2], const uint32_t b[2]) {
    return (uint32_t)(determinant(a, b) >> 16);
}

uint32_t stcc_cross_high(const uint32_t a[2], const uint32_t b[2]) {
    return (uint32_t)(determinant(a, b) >> 32);
}

uint32_t stcc_cross_y(const uint32_t a[3], const uint32_t b[3]) {
    return stcc_q16_mul(a[0], b[2]) - stcc_q16_mul(a[2], b[0]);
}

uint32_t stcc_q16_determinant_y(const uint32_t a[3], const uint32_t b[3]) {
    return stcc_q16_sum_products(0u - a[0], b[2], b[0], a[2]);
}

void stcc_q16_cross(uint32_t out[3], const uint32_t a[3], const uint32_t b[3]) {
    const uint32_t x = a[0], y = a[1], z = a[2], u = b[0], v = b[1], t = b[2];
    out[0] = stcc_q16_mul(z, v) - stcc_q16_mul(y, t);
    out[1] = stcc_q16_mul(x, t) - stcc_q16_mul(z, u);
    out[2] = stcc_q16_mul(y, u) - stcc_q16_mul(x, v);
}

void stcc_transform_vector(uint32_t out[3], const uint32_t matrix[12], const uint32_t in[3]) {
    uint32_t x = stcc_q16_dot(matrix, in);
    uint32_t y = stcc_q16_dot(matrix + 4, in);
    uint32_t z = stcc_q16_dot(matrix + 8, in);
    out[0] = x;
    out[1] = y;
    out[2] = z;
}

/* A rigid transform's inverse rotation uses the original columns.
 * Keep input values alive until all three sums have been evaluated. */
void stcc_unrotate_vector(uint32_t out[3], const uint32_t matrix[12], const uint32_t in[3]) {
    uint32_t x = dot3(matrix[0], matrix[4], matrix[8], in);
    uint32_t y = dot3(matrix[1], matrix[5], matrix[9], in);
    uint32_t z = dot3(matrix[2], matrix[6], matrix[10], in);
    out[0] = x;
    out[1] = y;
    out[2] = z;
}

/* Camera position in model space. Negate after truncating each dot. */
void stcc_view_origin(uint32_t out[3], const uint32_t matrix[12]) {
    const uint32_t translation[3] = {matrix[3], matrix[7], matrix[11]};
    stcc_unrotate_vector(out, matrix, translation);
    for (unsigned i = 0; i < 3; ++i)
        out[i] = 0u - out[i];
}

void stcc_transform_point(uint32_t out[3], const uint32_t matrix[12], const uint32_t in[3]) {
    stcc_transform_vector(out, matrix, in);
    out[0] += matrix[3];
    out[1] += matrix[7];
    out[2] += matrix[11];
}

uint32_t stcc_limit_signed(uint32_t value, uint32_t bound) {
    if (stcc_i32(value) < 0) {
        if (stcc_i32(0u - value) > stcc_i32(bound))
            value = 0u - bound;
    } else if (stcc_i32(value) > stcc_i32(bound))
        value = bound;
    return value;
}

uint32_t stcc_limit_magnitude(uint32_t value, uint32_t bound) {
    return stcc_limit_signed(value, stcc_abs32(bound));
}

uint32_t stcc_wrap_angle(uint32_t angle) {
    if (stcc_i32(angle) < 0) {
        if (stcc_i32(angle) < -0x3243f)
            angle += ((0x3243eu - angle) / 0x6487eu) * 0x6487eu;
    } else if (angle >= 0x3243fu) {
        uint32_t periods = (angle + 0x3243fu) / 0x6487eu;
        angle -= periods * 0x6487eu;
    }
    return angle;
}

/* Uniform cubic B-spline. Keep the original Q16 approximations to 1/6 and 2/3. */
void stcc_spline_weights(uint32_t phase, uint32_t weights[4]) {
    const uint32_t inverse = 0x10000u - phase;
    const uint32_t square = stcc_q16_mul(phase, phase);
    const uint32_t cube = stcc_q16_mul(square, phase);
    const uint32_t inverse_cube = stcc_q16_mul(stcc_q16_mul(inverse, inverse), inverse);
    weights[0] = stcc_q16_mul(inverse_cube, 0x2aaa);
    weights[1] = stcc_sar32(cube, 1) - square + 0xaaaa;
    weights[2] = stcc_sar32(square, 1) + stcc_sar32(phase, 1) - stcc_sar32(cube, 1) + 0x2aaa;
    weights[3] = stcc_q16_mul(cube, 0x2aaa);
}
