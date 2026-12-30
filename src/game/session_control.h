#ifndef STCC_GAME_SESSION_CONTROL_H
#define STCC_GAME_SESSION_CONTROL_H
#include "game_error.h"
#include "geometry_view.h"
#include "vehicle_pose.h"
#include "vehicle_body.h"
#include "menu_scores.h"
#include "result_panel.h"
#include "race_view.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* Recording and playback are selected before the first course. Only an
 * active course advances a sample cursor. A ghost may also run on its own. */
typedef enum StccReplayMode {
    STCC_REPLAY_OFF,
    STCC_REPLAY_RECORD,
    STCC_REPLAY_PLAYBACK,
    STCC_REPLAY_LIVE,
    STCC_REPLAY_RECORDING,
    STCC_REPLAY_PLAYING
} StccReplayMode;

typedef enum StccRaceLayout {
    STCC_RACE_LAYOUT_STANDARD,
    STCC_RACE_LAYOUT_TRIAL,
    STCC_RACE_LAYOUT_GRAND_PRIX,
    STCC_RACE_LAYOUT_PAIRED
} StccRaceLayout;

typedef struct StccPlayerSelection {
    uint32_t flags;
    uint8_t course_layout, course_option, handicap_side, handicap;
    uint32_t transmission, vehicle, course;
} StccPlayerSelection;

/* Remember the cars entered at selection. Replay and ghost setup can
 * subsequently change the cars being driven. */
typedef struct StccEntryCar {
    uint8_t transmission, vehicle;
} StccEntryCar;

/* The GO banner stays on screen after the cars are released. Suppressed
 * starts can release them without running the banner animation at all. */
typedef enum StccStartSignal {
    STCC_START_WAITING,
    STCC_START_COUNTING,
    STCC_START_GREEN,
    STCC_START_DONE
} StccStartSignal;

typedef enum StccStartBanner {
    STCC_BANNER_BEGIN,
    STCC_BANNER_NOTICE,
    STCC_BANNER_LIGHTS,
    STCC_BANNER_GO,
    STCC_BANNER_END
} StccStartBanner;

typedef struct StccRaceStart {
    StccStartBanner phase;
    StccStartSignal status;
    unsigned ticks;
} StccRaceStart;

typedef enum StccGameScene {
    STCC_SCENE_TITLE = 0,
    STCC_SCENE_RACE = 1,
    STCC_SCENE_NETWORK = 2
} StccGameScene;

typedef enum StccSessionPhase {
    STCC_SESSION_BEGIN = 0,
    STCC_SESSION_SELECT = 1,
    STCC_SESSION_SELECTED = 2,
    STCC_SESSION_LOAD = 4,
    STCC_SESSION_DRIVE = 5,
    STCC_SESSION_RESULTS_START = 6,
    STCC_SESSION_RESULTS = 7,
    STCC_SESSION_EXIT_START = 8,
    STCC_SESSION_EXIT_MUTE,
    STCC_SESSION_EXIT_MODELS,
    STCC_SESSION_EXIT_INTRO,
    STCC_SESSION_EXIT_WAIT,
    STCC_SESSION_EXIT_POSE,
    STCC_SESSION_EXIT_ANIMATE
} StccSessionPhase;

/* Replays store the result sequence and the current screen separately.
 * Paired mode uses just the first four sequence values and two pages. */
typedef enum StccResultStage {
    STCC_RESULT_TROPHIES,
    STCC_RESULT_TROPHY,
    STCC_RESULT_BONUS_START,
    STCC_RESULT_BONUS,
    STCC_RESULT_HIDE_TROPHY,
    STCC_RESULT_RESET,
    STCC_RESULT_RANK,
    STCC_RESULT_CHECK_NAME,
    STCC_RESULT_NAME_START,
    STCC_RESULT_NAME,
    STCC_RESULT_SAVE_NAME,
    STCC_RESULT_STANDINGS_START,
    STCC_RESULT_STANDINGS,
    STCC_RESULT_FINISHED,

    STCC_PAIR_RESULT_RESET = 0,
    STCC_PAIR_RESULT_START,
    STCC_PAIR_RESULT_SHOW,
    STCC_PAIR_RESULT_FINISHED
} StccResultStage;

typedef enum StccRankingPage {
    STCC_RANKING_BEGIN,
    STCC_RANKING_REPLAY,
    STCC_RANKING_RETURN,
    STCC_RANKING_FINISH,

    STCC_PAIR_RANKING_BEGIN = 0,
    STCC_PAIR_RANKING_ACTIVE
} StccRankingPage;

typedef enum StccResultStatus {
    STCC_RESULT_IDLE,
    STCC_RESULT_ACTIVE,
    STCC_RESULT_COMPLETE
} StccResultStatus;

typedef struct StccSessionControl {
    StccGameScene scene;
    StccSessionPhase phase;
    uint32_t finish_time, race_modifier, race_ticks;
    uint32_t rolling_speed;
    bool interactive;
    bool championship_ending; /* Podium and final replay under the credits. */
    uint32_t course_times[5], total_times[2], qualifying_time;
    bool ghost_available[5];
    uint32_t course_count, positions[2];
    bool has_rally_profile, rival_is_own;
    uint8_t restore_touring_car;
    bool view_suspended, title_cars_prepared;
    StccPlayerSelection selection[2];
    uint8_t saved_selection[2];
    bool paused, was_paused;
    uint8_t pause_player;
    StccScoreStatus score_status;
    bool scores_active;
    uint32_t music_choice, race_index;
    StccRaceLayout race_layout;
    StccReplayMode replay_mode;
    uint32_t classified_count;
    bool motion_override;
    bool paired_active, return_to_menu, exit_chord, race_entered;
    unsigned local_player_count;
    StccDriverState player_status[8];
    StccRaceView view[STCC_RACE_VIEW_COUNT];
    uint16_t pair_wins[2][2];
    uint8_t pair_winner;
    bool start_sound_played;
    StccEntryCar entrants[2];
    const StccVehiclePose *ranked[STCC_MAX_CARS];
    StccViewScale view_scale;
    StccRaceResultPanel result_panel;
    StccRankingPage result_phase;
    StccResultStatus result_status;
    uint32_t replay_reserved_ticks;
    StccPlayerResult player_results[2];
    StccRaceStart race_start[2];
} StccSessionControl;

/* Input timing and the front end continue running across replay rewinds. */
typedef struct StccRunState {
    uint32_t update_count, start_counter;
    StccViewScale vehicle_scale;
    StccResultStage result_sequence;
    StccResultStatus result_sequence_status;
    uint32_t title_returned, special_player, input_delay;
    bool pause_allowed;
} StccRunState;

extern StccSessionControl stcc_session;
extern StccRunState stcc_run;

/* Playback is selected before the start and remains selected while running. */
static inline bool stcc_replaying(void) {
    return stcc_session.replay_mode == STCC_REPLAY_PLAYBACK ||
           stcc_session.replay_mode == STCC_REPLAY_PLAYING;
}

static inline bool stcc_replay_course_running(void) {
    return stcc_session.replay_mode == STCC_REPLAY_LIVE ||
           stcc_session.replay_mode == STCC_REPLAY_RECORDING ||
           stcc_session.replay_mode == STCC_REPLAY_PLAYING;
}

static inline unsigned stcc_local_player_index(unsigned player) {
    if (player >= 2)
        stcc_fatal("Local player index exceeds two slots");
    return player;
}

static inline unsigned stcc_course_index(unsigned course) {
    if (course >= 5)
        stcc_fatal("Course index exceeds five slots");
    return course;
}

void stcc_session_reset(void);
#endif
