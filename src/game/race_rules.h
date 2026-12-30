#ifndef STCC_GAME_RACE_RULES_H
#define STCC_GAME_RACE_RULES_H
#include <stdint.h>
#include <stdbool.h>
#include "vehicle_pose.h"
#include <stddef.h>
enum {
    STCC_RACE_CLOCK_STEP = 0x7ff,
    STCC_NO_TIME = 0x7fff0000,
    STCC_UNFINISHED_TIME = 9000 << 16
};

/* Accumulated championship standings; independent of the live position list. */
typedef struct StccChampionshipRecord {
    uint32_t time;
    uint8_t name[8], entity, transmission, vehicle;
} StccChampionshipRecord;

void stcc_grant_starting_time(void);
void stcc_clear_series_times(void);
void stcc_add_round_times(void);
void stcc_set_qualifying_order(void);
void stcc_initialize_race_field(void);

typedef struct StccRaceCourseRules {
    uint32_t start_section, laps, bonus[21];
} StccRaceCourseRules;

typedef enum StccRaceFormat {
    STCC_FORMAT_SPRINT,
    STCC_FORMAT_CHAMPIONSHIP,
    STCC_FORMAT_TIME_TRIAL,
    STCC_FORMAT_SINGLE_RACE
} StccRaceFormat;

typedef struct StccRaceModeSetup {
    StccRaceFormat format;
    unsigned capacity;
    bool reversed, ghost_list_initialized;
} StccRaceModeSetup;

typedef enum StccClassification {
    STCC_UNCLASSIFIED,
    STCC_CLASSIFIED,
    STCC_DID_NOT_FINISH
} StccClassification;

typedef struct StccDriverStanding {
    unsigned rank;
    StccClassification result;
} StccDriverStanding;

typedef struct StccRaceFinish {
    StccClassification result;
    unsigned driver;
    uint32_t time;
} StccRaceFinish;

typedef struct StccRaceEntry {
    uint32_t elapsed, completed_laps, lap_time;
    StccRaceFinish finish;
    StccRaceFinish previous_finish;
} StccRaceEntry;

/* Restored as a unit after playing a replay. Each entry follows its grid slot
 * while championship rows are sorted by accumulated time. */
typedef struct StccRaceRules {
    StccRaceEntry cars[STCC_MAX_CARS];                  /* grid slot */
    StccDriverStanding drivers[STCC_MAX_CARS];          /* permanent driver identity */
    StccChampionshipRecord championship[STCC_MAX_CARS]; /* standings order */
    unsigned participant_count;
    bool card_prepared;
    StccRaceCourseRules course;
    StccRaceModeSetup setup;
} StccRaceRules;

/* These counters and the active course layout survive a replay rewind. */
typedef struct StccRaceTiming {
    uint32_t start, finish;
    bool flipped;
    uint32_t next_lap[2], pending_bonus[2];
    uint32_t minima[2], endless_laps;
} StccRaceTiming;

extern StccRaceRules stcc_race;
extern StccRaceTiming stcc_timing;

uint32_t stcc_course_ticks(uint32_t frames);

void stcc_reset_race_timing(void);

void stcc_reset_race_rules(uint32_t count);
bool stcc_advance_race_clock(unsigned player);

void stcc_estimate_unfinished_times(void);
uint32_t stcc_finish_line_time(const StccVehiclePose *car, uint32_t base, uint32_t section);
#endif
