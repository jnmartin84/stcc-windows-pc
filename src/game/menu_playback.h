#ifndef STCC_GAME_MENU_PLAYBACK_H
#define STCC_GAME_MENU_PLAYBACK_H
#include "attract_controller.h"
#include <stdint.h>

typedef struct StccDemoFrame {
    bool reveal;
    bool finished;
} StccDemoFrame;

/* Trackside replay cameras share their anchors and scale with the three films. */
bool stcc_trackside_camera(unsigned family, unsigned index, uint32_t position[3], uint32_t *scale);
void stcc_begin_ranking_demo(void);
StccDemoFrame stcc_update_ranking_demo(void);
void stcc_begin_recorded_demo(StccDemo demo);
StccDemoFrame stcc_update_recorded_demo(void);
void stcc_draw_demo_logo(void);
void stcc_stop_demo_logo(void);

#endif
