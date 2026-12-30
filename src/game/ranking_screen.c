#include "car_variants.h"
#include "fixed_point.h"
#include "player_input.h"
#include "timer.h"
#include "menu.h"
#include "session_control.h"
#include "race_options.h"
#include "control_settings.h"
#include "sound_events.h"
#include "render.h"
#include "ranking_screen.h"
#include "challenge_code.h"
#include "replay_files.h"
#include <string.h>
#include "race_result.h"
#include "race_records.h"
#include "race_text.h"
#include "selection_assets.h"
#include "image_queue.h"
#include "replay.h"
#include "game_error.h"

/* The ranking sheet has fixed glyph sizes and two palettes for the
 * selected row and the rest of the standings. */
typedef struct RankGlyph {
    int16_t width, height;
} RankGlyph;

static const RankGlyph glyphs[67] = {
    {272, 40}, {288, 40}, {248, 40}, {272, 40}, {272, 40},  {56, 32},  {64, 32},  {56, 32},
    {48, 32},  {96, 32},  {64, 32},  {224, 24}, {224, 24},  {224, 24}, {224, 24}, {224, 24},
    {224, 24}, {224, 24}, {432, 40}, {360, 40}, {392, 40},  {408, 40}, {512, 40}, {560, 40},
    {8, 24},   {256, 48}, {184, 32}, {136, 32}, {184, 32},  {112, 32}, {152, 32}, {48, 24},
    {48, 24},  {16, 24},  {16, 24},  {48, 24},  {48, 24},   {72, 24},  {16, 24},  {16, 24},
    {48, 24},  {48, 24},  {72, 24},  {16, 24},  {640, 480}, {232, 72}, {232, 72}, {232, 72},
    {232, 72}, {232, 72}, {232, 72}, {232, 72}, {232, 72},  {232, 72}, {232, 72}, {96, 16},
    {16, 16},  {198, 16}, {16, 24},  {184, 32}, {184, 32},  {296, 32}, {296, 32}, {296, 32},
    {440, 40}, {232, 72}, {0, 0}};
static const uint8_t type_frames[12] = {0, 1, 2, 3, 3, 4, 0, 1, 2, 3, 5, 5};
static const uint8_t portraits[12] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 3, 9, 20};
static const uint8_t labels[12] = {0, 1, 2, 3, 4, 5, 0, 1, 2, 3, 6, 6};
static const uint8_t you[] = "..YOU..", out[] = "OUT OF RANK";
static const uint8_t press_enter[] = "   PRESS ENTER    ", press_start[] = "PRESS START BUTTON";

typedef enum RankingLayout {
    RANK_CHAMPIONSHIP,
    RANK_TRIAL,
    RANK_GRAND_PRIX,
    RANK_ALTERNATE,
    RANK_EXHIBITION,
    RANK_CHALLENGE
} RankingLayout;

typedef struct RankingScreen {
    RankingLayout layout;
    bool save_selected, recording_fits, replay_selected;
    unsigned prompt, width, vehicle;
    int scroll, scroll_step, max_scroll;
    uint8_t challenge[17];
    uint8_t dates[2][16];
} RankingScreen;

static RankingScreen screen;

void stcc_ranking_screen_reset(void) {
    screen = (RankingScreen){0};
    memcpy(screen.dates[0], "1998/02/14 00:00", 16);
    memcpy(screen.dates[1], "1998/04/01 09:00", 16);
}

static const RankGlyph *metric(uint32_t image) {
    if (image >= sizeof glyphs / sizeof *glyphs)
        stcc_fatal("Ranking image exceeds the sheet");
    return &glyphs[image];
}

static unsigned category(unsigned vehicle) {
    if (vehicle >= STCC_CAR_COUNT)
        stcc_fatal("Ranking vehicle exceeds the twelve categories");
    return vehicle;
}

typedef enum RowClip {
    FULL_ROW,
    UPPER_HALF,
    LOWER_HALF
} RowClip;

static void draw_glyph(uint32_t x, uint32_t y, uint32_t image, uint32_t frame, RowClip clip) {
    int32_t height = metric(image)->height;
    uint32_t source = (uint32_t)height * frame;
    if (clip != FULL_ROW) {
        height /= 2;
        if (clip == LOWER_HALF)
            source += (uint32_t)height;
    }
    stcc_queue_rows(stcc_i32(image), stcc_i32(x), stcc_i32(y), stcc_i32(source), height);
}

static void draw_text(uint32_t x, uint32_t y, uint32_t image, const uint8_t *text, RowClip clip) {
    uint32_t width = (uint32_t)metric(image)->width;
    for (; *text; ++text, x += width) {
        uint32_t frame;
        uint8_t ch = *text;
        if (ch >= '0' && ch <= '9')
            frame = ch - '0' + 27;
        else if (ch >= 'A' && ch <= 'Z')
            frame = ch - 'A' + 1;
        else if (ch == '.')
            frame = 37;
        else if (ch == '-')
            frame = 38;
        else
            continue;

        draw_glyph(x, y, image, frame, clip);
    }
}

static void draw_time(uint32_t x, uint32_t y, uint32_t packed, uint32_t image, RowClip clip) {
    const uint32_t frames[9] = {(packed >> 4) & 15,
                                (packed >> 8) & 15,
                                10,
                                (packed >> 12) & 15,
                                (packed >> 16) & 15,
                                11,
                                (packed >> 20) & 15,
                                (packed >> 24) & 15,
                                packed >> 28};
    int32_t width = metric(image)->width;
    for (unsigned i = 0; i < 9; ++i) {
        if (i || frames[i])
            draw_glyph(x, y, image, frames[i], clip);
        x += (uint32_t)((i == 2 || i == 5) ? width / 2 : width);
    }
}

static void draw_placeholder(uint32_t x, uint32_t y) {
    static const uint8_t two[] = "--", three[] = "---";
    draw_text(x, y, 33, two, FULL_ROW);
    x += 32;
    draw_glyph(x, y, 34, 10, FULL_ROW);
    x += 8;
    draw_text(x, y, 33, two, FULL_ROW);
    x += 32;
    draw_glyph(x, y, 34, 11, FULL_ROW);
    x += 8;
    draw_text(x, y, 33, three, FULL_ROW);
}

static void draw_row(uint32_t row, RowClip clip) {
    int scroll = screen.scroll;
    uint32_t rank = row + (uint32_t)(scroll / 32);
    uint32_t y = row * 30u - (uint32_t)(scroll % 32) * (clip != LOWER_HALF) + 256u;
    uint32_t palette = rank == stcc_result.standings.selected || rank == 10 ? 0 : 5,
             image = palette + 33, position = rank + 1, transmission, vehicle;
    uint8_t number[3] = {0, 0, 0};
    const uint8_t *name;
    uint8_t row_name[8] = {0};
    const StccResultRow *entry = NULL;
    if (rank == 10) {
        number[0] = '-';
        number[1] = '-';
        name = you;
        vehicle = screen.vehicle;
        transmission = stcc_session.selection[0].transmission;
    } else {
        if (rank >= 20) {
            stcc_fatal("ranking scroll exceeds result rows");
            return;
        }
        number[0] = (uint8_t)('0' + position / 10);
        if (number[0] == '0')
            number[0] = ' ';
        number[1] = (uint8_t)('0' + position % 10);
        entry = &stcc_result.standings.rows[rank];
        memcpy(row_name, entry->name, 7);
        name = row_name;
        vehicle = entry->vehicle;
        transmission = (uint32_t)stcc_i8(entry->transmission);
    }
    draw_text(40, y, image, number, clip);
    draw_text(104, y, image, name, clip);
    if (rank == 10)
        draw_text(240, y, image, out, clip);
    else
        draw_time(240, y, entry->packed_time, palette + 34, clip);
    vehicle = type_frames[category(vehicle)];
    image = transmission + palette + 35;
    draw_glyph(428, y, palette + 37, vehicle, clip);
    draw_glyph(548, y, image, 0, clip);
}

static void draw_date(void) {
    int february = stcc_options.game_mode == STCC_MODE_MIRROR_CHALLENGE;
    uint32_t x = 156;
    int32_t value = stcc_options.timezone;
    unsigned i;
    uint8_t ch;
    uint8_t *date = screen.dates[february ? 0 : 1];
    if (february) {
        if (value < 20) {
            date[9] = '3';
            value = stcc_i8((uint32_t)value + 4);
        } else
            value = stcc_i8((uint32_t)value - 20);
    } else if (value < 11) {
        date[9] = '1';
        date[6] = '3';
        date[8] = '3';
        value = stcc_i8((uint32_t)value + 13);
    } else
        value = stcc_i8((uint32_t)value - 11);
    date[11] = (uint32_t)(value / 10 + '0');
    date[12] = (uint32_t)(value % 10 + '0');
    for (i = 0; i < 16 && (ch = date[i]); ++i) {
        uint32_t frame = ch == ' ' ? 10 : ch == '/' ? 11 : ch == ':' ? 12 : (uint32_t)ch - '0';
        draw_glyph(x, 432, 56, frame, FULL_ROW);
        x += ch == '/' || ch == ':' ? 8 : 16;
    }
}

static bool draw_footer(void) {
    if ((stcc_menu.challenge_unlocked == 1 && stcc_menu.challenge_override != 0) ||
        stcc_session.result_phase == STCC_RANKING_REPLAY ||
        stcc_options.game_mode == STCC_MODE_REVERSE_CHALLENGE)
        return false;
    draw_glyph(32, 432, 55, 0, FULL_ROW);
    draw_glyph(192, 448, 57, 0, FULL_ROW);
    draw_date();
    return true;
}

static void advance_scroll(void) {
    screen.scroll += screen.scroll_step;
    if (screen.scroll % 32 == 0)
        screen.scroll_step = 0;
}

static RankingLayout ranking_layout(void) {
    switch (stcc_options.game_mode) {
    case STCC_MODE_CHAMPIONSHIP:
        return stcc_session.race_modifier ? RANK_ALTERNATE : RANK_CHAMPIONSHIP;
    case STCC_MODE_TIME_TRIAL:
        return RANK_TRIAL;
    case STCC_MODE_GRAND_PRIX:
        return RANK_GRAND_PRIX;
    case STCC_MODE_EXHIBITION:
        return RANK_EXHIBITION;
    default:
        return RANK_CHALLENGE;
    }
}

static bool can_replay(void) {
    return screen.recording_fits && !stcc_result_ui.replay_blocked;
}

static void begin(void) {
    unsigned car = stcc_session.selection[0].vehicle;
    screen.replay_selected = false;
    if (car == STCC_CAR_PROTO_ALT) {
        stcc_session.result_phase = STCC_RANKING_FINISH;
        return;
    }

    screen.layout = ranking_layout();
    screen.vehicle = (uint8_t)car;
    /* Portraits use the selected livery. The live result code uses the
     * reduced number that the original screen stored on entry. */
    if (stcc_i32(car) >= STCC_CAR_COUNT)
        stcc_session.selection[0].vehicle = STCC_CAR_PROTO_ALT;
    else if (stcc_i32(car) >= STCC_CAR_ALFA_ALT)
        stcc_session.selection[0].vehicle = car - STCC_CAR_ALFA_ALT;
    stcc_reset_sounds();
    stcc_load_rankings();

    stcc_result.standings.name_format &= 3;
    stcc_session.replay_mode = STCC_REPLAY_PLAYBACK;
    stcc_session.result_status = STCC_RESULT_IDLE;
    screen.save_selected = true;
    screen.challenge[0] = 0;
    screen.scroll_step = 0;

    /* Six rows on screen. An unranked driver has an extra YOU row. */
    unsigned selected = stcc_result.standings.selected;
    screen.max_scroll = (selected == UINT32_MAX ? 5 : 4) * 32;
    if (selected == UINT32_MAX || stcc_i32(selected) >= 7)
        screen.scroll = screen.max_scroll;
    else
        screen.scroll = stcc_i32(selected) < 3 ? 0 : (selected - 2) * 32;

    for (unsigned i = 0; i < 10; ++i) {
        StccResultRow *entry = &stcc_result.standings.rows[i];
        entry->course &= 7;
        entry->transmission &= 1;
        entry->vehicle &= 127;
        if (entry->vehicle >= STCC_CAR_COUNT)
            entry->vehicle = STCC_CAR_PROTO_ALT;
    }

    const StccReplay *recording = &stcc_recordings[STCC_MAIN_RECORDING];
    screen.recording_fits = recording->length < recording->capacity;
    stcc_set_presentation(true);
    stcc_hold_frame();
    stcc_session.result_status = STCC_RESULT_ACTIVE;
    if (can_replay() && !stcc_result_ui.replay_used) {
        stcc_session.result_phase = STCC_RANKING_REPLAY;
        screen.width = 296;
        screen.prompt = 62;
    } else {
        stcc_session.result_phase = STCC_RANKING_RETURN;
        screen.width = 184;
        screen.prompt = 59;
    }
}

static void draw_winning_code(void) {
    if (stcc_result.standings.selected != 0)
        return;

    bool championship = screen.layout == RANK_CHAMPIONSHIP &&
                        stcc_options.side == STCC_SIDE_ARCADE &&
                        !stcc_options.lap_setting[STCC_SIDE_ARCADE] &&
                        stcc_options.difficulty[STCC_SIDE_ARCADE] == 1;
    if (!championship && !stcc_is_challenge(stcc_options.game_mode))
        return;

    /* Keep the first displayed code through scrolling and replay prompts. */
    bool first = !screen.challenge[0];
    if (first) {
        const StccPlayerSelection *entry = &stcc_session.selection[0];
        StccRankRecord winner = {.time = stcc_session.finish_time,
                                 .flags = stcc_options.record_flags,
                                 .transmission = (uint8_t)entry->transmission,
                                 .vehicle = (uint8_t)entry->vehicle};
        memcpy(winner.name, stcc_result.name, sizeof winner.name);
        unsigned event = championship ? 0 : 1 + stcc_options.game_mode - STCC_MODE_MIRROR_CHALLENGE;
        stcc_encode_challenge(&winner, event, screen.challenge);
    }

    draw_text(360, 154, 43, screen.challenge, FULL_ROW);
    if (first)
        stcc_save_challenge(stcc_menu.calendar_mode, screen.challenge, stcc_menu.date_name[0] != 0);
}

static void draw_trial_times(void) {
    uint32_t packed;
    const StccRaceHud *hud = &stcc_race_stats.hud[0];
    draw_glyph(352, 154, (uint32_t)stcc_i8(stcc_options.trial_course), 0, FULL_ROW);
    draw_glyph(28, 216, 29, 0, FULL_ROW);
    draw_glyph(216, 296, 27, 0, FULL_ROW);
    draw_glyph(432, 248, 30, 0, FULL_ROW);
    draw_glyph(416, 328, 28, 0, FULL_ROW);
    for (unsigned row = 0; row < 5; ++row) {
        if (stcc_i32(row) < stcc_i32(hud->completed_laps))
            draw_time(28,
                      248 + row * 32,
                      hud->lap_times[row],
                      row == stcc_race_stats.best_lap && (stcc_run.update_count & 8) ? 58 : 39,
                      FULL_ROW);
        else
            draw_placeholder(28, 248 + row * 32);
    }
    packed = stcc_session.total_times[0];
    if (!packed)
        draw_placeholder(216, 328);
    else
        draw_time(216,
                  328,
                  stcc_pack_race_time(packed),
                  stcc_race_stats.total_record == 1 && (stcc_run.update_count & 8) ? 58 : 39,
                  FULL_ROW);

    packed = stcc_current_trial()->lap.time;
    draw_time(432,
              280,
              stcc_pack_race_time(packed),
              stcc_i32(stcc_race_stats.best_lap) >= 0 && (stcc_run.update_count & 8) ? 58 : 39,
              FULL_ROW);
    packed = stcc_current_trial()->ranks[0].time;
    draw_time(432,
              360,
              stcc_pack_race_time(packed),
              stcc_race_stats.total_record == 1 && (stcc_run.update_count & 8) ? 58 : 39,
              FULL_ROW);
}

static void draw_standings(void) {
    static const unsigned headings[] = {18, 20, 19, 21, 22, 23};
    unsigned vehicle = category(screen.vehicle);
    draw_glyph(0, 0, 44, 0, FULL_ROW);
    draw_glyph(16, 16, headings[screen.layout], 0, FULL_ROW);
    draw_glyph(384, 88, 25, 0, FULL_ROW);
    draw_glyph(48, 68, 45 + portraits[vehicle], 0, FULL_ROW);
    draw_glyph(28, 158, 11 + labels[vehicle], 0, FULL_ROW);
    draw_glyph(252, 158, stcc_session.selection[0].transmission + 31, 0, FULL_ROW);

    bool footer = false;
    if (screen.layout == RANK_TRIAL) {
        draw_trial_times();
    } else {
        draw_winning_code();
        if (screen.layout == RANK_CHALLENGE)
            footer = draw_footer();
        draw_glyph(32, 216, 5, 0, FULL_ROW);
        draw_glyph(128, 216, 6, 0, FULL_ROW);
        draw_glyph(284, 216, 7, 0, FULL_ROW);
        draw_glyph(436, 216, 8, 0, FULL_ROW);
        draw_glyph(520, 216, 9, 0, FULL_ROW);

        if (screen.scroll_step) {
            draw_row(0, LOWER_HALF);
            for (unsigned row = 1; row < 6; ++row)
                draw_row(row, FULL_ROW);
            draw_row(6, UPPER_HALF);
        } else
            for (unsigned row = 0; row < 6; ++row) {
                draw_row(row, FULL_ROW);
            }
    }
    if (can_replay()) {
        unsigned x = footer ? 432 : 320 - (screen.width >> 1);
        draw_glyph(x, 436, screen.prompt, 0, FULL_ROW);
    }
}

static void input_scroll(void) {
    if (screen.layout == RANK_TRIAL)
        return;

    uint16_t held = stcc_player_inputs[0].held;
    if (held & STCC_MENU_UP) {
        if (screen.scroll < screen.max_scroll)
            screen.scroll_step = 16;
    } else if ((held & STCC_MENU_DOWN) && screen.scroll > 0) {
        screen.scroll_step = -16;
    }
    advance_scroll();
}

static void update_prompt(bool saving) {
    const uint32_t tick = stcc_run.update_count;
    if (saving) {
        /* The save prompt cycles through the two lower frames or the
         * two upper frames of the same image sheet. */
        screen.prompt = screen.save_selected ? (tick & 8 ? 61 : 62) : (tick & 8 ? 63 : 62);
    } else if (can_replay()) {
        screen.prompt =
            tick & 8 ? (stcc_session.replay_mode == STCC_REPLAY_PLAYBACK ? 26 : 60) : 59;
    } else if ((tick & 24) < 16) {
        const uint8_t *message =
            stcc_controls.player[0].kind == STCC_SATURN_PAD ? press_start : press_enter;
        draw_text(176, 440, 43, message, FULL_ROW);
    }
}

static void choose_replay_option(bool saving, bool yes) {
    bool previous =
        saving ? screen.save_selected : stcc_session.replay_mode == STCC_REPLAY_PLAYBACK;
    if (previous != yes)
        stcc_trigger_sound(97);

    if (saving)
        screen.save_selected = yes;
    else
        stcc_session.replay_mode = yes ? STCC_REPLAY_PLAYBACK : STCC_REPLAY_OFF;
}

static void answer_replay_prompt(bool saving, bool confirm) {
    if (saving) {
        bool write = confirm && screen.save_selected;
        stcc_trigger_sound(write ? 99 : 98);
        if (write)
            stcc_save_replay();

        screen.width = 184;
        screen.prompt = 59;
        stcc_result_ui.replay_used = true;
        stcc_session.result_phase = STCC_RANKING_RETURN;
        return;
    }

    screen.replay_selected = confirm && stcc_session.replay_mode == STCC_REPLAY_PLAYBACK;
    stcc_trigger_sound(screen.replay_selected ? 99 : 98);
    if (screen.replay_selected)
        stcc_set_presentation(false);
    else
        stcc_session.replay_mode = STCC_REPLAY_OFF;
    stcc_session.result_phase = STCC_RANKING_FINISH;
}

static void update_standings(bool saving) {
    /* Draw the prompt selected on the preceding update. Scrolling consumes
     * two half-row steps before another choice can be accepted. */
    draw_standings();
    update_prompt(saving);
    if (screen.scroll_step) {
        advance_scroll();
        return;
    }

    uint16_t pressed = stcc_player_inputs[0].pressed;
    if (saving || can_replay()) {
        if (pressed & STCC_MENU_RIGHT)
            choose_replay_option(saving, false);
        else if (pressed & STCC_MENU_LEFT)
            choose_replay_option(saving, true);
        else if (pressed & (STCC_MENU_CONFIRM | STCC_MENU_CANCEL))
            answer_replay_prompt(saving, (pressed & STCC_MENU_CONFIRM) != 0);
    } else if (pressed & STCC_MENU_START) {
        stcc_session.replay_mode = STCC_REPLAY_OFF;
        stcc_trigger_sound(99);
        screen.replay_selected = false;
        stcc_session.result_phase = STCC_RANKING_FINISH;
    }
    input_scroll();
}

static void finish(void) {
    if (screen.replay_selected)
        stcc_session.phase = STCC_SESSION_BEGIN;
    else {
        stcc_session.phase = STCC_SESSION_EXIT_START;
        stcc_result_ui.replay_used = false;
    }
    stcc_session.result_status = STCC_RESULT_COMPLETE;
}

void stcc_update_ranking_screen(void) {
    switch (stcc_session.result_phase) {
    case STCC_RANKING_BEGIN:
        begin();
        break;
    case STCC_RANKING_REPLAY:
        update_standings(true);
        break;
    case STCC_RANKING_RETURN:
        update_standings(false);
        break;
    case STCC_RANKING_FINISH:
        finish();
        break;
    default:
        stcc_session.result_phase = STCC_RANKING_BEGIN;
        stcc_result_ui.replay_blocked = false;
        break;
    }

    stcc_run.update_count += 2;
    if (stcc_session.result_status == STCC_RESULT_COMPLETE)
        stcc_result_ui.replay_blocked = false;
}
