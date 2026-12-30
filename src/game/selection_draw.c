#include "car_variants.h"
#include "selection_draw.h"
#include "car_selection.h"
#include "devices.h"
#include "display.h"
#include "fixed_point.h"
#include "game_error.h"
#include "image_queue.h"
#include "race_options.h"
#include "race_records.h"
#include "race_rules.h"
#include "race_text.h"
#include "session_control.h"
#include <stdbool.h>

/* Selection and paired results use the same image sheets. */

static void option_region(int item, int x, int y, int frame) {
    stcc_queue_rows(item, x, y, stcc_i32((uint32_t)frame * 24u), 24);
}

static void option_heading(bool time_trial) {
    unsigned divider = stcc_display_format().pixel_bytes == 2 ? 52 : 118;
    stcc_queue_image(time_trial ? 27 : 57, 0, time_trial ? 0 : 18);
    stcc_queue_image(divider, 0, time_trial ? 92 : 128);
    if (time_trial)
        stcc_queue_image(divider, 0, 148);
}

static void course_arrows(bool time_trial) {
    bool selected = stcc_selection.rows[0] == STCC_PICK_COURSE ||
                    (!time_trial && stcc_selection.rows[1] == STCC_PICK_COURSE);
    unsigned blink = selected && stcc_run.update_count % 20u < 10;
    stcc_queue_image(104 + blink, 160, 280);
    stcc_queue_image(102 + blink, 452, 280);
}

static void option_car_badge(unsigned player, uint32_t car, bool time_trial) {
    static const uint8_t car_images[10][2] = {
        {62, 4}, {64, 5}, {68, 8}, {69, 10}, {61, 4}, {63, 5}, {67, 8}, {58, 9}, {59, 9}, {60, 9}};
    static const int badge_x[2] = {20, 336}, name_x[2] = {87, 408}, car_x[2] = {49, 358};
    int offset = time_trial ? 154 : 0;
    stcc_queue_image(player == 1 && (car == 8 || car == 9) ? 44 : (int)player + 42,
                     badge_x[player] + offset,
                     96);
    stcc_queue_image(car_images[car][1], name_x[player] + offset, 100);
    stcc_queue_image(car_images[car][0], car_x[player] + offset, 130);
}

static void option_car(unsigned player) {
    StccGameMode mode = stcc_options.game_mode;
    bool time_trial = mode == STCC_MODE_TIME_TRIAL;
    int offset = time_trial ? 154 : 0;
    unsigned car = stcc_session.selection[player].vehicle;
    if (stcc_selection.special[player])
        car = player == 0 && stcc_selection.alternate[0] ? 8 : 7;
    else if (car < 3 && stcc_selection.alternate[player])
        car += 4;
    if (player == 1 && stcc_selection.pair_mode == STCC_PAIR_RIVAL)
        car += stcc_session.rival_is_own ? 1 : 2;
    if (car >= 10)
        stcc_fatal("Selection car badge outside recovered table");
    option_car_badge(player, car, time_trial);
    if ((mode != STCC_MODE_RIVAL || player == 0) && stcc_selection.rows[player] == STCC_PICK_CAR) {
        bool arrow = time_trial ? stcc_selection.trial_arrow : stcc_run.update_count % 20u < 10;
        stcc_queue_image((int)arrow + 104, 20 + offset + 308 * (int)player, 162);
        stcc_queue_image((int)arrow + 102, 284 + offset + 308 * (int)player, 162);
    }
}

static void option_transmission(unsigned player, bool time_trial) {
    static const int positions[3][2] = {{48, 248}, {480, 248}, {249, 199}};
    if (!time_trial && stcc_selection.pair_mode == STCC_PAIR_RIVAL && player == 1)
        return;
    if (stcc_selection.special[player] && stcc_selection.alternate[player])
        return;

    const int *at = positions[time_trial ? 2 : player];
    StccOptionRow row = stcc_selection.rows[player];
    bool highlight =
        row >= STCC_PICK_COURSE || (row >= STCC_PICK_SETUP && stcc_run.update_count % 40u < 20);
    bool second = (stcc_session.selection[player].transmission & 1) != 0;
    stcc_queue_image(highlight && !second ? 0 : 1, at[0], at[1]);
    stcc_queue_image(highlight && second ? 2 : 3, at[0] + 56, at[1]);
}

static void option_tuning(unsigned player, int x, int y) {
    bool blink = stcc_run.update_count % 40u < 20;
    if (stcc_selection.setup_prompt[player] == STCC_SETUP_OFFER) {
        stcc_queue_image(25 + (blink && stcc_selection.saved_choice[player] == 0), x, y);
        stcc_queue_image(28 + (blink && stcc_selection.saved_choice[player] != 0), x + 88, y);
    } else if (stcc_selection.setup_prompt[player] == STCC_SETUP_CHOOSE) {
        for (unsigned i = 0; i < STCC_GARAGE_SLOTS; ++i) {
            if (!stcc_selection.garage[player].available[i])
                continue;
            stcc_queue_image(11 + 2 * (int)i +
                                 ((int)i == stcc_i8(stcc_session.saved_selection[player]) &&
                                  (stcc_selection.rows[player] > STCC_PICK_GEARBOX || blink)),
                             x,
                             y);
            x += 44;
        }
    }
}

static void option_hint(unsigned player, bool time_trial) {
    if (!stcc_selection.allow_special || stcc_selection.special[player] ||
        stcc_selection.rows[player] != STCC_PICK_CAR)
        return;

    int x = time_trial ? 96 : 64 + 400 * (int)player;
    int y = time_trial ? 182 : 208;
    stcc_queue_image(stcc_player_device(0) == STCC_DEVICE_SATURN_PAD ? 117 : 109, x, y);
}

static void option_course(void) {
    bool time_trial = stcc_options.game_mode == STCC_MODE_TIME_TRIAL;
    int course = stcc_i8(time_trial ? stcc_options.trial_course : stcc_options.course);
    stcc_queue_image(course + 47, 203, time_trial ? 238 : 232);
    stcc_queue_image((stcc_selection.rows[0] != STCC_PICK_COURSE) + 96,
                     time_trial ? 183 : 160,
                     time_trial ? 366 : 372);
    stcc_queue_image(24, time_trial ? 499 : 478, time_trial ? 335 : 341);
    stcc_queue_image(23, time_trial ? 312 : 290, time_trial ? 366 : 372);
    option_region(80, time_trial ? 307 : 285, time_trial ? 366 : 372, course);
    if (stcc_selection.rows[0] == STCC_PICK_COURSE || stcc_selection.rows[1] == STCC_PICK_COURSE)
        course_arrows(time_trial);
}

static void option_laps(bool time_trial) {
    int selected = stcc_i8(time_trial ? stcc_options.trial_variant : stcc_options.course_variant);
    int y = time_trial ? 398 : 396;
    stcc_queue_image(
        (stcc_selection.rows[0] != STCC_PICK_VARIANT) + 100, time_trial ? 213 : 194, y);

    for (int index = 0; index < 2; ++index) {
        int inactive = index != selected;
        if (time_trial && index == 1) {
            stcc_queue_image(19 + inactive, 418, y);
        } else {
            int x = time_trial ? 312 : index ? 412 : 298;
            int laps = time_trial || index ? 5 : 3;
            option_region(70 + inactive, x, y, laps);
            stcc_queue_image(82 + inactive, x + 16, y);
        }
    }
}

static void option_handicap(void) {
    int value = stcc_i8(stcc_options.handicap), magnitude = value < 0 ? -value : value;
    stcc_queue_image((stcc_selection.rows[0] != STCC_PICK_HANDICAP) + 98, 72, 444);
    stcc_queue_image(72, 296, 444);
    stcc_queue_image(value < 0 ? 84 : 90, 358, 444);
    option_region(70, 374, 444, magnitude / 10);
    option_region(70, 390, 444, magnitude % 10);
    stcc_queue_image(92, 406, 444);
    if (value < 0)
        stcc_queue_image(104, 326, 444);
    if (value > 0)
        stcc_queue_image(102, 462, 444);
}

static void option_ready(void) {
    if ((stcc_selection.rows[0] >= STCC_PICK_COURSE ||
         stcc_selection.rows[1] >= STCC_PICK_COURSE) &&
        stcc_run.update_count % 40u < 20)
        stcc_queue_image(56, 230, 282);
}

void stcc_draw_choice_sheet(bool time_trial) {
    if (time_trial) {
        /* On the load tick the badge is also drawn underneath the heading
         * using the last blink state, before normal animation resumes. */
        if (stcc_selection.step == STCC_SELECT_LOAD)
            option_car(0);
        stcc_selection.trial_arrow =
            stcc_selection.rows[0] == STCC_PICK_CAR && stcc_run.update_count % 20u < 10;
    }
    option_heading(time_trial);
    for (unsigned player = 0; player < (time_trial ? 1u : 2u); ++player) {
        option_car(player);
        option_transmission(player, time_trial);
        option_tuning(player, time_trial ? 60 : 22 + 432 * (int)player, time_trial ? 256 : 215);
        option_hint(player, time_trial);
    }
    option_course();
    option_laps(time_trial);

    bool inactive = stcc_selection.rows[0] != STCC_PICK_GHOST_OR_DRAFT;
    if (time_trial) {
        bool ghost = stcc_options.ghost == 1;
        stcc_queue_image(21 + inactive, 144, 430);
        stcc_queue_image(88 + !ghost, 312, 430);
        stcc_queue_image(86 + ghost, 366, 430);
    } else {
        bool drafting = stcc_options.drafting != 0;
        stcc_queue_image(94 + inactive, 170, 420);
        stcc_queue_image(88 + !drafting, 296, 420);
        stcc_queue_image(86 + drafting, 368, 420);
        option_handicap();
    }
    option_ready();
}

static void result_digit(int x, int y, uint32_t digit) {
    option_region(110, x * 8, y * 8, stcc_i32(digit) > 12 ? 12 : stcc_i32(digit));
}

static void result_time(int x, int y, uint32_t packed, bool present) {
    static const uint8_t offsets[9] = {0, 2, 4, 5, 7, 9, 10, 12, 14};
    static const uint8_t shifts[9] = {4, 8, 0, 12, 16, 0, 20, 24, 28};
    for (unsigned i = 0; i < 9; ++i) {
        uint32_t digit = i == 2 ? 11 : i == 5 ? 10 : present ? (packed >> shifts[i]) & 15u : 13u;
        result_digit(x + offsets[i], y, digit);
    }
}

static void result_player(unsigned player, unsigned laps) {
    static const int winner_x[2] = {5, 47}, lap_x[2] = {4, 62}, total_x[2] = {22, 43};
    bool winner = stcc_session.pair_winner == player + 1;
    int wins = stcc_i16(stcc_session.pair_wins[stcc_options.game_mode != STCC_MODE_PAIRED][player]);
    int completed = stcc_i32(stcc_race.cars[player].completed_laps);

    stcc_queue_image(115 + winner, winner_x[player] * 8, 248);
    stcc_queue_image(111, lap_x[player] * 8, 296);
    for (unsigned i = 0; i < laps; ++i)
        result_time(lap_x[player],
                    41 + 3 * i,
                    stcc_race_stats.hud[player].lap_times[i],
                    (int)i < completed);

    stcc_queue_image(112, total_x[player] * 8, 296);
    uint32_t time = winner ? stcc_pack_race_time(stcc_session.total_times[player]) : 0;
    result_time(total_x[player], 41, time, winner);
    int x = total_x[player], y = 352;
    while (wins > 0) {
        int single = wins < 10;
        wins -= single ? 1 : 10;
        stcc_queue_image(113 + single, x * 8, y);
        x += single ? 2 : 3;
        if (x > total_x[player] + 16) {
            y += 24;
            x = total_x[player];
        }
    }
}

void stcc_draw_paired_results(void) {
    if (stcc_options.course_variant > 1)
        stcc_fatal("Paired result requires a three or five lap race");
    unsigned laps = stcc_options.course_variant ? 5 : 3;
    option_heading(false);

    for (unsigned player = 0; player < 2; ++player) {
        const StccPlayerSelection *selection = &stcc_session.selection[player];
        if (selection->vehicle >= STCC_CAR_COUNT)
            stcc_fatal("Paired result has an invalid vehicle");
        unsigned car = stcc_car_variants[selection->vehicle].paired_badge;
        if (!player && stcc_selection.special[0] && stcc_selection.alternate[0])
            ++car;
        if (player == 1 && stcc_selection.pair_mode == STCC_PAIR_RIVAL)
            car += stcc_session.rival_is_own ? 1 : 2;
        if (car >= 10)
            stcc_fatal("Paired result badge is outside the image sheet");
        option_car_badge(player, car, stcc_options.game_mode == STCC_MODE_TIME_TRIAL);
        stcc_queue_image(selection->transmission & 1, player ? 464 : 144, 216);
    }

    stcc_queue_image(23, 220, 216);
    option_region(80, 215, 216, stcc_i8(stcc_options.course));
    course_arrows(false);
    option_region(70, 280, 238, laps);
    stcc_queue_image(82, 296, 238);
    for (unsigned player = 0; player < 2; ++player)
        result_player(player, laps);
}
