#ifndef STCC_GAME_GEOMETRY_VIEW_H
#define STCC_GAME_GEOMETRY_VIEW_H
#include <stdint.h>

enum {
    STCC_DEFAULT_FOCAL_LENGTH = 0x135ad6c
};

typedef struct StccViewScale {
    uint32_t horizontal, vertical;
} StccViewScale;

typedef enum StccLayoutMode {
    STCC_LAYOUT_SINGLE,
    STCC_LAYOUT_MIRROR,
    STCC_LAYOUT_STACKED,
    STCC_LAYOUT_DIAGONAL,
    STCC_LAYOUT_LEFT,
    STCC_LAYOUT_RIGHT,
    STCC_LAYOUT_FULL
} StccLayoutMode;

/* Inclusive bounds in the game's logical display coordinates. */
typedef struct StccViewport {
    int left, top, right, bottom;
} StccViewport;

typedef struct StccViewLayout {
    uint32_t width;
    StccViewport current, first, second;
} StccViewLayout;

void stcc_set_view_scale(uint32_t focal_length);
void stcc_apply_view_scale(void);
StccViewLayout stcc_view_layout(void);
void stcc_resize_view(int delta);
void stcc_reset_view_size(void);
#endif
