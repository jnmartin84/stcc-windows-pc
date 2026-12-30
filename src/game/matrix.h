#ifndef STCC_GAME_MATRIX_H
#define STCC_GAME_MATRIX_H
#include <stdint.h>

typedef enum StccAxis {
    STCC_X,
    STCC_Y,
    STCC_Z
} StccAxis;

extern const uint32_t stcc_identity_matrix[12];

void stcc_heading_vector(uint32_t out[3], uint32_t yaw);
void stcc_rotate_horizontal(uint32_t out[3], const uint32_t point[3], uint32_t yaw);
void stcc_scene_rotate_sincos(StccAxis axis, uint32_t sine, uint32_t cosine);
void stcc_matrix_rotate(uint32_t matrix[12], StccAxis axis, uint32_t radians);
void stcc_matrix_from_rotation(uint32_t matrix[12], const uint32_t rotation[3]);

/* The renderer uses a stack of row-major Q16 affine transforms.
 * Angles are Q16 radians unless a call explicitly takes turns. */
void stcc_release_matrix_stack(void);
void stcc_begin_matrix_stack(void);
void stcc_load_matrix(const uint32_t source[12]);
/* Borrow only until the next mutation or push of the scene stack. */
const uint32_t *stcc_current_matrix(void);
void stcc_scene_identity(void);
void stcc_push_matrix(void);
void stcc_pop_matrix(void);
void stcc_reflect_depth(uint32_t offset);
void stcc_scene_compose(const uint32_t source[12]);
void stcc_scene_translate(const uint32_t source[3]);
void stcc_scene_scale(uint32_t x, uint32_t y, uint32_t z);
void stcc_scene_rotate_turns(StccAxis axis, uint32_t angle);

void stcc_scene_rotate(StccAxis axis, uint32_t angle);
void stcc_scene_rotate_euler(const uint32_t rotation[3]);
#endif
