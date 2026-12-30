#ifndef STCC_GAME_ATTRACT_CONTROLLER_H
#define STCC_GAME_ATTRACT_CONTROLLER_H
#include <stdbool.h>

typedef enum StccDemo {
    STCC_DEMO_FIRST,
    STCC_DEMO_SECOND,
    STCC_DEMO_THIRD,
    STCC_DEMO_RANKINGS,
    STCC_DEMO_CYCLE_END
} StccDemo;

StccDemo stcc_current_demo(void);
bool stcc_at_title_menu(void);
void stcc_restart_attract(void);
void stcc_update_attract(void);

#endif
