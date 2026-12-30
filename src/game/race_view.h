#ifndef STCC_GAME_RACE_VIEW_H
#define STCC_GAME_RACE_VIEW_H

#include <stdbool.h>

enum {
    STCC_RACE_VIEW_COUNT = 2
};

typedef enum StccViewMode {
    STCC_VIEW_UNSET = 0,
    STCC_VIEW_PRIMARY = 1,
    STCC_VIEW_CHASE = 2,
    STCC_VIEW_DISTANT = 3,
    STCC_VIEW_RESET = 4,
    STCC_VIEW_ORBIT = 5,
    STCC_VIEW_APPROACH = 6,
    STCC_VIEW_REVERSE = 7,
    STCC_VIEW_LEFT = 8,
    STCC_VIEW_RIGHT = 9,
    STCC_VIEW_BROADCAST = 10
} StccViewMode;

/* Replays restore the selected views with the rest of the race session.
 * The current car and its transform come from the active grid. */
typedef struct StccRaceView {
    StccViewMode mode;
    bool active, parked;
} StccRaceView;

void stcc_prepare_race_views(bool split_screen);
void stcc_park_camera(unsigned player);
void stcc_hide_race_view(unsigned player);
void stcc_hide_race_views(void);

#endif
