#include "scene_lighting.h"
#include <stdlib.h>

/* Art-directed from each shipped sky family. The directional term is
 * normalized against level ground in model_scene.c, so original texture
 * brightness is retained on the road while walls, cars and scenery gain form. */
static const StccSceneEnvironment environment_values[6] = {
    {{-0.34f, -0.82f, -0.46f},
     0.44f,
     0.56f,
     {1.00f, 0.96f, 0.90f},
     {0.53f, 0.63f, 0.79f, 1.0f},
     25.0f,
     300.0f,
     true},
    {{-0.40f, -0.80f, -0.45f},
     0.42f,
     0.58f,
     {1.00f, 0.95f, 0.88f},
     {0.57f, 0.66f, 0.82f, 1.0f},
     30.0f,
     338.0f,
     true},
    {{0.30f, -0.84f, -0.45f},
     0.46f,
     0.54f,
     {0.92f, 0.96f, 1.00f},
     {0.49f, 0.57f, 0.73f, 1.0f},
     23.0f,
     263.0f,
     true},
    {{-0.26f, -0.76f, -0.59f},
     0.45f,
     0.55f,
     {1.00f, 0.91f, 0.84f},
     {0.68f, 0.60f, 0.72f, 1.0f},
     20.0f,
     238.0f,
     true},
    {{0.38f, -0.74f, -0.55f},
     0.47f,
     0.53f,
     {0.96f, 0.94f, 1.00f},
     {0.63f, 0.57f, 0.72f, 1.0f},
     25.0f,
     275.0f,
     true},
    {{-0.52f, -0.68f, -0.51f},
     0.48f,
     0.52f,
     {1.00f, 0.83f, 0.72f},
     {0.61f, 0.45f, 0.58f, 1.0f},
     18.0f,
     225.0f,
     true},
};

static const unsigned environment_courses[9] = {0, 1, 2, 3, 0, 2, 3, 4, 5};

const StccSceneEnvironment *stcc_course_environment(unsigned course) {
    static const StccSceneEnvironment disabled;
    if (getenv("STCC_ORIGINAL_LIGHTING"))
        return &disabled;
    return &environment_values[environment_courses[course < 9 ? course : 0]];
}
