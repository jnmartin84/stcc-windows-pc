#include "car_variants.h"
#include "fixed_point.h"
#include "race_ranking.h"
#include "session_control.h"
#include "course_configuration.h"
#include "race_options.h"
#include "sound_events.h"
#include "race_records.h"
#include "race_notice.h"
#include "race_rules.h"
#include "track_geometry.h"
#include "game_error.h"
#include "race_progress.h"
#include "race_text.h"
#include "vehicle_pose.h"
#include "vehicle_body.h"
#include "vehicle_learning.h"
#include <string.h>

StccRaceRules stcc_race;
StccRaceTiming stcc_timing;

void stcc_reset_race_timing(void) {
    memset(&stcc_race, 0, sizeof stcc_race);
    memset(&stcc_timing, 0, sizeof stcc_timing);
}

void stcc_reset_race_rules(uint32_t count) {
    if (count > STCC_MAX_CARS)
        stcc_fatal("Invalid starting grid size");

    for (unsigned i = 0; i < STCC_MAX_CARS; ++i) {
        stcc_race.drivers[i].result = i < count ? STCC_UNCLASSIFIED : STCC_DID_NOT_FINISH;
        stcc_race.cars[i].finish.result = STCC_UNCLASSIFIED;
    }
}

static void update_best_lap(uint32_t player, uint32_t time) {
    if (player >= 2) {
        stcc_fatal("Race minimum exceeds two players");
    }
    if (stcc_i32(time) < stcc_i32(stcc_timing.minima[player]))
        stcc_timing.minima[player] = time;
}

enum {
    RACE_CLOCK_LIMIT = 0xe0fffbf
};

static uint32_t advance_clock(uint32_t time) {
    time += STCC_RACE_CLOCK_STEP;
    return stcc_i32(time) > RACE_CLOCK_LIMIT ? RACE_CLOCK_LIMIT : time;
}

static void wrap_endless_lap(StccVehicleBody *body) {
    ++stcc_timing.endless_laps;
    body->pose.progress -= STCC_COURSE_SEGMENTS;

    if (body->role == STCC_BODY_PLAYER)
        body->motion.player.progress -= STCC_COURSE_SEGMENTS;
    else if (body->role == STCC_BODY_OPPONENT)
        body->motion.opponent.target_speed -= STCC_COURSE_SEGMENTS << 16;
    else
        stcc_fatal("Endless lap has no active driver");
}

static void credit_lap_bonus(unsigned player) {
    if (stcc_race.setup.format == STCC_FORMAT_TIME_TRIAL)
        return;

    uint32_t lap = stcc_timing.next_lap[player];
    if (lap >= 21)
        stcc_fatal("Race bonus lap exceeds course table");

    stcc_timing.pending_bonus[player] += stcc_race.course.bonus[lap];
    stcc_race.course.bonus[lap] = 0;
}

static void record_lap(unsigned player, StccVehicleBody *body, StccRaceEntry *entry) {
    if (stcc_race.setup.format != STCC_FORMAT_SPRINT && stcc_options.game_mode != STCC_MODE_RIVAL)
        stcc_record_best_lap(entry->lap_time);

    stcc_finish_splits(body, entry->lap_time);
    stcc_set_hud_lap_time(player, entry->completed_laps, stcc_pack_race_time(entry->lap_time));
    if (stcc_session.paired_active || stcc_options.game_mode == STCC_MODE_RIVAL)
        update_best_lap(player, entry->lap_time);

    entry->lap_time = 0;
    credit_lap_bonus(player);
}

/* The lap chime is only played at an intermediate crossing. */
static bool update_player_lap(unsigned player, StccRaceEntry *entry) {
    StccVehicleBody *body = &stcc_grid.body[player];
    const StccVehiclePose *vehicle = &body->pose;
    uint32_t boundary = stcc_timing.start + stcc_timing.next_lap[player] * STCC_COURSE_SEGMENTS;
    if (stcc_race.setup.reversed)
        boundary = 0u - boundary;

    int32_t position = stcc_i16(vehicle->progress);
    if (stcc_race.setup.reversed ? position > stcc_i32(boundary) : position < stcc_i32(boundary))
        return false;

    if (vehicle->kind == STCC_KIND_PROTO)
        stcc_finish_learning_lap(player);

    uint32_t adjustment = stcc_finish_line_time(vehicle, 0, stcc_timing.start);
    if (stcc_i32(entry->lap_time) < RACE_CLOCK_LIMIT)
        entry->lap_time += adjustment;

    record_lap(player, body, entry);
    if (stcc_options.game_mode == STCC_MODE_TIME_TRIAL && stcc_options.trial_variant == 1) {
        wrap_endless_lap(body);
    } else {
        ++entry->completed_laps;
        ++stcc_timing.next_lap[player];
    }

    if (boundary == stcc_timing.finish) {
        uint32_t time = entry->elapsed;
        if (stcc_i32(time) < RACE_CLOCK_LIMIT)
            time += adjustment;
        entry->finish = (StccRaceFinish){STCC_CLASSIFIED, vehicle->entity, time};
        stcc_session.course_times[stcc_course_index(stcc_session.race_index)] = time;
        return false;
    }

    if (entry->completed_laps == stcc_race.course.laps - 1 &&
        (stcc_options.game_mode != STCC_MODE_RIVAL || player != 1))
        stcc_show_final_lap();
    return true;
}

static void check_opponent_finish(unsigned index, uint32_t elapsed) {
    StccRaceFinish *finish = &stcc_race.cars[index].finish;
    if (finish->result != STCC_UNCLASSIFIED)
        return;

    const StccVehiclePose *vehicle = &stcc_grid.body[index].pose;
    if (stcc_i16(vehicle->progress) >= stcc_i32(stcc_timing.finish)) {
        uint32_t time = stcc_finish_line_time(vehicle, elapsed, stcc_timing.start);
        *finish = (StccRaceFinish){STCC_CLASSIFIED, vehicle->entity, time};
    }
}

bool stcc_advance_race_clock(unsigned player) {
    StccRaceEntry *entry = &stcc_race.cars[stcc_local_player_index(player)];
    bool play_chime = false;

    entry->elapsed = advance_clock(entry->elapsed);
    entry->lap_time = advance_clock(entry->lap_time);

    for (unsigned i = 0; i < stcc_race.participant_count; ++i) {
        if (i == player)
            play_chime = update_player_lap(player, entry);
        else
            check_opponent_finish(i, entry->elapsed);
    }

    if (stcc_timing.pending_bonus[player] && stcc_options.game_mode != STCC_MODE_RIVAL) {
        stcc_show_time_bonus();
        stcc_session.race_ticks += stcc_timing.pending_bonus[player];
        stcc_timing.pending_bonus[player] = 0;
    }
    if (play_chime && !stcc_session.championship_ending &&
        (stcc_options.game_mode != STCC_MODE_RIVAL || player == 0))
        stcc_trigger_sound(0x44);

    /* Other players must see the same finish state for this entire tick. */
    return entry->previous_finish.result != STCC_UNCLASSIFIED;
}

void stcc_estimate_unfinished_times(void) {
    for (unsigned slot = 0; slot < stcc_race.participant_count; ++slot) {
        StccRaceFinish *finish = &stcc_race.cars[slot].finish;
        if (finish->result != STCC_UNCLASSIFIED)
            continue;

        const StccVehiclePose *car = &stcc_grid.body[slot].pose;
        uint32_t remaining = stcc_timing.finish - stcc_extend16(car->progress);
        if (stcc_race.setup.reversed)
            remaining = 0u - remaining;

        uint32_t time = stcc_race.cars[0].elapsed;
        if (stcc_i32(remaining) > 0)
            time += stcc_q16_mul(remaining << 16, 0x1b64);
        *finish = (StccRaceFinish){STCC_DID_NOT_FINISH, car->entity, time};
    }
}

/* Scale a signed frame count and keep the signed upper 16 bits of
 * the Q16 result. The course table relies on truncation at both steps. */
uint32_t stcc_course_ticks(uint32_t frames) {
    return stcc_sar32(stcc_q16_mul(frames << 16, 0x111eb), 16);
}

void stcc_configure_timing(const StccCourseStage *stage) {
    uint32_t pending;
    stcc_timing.start = stage->start;
    stcc_race.course.start_section = stage->start;

    if (stcc_race.setup.format == STCC_FORMAT_TIME_TRIAL) {
        pending = 2970;
        stcc_race.course.laps = stcc_options.trial_variant ? UINT32_MAX : 5;
    } else {
        unsigned difficulty = stcc_options.game_mode == STCC_MODE_MIRROR_CHALLENGE
                                  ? 1
                                  : stcc_options.difficulty[stcc_active_side()];
        if (difficulty >= 4)
            stcc_fatal("Race difficulty exceeds the course schedule");

        const uint16_t *times = stage->laps == STCC_ENDURANCE_LAPS
                                    ? stage->endurance
                                    : stage->by_difficulty[difficulty];
        pending = stcc_course_ticks(times[0]);
        stcc_race.course.laps = stage->laps;
        for (unsigned lap = 1; lap < stage->laps; ++lap)
            stcc_race.course.bonus[lap] = stcc_course_ticks(times[lap]);
        stcc_race.course.bonus[stage->laps] = 0;
    }

    if (stcc_race.course.laps == UINT32_MAX) {
        stcc_timing.finish = INT32_MAX;
    } else {
        uint32_t boundary = stage->start + stcc_race.course.laps * STCC_COURSE_SEGMENTS;
        stcc_timing.finish = stcc_race.setup.reversed ? 0u - boundary : boundary;
    }

    for (unsigned i = 0; i < 2; ++i) {
        stcc_timing.pending_bonus[i] = pending;
        stcc_timing.next_lap[i] = 1;
        stcc_race.cars[i].elapsed = 0;
        stcc_race.cars[i].lap_time = 0;
        stcc_race.cars[i].completed_laps = 0;
    }
    stcc_race.course.bonus[0] = 0;
}

/* Transfer the initial clock once, then at most sixty signed ticks
 * per admitted update. Unsigned arithmetic preserves the original wrap. */
void stcc_grant_starting_time(void) {
    uint32_t bonus = stcc_timing.pending_bonus[0];
    if (!bonus)
        return;

    if (!stcc_session.race_index) {
        stcc_session.race_ticks = bonus;
        stcc_timing.pending_bonus[0] = 0;
    } else if (stcc_run.update_count & 0x10) {
        if (stcc_i32(bonus) > 60)
            bonus = 60;
        stcc_session.race_ticks += bonus;
        stcc_timing.pending_bonus[0] -= bonus;
    }
}

void stcc_clear_series_times(void) {
    for (unsigned i = 0; i < STCC_MAX_CARS; ++i) {
        stcc_race.championship[i].time = 0;
        stcc_race.drivers[i].result = STCC_UNCLASSIFIED;
    }
}

/* The player's unfinished penalty affects order only. Preserve wrap before
 * comparing the signed times. */
static int32_t classification_time(const StccChampionshipRecord *row) {
    uint32_t time = row->time;
    if (!row->entity && stcc_race.drivers[0].result == STCC_DID_NOT_FINISH)
        time += STCC_UNFINISHED_TIME;
    return stcc_i32(time);
}

static void sort_championship(void) {
    StccChampionshipRecord *rows = stcc_race.championship;

    /* Equal times retain their previous order. */
    for (unsigned i = 1; i < STCC_MAX_CARS; ++i) {
        StccChampionshipRecord row = rows[i];
        int32_t time = classification_time(&row);
        unsigned rank = i;
        while (rank > 0 && classification_time(&rows[rank - 1]) > time) {
            rows[rank] = rows[rank - 1];
            --rank;
        }
        rows[rank] = row;
    }

    for (unsigned i = 0; i < STCC_MAX_CARS; ++i) {
        unsigned driver = rows[i].entity;
        if (driver >= STCC_MAX_CARS)
            stcc_fatal("Championship result has no driver");
        stcc_race.drivers[driver].rank = i;
    }
    stcc_session.positions[0] = stcc_race.drivers[0].rank;
}

void stcc_add_round_times(void) {
    for (unsigned slot = 0; slot < stcc_session.classified_count; ++slot) {
        const StccRaceFinish *finish = &stcc_race.cars[slot].previous_finish;
        if (finish->driver >= STCC_MAX_CARS)
            stcc_fatal("Invalid driver at finish");
        StccDriverStanding *driver = &stcc_race.drivers[finish->driver];
        if (driver->result != STCC_UNCLASSIFIED)
            continue;

        if (driver->rank >= STCC_MAX_CARS)
            stcc_fatal("Invalid championship rank");
        stcc_race.championship[driver->rank].time += finish->time;
        driver->result = finish->result == STCC_CLASSIFIED ? STCC_CLASSIFIED : STCC_DID_NOT_FINISH;
    }
    sort_championship();
}

static StccChampionshipRecord local_entry(unsigned player, bool paired) {
    const StccEntryCar *entry = &stcc_session.entrants[player];
    StccChampionshipRecord row = {
        .entity = player, .transmission = entry->transmission, .vehicle = entry->vehicle};
    memcpy(row.name, paired ? ".RIVAL." : "..YOU..", sizeof row.name);
    return row;
}

static StccChampionshipRecord
computer_entry(unsigned driver, unsigned appearance, unsigned offset) {
    return (StccChampionshipRecord){.name = "..COM..",
                                    .entity = driver,
                                    .transmission = appearance & 1u,
                                    .vehicle = (offset + appearance) & 3u};
}

void stcc_set_qualifying_order(void) {
    /* Seven fixed qualifying times, in Q16 seconds. */
    static const uint32_t times[] = {
        0x1885e3, 0x18e000, 0x192ccc, 0x196a3d, 0x19c3d7, 0x1a3916, 0x1a92b0};

    StccChampionshipRecord *rows = stcc_race.championship;
    rows[0] = local_entry(0, false);
    rows[0].time = stcc_session.qualifying_time;
    stcc_race.drivers[0].result =
        stcc_i32(rows[0].time) > (5000 << 16) ? STCC_DID_NOT_FINISH : STCC_UNCLASSIFIED;

    unsigned offset = (rows[0].vehicle - 1u) & 3u;
    for (unsigned i = 1; i < STCC_MAX_CARS; ++i) {
        stcc_race.drivers[i].result = STCC_UNCLASSIFIED;
        rows[i] = computer_entry(i, i - 1, offset);
        rows[i].time = times[i - 1];
    }
    sort_championship();
}

void stcc_initialize_race_field(void) {
    unsigned first = stcc_session.positions[0], second = stcc_session.positions[1];
    bool paired = stcc_session.paired_active;
    if (first >= STCC_MAX_CARS || (paired && second >= STCC_MAX_CARS))
        stcc_fatal("Invalid starting position");

    /* Fill from the rear. The first computer car uses model three, then
     * models zero through three repeat. Local drivers occupy fixed ranks. */
    unsigned assigned = 0;
    for (unsigned i = 0; i < STCC_MAX_CARS; ++i) {
        unsigned rank = STCC_MAX_CARS - 1 - i;
        stcc_race.drivers[i].rank = rank;
        StccChampionshipRecord *row = &stcc_race.championship[rank];
        if (paired && rank == second)
            *row = local_entry(1, true);
        else if (rank == first)
            *row = local_entry(0, paired);
        else
            *row = computer_entry(i, assigned++, 3);
    }
}
