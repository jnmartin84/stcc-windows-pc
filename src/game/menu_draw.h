#ifndef STCC_GAME_MENU_DRAW_H
#define STCC_GAME_MENU_DRAW_H
#include "race_records.h"
#include <stdbool.h>

enum RecordFilter {
    FILTER_SIDE,
    FILTER_CATEGORY,
    FILTER_LAYOUT,
    FILTER_EVENT,
    FILTER_COURSE,
    FILTER_CAR,
    FILTER_TRANSMISSION,
    FILTER_SETUP,
    FILTER_CHALLENGE,
    FILTER_COUNT
};

enum RecordCategory {
    RECORD_CHAMPIONSHIP,
    RECORD_EXHIBITION,
    RECORD_ALTERNATE,
    RECORD_TIME_TRIAL,
    RECORD_GRAND_PRIX,
    RECORD_CHALLENGE
};

typedef struct RecordBrowser {
    int cursor, choice[FILTER_COUNT];
    int row_scroll, row_step, column_scroll, column_step;
    int hint;
    bool blink;
    const StccRankRecord *rows;
    StccRankRecord combined[5], best_lap;
    uint8_t password[17];
} RecordBrowser;

typedef struct RecordColumn {
    int x, count, sheet;
} RecordColumn;

extern const RecordColumn stcc_record_columns[FILTER_COUNT];

bool stcc_record_column_visible(const RecordBrowser *browser, int column);
bool stcc_record_choice_available(const RecordBrowser *browser, int column, int row);
void stcc_draw_record_list(const RecordBrowser *browser, bool details);
void stcc_draw_record_screen(const RecordBrowser *browser);

#endif
