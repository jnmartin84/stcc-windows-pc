#include "car_variants.h"
#include "race_ranking.h"
#include "fixed_point.h"
#include "vehicle_body.h"
#include "course_configuration.h"
#include "track_objects.h"
#include "sound_events.h"
#include "image_queue.h"
#include "session_control.h"
#include "race_options.h"
#include "installation.h"
#include "game_settings.h"
#include "race_hud_draw.h"
#include "race_records.h"
#include "race_rules.h"
#include "race_progress.h"
#include "race_text.h"
#include "scene_frame.h"
#include "game_error.h"
#include <string.h>

/* The primary, trial, paired and attract screens use separate sprite sheets. */
#include "race_hud_metrics.inc"

typedef struct BestLapNotice {
    uint32_t best;
    unsigned ticks;
} BestLapNotice;

static struct {
    BestLapNotice notice[2];
    uint32_t row_image;
    uint32_t start_notice;
    uint32_t remembered_best, changed_lap;
    bool diagonal, endless, full_gauges;
} state;

static void reset_hud(uint32_t player);
static void draw_layout(void);
static void challenge_counter(void);
static void trial_difference(void);
static void countdown(void);
static void primary_frame(void);
static void trial_frame(void);

typedef struct HudSheet {
    const HudMetric *metrics;
    unsigned count;
} HudSheet;

static const HudSheet primary_sheet = {primary_metrics,
                                       sizeof primary_metrics / sizeof *primary_metrics};
static const HudSheet trial_sheet = {trial_metrics, sizeof trial_metrics / sizeof *trial_metrics};
static const HudSheet paired_sheet = {paired_metrics,
                                      sizeof paired_metrics / sizeof *paired_metrics};
static const HudSheet ranking_sheet = {
    attract_ranking_metrics, sizeof attract_ranking_metrics / sizeof *attract_ranking_metrics};
static const HudSheet *sheet;

void stcc_reset_hud(void) {
    memset(&state, 0, sizeof state);
    sheet = NULL;
}

static const HudMetric *sprite_size(unsigned image) {
    if (!sheet || image >= sheet->count)
        stcc_fatal("Sprite is outside the current HUD sheet");
    return &sheet->metrics[image];
}

void stcc_select_ranking_sheet(void) {
    sheet = &ranking_sheet;
}

void stcc_hud_sprite(int x, int y, unsigned image, int frame) {
    int32_t height = sprite_size(image)->frame_height[!stcc_japanese];
    stcc_queue_rows(image, x, y, frame * height, height);
}

/* Packed time starts with the hours digit in the low nibble. The HUD
 * displays the remaining minutes, seconds and thousandths in that order. */
int stcc_hud_clock(int x, int y, uint32_t packed, unsigned image, bool omit_leading_zero) {
    int width = sprite_size(image)->cell_width;
    bool narrow = !omit_leading_zero && (image == 12 || image == 13);
    bool tight = narrow && !stcc_session.paired_active;
    if (tight || (omit_leading_zero && image == 17 &&
                  (stcc_session.paired_active || stcc_session.scene == STCC_SCENE_TITLE)))
        width -= 4;

    if (!omit_leading_zero || ((packed >> 4) & 15))
        stcc_hud_sprite(x, y, image, (packed >> 4) & 15);
    x += width;
    stcc_hud_sprite(x, y, image, (packed >> 8) & 15);
    x += width;
    stcc_hud_sprite(x, y, image, 10);
    x += tight ? 6 : 8;

    stcc_hud_sprite(x, y, image, (packed >> 12) & 15);
    x += width;
    stcc_hud_sprite(x, y, image, (packed >> 16) & 15);
    x += width;
    stcc_hud_sprite(x, y, image, 11);
    x += narrow ? 9 : 12;

    for (unsigned shift = 20; shift <= 28; shift += 4) {
        stcc_hud_sprite(x, y, image, (packed >> shift) & 15);
        x += width;
    }
    return x;
}

static void draw_speed(int x, int y, unsigned width, unsigned image, int speed) {
    if (speed < 0)
        speed = 0;
    if (speed > 999)
        speed = 999;

    stcc_hud_sprite(x, y, image, speed / 100);
    stcc_hud_sprite(x + width, y, image, speed / 10 % 10);
    stcc_hud_sprite(x + 2 * width, y, image, speed % 10);
}

static unsigned tachometer_image(const StccRaceHud *hud) {
    int rpm = stcc_i32(hud->engine_rate) / 100;
    if (rpm < 0)
        rpm = 0;
    if (rpm > 119)
        rpm = 119;
    return rpm_images[rpm] + 42;
}

/* Diagonal split shifts the upper instruments and lower lap display
 * towards the center. Both players still use a 240-pixel-high viewport. */
typedef struct PairedLayout {
    int lap_x, instruments_x, top;
} PairedLayout;

static const PairedLayout *paired_layout(unsigned player) {
    static const PairedLayout horizontal[] = {{0, 0, 0}, {0, 0, 240}};
    static const PairedLayout diagonal[] = {{0, -172, 0}, {168, 0, 240}};
    return &(state.diagonal ? diagonal : horizontal)[stcc_local_player_index(player)];
}

static int paired_center_offset(unsigned player) {
    const PairedLayout *layout = paired_layout(player);
    return player ? layout->lap_x : layout->instruments_x;
}

static void draw_paired_times(unsigned player, const PairedLayout *layout, unsigned lap) {
    const StccRaceHud *hud = &stcc_race_stats.hud[player];
    uint32_t best = stcc_timing.minima[player];
    int x = layout->instruments_x + 504;
    int y = layout->top + 24;
    int current_x = layout->lap_x + 8;
    BestLapNotice *notice = &state.notice[player];

    if (notice->ticks) {
        uint32_t packed = stcc_pack_race_time(best);
        bool blink = (stcc_run.update_count & 15) >= 8;
        if (blink)
            stcc_hud_clock(current_x, y, packed, 0, false);
        if (--notice->ticks == 0 || blink)
            stcc_hud_clock(x, y, packed, 0, false);
    } else {
        stcc_hud_clock(current_x, y, hud->lap_times[lap], 0, false);
        if (best == STCC_NO_TIME) {
            static const unsigned digits[] = {13, 13, 10, 13, 13, 11, 13, 13, 13};
            for (int i = 0; i < 9; ++i)
                stcc_hud_sprite(x - 16 + i * 16, y, 0, digits[i]);
        } else {
            stcc_hud_clock(x, y, stcc_pack_race_time(best), 0, false);
        }
    }

    if (notice->best != best) {
        notice->best = best;
        /* The last tick always leaves the new best on screen. */
        notice->ticks = hud->completed_laps ? 121 : 0;
    }
}

static void draw_paired_split(unsigned player, const PairedLayout *layout) {
    uint32_t difference;
    unsigned remaining = stcc_take_split(player, &difference);
    if ((remaining & 15) < 8 || stcc_i32(difference) < 0)
        return;

    int x = paired_center_offset(player);
    int y = layout->top + (state.diagonal ? 44 : 16);
    stcc_hud_sprite(x + 224, y, 16, 13);
    stcc_hud_clock(x + 248, y, stcc_pack_race_time(difference), 16, false);
}

static void draw_paired_hud(unsigned player) {
    StccRaceHud *hud = &stcc_race_stats.hud[player];
    if (hud->phase == STCC_HUD_BEGIN) {
        sheet = &paired_sheet;
        reset_hud(player);
        stcc_timing.minima[player] = STCC_NO_TIME;
        state.notice[player] = (BestLapNotice){.best = STCC_NO_TIME};
        state.diagonal = stcc_scene.view_mode == STCC_LAYOUT_DIAGONAL;
        hud->phase = STCC_HUD_FIRST;
        return;
    }
    if (hud->phase == STCC_HUD_FIRST) {
        hud->phase = STCC_HUD_ACTIVE;
        return;
    }

    const PairedLayout *layout = paired_layout(player);
    int lap_x = layout->lap_x;
    int x = layout->instruments_x;
    int y = layout->top;
    unsigned lap = hud->completed_laps < hud->total_laps ? hud->completed_laps : hud->total_laps;
    if (lap >= 20)
        stcc_fatal("Paired HUD lap outside history");

    stcc_hud_sprite(lap_x + 8, y + 8, 2, 0);
    stcc_hud_sprite(x + 528, y + 8, 7, 0);
    stcc_hud_sprite(x + 560, y + 116, 3, hud->gear);
    stcc_hud_sprite(lap_x + 8, y + 178, 15, 0);
    stcc_hud_sprite(lap_x + 40, y + 198, 14, stcc_i8(stcc_options.course_variant));
    draw_paired_times(player, layout, lap);

    stcc_hud_sprite(x + 506, y + 156, tachometer_image(hud), 0);
    stcc_hud_sprite(x + 600, y + 214, 10, stcc_settings.speed_units);
    stcc_hud_sprite(x + 592, y + 116, 3, ((hud->gear_ticks + 1) & 7) + 1);
    stcc_hud_sprite(x + 568, y + 194, 9, 0);
    draw_speed(x + 552, y + 214, 16, 11, stcc_i32(hud->speed));

    stcc_hud_sprite(lap_x + 8, y + 198, 13, lap);
    draw_paired_split(player, layout);
}

/* Single-player and trial displays. */

static int countdown_position(const StccRaceHud *hud) {
    return hud->course ? 96 : 32;
}

static void reset_hud(uint32_t player) {
    StccRaceHud *h = &stcc_race_stats.hud[stcc_local_player_index(player)];
    h->speed = 0;
    h->engine_rate = 0;
    h->completed_laps = 0;
    memset(h->lap_times, 0, sizeof h->lap_times);
    stcc_timing.endless_laps = 0;
    if (stcc_i32(h->course) < 0)
        h->course = 0;
    else if (stcc_i32(h->course) > 7)
        h->course = 7;
    h->gear = h->gear & 1;
    if (stcc_i32(h->total_laps) > 19)
        h->total_laps = 19;
    state.remembered_best = h->best;
    state.row_image = h->course ? 13 : 11;
    state.changed_lap = UINT32_MAX;
    state.full_gauges = stcc_i32(stcc_session.selection[0].vehicle) < STCC_CAR_PROTO_ALT;
}

static void primary_initialize(void) {
    StccGameMode mode = stcc_options.game_mode;
    state.endless = mode == STCC_MODE_TIME_TRIAL && stcc_options.trial_variant == 1;
    if (mode == STCC_MODE_TIME_TRIAL || mode == STCC_MODE_RIVAL) {
        sheet = &trial_sheet;
        stcc_timing.minima[0] = STCC_NO_TIME;
        stcc_race_stats.hud[0].phase = STCC_HUD_FIRST_TRIAL;
    } else {
        sheet = &primary_sheet;
        stcc_race_stats.hud[0].phase = STCC_HUD_FIRST;
    }
    reset_hud(0);
}

static void draw_primary_hud(void) {
    StccRaceHud *hud = &stcc_race_stats.hud[0];
    switch (hud->phase) {
    case STCC_HUD_BEGIN:
        primary_initialize();
        break;
    case STCC_HUD_FIRST:
    case STCC_HUD_ACTIVE:
        primary_frame();
        hud->phase = stcc_session.motion_override ? STCC_HUD_RECOVERY_LABEL : STCC_HUD_ACTIVE;
        break;
    case STCC_HUD_RECOVERY_LABEL:
        stcc_hud_sprite(276, 80, 3, 0);
        stcc_draw_replay_status();
        hud->phase = STCC_HUD_RECOVERING;
        break;
    case STCC_HUD_RECOVERING:
        countdown();
        stcc_draw_replay_status();
        if (stcc_session.motion_override)
            stcc_hud_sprite(276, 80, 3, 0);
        else
            hud->phase = STCC_HUD_RETURN;
        break;
    case STCC_HUD_RETURN:
        hud->phase = STCC_HUD_FIRST;
        break;
    case STCC_HUD_FIRST_TRIAL:
    case STCC_HUD_TRIAL:
        trial_frame();
        hud->phase = STCC_HUD_TRIAL;
        break;
    }
}

void stcc_hud_large_time(int x, int y, uint32_t packed) {
    static const uint16_t dx[] = {0, 72, 144, 180, 252, 324, 376, 448, 520};
    const uint32_t digit[] = {packed >> 4 & 15,
                              packed >> 8 & 15,
                              10,
                              packed >> 12 & 15,
                              packed >> 16 & 15,
                              11,
                              packed >> 20 & 15,
                              packed >> 24 & 15,
                              packed >> 28};
    unsigned i;
    for (i = 0; i < 9; ++i)
        stcc_hud_sprite(x + dx[i], y, 11, digit[i]);
}

static void lap_label(uint32_t lap, uint32_t row, uint32_t selected) {
    uint32_t image = selected ? state.row_image : 12, second = 12;
    uint32_t tens = stcc_i32(lap) > 8 ? (uint32_t)(stcc_i32(lap + 1) / 10) : 12,
             ones = (uint32_t)(stcc_i32(lap + 1) % 10), y = 84u + row * 24;
    if (state.endless == 1) {
        tens = ones = 12;
        second = image;
    }
    stcc_hud_sprite(12, y, image, tens);
    stcc_hud_sprite(24, y, second, ones);
    stcc_hud_sprite(36, y, image, 12);
}

static void previous_laps(uint32_t shown, uint32_t current) {
    const StccRaceHud *h = &stcc_race_stats.hud[0];
    uint32_t row, lap;
    for (row = 0; stcc_i32(row) < stcc_i32(shown); ++row) {
        lap = stcc_i32(current) < 5 ? row : row - 4 + current;
        if (row + 1 == shown && stcc_i32(state.changed_lap) >= 0 &&
            (stcc_run.update_count & 15) < 8 && h->lap_times[shown] > state.remembered_best)
            continue;
        if (lap >= 20) {
            stcc_fatal("HUD previous lap outside history");
            return;
        }
        stcc_hud_clock(40, 84u + row * 24, h->lap_times[lap], state.row_image, false);
        lap_label(lap, row, 1);
    }
}

static void selected_lap(uint32_t row, uint32_t lap) {
    const StccRaceHud *h = &stcc_race_stats.hud[0];
    uint32_t blink = (stcc_run.update_count & 15) >= 8;
    if (lap >= 20) {
        stcc_fatal("HUD selected lap outside history");
        return;
    }
    lap_label(lap, row, blink);
    stcc_hud_clock(40, 84 + row * 24, h->lap_times[lap], blink ? state.row_image : 12, false);
}

static void laps(void) {
    const StccRaceHud *h = &stcc_race_stats.hud[0];
    uint32_t count = h->completed_laps, shown, end, row;
    if (!h->course)
        return;
    if (!state.endless && stcc_i32(count) > stcc_i32(h->total_laps))
        count = h->total_laps;
    if (stcc_i32(count) > 19)
        count = 19;
    shown = count;
    if (stcc_i32(count) > 4)
        shown = 4;
    else {
        end = stcc_i32(h->total_laps) > 4 ? 4 : h->total_laps;
        for (row = count + 1; stcc_i32(row) <= stcc_i32(end); ++row)
            lap_label(row, row, 1);
    }
    selected_lap(shown, count);
    previous_laps(shown, count);
}

void stcc_draw_replay_status(void) {
    int replay = stcc_replaying();
    if ((replay || stcc_session.selection[0].vehicle == STCC_CAR_PROTO_ALT) &&
        (stcc_run.update_count & 15) >= 8)
        stcc_hud_sprite(0, 424, replay ? 89 : 90, 0);
}

static void draw_layout(void) {
    StccGameMode mode = stcc_options.game_mode;
    if (mode == STCC_MODE_RIVAL) {
        stcc_hud_sprite(12, 60, 1, 0);
    } else if (mode == STCC_MODE_PYLON_CHALLENGE) {
        stcc_hud_sprite(484, 4, 0, 0);
    } else if (!stcc_race_stats.hud[0].course) {
        stcc_hud_sprite(484, 4, 0, 0);
        stcc_hud_sprite(276, 16, 3, 0);
    } else if (stcc_session.race_layout == STCC_RACE_LAYOUT_TRIAL) {
        if (!state.endless)
            stcc_hud_sprite(484, 64, 0, 0);
        stcc_hud_sprite(12, 60, 1, 0);
    } else {
        if (stcc_session.race_layout != STCC_RACE_LAYOUT_PAIRED)
            stcc_hud_sprite(484, 80, 0, 0);
        stcc_hud_sprite(12, 60, 1, 0);
        stcc_hud_sprite(556, 8, 2, 0);
        stcc_hud_sprite(276, 80, 3, 0);
    }
}

static void draw_gauges(const StccRaceHud *hud) {
    if (state.full_gauges)
        stcc_hud_sprite(456, 356, tachometer_image(hud), 0);
    stcc_hud_sprite(592, 448, 8, stcc_settings.speed_units);
    if (state.full_gauges)
        stcc_hud_sprite(592, 316, 7, ((hud->gear_ticks + 1) & 7) + 1);
    stcc_hud_sprite(state.full_gauges ? 560 : 528, 412, 5, 0);
}

static void challenge_counter(void) {
    int32_t score = stcc_i32(stcc_objects_remaining()), hundreds = score / 100,
            remainder = score % 100;
    uint32_t y = countdown_position(&stcc_race_stats.hud[0]);
    stcc_hud_sprite(272, y, 9, (uint32_t)hundreds);
    stcc_hud_sprite(304, y, 9, (uint32_t)(remainder / 10));
    stcc_hud_sprite(336, y, 9, (uint32_t)(remainder % 10));
}

static void trial_difference(void) {
    uint32_t difference, remaining = stcc_take_split(0, &difference);
    if ((remaining & 15) < 8)
        return;
    if (stcc_i32(difference) < 0)
        stcc_hud_sprite(200, 136, 34, 14);
    else if (difference)
        stcc_hud_sprite(200, 136, 34, 13);
    if (stcc_i32(difference) < 0)
        difference = 0u - difference;
    stcc_hud_clock(224, 136, stcc_pack_race_time(difference), 34, true);
}

static void countdown(void) {
    const StccRaceHud *h = &stcc_race_stats.hud[0];
    int32_t ticks = stcc_i32(h->countdown);
    uint32_t tens = 0, ones = 0, image, y;
    if (ticks >= 3000)
        tens = ones = 9;
    else if (ticks > 0) {
        tens = (uint32_t)((ticks / 30) / 10) & 15;
        ones = (uint32_t)((ticks / 30) % 10) & 15;
    }
    image = ticks < 180 ? 4 : 9;
    switch (ticks) {
    case 59:
    case 89:
    case 119:
    case 149:
    case 179:
        stcc_send_sound(71);
        break;
    }
    y = countdown_position(h);
    stcc_hud_sprite(288, y, image, tens);
    stcc_hud_sprite(320, y, image, ones);
}

static void lap_state(void) {
    StccRaceHud *hud = &stcc_race_stats.hud[0];
    if (stcc_i32(hud->completed_laps) > 19)
        hud->completed_laps = 19;
    if (state.remembered_best != hud->best) {
        unsigned count = state.endless ? stcc_timing.endless_laps : hud->completed_laps;
        state.changed_lap = count - 1;
        state.remembered_best = hud->best;
    }
    if (!hud->course)
        stcc_hud_large_time(32, 64, hud->lap_times[0]);
}

static void best_time(int x, int y, unsigned image) {
    const StccRaceHud *h = &stcc_race_stats.hud[0];
    uint32_t packed = h->best;
    if (state.remembered_best != packed) {
        state.remembered_best = packed;
        state.changed_lap = h->completed_laps - 1;
    }
    if (stcc_i32(state.changed_lap) < 0 || (stcc_run.update_count & 15) >= 8)
        stcc_hud_clock(x, y, packed, image, true);
    if (state.changed_lap != h->completed_laps - 1) {
        state.changed_lap = UINT32_MAX;
        stcc_hud_clock(x, y, h->best, image, true);
    }
}

static void time_status(uint32_t x, uint32_t y, uint32_t image) {
    uint32_t packed;
    unsigned i;
    static const uint8_t empty[] = {12, 12, 10, 12, 12, 11, 12, 12, 12};
    if (stcc_options.game_mode != STCC_MODE_RIVAL) {
        best_time(x, y, image);
        return;
    }
    packed = stcc_timing.minima[0];
    if (packed == STCC_NO_TIME) {
        for (i = 0; i < 9; ++i)
            stcc_hud_sprite(x + i * 16, y, image, empty[i]);
    } else
        stcc_hud_clock(x, y, stcc_pack_race_time(packed), image, true);
}

static void draw_instruments(StccRaceHud *hud, bool trial) {
    if (state.full_gauges)
        stcc_hud_sprite(560, 316, 7, hud->gear);

    laps();
    hud->position &= 7;
    draw_gauges(hud);

    if (!trial && hud->course && stcc_session.race_layout != STCC_RACE_LAYOUT_TRIAL)
        stcc_hud_sprite(484, 8, 14, hud->position);

    if (stcc_options.game_mode == STCC_MODE_PYLON_CHALLENGE)
        challenge_counter();
    else if (trial)
        trial_difference();
    else if (stcc_session.race_layout != STCC_RACE_LAYOUT_TRIAL)
        countdown();

    draw_speed(520, 432, 24, 10, stcc_i32(hud->speed));
    lap_state();
    stcc_draw_replay_status();
}

static void primary_frame(void) {
    StccRaceHud *h = &stcc_race_stats.hud[0];
    StccGameMode mode = stcc_options.game_mode;
    if (stcc_session.race_layout != STCC_RACE_LAYOUT_PAIRED)
        best_time(492, h->course ? 106 : 32, 91);
    draw_layout();
    if (!stcc_session.race_layout && mode != STCC_MODE_EXHIBITION &&
        mode != STCC_MODE_MIRROR_CHALLENGE && mode != STCC_MODE_REVERSE_CHALLENGE) {
        unsigned frame = h->course == 7 ? 4 : h->course;
        if (mode == STCC_MODE_PYLON_CHALLENGE) {
            frame = stcc_schedule.pylon_stage + 1;
            stcc_hud_sprite(8, 4, 6, frame);
        } else
            stcc_hud_sprite(8, 8, 6, frame);
    }
    draw_instruments(h, false);
}

static void trial_frame(void) {
    uint32_t packed;
    StccRaceHud *h = &stcc_race_stats.hud[0];

    if (stcc_options.game_mode != STCC_MODE_RIVAL && !state.endless &&
        stcc_session.race_layout != STCC_RACE_LAYOUT_PAIRED) {
        packed = stcc_current_trial()->ranks[0].time;
        stcc_hud_clock(492, 88, stcc_pack_race_time(packed), 91, true);
    }
    stcc_hud_sprite(484, 8, 14, 0);
    time_status(492, 32, 35);
    if (!state.endless) {
        stcc_hud_sprite(12, 8, 16, 0);
        stcc_hud_clock(32, 32, stcc_pack_race_time(stcc_race.cars[0].elapsed), 13, false);
    }
    draw_layout();
    draw_instruments(h, true);
}

static uint32_t gauge(uint32_t value, uint32_t scale) {
    return stcc_sar32(stcc_q16_mul(value, scale), 16);
}

static void race_hud_values(uint32_t player) {
    StccRaceHud *hud = &stcc_race_stats.hud[stcc_local_player_index(player)];
    const StccVehicleBody *vehicle = &stcc_grid.body[player];
    uint32_t speed, engine_rate;

    if (vehicle->role == STCC_BODY_PLAYER) {
        const StccVehiclePlayerBody *motion = &vehicle->motion.player;
        hud->gear = motion->engine.gear;
        hud->gear_ticks = motion->engine.duration;
        engine_rate = motion->engine.rate;
        speed = motion->forward_speed;
    } else if (vehicle->role == STCC_BODY_OPPONENT) {
        const StccVehicleOpponentBody *opponent = &vehicle->motion.opponent;
        hud->gear = opponent->hud.gear;
        hud->gear_ticks = opponent->hud.gear_ticks;
        engine_rate = opponent->hud.rate;
        speed = opponent->speed;
    } else {
        stcc_fatal("Race HUD has no player or special-car body");
    }

    hud->position = stcc_session.positions[player];
    hud->speed = gauge(speed, stcc_settings.speed_units == 1 ? 0x43ecad : 0x6c0000);
    hud->engine_rate = gauge(engine_rate, 0xe666);
    hud->completed_laps = stcc_race.cars[player].completed_laps;
    hud->total_laps = stcc_race.course.laps - 1;
    hud->countdown = gauge(stcc_session.race_ticks << 16, 0xeff0);
    stcc_set_hud_lap_time(
        player, hud->completed_laps, stcc_pack_race_time(stcc_race.cars[player].lap_time));
}

void stcc_update_race_hud(uint32_t player) {
    race_hud_values(player);
    if (stcc_session.paired_active)
        draw_paired_hud(player);
    else
        draw_primary_hud();
}

/* Preparation notice, 3-2-1 and GO. */

static void start_initialize(uint32_t player) {
    StccRaceStart *p = &stcc_session.race_start[stcc_local_player_index(player)];
    StccGameMode mode = stcc_options.game_mode;
    unsigned course = (mode == STCC_MODE_TIME_TRIAL ? stcc_extend8(stcc_options.trial_course)
                                                    : stcc_session.race_index) +
                      1;
    if (stcc_session.paired_active && mode == STCC_MODE_PAIRED)
        sheet = &paired_sheet;
    else if (mode == STCC_MODE_TIME_TRIAL || mode == STCC_MODE_RIVAL)
        sheet = &trial_sheet;
    else
        sheet = &primary_sheet;
    p->ticks = 119;
    p->status = STCC_START_WAITING;
    p->phase = STCC_BANNER_NOTICE;
    if (stcc_session.race_layout > STCC_RACE_LAYOUT_TRIAL || mode == STCC_MODE_RIVAL ||
        mode == STCC_MODE_REVERSE_CHALLENGE) {
        stcc_send_sound(66);
        p->status = STCC_START_COUNTING;
        p->phase = STCC_BANNER_LIGHTS;
        state.start_notice = 0;
    } else if (!course) {
        state.start_notice = stcc_japanese ? 1 : 2;
        p->ticks += 30;
    } else {
        state.start_notice = 0;
        p->ticks += course == 1 || course == 4 ? 120 : 60;
    }
    stcc_draw_replay_status();
    if (stcc_session.paired_active) {
        p->ticks = 119;
        p->status = STCC_START_COUNTING;
        p->phase = p->phase == STCC_BANNER_LIGHTS ? STCC_BANNER_GO : STCC_BANNER_LIGHTS;
    }
}

static void start_wait(uint32_t player) {
    static const int16_t positions[3][2] = {{24, 208}, {80, 208}, {108, 196}};
    static const uint8_t images[3] = {36, 35, 35};
    StccRaceStart *p = &stcc_session.race_start[stcc_local_player_index(player)];
    stcc_draw_replay_status();
    if (stcc_options.game_mode != STCC_MODE_PYLON_CHALLENGE && (stcc_run.update_count & 31) < 16) {
        unsigned i = state.start_notice;
        if (i >= 3) {
            stcc_fatal("Race start notice outside three images");
            return;
        }
        stcc_hud_sprite((uint32_t)positions[i][0], (uint32_t)positions[i][1], images[i], 0);
    }
    --p->ticks;
    if (p->ticks == 119) {
        stcc_send_sound(66);
        p->status = STCC_START_COUNTING;
        p->phase = STCC_BANNER_LIGHTS;
    }
}

void stcc_draw_wrong_way(unsigned player) {
    if (stcc_session.paired_active) {
        uint32_t x = paired_center_offset(player) + (stcc_japanese ? 260 : 228);
        uint32_t y = player * 240 + (state.diagonal ? 40 : 32);
        stcc_hud_sprite(x, y, 8, 0);
    } else {
        stcc_hud_sprite(stcc_japanese ? 224 : 180, stcc_japanese ? 136 : 132, 39, 0);
    }
}

static void start_countdown(uint32_t player) {
    StccRaceStart *p = &stcc_session.race_start[stcc_local_player_index(player)];
    uint32_t x, y, image, digit;
    stcc_draw_replay_status();
    if (stcc_session.paired_active) {
        image = 4;
        x = paired_center_offset(player) + 280;
        y = player == 1 ? 344 : 104;
    } else {
        image = 37;
        x = 260;
        y = 224;
    }
    digit = p->ticks / 30;
    if (stcc_options.game_mode != STCC_MODE_RIVAL || player != 1)
        stcc_hud_sprite(x, y, image, digit - 1);
    --p->ticks;
    if (p->ticks == 89 || p->ticks == 59)
        stcc_send_sound(66);
    if (p->ticks <= 29) {
        stcc_send_sound(79);
        p->status = STCC_START_GREEN;
        p->phase = STCC_BANNER_GO;
    }
}

static void start_complete(uint32_t player) {
    StccRaceStart *p = &stcc_session.race_start[stcc_local_player_index(player)];
    uint32_t peer, y, image;
    stcc_draw_replay_status();
    peer = stcc_session.paired_active;
    image = peer ? 12 : 38;
    y = peer ? (player == 1 ? 344 : 104) : 224;
    if ((stcc_options.game_mode != STCC_MODE_RIVAL || player != 1) &&
        (stcc_run.update_count & 15) < 8)
        stcc_hud_sprite(peer ? paired_center_offset(player) + 200 : 188, y, image, 0);
    --p->ticks;
    if (stcc_i32(p->ticks) < 0) {
        p->ticks = 0;
        p->status = STCC_START_DONE;
        p->phase = STCC_BANNER_END;
    }
}

void stcc_update_start_banner(unsigned player) {
    StccRaceStart *p = &stcc_session.race_start[stcc_local_player_index(player)];
    switch (p->phase) {
    case STCC_BANNER_BEGIN:
        start_initialize(player);
        break;
    case STCC_BANNER_NOTICE:
        start_wait(player);
        break;
    case STCC_BANNER_LIGHTS:
        start_countdown(player);
        break;
    case STCC_BANNER_GO:
        start_complete(player);
        break;
    case STCC_BANNER_END:
        break;
    }
}
