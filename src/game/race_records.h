#ifndef STCC_GAME_RACE_RECORDS_H
#define STCC_GAME_RACE_RECORDS_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
typedef struct StccLapRecord {
    uint32_t time;
    uint8_t name[8];
} StccLapRecord;

typedef struct StccRankRecord {
    uint32_t time;
    uint8_t name[8], flags, course, transmission, vehicle;
} StccRankRecord;

typedef struct StccRecordProgression {
    uint8_t course_unlock[2];
    int8_t arcade_progress, pc_progress;
    uint32_t challenge_entries[3];
} StccRecordProgression;

extern StccRecordProgression stcc_progression;
void stcc_record_challenge_entry(unsigned challenge);

static inline bool stcc_completed_both_sides(void) {
    return stcc_progression.arcade_progress >= 3 && stcc_progression.pc_progress >= 3;
}

/* Pit recovery winds this sequence back by one stage. */
typedef enum StccHudPhase {
    STCC_HUD_BEGIN,
    STCC_HUD_FIRST,
    STCC_HUD_ACTIVE,
    STCC_HUD_RECOVERY_LABEL,
    STCC_HUD_RECOVERING,
    STCC_HUD_RETURN,
    STCC_HUD_FIRST_TRIAL,
    STCC_HUD_TRIAL
} StccHudPhase;

typedef struct StccRaceHud {
    uint32_t course, position, gear, gear_ticks, countdown, speed, best, engine_rate;
    uint32_t completed_laps, total_laps, lap_times[20];
    StccHudPhase phase;
} StccRaceHud;

/* Replay saves the current timing display, leaving published leaderboard
 * entries and the pending ranking position in place. */
typedef struct StccRaceStats {
    StccRaceHud hud[2];
    uint32_t special_best, best_lap, total_record;
    bool best_changed;
} StccRaceStats;

typedef struct StccRanking {
    uint32_t position, time;
} StccRanking;

typedef struct StccTrialRecords {
    StccLapRecord lap, ranks[5];
} StccTrialRecords;

extern StccRaceStats stcc_race_stats;
extern StccRanking stcc_ranking;

void stcc_reset_race_records(void);
void stcc_load_default_records(void);
void stcc_reset_trial_records(void);
void stcc_set_hud_lap_time(unsigned player, unsigned lap, uint32_t packed_time);
unsigned stcc_trial_vehicle_class(uint32_t vehicle);
StccTrialRecords *
stcc_trial_records(unsigned course, unsigned vehicle, unsigned transmission, unsigned tuned);
StccTrialRecords *stcc_current_trial(void);
struct StccStandings;
void stcc_capture_standings(struct StccStandings *standings);
const StccRankRecord *stcc_rank_table(unsigned table);

void stcc_insert_ranking(void);
void stcc_store_record_name(void);
bool stcc_needs_record_name(void);
void stcc_record_best_lap(uint32_t time);
void stcc_prepare_race_hud(uint32_t player);
#endif
