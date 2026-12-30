#ifndef STCC_GAME_SCENE_LIGHTING_H
#define STCC_GAME_SCENE_LIGHTING_H

#include <stdbool.h>

typedef struct StccSceneEnvironment {
    float sun[3];
    float ambient, diffuse;
    float sun_color[3];
    float fog_color[4];
    float fog_start, fog_end;
    bool enabled;
} StccSceneEnvironment;

/* Display-only course environment. STCC_ORIGINAL_LIGHTING disables both
 * directional modulation and distance fog without changing scene geometry. */
const StccSceneEnvironment *stcc_course_environment(unsigned course);

#endif
