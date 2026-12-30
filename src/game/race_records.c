#include "asset_path.h"
#include "car_variants.h"
#include "configuration_file.h"
#include "track_scene.h"
#include "fixed_point.h"
#include "image_present.h"
#include "session_control.h"
#include "race_options.h"
#include "race_result.h"
#include "race_records.h"
#include "game_error.h"
#include "race_rules.h"
#include "race_text.h"
#include <stdlib.h>
#include <string.h>

/* Personal bests, trial leaderboards and championship standings persist
 * across races. The live HUD and lap records rewind with the replay. */
static struct {
    uint32_t course[3][9], special[3], pylon[3];
    StccTrialRecords trials[100];
    StccRankRecord rank[19][10];
} records;

StccRecordProgression stcc_progression;
StccRaceStats stcc_race_stats;
StccRanking stcc_ranking;

unsigned stcc_trial_vehicle_class(uint32_t vehicle) {
    if (stcc_i32(vehicle) >= STCC_CAR_PROTO)
        return 4;
    return stcc_i32(vehicle) >= 6 ? vehicle - 6 : vehicle;
}

StccTrialRecords *
stcc_trial_records(unsigned course, unsigned vehicle, unsigned transmission, unsigned tuned) {
    if (course >= 5 || vehicle >= 5 || transmission >= 2 || tuned >= 2)
        stcc_fatal("Time trial selection exceeds the record tables");

    unsigned index = ((course * 5 + vehicle) * 2 + transmission) * 2 + tuned;
    return &records.trials[index];
}

StccTrialRecords *stcc_current_trial(void) {
    unsigned course = stcc_options.trial_course;
    unsigned vehicle = stcc_trial_vehicle_class(stcc_session.selection[0].vehicle);
    unsigned transmission = stcc_session.selection[0].transmission;
    unsigned tuned = stcc_session.saved_selection[0] != 255;
    return stcc_trial_records(course, vehicle, transmission, tuned);
}

const StccRankRecord *stcc_rank_table(unsigned table) {
    if (table >= 19) {
        stcc_fatal("Ranking table outside nineteen shipped tables");
        return NULL;
    }
    return records.rank[table];
}

void stcc_record_challenge_entry(unsigned challenge) {
    if (challenge >= 3) {
        stcc_fatal("Challenge progression exceeds three events");
        return;
    }
    if (!stcc_progression.challenge_entries[challenge]) {
        stcc_progression.challenge_entries[challenge] = 1;
    }
}

static void profile_lap(StccProfile *file, StccLapRecord *lap) {
    profile_u32(file, &lap->time);
    profile_bytes(file, lap->name, sizeof lap->name);
}

static void profile_rank_table(StccProfile *file, StccRankRecord table[10]) {
    for (unsigned i = 0; i < 10; ++i) {
        StccRankRecord *entry = &table[i];
        profile_u32(file, &entry->time);
        profile_bytes(file, entry->name, sizeof entry->name);
        profile_bytes(file, &entry->flags, 1);
        profile_bytes(file, &entry->course, 1);
        profile_bytes(file, &entry->transmission, 1);
        profile_bytes(file, &entry->vehicle, 1);
    }
}

static void profile_lap_times(StccProfile *file) {
    for (unsigned i = 0; i < 100; ++i)
        profile_lap(file, &records.trials[i].lap);
}

static void profile_rankings(StccProfile *file) {
    for (unsigned table = 0; table < 16; ++table)
        profile_rank_table(file, records.rank[table]);
    for (unsigned trial = 0; trial < 100; ++trial)
        for (unsigned rank = 0; rank < 5; ++rank)
            profile_lap(file, &records.trials[trial].ranks[rank]);
    for (unsigned table = 16; table < 19; ++table)
        profile_rank_table(file, records.rank[table]);
}

void stcc_profile_records(StccProfile *file) {
    file->offset = 0;
    for (unsigned group = 0; group < 3; ++group)
        for (unsigned course = 0; course < 9; ++course)
            profile_u32(file, &records.course[group][course]);

    for (unsigned i = 0; i < 3; ++i)
        profile_u32(file, &records.special[i]);
    for (unsigned i = 0; i < 3; ++i)
        profile_u32(file, &records.pylon[i]);
    profile_lap_times(file);

    /* The save file stores record codes between the two tables. */
    file->offset = 0x6c4;
    profile_rankings(file);

    file->offset = 0x2a20;
    profile_bytes(file, stcc_progression.course_unlock, 2);
    profile_bytes(file, &stcc_progression.arcade_progress, 1);
    profile_bytes(file, &stcc_progression.pc_progress, 1);

    file->offset = 0x2a78;
    for (unsigned i = 0; i < 3; ++i)
        profile_u32(file, &stcc_progression.challenge_entries[i]);
}

void stcc_reset_race_records(void) {
    stcc_race_stats = (StccRaceStats){0};
    stcc_ranking = (StccRanking){0};
    stcc_progression = (StccRecordProgression){0};
    memset(&records, 0, sizeof records);
    stcc_reset_race_options();
}

void stcc_load_default_records(void) {
    static const uint32_t course[] = {
        0x260000, 0x280000, 0x3c0000, 0x3c0000, 0x260000, 0x270000, 0x3c0000, 0x3c0000, 0};

    for (unsigned i = 0; i < 3; ++i) {
        for (unsigned j = 0; j < 9; ++j)
            records.course[i][j] = course[j];
        records.special[i] = 0x3c0000;
        records.pylon[i] = i ? 0x3c0000 : 0x280000;
    }

    /* The disc tables use the same records as a save, with no gap between
     * lap times, championship standings and trial rankings. */
    enum { bytes = (100 + 100 * 5) * 12 + 19 * 10 * 16 };
    uint8_t *data = malloc(bytes);
    if (!data)
        stcc_fatal("Cannot allocate default race records");
    if (!stcc_read_binary("RECORDS.BIN", data, bytes)) {
        free(data);
        stcc_fatal("Cannot read RECORDS.BIN. Run tools/prepare.py again.");
    }

    StccProfile defaults = {data, bytes, 0, true};
    profile_lap_times(&defaults);
    profile_rankings(&defaults);
    free(data);
    memset(&stcc_progression, 0, sizeof stcc_progression); /* shipped default fields */
}

/* The first 27 profile words are three sets of nine course records.
 * Exhibition, the holiday events and each pylon stage have separate slots. */
static uint32_t *best_lap_slot(unsigned course) {
    switch (stcc_options.game_mode) {
    case STCC_MODE_TIME_TRIAL:
        return &stcc_race_stats.special_best;
    case STCC_MODE_EXHIBITION:
        return &records.special[0];
    case STCC_MODE_MIRROR_CHALLENGE:
        return &records.special[1];
    case STCC_MODE_REVERSE_CHALLENGE:
        return &records.special[2];
    case STCC_MODE_PYLON_CHALLENGE:
        if (course < 1 || course > 3)
            stcc_fatal("Pylon record requires course one through three");
        return &records.pylon[course - 1];
    default:
        if (course >= 9)
            stcc_fatal("Course record exceeds the nine available slots");
        unsigned group = stcc_options.side == STCC_SIDE_PC                   ? 2
                         : stcc_race.setup.format == STCC_FORMAT_SINGLE_RACE ? 1
                                                                             : 0;
        return &records.course[group][course];
    }
}

void stcc_record_best_lap(uint32_t time) {
    /* The loaded course survives hiding the track on the finish tick. */
    unsigned course = stcc_options.game_mode == STCC_MODE_PYLON_CHALLENGE ? stcc_active_course()
                                                                          : stcc_track_scene.course;
    uint32_t *best = best_lap_slot(course);
    if (stcc_i32(time) >= stcc_i32(*best))
        return;

    *best = time;
    stcc_race_stats.hud[0].best = stcc_pack_race_time(time);
    if (stcc_options.game_mode == STCC_MODE_TIME_TRIAL) {
        stcc_race_stats.best_changed = true;
        stcc_race_stats.best_lap = stcc_race.cars[0].completed_laps;
    }
}

void stcc_reset_trial_records(void) {
    stcc_race_stats.best_lap = UINT32_MAX;
    stcc_race_stats.best_changed = false;
}

void stcc_set_hud_lap_time(unsigned player, unsigned lap, uint32_t packed_time) {
    if (lap >= 20)
        stcc_fatal("Race HUD lap exceeds twenty slots");
    stcc_race_stats.hud[stcc_local_player_index(player)].lap_times[lap] = packed_time;
}

void stcc_prepare_race_hud(uint32_t player) {
    StccRaceHud *hud = &stcc_race_stats.hud[stcc_local_player_index(player)];
    hud->phase = STCC_HUD_BEGIN;
    hud->course = stcc_session.race_index == 3 ? 7 : stcc_session.race_index + 1;
    hud->completed_laps = stcc_race.cars[player].completed_laps;
    hud->total_laps = stcc_race.course.laps - 1;
    hud->countdown = stcc_session.race_ticks;

    uint32_t time;
    if (stcc_options.game_mode == STCC_MODE_RIVAL)
        time = STCC_NO_TIME;
    else if (stcc_options.game_mode == STCC_MODE_TIME_TRIAL)
        time = stcc_current_trial()->lap.time;
    else
        time = *best_lap_slot(stcc_active_course());
    hud->best = stcc_pack_race_time(time);
}

/* The first 16 tables cover the two sides, individual courses and the
 * event layouts. The last three are reserved for the challenge modes. */
static StccRankRecord *selected_ranking(void) {
    StccGameSide side = stcc_active_side();
    unsigned layout = stcc_options.lap_setting[side];
    uint32_t table;
    switch (stcc_options.game_mode) {
    case STCC_MODE_GRAND_PRIX:
        table = 9 + stcc_session.selection[0].course;
        break;
    case STCC_MODE_MIRROR_CHALLENGE:
    case STCC_MODE_PYLON_CHALLENGE:
    case STCC_MODE_REVERSE_CHALLENGE:
        return records.rank[16 + stcc_options.game_mode - STCC_MODE_MIRROR_CHALLENGE];
    case STCC_MODE_EXHIBITION:
        table = 13 + layout;
        break;
    default:
        table = (side == STCC_SIDE_PC ? 6 : stcc_result_ui.record_variant * 3) + layout;
        break;
    }

    if (table >= 16)
        stcc_fatal("Ranking selection exceeds the available leaderboards");
    return records.rank[table];
}

static unsigned insert_trial(uint32_t time) {
    StccLapRecord *rows = stcc_current_trial()->ranks;
    for (unsigned i = 0; i < 5; ++i) {
        if (stcc_i32(time) >= stcc_i32(rows[i].time))
            continue;

        if (!stcc_replaying()) {
            memmove(rows + i + 1, rows + i, (4 - i) * sizeof *rows);
            rows[i].time = time;
        }
        return i;
    }
    return UINT32_MAX;
}

static unsigned insert_ranking(uint32_t time) {
    StccRankRecord *rows = selected_ranking();
    for (unsigned i = 0; i < 10; ++i) {
        if (stcc_i32(time) >= stcc_i32(rows[i].time))
            continue;

        if (!stcc_replaying()) {
            /* Flags belong to the rank, even when a different car takes it. */
            for (unsigned j = 9; j > i; --j) {
                uint8_t flags = rows[j].flags;
                rows[j] = rows[j - 1];
                rows[j].flags = flags;
            }
            rows[i].time = time;
        }
        return i;
    }
    return UINT32_MAX;
}

void stcc_insert_ranking(void) {
    stcc_show_loading_strip();
    stcc_ranking.position = UINT32_MAX;
    stcc_race_stats.total_record = 0;
    if (stcc_session.selection[0].vehicle != STCC_CAR_PROTO_ALT) {
        if (stcc_options.game_mode == STCC_MODE_TIME_TRIAL) {
            stcc_ranking.position = insert_trial(stcc_ranking.time);
            stcc_race_stats.total_record = stcc_ranking.position == 0;
        } else {
            stcc_ranking.position = insert_ranking(stcc_ranking.time);
        }
    }
}

static void write_name(uint8_t name[8]) {
    unsigned length = stcc_options.name_format < 2 ? 3 : 7;
    memset(name, '.', 7);
    memcpy(name, stcc_result.name, length);
}

static void write_trial_name(uint8_t name[8]) {
    write_name(name);
    uint32_t vehicle = stcc_session.selection[0].vehicle;
    if (vehicle >= 6 && vehicle <= 9)
        name[0] |= 128;
}

void stcc_store_record_name(void) {
    uint32_t selected = stcc_ranking.position;
    StccGameMode kind = stcc_options.game_mode;
    if (kind == STCC_MODE_TIME_TRIAL && !stcc_replaying()) {
        if (stcc_race_stats.best_changed &&
            stcc_session.selection[0].vehicle != STCC_CAR_PROTO_ALT) {
            StccLapRecord *lap = &stcc_current_trial()->lap;
            write_trial_name(lap->name);
            lap->time = stcc_race_stats.special_best;
        }
        if (stcc_i32(selected) >= 0) {
            if (selected >= 5)
                stcc_fatal("Trial name rank exceeds five rows");
            write_trial_name(stcc_current_trial()->ranks[selected].name);
        }
    } else if (!stcc_replaying() && stcc_i32(selected) >= 0) {
        if (selected >= 10)
            stcc_fatal("Name rank exceeds ten rows");
        StccRankRecord *row = &selected_ranking()[selected];
        row->flags = stcc_options.record_flags;
        row->course = (uint8_t)stcc_result.course;
        row->transmission = (uint8_t)stcc_result.transmission;
        row->vehicle = (uint8_t)stcc_result.vehicle;
        write_name(row->name);
        if (!kind && stcc_options.difficulty[STCC_SIDE_ARCADE] != 1)
            row->vehicle |= 128;
    }
}

bool stcc_needs_record_name(void) {
    if (stcc_replaying())
        return false;

    bool best_lap = stcc_options.game_mode == STCC_MODE_TIME_TRIAL &&
                    stcc_race_stats.best_changed &&
                    stcc_session.selection[0].vehicle != STCC_CAR_PROTO_ALT;
    return best_lap || (stcc_i32(stcc_ranking.position) >= 0 && (stcc_options.name_format & 1));
}

void stcc_capture_standings(StccStandings *standings) {
    standings->selected = stcc_ranking.position;
    standings->name_format = stcc_options.name_format;
    if (stcc_options.game_mode == STCC_MODE_TIME_TRIAL) {
        const StccLapRecord *ranks = stcc_current_trial()->ranks;
        for (unsigned i = 0; i < 5; ++i) {
            StccResultRow *row = &standings->rows[i];
            memcpy(row->name, ranks[i].name, sizeof row->name);
            row->packed_time = stcc_pack_race_time(ranks[i].time);
        }
        return;
    }

    /* Only the visible ten rows change. Replays also store the untouched
     * tail and must keep its previous contents. */
    const StccRankRecord *ranks = selected_ranking();
    for (unsigned i = 0; i < 10; ++i) {
        StccResultRow *row = &standings->rows[i];
        row->transmission = ranks[i].transmission;
        row->course = ranks[i].course;
        row->vehicle = ranks[i].vehicle;
        memcpy(row->name, ranks[i].name, sizeof row->name);
        row->packed_time = stcc_pack_race_time(ranks[i].time);
    }
}
