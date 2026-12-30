#ifndef STCC_GAME_ATTRACT_RANKING_H
#define STCC_GAME_ATTRACT_RANKING_H
#include "race_records.h"
#include <stdbool.h>

typedef enum StccDemoRankPhase {
    STCC_RANK_LOAD,
    STCC_RANK_ARRIVE,
    STCC_RANK_SHOW,
    STCC_RANK_DEPART,
    STCC_RANK_FINISH,
    STCC_RANK_IDLE
} StccDemoRankPhase;

typedef struct StccDemoRanking {
    const StccRankRecord *rows;
    uint32_t time[8];
    StccDemoRankPhase phase;
    int remaining, offset;
    bool alternate, short_names;
} StccDemoRanking;

void stcc_update_demo_ranking(StccDemoRanking *ranking);

#endif
