#ifndef STCC_GAME_SCENE_FRAME_H
#define STCC_GAME_SCENE_FRAME_H
#include "geometry_view.h"
#include "scene_lighting.h"
#include <stdbool.h>
typedef struct StccSceneSettings {
    const StccSceneEnvironment *environment;
    unsigned course;
    StccLayoutMode view_mode;
    bool view_flip;
    unsigned subdivision;
    int32_t sort_limit;
} StccSceneSettings;

extern StccSceneSettings stcc_scene;

void stcc_prepare_scene(void);
/* Retain the displayed geometry through pause; reset before the next update. */
void stcc_begin_scene_update(void);
struct StccFrameSurface;
void stcc_draw_scene(const struct StccFrameSurface *surface);
void stcc_discard_scene(void);
void stcc_close_scene(void);
#endif
