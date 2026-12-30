#include "race_rules.h"
#include "menu.h"
#include "race_records.h"
#include "menu_assets.h"
#include "menu_draw.h"
#include "challenge_code.h"
#include "fixed_point.h"
#include "game_error.h"
#include "render.h"
#include "session_control.h"
#include "sound_events.h"
#include "timer.h"
#include <string.h>

static RecordBrowser browser;

bool stcc_record_column_visible(const RecordBrowser *menu, int column) {
    int category = menu->choice[FILTER_CATEGORY];
    switch (column) {
    case FILTER_SIDE:
    case FILTER_CATEGORY:
        return true;
    case FILTER_LAYOUT:
        return category == RECORD_CHAMPIONSHIP || category == RECORD_ALTERNATE ||
               category == RECORD_EXHIBITION;
    case FILTER_EVENT:
        return category == RECORD_EXHIBITION;
    case FILTER_COURSE:
        return category == RECORD_TIME_TRIAL || category == RECORD_GRAND_PRIX;
    case FILTER_CHALLENGE:
        return category == RECORD_CHALLENGE;
    default:
        return category == RECORD_TIME_TRIAL;
    }
}

bool stcc_record_choice_available(const RecordBrowser *menu, int column, int row) {
    const StccRecordProgression *progress = &stcc_progression;
    switch (column) {
    case FILTER_CATEGORY:
        switch (row) {
        case RECORD_CHAMPIONSHIP:
            return true;
        case RECORD_EXHIBITION:
            return menu->choice[FILTER_SIDE] && progress->pc_progress >= 1;
        case RECORD_ALTERNATE:
            return !menu->choice[FILTER_SIDE] && progress->arcade_progress >= 2;
        case RECORD_TIME_TRIAL:
            return menu->choice[FILTER_SIDE];
        case RECORD_GRAND_PRIX:
            return !menu->choice[FILTER_SIDE] && progress->arcade_progress >= 1;
        case RECORD_CHALLENGE:
            return menu->choice[FILTER_SIDE] && (stcc_i32(progress->challenge_entries[0]) > 0 ||
                                                 stcc_i32(progress->challenge_entries[1]) > 0 ||
                                                 stcc_i32(progress->challenge_entries[2]) > 0);
        }
        return false;
    case FILTER_COURSE:
        if (row == 3)
            return progress->course_unlock[0] == 1 || progress->course_unlock[1] == 1;
        if (row == 4)
            return menu->choice[FILTER_CATEGORY] == RECORD_TIME_TRIAL && progress->pc_progress >= 1;
        return true;
    case FILTER_CAR:
        return row != 5 || progress->pc_progress >= 2;
    case FILTER_CHALLENGE:
        return stcc_i32(progress->challenge_entries[row]) > 0;
    default:
        return true;
    }
}

static StccRankRecord trial_row(const StccLapRecord *lap, int car, int transmission) {
    StccRankRecord row = {.time = lap->time,
                          .transmission = (uint8_t)transmission,
                          .vehicle = (uint8_t)(car == 4 ? 10 : car)};
    memcpy(row.name, lap->name, 7);
    if ((row.name[0] & 128) && row.vehicle <= 2)
        row.vehicle += 6;
    return row;
}

/* Later ties take priority both in the top five and for the fastest lap. */
static void merge_trials(const StccTrialRecords *records, int car, int transmission) {
    for (int i = 0; i < 5; ++i) {
        const StccLapRecord *lap = &records->ranks[i];
        int rank = 0;
        while (rank < 5 && stcc_i32(lap->time) > stcc_i32(browser.combined[rank].time))
            ++rank;
        if (rank == 5)
            continue;
        for (int j = 4; j > rank; --j)
            browser.combined[j] = browser.combined[j - 1];
        browser.combined[rank] = trial_row(lap, car, transmission);
    }

    if (stcc_i32(records->lap.time) <= stcc_i32(browser.best_lap.time))
        browser.best_lap = trial_row(&records->lap, car, transmission);
}

static void select_trials(void) {
    const int *filter = browser.choice;
    int cars = stcc_record_choice_available(&browser, FILTER_CAR, 5) ? 5 : 4;
    StccRankRecord empty = {.time = STCC_NO_TIME, .name = "......."};
    for (int i = 0; i < 5; ++i)
        browser.combined[i] = empty;
    browser.best_lap = empty;

    /* Each optional filter has an All entry at row zero. */
    for (int car = 0; car < cars; ++car) {
        if (filter[FILTER_CAR] && filter[FILTER_CAR] != car + 1)
            continue;
        for (int transmission = 0; transmission < 2; ++transmission) {
            if (filter[FILTER_TRANSMISSION] && filter[FILTER_TRANSMISSION] != transmission + 1)
                continue;
            for (int tuned = 0; tuned < 2; ++tuned) {
                if (filter[FILTER_SETUP] && filter[FILTER_SETUP] != tuned + 1)
                    continue;
                merge_trials(stcc_trial_records(filter[FILTER_COURSE], car, transmission, tuned),
                             car,
                             transmission);
            }
        }
    }
    browser.rows = browser.combined;
}

static unsigned ranking_index(void) {
    const int *filter = browser.choice;
    switch (filter[FILTER_CATEGORY]) {
    case RECORD_GRAND_PRIX:
        return 9 + filter[FILTER_COURSE];
    case RECORD_EXHIBITION:
        return 13 + filter[FILTER_LAYOUT];
    case RECORD_CHALLENGE:
        return 16 + filter[FILTER_CHALLENGE];
    case RECORD_ALTERNATE:
        return 3 + filter[FILTER_LAYOUT];
    default:
        return (filter[FILTER_SIDE] ? 6 : 0) + filter[FILTER_LAYOUT];
    }
}

/* Records do not change while browsing. Rebuild the filtered list and
 * password only on entry or when the player changes a selection. */
static void select_records(void) {
    int *filter = browser.choice;
    if (browser.cursor == FILTER_SIDE)
        filter[FILTER_CATEGORY] = RECORD_CHAMPIONSHIP;
    if (filter[FILTER_CATEGORY] == RECORD_GRAND_PRIX && filter[FILTER_COURSE] == 4)
        filter[FILTER_COURSE] = 0;

    browser.row_scroll = 0;
    browser.hint = 0;
    browser.password[0] = 0;
    if (filter[FILTER_CATEGORY] == RECORD_TIME_TRIAL) {
        select_trials();
        return;
    }

    unsigned table = ranking_index();
    browser.rows = stcc_rank_table(table);
    const StccRankRecord *winner = browser.rows;
    if ((table == 0 || table >= 16) && !(winner->vehicle & 0x80))
        stcc_encode_challenge(winner, table ? table - 15 : 0, browser.password);
}

void stcc_open_records(void) {
    stcc_load_records_menu();

    browser = (RecordBrowser){.blink = browser.blink};
    for (int event = 0; event < 3; ++event) {
        if (stcc_record_choice_available(&browser, FILTER_CHALLENGE, event)) {
            browser.choice[FILTER_CHALLENGE] = event;
            break;
        }
    }
    select_records();
    stcc_draw_record_list(&browser, false);
    stcc_draw_record_screen(&browser);
    stcc_set_presentation(true);
    stcc_menu.page = STCC_PAGE_RECORDS_INPUT;
}

static void scroll_records(void) {
    if (browser.row_step) {
        browser.row_scroll += browser.row_step;
        if (browser.row_scroll % 24 == 0)
            browser.row_step = 0;
    }
    if (browser.column_step) {
        browser.column_scroll += browser.column_step;
        if (browser.column_scroll >= 256 || browser.column_scroll <= 0) {
            browser.column_scroll = browser.column_step > 0 ? 256 : 0;
            browser.column_step = 0;
        }
    }
}

static void move_column(int step) {
    if (browser.column_step)
        return;
    for (int next = browser.cursor + step; next >= 0 && next < FILTER_COUNT; next += step) {
        if (stcc_record_column_visible(&browser, next)) {
            stcc_trigger_sound(122);
            browser.cursor = next;
            break;
        }
    }
    if (step > 0 && browser.cursor == FILTER_CAR)
        browser.column_step = 32;
    if (step < 0 && browser.cursor == FILTER_COURSE)
        browser.column_step = -32;
}

static void change_filter(int step) {
    int column = browser.cursor;
    int count = stcc_record_columns[column].count;
    int value = browser.choice[column];
    stcc_trigger_sound(121);
    for (int i = 0; i < count; ++i) {
        value += step;
        if (value < 0)
            value = count - 1;
        if (value == count)
            value = 0;
        if (stcc_record_choice_available(&browser, column, value)) {
            browser.choice[column] = value;
            select_records();
            stcc_draw_record_list(&browser, false);
            return;
        }
    }
    stcc_fatal("No available record filter value");
}

static void record_keys(uint16_t keys) {
    if (keys & 0x20)
        return;
    if (keys & (STCC_MENU_CANCEL | STCC_MENU_START)) {
        stcc_trigger_sound(98);
        stcc_wait_menu_ticks(20);
        stcc_menu.page = STCC_PAGE_MODE_START;
    } else if (keys & STCC_MENU_RIGHT)
        move_column(1);
    else if (keys & STCC_MENU_LEFT)
        move_column(-1);
    else if (keys & STCC_MENU_UP)
        change_filter(-1);
    else if (keys & STCC_MENU_DOWN)
        change_filter(1);
}

static void scroll_list(uint16_t held) {
    if (browser.choice[FILTER_CATEGORY] == RECORD_TIME_TRIAL)
        return;
    if (held & STCC_MENU_PAGE_UP) {
        if (browser.row_scroll > 0) {
            browser.row_step = -4;
            --browser.hint;
        }
    } else if ((held & STCC_MENU_PAGE_DOWN) && browser.row_scroll < 120) {
        browser.row_step = 4;
        ++browser.hint;
    }
}

void stcc_update_records(void) {
    scroll_records();
    stcc_draw_record_screen(&browser);
    browser.blink = stcc_run.update_count % 10 < 5;
    if (!browser.row_step) {
        record_keys(stcc_menu.repeat.keys[0]);
        scroll_list(stcc_player_inputs[0].held);
    }
    if (stcc_menu.page != STCC_PAGE_RECORDS_INPUT)
        stcc_release_records_menu();
}
