#ifndef STCC_GAME_SAVED_CAR_H
#define STCC_GAME_SAVED_CAR_H

typedef enum StccGaragePhase {
    STCC_GARAGE_EXIT,
    STCC_GARAGE_OPEN_LIST,
    STCC_GARAGE_LIST,
    STCC_GARAGE_OPEN_CARS,
    STCC_GARAGE_CARS,
    STCC_GARAGE_OPEN_TRANSMISSION,
    STCC_GARAGE_TRANSMISSION,
    STCC_GARAGE_OPEN_TUNING,
    STCC_GARAGE_TUNING,
    STCC_GARAGE_OPEN_CONFIRM,
    STCC_GARAGE_CONFIRM
} StccGaragePhase;

void stcc_reset_garage_editor(void);
void stcc_open_garage(void);
void stcc_update_garage_editor(void);

#endif
