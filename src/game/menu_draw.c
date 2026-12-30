#include "menu_draw.h"
#include "control_settings.h"
#include "fixed_point.h"
#include "game_error.h"
#include "image_queue.h"
#include "race_text.h"
#include <string.h>

const RecordColumn stcc_record_columns[FILTER_COUNT] = {[FILTER_SIDE] = {32, 2, 7},
                                                        [FILTER_CATEGORY] = {184, 6, 9},
                                                        [FILTER_LAYOUT] = {352, 3, 11},
                                                        [FILTER_EVENT] = {432, 1, 13},
                                                        [FILTER_COURSE] = {352, 5, 13},
                                                        [FILTER_CAR] = {568, 6, 15},
                                                        [FILTER_TRANSMISSION] = {704, 3, 19},
                                                        [FILTER_SETUP] = {760, 3, 21},
                                                        [FILTER_CHALLENGE] = {352, 3, 23}};

static void draw_column(const RecordBrowser *menu, int column) {
    static const int challenge_rows[] = {126, 21, 42};
    const RecordColumn *layout = &stcc_record_columns[column];
    int x = layout->x - menu->column_scroll - 16;
    int y = 96;
    for (int row = 0; row < layout->count; ++row) {
        if (!stcc_record_choice_available(menu, column, row))
            continue;
        bool dim = row != menu->choice[column] || (column == menu->cursor && menu->blink);
        int image = layout->sheet + dim;
        int source = row * 21;
        if (column == FILTER_EVENT)
            source = 4 * 21;
        if (column == FILTER_CHALLENGE)
            source = challenge_rows[row];
        if (column == FILTER_CAR && row)
            image += 2;

        if (column == FILTER_SETUP && !row)
            stcc_queue_image(15 + dim, x, y);
        else
            stcc_queue_rows(image, x, y, source, 21);
        y += 24;
    }
}

/* Record positions use an eight-pixel grid. Only the lower rankings
 * scroll inside the 96-pixel window beneath the winner. */
static void draw_cell(int image, int x, int y, int source, int height, int scroll) {
    int top = y * 8 + 24;
    if (scroll >= 0) {
        top -= scroll;
        if (top < 344) {
            int cut = 344 - top;
            source += cut;
            height -= cut;
            top = 344;
        } else if (top + height > 440) {
            height = 440 - top;
        }
    }
    if (height > 0)
        stcc_queue_rows(image, x * 8 - 16, top, source, height);
}

static int character(uint8_t ch) {
    if (ch >= '0' && ch <= '9')
        return ch - '0' + 31;
    if (ch >= 'A' && ch <= 'Z')
        return ch - 'A' + 1;
    if (ch == '.')
        return 27;
    if (ch == ' ')
        return 0;
    return stcc_i8(ch);
}

static void draw_text(int x, int y, const uint8_t *text, int scroll) {
    for (; *text; ++text, x += 2)
        draw_cell(2, x, y, character(*text) * 16, 16, scroll);
}

static void draw_time(int x, int y, uint32_t time, int scroll) {
    uint32_t digits = stcc_pack_race_time(time) >> 4;
    for (int pos = 0; pos < 9; ++pos) {
        if (pos == 2 || pos == 5) {
            draw_cell(2, x, y, (pos == 2 ? 42 : 41) * 16, 16, scroll);
            ++x;
        } else {
            draw_cell(2, x, y, ((digits & 15) + 31) * 16, 16, scroll);
            digits >>= 4;
            x += 2;
        }
    }
}

static void draw_name(int x, int y, const StccRankRecord *record, int scroll) {
    uint8_t name[8] = {0};
    memcpy(name, record->name, 7);
    name[0] &= 127;
    draw_text(x, y, name, scroll);
}

static void draw_car(int x, int y, unsigned vehicle, int scroll) {
    static const uint8_t images[] = {28, 30, 34, 38, 32, 33, 29, 31, 35, 38, 36, 37};
    if (vehicle >= sizeof images)
        stcc_fatal("Record vehicle icon out of bounds");
    draw_cell(images[vehicle], x - 1, y, 0, 24, scroll);
}

static void draw_row(const StccRankRecord *record, int y, int rank, int scroll) {
    bool winner = scroll < 0;
    const uint8_t number[] = {rank < 10 ? ' ' : '1', '0' + rank % 10, 0};
    draw_text(4, y, number, scroll);
    draw_name(winner ? 12 : 9, y, record, scroll);
    draw_time(winner ? 28 : 24, y, record->time, scroll);
    draw_car(winner ? 48 : 42, y - 1, record->vehicle & 15, scroll);
    draw_cell(3 + record->transmission, winner ? 63 : 55, y, 0, 16, scroll);
}

void stcc_draw_record_list(const RecordBrowser *menu, bool details) {
    const StccRankRecord *rows = menu->rows;
    stcc_queue_image(menu->password[0] ? 5 : 6, 16, 248);
    draw_row(rows, 30, 1, -1);
    if (menu->password[0]) {
        draw_text(28, 34, (const uint8_t *)"PASSWORD", -1);
        draw_text(46, 34, menu->password, -1);
    }

    bool trial = menu->choice[FILTER_CATEGORY] == RECORD_TIME_TRIAL;
    int rank = 1;
    for (int i = 1; i < (trial ? 5 : 10); ++i) {
        if (stcc_i32(rows[i].time) > stcc_i32(rows[i - 1].time))
            ++rank;
        draw_row(&rows[i], 41 + (i - 1) * 3, rank, menu->row_scroll);
    }

    if (trial && details) {
        const StccRankRecord *lap = &menu->best_lap;
        draw_text(63, 40, (const uint8_t *)"BEST LAP", -1);
        draw_name(62, 43, lap, -1);
        draw_time(62, 46, lap->time, -1);
        draw_car(62, 49, lap->vehicle, -1);
        draw_cell(3 + lap->transmission, 74, 50, 0, 16, -1);
    }
}

void stcc_draw_record_screen(const RecordBrowser *menu) {
    bool trial = menu->choice[FILTER_CATEGORY] == RECORD_TIME_TRIAL;
    if (!trial) {
        int source = stcc_controls.player[0].kind == STCC_SATURN_PAD ? 0 : 32;
        if (menu->hint > 0)
            stcc_queue_rows(27, 32, 328, source, 16);
        if (menu->hint < 5)
            stcc_queue_rows(27, 32, 448, source + 16, 16);
    }

    for (int column = 0; column < FILTER_COUNT; ++column) {
        if (stcc_record_column_visible(menu, column))
            draw_column(menu, column);
    }
    if (trial) {
        bool right = menu->cursor <= FILTER_COURSE;
        stcc_queue_image((right ? 40 : 42) - menu->blink, right ? 580 : 32, 144);
    }
    stcc_draw_record_list(menu, true);
}
