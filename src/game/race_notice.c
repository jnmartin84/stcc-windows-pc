#include "fixed_point.h"
#include "session_control.h"
#include "sky.h"
#include "timer.h"
#include "sound_events.h"
#include "race_hud_draw.h"
#include "race_notice.h"
#include "game_error.h"
#include "effect_types.h"
#include <string.h>

static struct {
    bool wrong_way[2], time_bonus;
    unsigned wrong_way_ticks[2], bonus_ticks;
} notice;

void stcc_clear_race_notices(void) {
    memset(&notice, 0, sizeof notice);
}

void stcc_show_time_bonus(void) {
    notice.time_bonus = true;
}

void stcc_warn_wrong_way(unsigned player) {
    notice.wrong_way[stcc_local_player_index(player)] = true;
}

static bool flash_visible(void) {
    return (stcc_run.update_count & 63u) > 8;
}

void stcc_update_race_notices(unsigned player) {
    unsigned local = stcc_local_player_index(player);
    if (!stcc_session.paired_active && notice.time_bonus) {
        notice.time_bonus = false;
        notice.bonus_ticks = 90;
    }

    if (notice.wrong_way[local])
        ++notice.wrong_way_ticks[local];
    else
        notice.wrong_way_ticks[local] = 0;
    notice.wrong_way[local] = false;

    if (notice.wrong_way_ticks[local] > 60) {
        notice.bonus_ticks = 0;
        if (flash_visible())
            stcc_draw_wrong_way(local);
    } else if (notice.bonus_ticks && --notice.bonus_ticks && flash_visible()) {
        stcc_hud_sprite(160, 136, 40, 0);
    }
}

static Countdown *schedule(void (*step)(Countdown *)) {
    EffectData *data = stcc_effect_add(EFFECT_COUNTDOWN);
    if (!data)
        stcc_fatal("Countdown effect pool exhausted");
    data->countdown.step = step;
    return &data->countdown;
}

static void final_lap(Countdown *node) {
    if (!node->ticks) {
        node->step = NULL;
        return;
    }

    if (!stcc_session.paired_active && flash_visible())
        stcc_hud_sprite(200, 288, 41, 0);
    --node->ticks;
}

static void begin_final_lap(Countdown *node) {
    node->ticks = 45;
    node->step = final_lap;
}

void stcc_show_final_lap(void) {
    if (!stcc_session.championship_ending)
        schedule(begin_final_lap);
}

static void step_lights(Countdown *node) {
    stcc_update_start_banner(node->player);
    StccStartSignal signal = stcc_session.race_start[node->player].status;
    if (stcc_session.race_index == 2 && signal < STCC_START_GREEN)
        ++stcc_run.start_counter;
    if (signal == STCC_START_DONE)
        node->step = NULL;
}

static void step_silent_start(Countdown *node) {
    if (stcc_i32(--stcc_run.start_counter) < 0) {
        stcc_session.race_start[node->player].status = STCC_START_GREEN;
        node->step = NULL;
    }
}

void stcc_begin_start_lights(unsigned player) {
    bool silent = stcc_session.championship_ending;
    Countdown *node = schedule(silent ? step_silent_start : step_lights);
    node->player = stcc_local_player_index(player);

    stcc_black_backdrop(0);
    stcc_hold_frame();
    stcc_session.race_start[player].phase = STCC_BANNER_BEGIN;
    if (silent)
        return;

    if (stcc_session.race_index == 2)
        stcc_run.start_counter = 0;
    stcc_update_start_banner(player);
}

static void delayed_sound(Countdown *node) {
    if (node->ticks) {
        --node->ticks;
        return;
    }

    stcc_trigger_sound(node->sound);
    node->step = NULL;
}

/* The sound plays on the update after sixteen silent ticks. */
void stcc_schedule_race_sound(uint32_t event) {
    Countdown *node = schedule(delayed_sound);
    node->ticks = 16;
    node->sound = event;
}
