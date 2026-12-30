#include "car_variants.h"
#include "fixed_point.h"
#include "race_options.h"
#include "race_records.h"
#include "player_input.h"
#include "render.h"
#include "attract_ranking.h"
#include "selection_assets.h"
#include "race_hud_draw.h"
#include "race_text.h"

static void prepare_ranking(StccDemoRanking *ranking) {
    ranking->alternate = (stcc_player_inputs[0].held & 0x70) == 0x70;
    ranking->short_names = (stcc_options.name_format & 3) < 2;
    ranking->rows = stcc_rank_table(ranking->alternate ? 3 : 0);
    for (unsigned i = 0; i < 8; ++i)
        ranking->time[i] = stcc_pack_race_time(ranking->rows[i].time);
}

static uint32_t ranking_glyph(uint8_t character) {
    int32_t c = stcc_i8(character);
    if (c == ' ')
        return 27;
    if (c == ':')
        return 28;
    if (c == '.')
        return 26;
    if (c == '-')
        return 39;
    /* The demo font only maps digits 1 through 8. */
    if (c > '0' && c < '9')
        return (uint32_t)(c - 19);
    c -= 'A';
    return c < 0 || c > 28 ? 27u : (uint32_t)c;
}

static void draw_ranking(const StccDemoRanking *ranking) {
    static const uint8_t makes[] = {0, 1, 2, 3, 3, 4, 0, 1, 2, 3, 5, 5};
    const int spacing = ranking->short_names ? 40 : 16;
    const unsigned limit = ranking->short_names ? 3 : 7;
    const unsigned font = ranking->short_names ? 13 : 14;

    stcc_hud_sprite(116, 16, 22, 0);
    stcc_hud_sprite(16, 80, 20, 0);
    if (ranking->alternate)
        stcc_hud_sprite(528, 48, 21, 0);

    for (unsigned i = 0; i < 8; ++i) {
        const StccRankRecord *row = &ranking->rows[i];
        int x = 24 + ((i & 1) ? ranking->offset : -ranking->offset);
        int y = 120 + (int)i * 41;
        unsigned vehicle = row->vehicle & 127;
        if (vehicle >= STCC_CAR_COUNT)
            vehicle = STCC_CAR_PROTO_ALT;

        stcc_hud_sprite(x, y + 4, 0, i);
        stcc_hud_sprite(x + 64, y, 15, row->course & 7);
        x += ranking->short_names ? 118 : 110;
        for (unsigned j = 0; j < limit && row->name[j]; ++j)
            stcc_hud_sprite(x + (int)j * spacing, y, font, ranking_glyph(row->name[j]));

        x += ranking->short_names ? 148 : 132;
        x = stcc_hud_clock(x, y, ranking->time[i], 17, true) + 8;
        stcc_hud_sprite(x, y, vehicle + 1, 0);
        stcc_hud_sprite(x + 132, y + 4, 18, makes[vehicle]);
        stcc_hud_sprite(x + 212, y, 16, row->transmission & 1);
    }
}

void stcc_update_demo_ranking(StccDemoRanking *ranking) {
    switch (ranking->phase) {
    case STCC_RANK_LOAD:
        prepare_ranking(ranking);
        stcc_load_demo_rankings();
        stcc_hud_sprite(-160, 4, 22, 0);
        stcc_hud_sprite(6, 10, 20, 0);
        if (ranking->alternate)
            stcc_hud_sprite(528, 24, 21, 0);

        ranking->offset = -640;
        ranking->phase = STCC_RANK_ARRIVE;
        break;

    case STCC_RANK_ARRIVE:
    case STCC_RANK_DEPART:
        stcc_set_presentation(true);
        if (ranking->offset == 0) {
            ranking->phase = STCC_RANK_SHOW;
            ranking->remaining = 300;
        } else if (ranking->offset == 608) {
            ranking->phase = STCC_RANK_FINISH;
        }
        draw_ranking(ranking);
        break;

    case STCC_RANK_SHOW:
        if (--ranking->remaining < 0)
            ranking->phase = STCC_RANK_DEPART;
        draw_ranking(ranking);
        break;

    case STCC_RANK_FINISH:
        ranking->phase = STCC_RANK_IDLE;
        break;
    case STCC_RANK_IDLE:
        break;
    }

    if ((ranking->phase == STCC_RANK_ARRIVE && ranking->offset < 0) ||
        (ranking->phase == STCC_RANK_DEPART && ranking->offset < 608))
        ranking->offset += 16;
}
