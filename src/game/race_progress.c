#include "car_variants.h"
#include "race_progress.h"
#include "fixed_point.h"
#include "game_error.h"
#include "race_options.h"
#include "race_records.h"
#include "race_rules.h"
#include "session_control.h"
#include "track_geometry.h"
#include <string.h>

enum {
    SPLITS_PER_LAP = 4,
    SPLIT_HISTORY = 5 * SPLITS_PER_LAP,
    CHECKPOINT_INTERVAL = 80,
    CHECKPOINT_DISPLAY = 90,
    FINISH_DISPLAY = 50
};

typedef enum SplitDriver {
    SPLIT_OPPONENT,
    SPLIT_PLAYER,
    SPLIT_DISABLED
} SplitDriver;

typedef enum SplitSource {
    RACE_CLOCK,
    PAIRED_CLOCK,
    BEST_LAP
} SplitSource;

typedef struct LapSplits {
    SplitDriver driver;
    SplitSource source;
    uint16_t position, next_checkpoint;
    uint8_t checkpoint, lap, entity;
    uint32_t display_ticks, difference;
    uint32_t stamps[SPLIT_HISTORY];
} LapSplits;

static struct {
    LapSplits cars[2];
    uint32_t clock;
    int show_difference;
} splits;

/* Translate a wrapping track section into continuous lap progress.
 * Small backwards movements must stay on the current lap. */
uint16_t stcc_wrap_lap_progress(uint16_t current, uint16_t previous) {
    int32_t before = stcc_i16(previous);
    int32_t delta = (stcc_i16(current) - before) % STCC_COURSE_SEGMENTS;
    if (delta < -200)
        delta += STCC_COURSE_SEGMENTS;
    else if (delta > 200)
        delta -= STCC_COURSE_SEGMENTS;
    return (uint16_t)(before + delta);
}

void stcc_reset_splits(void) {
    memset(&splits, 0, sizeof splits);
}

void stcc_begin_splits(const StccVehicleBody *body) {
    unsigned player = body->pose.entity != 0;
    LapSplits *car = &splits.cars[player];
    const StccRaceOptions *options = &stcc_options;
    StccGameMode mode = options->game_mode;

    if (player && mode == STCC_MODE_TIME_TRIAL) {
        car->driver = SPLIT_DISABLED;
        return;
    }
    if (body->pose.entity >= 8)
        stcc_fatal("Split clock exceeds eight participants");

    *car = (LapSplits){.driver = body->kind == STCC_KIND_PROTO_ALT ? SPLIT_OPPONENT : SPLIT_PLAYER,
                       .source = mode == STCC_MODE_RIVAL    ? PAIRED_CLOCK
                                 : mode == STCC_MODE_PAIRED ? RACE_CLOCK
                                                            : BEST_LAP,
                       .next_checkpoint = CHECKPOINT_INTERVAL,
                       .entity = body->pose.entity};

    /* In a solo time trial, the other slot holds the fastest lap so far.
     * Only its finish time is known until a new record supplies the splits. */
    if (car->source == BEST_LAP) {
        LapSplits *best = &splits.cars[player ^ 1u];
        memset(best->stamps, 0, SPLITS_PER_LAP * sizeof best->stamps[0]);
        best->stamps[3] = stcc_current_trial()->lap.time;
    }

    splits.clock = 0;
    splits.show_difference = options->show_difference == 1;
}

void stcc_advance_split_clock(void) {
    splits.clock += STCC_RACE_CLOCK_STEP;
}

static void compare_splits(unsigned player, unsigned checkpoint, uint32_t stamp, int finish) {
    LapSplits *car = &splits.cars[player];
    LapSplits *other = &splits.cars[player ^ 1u];
    unsigned duration = finish ? FINISH_DISPLAY : CHECKPOINT_DISPLAY;

    if (car->source == BEST_LAP) {
        if (checkpoint >= SPLIT_HISTORY)
            stcc_fatal("Checkpoint exceeds lap history");
        car->stamps[checkpoint] = stamp;
        car->difference = stamp - other->stamps[checkpoint];
        if (splits.show_difference && (finish || other->stamps[checkpoint]))
            car->display_ticks = duration;

        if (finish && stcc_i32(car->difference) < 0)
            memcpy(other->stamps, car->stamps, SPLITS_PER_LAP * sizeof car->stamps[0]);
        return;
    }

    unsigned index = (unsigned)(stcc_i8(car->lap) * SPLITS_PER_LAP) + checkpoint;
    if (index >= SPLIT_HISTORY)
        stcc_fatal("Split time exceeds five-lap history");
    car->stamps[index] = splits.clock;

    if (car->source == PAIRED_CLOCK) {
        /* Both cars update the same signed difference in player-one order. */
        if (splits.clock && other->stamps[index]) {
            splits.cars[0].difference = splits.cars[0].stamps[index] - splits.cars[1].stamps[index];
            splits.cars[0].display_ticks = duration;
        }
    } else {
        car->difference = splits.clock - other->stamps[index];
        if (stcc_i32(car->difference) >= 0 && splits.show_difference && other->stamps[index])
            car->display_ticks = duration;
    }
}

void stcc_update_splits(const StccVehicleBody *body) {
    if (!body)
        stcc_fatal("Split times require a vehicle");
    unsigned player = body->pose.entity != 0;
    LapSplits *car = &splits.cars[player];
    if (car->driver == SPLIT_DISABLED)
        return;

    uint16_t section;
    if (car->driver == SPLIT_PLAYER && body->role == STCC_BODY_PLAYER)
        section = body->motion.player.section;
    else if (car->driver == SPLIT_OPPONENT && body->role == STCC_BODY_OPPONENT)
        section = (uint16_t)(body->motion.opponent.segment & 0xfffu);
    else
        stcc_fatal("Split timing driver does not match the vehicle role");

    car->position = stcc_wrap_lap_progress(section, car->position);
    if (stcc_i16(car->position) >= STCC_COURSE_SEGMENTS) {
        if (stcc_i16(car->next_checkpoint) >= STCC_COURSE_SEGMENTS) {
            car->next_checkpoint = CHECKPOINT_INTERVAL;
            car->checkpoint = 0;
        }
        car->position -= STCC_COURSE_SEGMENTS;
    }

    if (stcc_i16(car->position) > stcc_i16(car->next_checkpoint)) {
        car->next_checkpoint += CHECKPOINT_INTERVAL;
        compare_splits(player, car->checkpoint, stcc_race.cars[car->entity].lap_time, 0);
        ++car->checkpoint;
    }
}

void stcc_finish_splits(const StccVehicleBody *body, uint32_t lap_time) {
    unsigned player = body->pose.entity != 0;
    LapSplits *car = &splits.cars[player];
    if (car->driver == SPLIT_DISABLED)
        return;

    compare_splits(player, SPLITS_PER_LAP - 1, lap_time, 1);
    ++car->lap;
}

uint32_t stcc_take_split(unsigned player, uint32_t *difference) {
    LapSplits *car = &splits.cars[stcc_local_player_index(player)];
    *difference = car->difference;
    if (stcc_i32(car->display_ticks) <= 0)
        return 0;

    return car->display_ticks--;
}
