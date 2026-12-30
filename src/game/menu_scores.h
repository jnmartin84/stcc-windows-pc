#ifndef STCC_GAME_MENU_SCORES_H
#define STCC_GAME_MENU_SCORES_H
#include <stdint.h>
#include <stdbool.h>
/* The score screen asks the race to finish its camera sequence and sort
 * the grid before it slides the eight standings into view. */
typedef enum StccScoreStatus {
    STCC_SCORES_LOADING,
    STCC_SCORES_WAITING,
    STCC_SCORES_READY,
    STCC_SCORES_FINISHED
} StccScoreStatus;

void stcc_begin_scores(uint32_t page);
void stcc_update_scores(void);

#endif
