#ifndef STCC_GAME_MATH3D_H
#define STCC_GAME_MATH3D_H
#include <stdint.h>
#include <stdbool.h>

/* Products in a dot sum lose their fractional bits only after addition.
 * The simulation uses the reverse cross product (b times a), truncating
 * each product separately. The transforms allow in-place operation. */
uint32_t stcc_q16_dot(const uint32_t a[3], const uint32_t b[3]);
uint32_t stcc_q16_sum_products(uint32_t a, uint32_t b, uint32_t c, uint32_t d);
void stcc_q16_cross(uint32_t out[3], const uint32_t a[3], const uint32_t b[3]);
uint32_t stcc_cross_y(const uint32_t a[3], const uint32_t b[3]);

uint32_t stcc_vector_length(const uint32_t vector[3]);
bool stcc_vector_shorter_than(const uint32_t vector[3], uint32_t limit);

/* All vector operations permit output to alias the input. Normalization
 * returns the original length. Projection returns the signed component. */
uint32_t stcc_vector_normalize(uint32_t out[3], const uint32_t in[3]);
void stcc_vector_scale_to(uint32_t out[3], const uint32_t in[3], uint32_t length);
uint32_t stcc_vector_project(uint32_t out[3], const uint32_t axis[3], const uint32_t velocity[3]);
uint32_t stcc_vector_component(const uint32_t axis[3], const uint32_t velocity[3]);

void stcc_spline_weights(uint32_t phase, uint32_t weights[4]);
void stcc_transform_point(uint32_t out[3], const uint32_t matrix[12], const uint32_t in[3]);
void stcc_transform_vector(uint32_t out[3], const uint32_t matrix[12], const uint32_t in[3]);
void stcc_unrotate_vector(uint32_t out[3], const uint32_t matrix[12], const uint32_t in[3]);
void stcc_view_origin(uint32_t out[3], const uint32_t matrix[12]);

/* The projected Y determinant takes the opposite sign to stcc_cross_y. */
uint32_t stcc_q16_determinant_y(const uint32_t a[3], const uint32_t b[3]);
uint32_t stcc_q16_cross_2d(const uint32_t a[2], const uint32_t b[2]);
uint32_t stcc_cross_high(const uint32_t a[2], const uint32_t b[2]);

uint32_t stcc_limit_signed(uint32_t value, uint32_t bound);
uint32_t stcc_limit_magnitude(uint32_t value, uint32_t bound);
uint32_t stcc_wrap_angle(uint32_t radians);

#endif
