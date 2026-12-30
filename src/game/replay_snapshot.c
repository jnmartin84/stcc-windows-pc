#include "fixed_point.h"
#include "session_control.h"
#include "race_rules.h"
#include "race_options.h"
#include "race_records.h"
#include "race_result.h"
#include "player_input.h"
#include "race_ranking.h"
#include "replay.h"
#include "game_error.h"
#include "driving_input.h"
#include "vehicle_pose.h"
#include <stdlib.h>
#include <string.h>

typedef struct ReplaySessionCheckpoint {
    StccSessionControl session;
    StccRaceRules rules;
    StccRaceStats stats;
    StccRaceResult result;
    StccPlayerInput input[2];
    StccVehiclePose starting_vehicle;
} ReplaySessionCheckpoint;

static void capture_session(ReplaySessionCheckpoint *out) {
    out->session = stcc_session;
    out->rules = stcc_race;
    out->stats = stcc_race_stats;
    out->result = stcc_result;
    memcpy(out->input, stcc_player_inputs, sizeof stcc_player_inputs);
    out->starting_vehicle = stcc_lead_car;
}

static void restore_session(const ReplaySessionCheckpoint *saved) {
    stcc_race = saved->rules;
    stcc_race_stats = saved->stats;
    stcc_result = saved->result;
    memcpy(stcc_player_inputs, saved->input, sizeof stcc_player_inputs);
    stcc_lead_car = saved->starting_vehicle;
    stcc_session = saved->session;
}

/* The credits replay uses the third race. The grid occupies the same live
 * slots on restoration, so session pointers into it stay valid. After the
 * grid has been restored, that storage holds the state to return to. */
typedef struct ChampionshipReplay {
    ReplaySessionCheckpoint start;

    union {
        StccRaceGrid grid;
        ReplaySessionCheckpoint results;
    };

    bool playing;
} ChampionshipReplay;

static ChampionshipReplay *ending;

void stcc_end_replay_course(void) {
    if (stcc_session.paired_active)
        return;

    if (stcc_session.replay_mode == STCC_REPLAY_RECORDING)
        stcc_session.replay_mode = STCC_REPLAY_RECORD;
    else if (stcc_session.replay_mode == STCC_REPLAY_PLAYING)
        stcc_session.replay_mode = STCC_REPLAY_PLAYBACK;
    else if (stcc_session.replay_mode == STCC_REPLAY_LIVE)
        stcc_session.replay_mode = STCC_REPLAY_OFF;
}

void stcc_release_replay_checkpoint(void) {
    free(ending);
    ending = NULL;
}

static void capture_championship(void) {
    if (!ending) {
        ending = malloc(sizeof *ending);
        if (!ending)
            stcc_fatal("Cannot save the third race for the credits");
    }
    capture_session(&ending->start);
    ending->grid = stcc_grid;
    ending->playing = false;
}

static void start_credits_replay(StccReplay *replay, int32_t mark) {
    if (!ending || ending->playing)
        stcc_fatal("Credits replay requires the third race");
    if (mark >= 0 && mark < 8)
        replay->cursor = replay->marks[mark];

    stcc_grid = ending->grid;
    capture_session(&ending->results);
    restore_session(&ending->start);
    ending->playing = true;
    stcc_session.replay_mode = STCC_REPLAY_PLAYING;
    stcc_session.championship_ending = true;
}

void stcc_finish_credits_replay(void) {
    if (!ending || !ending->playing)
        stcc_fatal("Credits replay has no results to restore");
    restore_session(&ending->results);
    /* A finish check can still run on this tick. Retain the checkpoint
     * until the session hands off to the results screen. */
    stcc_session.replay_mode = STCC_REPLAY_OFF;
}

void stcc_begin_replay_course(void) {
    stcc_reset_driving_inputs();
    stcc_run.update_count = 0;

    StccReplay *replay = &stcc_recordings[STCC_MAIN_RECORDING];
    if (!replay->samples)
        stcc_fatal("Replay switch has no recording");

    int32_t mark = stcc_i32(stcc_session.race_index + 1u);
    if (stcc_session.replay_mode == STCC_REPLAY_PLAYBACK) {
        if (stcc_session.championship_ending) {
            start_credits_replay(replay, mark);
            return;
        }
    } else {
        replay->vehicle = stcc_session.selection[0].vehicle;
        replay->transmission = stcc_session.selection[0].transmission;
        if (mark < 0)
            stcc_fatal("Replay mark precedes first course");
        if (mark < 8)
            replay->marks[mark] = replay->length;

        if (stcc_options.game_mode == STCC_MODE_CHAMPIONSHIP && stcc_session.race_index == 2)
            capture_championship();
    }

    if (stcc_session.replay_mode == STCC_REPLAY_RECORD)
        stcc_session.replay_mode = STCC_REPLAY_RECORDING;
    else if (stcc_session.replay_mode == STCC_REPLAY_PLAYBACK)
        stcc_session.replay_mode = STCC_REPLAY_PLAYING;
    else if (stcc_session.replay_mode == STCC_REPLAY_OFF)
        stcc_session.replay_mode = STCC_REPLAY_LIVE;
}
