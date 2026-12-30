#include "result_panel.h"
#include "fixed_point.h"
#include "game_error.h"
#include "image_queue.h"
#include "images.h"
#include "installation.h"
#include "race_hud_draw.h"
#include "race_options.h"
#include "race_text.h"
#include "session_control.h"

static bool uses_result_message(void) {
    StccGameMode mode = stcc_options.game_mode;
    return stcc_session.race_layout || mode == STCC_MODE_EXHIBITION ||
           mode == STCC_MODE_MIRROR_CHALLENGE || mode == STCC_MODE_REVERSE_CHALLENGE;
}

static void begin_panel(StccPanelKind kind) {
    stcc_session.result_panel = (StccRaceResultPanel){.kind = kind,
                                                      .phase = STCC_PANEL_DELAY,
                                                      .ticks = 3,
                                                      .position = stcc_session.positions[0] & 7};
}

void stcc_begin_timeout_panel(void) {
    stcc_session.player_status[0] = STCC_DRIVER_FINISHING;
    begin_panel(uses_result_message() ? STCC_PANEL_MESSAGE : STCC_PANEL_TIMEOUT);
}

void stcc_begin_result_message(void) {
    begin_panel(STCC_PANEL_MESSAGE);
}

void stcc_collect_course_times(void) {
    if (uses_result_message()) {
        stcc_begin_result_message();
        return;
    }

    begin_panel(STCC_PANEL_TIMES);
    StccRaceResultPanel *panel = &stcc_session.result_panel;
    panel->courses = stcc_session.race_index;
    if (panel->courses > 3)
        stcc_fatal("Too many courses for the race result panel");

    for (unsigned i = 0; i < panel->courses; ++i)
        panel->times[i] = stcc_pack_race_time(stcc_session.course_times[i]);
    panel->total = stcc_pack_race_time(stcc_session.total_times[0]);
}

static void draw_heading(const StccRaceResultPanel *panel, bool moving) {
    int y = panel->offset;
    if (stcc_options.game_mode == STCC_MODE_PYLON_CHALLENGE && (moving || panel->courses == 3)) {
        stcc_hud_sprite(124, y + 80, 15, 0);
    } else if (panel->courses == 3) {
        if (panel->position == 0) {
            stcc_hud_sprite(56, y + 44, 16, 0);
            stcc_hud_sprite(124, y + 4, 15, 0);
        } else {
            stcc_hud_sprite(192, y + 8, 17, 0);
            stcc_hud_sprite(200, y + 28, 18, panel->position - 1);
        }
    } else {
        stcc_hud_sprite(140, y + (panel->kind == STCC_PANEL_MESSAGE ? 208 : 80), 19, 0);
    }
}

static void draw_timeout(void) {
    stcc_hud_sprite(140, 80, 19, 0);
    if (stcc_japanese) {
        stcc_hud_sprite(160, 256, 20, 0);
        stcc_hud_sprite(160, 336, 21, 0);
    } else {
        stcc_hud_sprite(104, 302, 20, 0);
    }
}

static void draw_placeholder(int y) {
    for (int x = 356; x < 356 + 3 * 64; x += 64) {
        stcc_hud_sprite(x, y, 24, 12);
        stcc_hud_sprite(x + 24, y, 24, 12);
        stcc_hud_sprite(x + 48, y, 24, 13);
    }
}

static void draw_panel(const StccRaceResultPanel *panel, bool total) {
    if (panel->kind == STCC_PANEL_TIMEOUT) {
        draw_timeout();
        return;
    }

    draw_heading(panel, false);
    if (panel->kind == STCC_PANEL_MESSAGE)
        return;

    stcc_hud_sprite(84, 168, 22, 0);
    for (unsigned row = 0; row < panel->rows; ++row) {
        int y = 220 + row * 48;
        stcc_hud_sprite(84, y + 4, 23, row);
        if (row < panel->courses)
            stcc_hud_clock(356, y, panel->times[row], 24, false);
        else if (row == panel->courses)
            stcc_hud_sprite(356, y, 25, 0);
        else
            draw_placeholder(y);
    }

    if (total) {
        stcc_hud_sprite(84, 368, 26, 0);
        if (panel->courses == 3)
            stcc_hud_clock(356, 368, panel->total, 24, false);
        else
            stcc_hud_sprite(356, 374, 25, 0);
    }
}

void stcc_update_result_panel(void) {
    if (stcc_session.paired_active)
        return;

    StccRaceResultPanel *panel = &stcc_session.result_panel;
    switch (panel->phase) {
    case STCC_PANEL_DELAY:
        if (--panel->ticks == 0) {
            panel->offset = panel->courses == 3 ? 56 : 48;
            panel->phase = STCC_PANEL_SLIDE;
        }
        break;

    case STCC_PANEL_SLIDE:
        draw_heading(panel, true);
        if (panel->offset)
            panel->offset -= 4;
        else
            panel->phase = STCC_PANEL_HEADING;
        break;

    case STCC_PANEL_HEADING:
        draw_panel(panel, false);
        panel->ticks = 30;
        panel->phase = STCC_PANEL_REVEAL;
        break;

    case STCC_PANEL_REVEAL:
        panel->ticks -= 2;
        if (panel->ticks < 0) {
            if (panel->kind == STCC_PANEL_TIMES && ++panel->rows < 3) {
                panel->ticks = 30;
            } else {
                panel->ticks = panel->kind == STCC_PANEL_TIMEOUT ? 90 : 180;
                panel->phase = STCC_PANEL_HOLD;
            }
        }
        draw_panel(panel, false);
        break;

    case STCC_PANEL_HOLD:
        panel->ticks -= 2;
        if (panel->ticks > 0)
            draw_panel(panel, panel->ticks < 150);
        else
            panel->phase = STCC_PANEL_DONE;
        break;

    case STCC_PANEL_DONE:
        break;
    }
}

void stcc_show_race_result(unsigned player, uint32_t time, uint32_t choice) {
    StccPlayerResult *result = &stcc_session.player_results[stcc_local_player_index(player)];
    *result = (StccPlayerResult){.phase = STCC_FINISH_DELAY,
                                 .ticks = 3,
                                 .time = stcc_pack_race_time(time),
                                 .selection = choice,
                                 .position = stcc_session.positions[player] & 7};

    stcc_session.player_status[player] = STCC_DRIVER_FINISHING;
}

void stcc_show_pylon_result(unsigned stage, uint32_t elapsed, uint32_t penalty) {
    stcc_show_race_result(0, stcc_session.total_times[0], stage);

    StccPlayerResult *result = &stcc_session.player_results[0];
    result->pylon.elapsed = stcc_pack_race_time(elapsed);
    result->pylon.penalty = stcc_pack_race_time(stcc_abs32(penalty));
    result->pylon.adjusted = stcc_pack_race_time(elapsed + penalty);
    result->pylon.bonus = stcc_i32(penalty) < 0;
}

static void draw_pylon_finish(const StccPlayerResult *result) {
    stcc_hud_sprite(160, 104, 28, 0);
    stcc_hud_sprite(152, 320, 29, 0);
    stcc_hud_clock(308, 320, result->time, 24, false);
    stcc_hud_clock(356, 200, result->pylon.elapsed, 12, false);
    if (result->pylon.bonus)
        stcc_hud_sprite(340, 240, 13, 13);
    stcc_hud_clock(356, 240, result->pylon.penalty, 13, false);

    stcc_hud_sprite(152, 292, 1, 0);
    stcc_hud_clock(356, 292, result->pylon.adjusted, 13, false);
    stcc_hud_sprite(136, 200, 30, 0);
    stcc_hud_sprite(284, 240, 31, result->selection & 7);
}

static void draw_finish(const StccPlayerResult *result) {
    StccRaceLayout layout = stcc_session.race_layout;
    StccGameMode mode = stcc_options.game_mode;
    bool simple = layout == STCC_RACE_LAYOUT_GRAND_PRIX || mode == STCC_MODE_EXHIBITION ||
                  mode == STCC_MODE_MIRROR_CHALLENGE || mode == STCC_MODE_REVERSE_CHALLENGE;
    unsigned course = result->selection & 7;

    stcc_hud_sprite(160, 104, 28, 0);
    if (layout == STCC_RACE_LAYOUT_TRIAL) {
        stcc_hud_sprite(152, 208, 29, 0);
        stcc_hud_clock(308, 208, result->time, 24, false);
        return;
    }

    stcc_hud_sprite(152, 292, 29, 0);
    if (course == 6) {
        if (layout != STCC_RACE_LAYOUT_GRAND_PRIX)
            stcc_hud_sprite(136, 200, 32, 0);
    } else if (!simple) {
        stcc_hud_sprite(136, 200, 30, 0);
        stcc_hud_sprite(284, 240, 31, course);
    }
    stcc_hud_sprite(simple ? 240 : 340, 216, 33, result->position);
    stcc_hud_clock(308, 292, result->time, 24, false);
}

static void show_finish(StccPlayerResult *result, unsigned player) {
    StccGameMode mode = stcc_options.game_mode;
    if (stcc_session.paired_active) {
        result->pair_image = stcc_session.pair_winner == player + 1 ? 5 : 6;
        result->ticks = 120;
        result->phase = STCC_FINISH_PAIR;
        return;
    }

    /* A regular finish remains visible until the race step changes. Only
     * qualifying and rival mode advance to the timed hold on their own. */
    if (mode == STCC_MODE_RIVAL) {
        stcc_hud_sprite(144, 208, 20 + (stcc_session.pair_winner != 1), 0);
    } else if (mode == STCC_MODE_PYLON_CHALLENGE) {
        draw_pylon_finish(result);
        return;
    } else if (result->selection == UINT32_MAX && mode != STCC_MODE_REVERSE_CHALLENGE) {
        stcc_hud_sprite(stcc_japanese ? 160 : 120, stcc_japanese ? 120 : 128, 27, 0);
        stcc_hud_large_time(32, 224, result->time);
    } else {
        draw_finish(result);
        return;
    }

    if (--result->ticks < 0) {
        result->phase = STCC_FINISH_HOLD;
        result->ticks = 60;
    }
}

void stcc_update_player_result(unsigned player) {
    StccPlayerResult *result = &stcc_session.player_results[stcc_local_player_index(player)];
    switch (result->phase) {
    case STCC_FINISH_DELAY:
        if (--result->ticks == 0) {
            result->ticks = stcc_options.game_mode == STCC_MODE_RIVAL ? 180 : 60;
            result->phase = STCC_FINISH_DISPLAY;
        }
        break;

    case STCC_FINISH_DISPLAY:
        show_finish(result, player);
        break;

    case STCC_FINISH_PAIR:
        stcc_hud_sprite(192, 87, stcc_session.player_results[0].pair_image, 0);
        stcc_hud_sprite(192, 327, stcc_session.player_results[1].pair_image, 0);
        if (--result->ticks < 0) {
            stcc_release_images(0, 86);
            stcc_reset_sprites();
            result->phase = STCC_FINISH_HOLD;
        }
        break;

    case STCC_FINISH_HOLD:
        stcc_draw_replay_status();
        if (--result->ticks <= 0) {
            result->phase = STCC_FINISH_DONE;
        } else if (result->selection == UINT32_MAX) {
            stcc_hud_sprite(0, 136, 34, 0);
            stcc_hud_large_time(32, 168, result->time);
        }
        break;

    case STCC_FINISH_DONE:
        stcc_draw_replay_status();
        break;
    }
}
