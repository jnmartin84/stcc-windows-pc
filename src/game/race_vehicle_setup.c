#include "car_variants.h"
#include "fixed_point.h"
#include "game_error.h"
#include "session_control.h"
#include "driving_input.h"
#include "race_options.h"
#include "starting_path.h"
#include "race_rules.h"
#include "race_progress.h"
#include "vehicle_ai.h"
#include "vehicle_body.h"
#include "race_vehicle_setup.h"
#include "race_ranking.h"
#include "vehicle_pose.h"
#include "vehicle_parameters.h"
#include "vehicle_tuning.h"
#include "replay.h"
#include "track_scene.h"
#include "track_geometry.h"

/* Grid slots are in race order. The yaw is shared by both lanes. */
typedef struct StartGrid {
    uint32_t yaw;
    StccPathPoint slots[STCC_MAX_CARS];
} StartGrid;

static const StartGrid grids[] = {
    {.yaw = -0x1921fu,
     .slots =
         {
             {-0x173333u, 0x30000u},
             {-0x256666u, -0x30000u},
             {-0x323333u, 0x30000u},
             {-0x406666u, -0x30000u},
             {-0x4d3333u, 0x30000u},
             {-0x5b6666u, -0x30000u},
             {-0x683333u, 0x30000u},
             {-0x766666u, -0x30000u},
         }},
    {.yaw = 0,
     .slots =
         {
             {-0x323333u, -0x6a6666u},
             {-0x2a3333u, -0x730000u},
             {-0x323333u, -0x7b9999u},
             {-0x2a3333u, -0x843333u},
             {-0x323333u, -0x8cccccu},
             {-0x2a3333u, -0x956666u},
             {-0x323333u, -0x9e0000u},
             {-0x2a3333u, -0xa69999u},
         }},
    {.yaw = -0x1921fu,
     .slots =
         {
             {0xd70000u, -0x50000u},
             {0xcd0000u, 0x50000u},
             {0xc30000u, -0x50000u},
             {0xb90000u, 0x50000u},
             {0xaf0000u, -0x50000u},
             {0xa50000u, 0x50000u},
             {0x9b0000u, -0x50000u},
             {0x910000u, 0x50000u},
         }},
};

static const uint8_t course_grid[] = {0, 0, 0, 1, 0, 0, 1, 0, 2};

/* The championship standings omit duplicate liveries. */
static const uint8_t opponent_models[STCC_MAX_CARS] = {
    STCC_CAR_ALFA,
    STCC_CAR_MERCEDES,
    STCC_CAR_OPEL,
    STCC_CAR_SUPRA,
    STCC_CAR_CELICA,
    STCC_CAR_DELTA,
    STCC_CAR_PROTO,
    STCC_CAR_PROTO_ALT,
};

void stcc_assign_grid_slots(void) {
    for (unsigned slot = 0; slot < STCC_MAX_CARS; ++slot) {
        StccVehicleBody *body = &stcc_grid.body[slot];
        StccVehiclePose *display = &body->pose;

        if (body->role != STCC_BODY_PLAYER)
            stcc_vehicle_reset_player(body);
        display->entity = display->slot = (uint8_t)slot;
    }
}

static void grid_pose(uint32_t position[3], uint32_t rotation[3], unsigned index) {
    unsigned course = stcc_active_course();
    if (course >= sizeof course_grid || index >= STCC_MAX_CARS)
        stcc_fatal("Invalid starting grid course or position");

    const StartGrid *grid = &grids[course_grid[course]];
    position[0] = grid->slots[index].x;
    position[1] = 0;
    position[2] = grid->slots[index].z;
    rotation[0] = 0;
    rotation[1] = grid->yaw;
    rotation[2] = 0;
}

void stcc_place_grid_car(StccVehiclePose *car, unsigned index) {
    grid_pose(car->position, car->rotation, index);
    car->velocity[0] = car->velocity[1] = car->velocity[2] = 0;
}

static void place_opponent(StccVehicleBody *body, unsigned position, uint8_t paint) {
    StccVehiclePose *car = &body->pose;

    stcc_place_grid_car(car, position);
    car->position[1] = 5u << 16;
    car->kind = body->kind;
    car->display_kind = paint;
    car->edge_mode = 0;
}

static uint8_t player_paint(unsigned player, bool ghost, uint8_t kind) {
    bool special_ghost = stcc_options.game_mode == STCC_MODE_TIME_TRIAL && stcc_options.ghost &&
                         stcc_i32(stcc_session.selection[1].vehicle) >= STCC_CAR_PROTO;
    if (!player)
        return special_ghost && stcc_i32(stcc_session.selection[0].vehicle) < STCC_CAR_PROTO
                   ? kind
                   : STCC_DISPLAY_PLAYER;
    if (ghost)
        return stcc_i32(stcc_session.selection[1].vehicle) >= STCC_CAR_PROTO ? STCC_DISPLAY_PLAYER
                                                                             : kind;
    return STCC_DISPLAY_RIVAL;
}

static void place_driver(StccVehicleBody *body, unsigned player, const StccReplay *ghost) {
    grid_pose(body->position, body->rotation, stcc_session.positions[player]);
    body->position[1] = 5u << 16;
    if (stcc_options.game_mode == STCC_MODE_REVERSE_CHALLENGE)
        body->rotation[1] += 0x3243fu;

    stcc_setup_player_car(body, &stcc_driving[player], ghost ? &ghost->tuning : NULL);
    if (ghost && stcc_i32(ghost->impact_wear) >= 0) {
        StccVehicleParameters *parameters = stcc_vehicle_parameters(body->pose.entity);
        if (!parameters)
            stcc_fatal("Ghost car has no tuning parameters");
        parameters->impact_wear_enabled = (uint8_t)ghost->impact_wear;
    }
}

void stcc_place_player(unsigned player, bool rolling_start, const StccReplay *ghost) {
    player = stcc_local_player_index(player);
    if (player == 0) {
        stcc_race.participant_count = 0;
        stcc_session.local_player_count = 0;
        stcc_run.special_player = 0;
    }

    unsigned vehicle = stcc_session.selection[player].vehicle;
    if (vehicle >= STCC_CAR_COUNT)
        stcc_fatal("Player selection has no vehicle model");

    StccVehicleBody *body = &stcc_grid.body[player];
    body->kind = stcc_car_variants[vehicle].body;
    body->display_kind = player_paint(player, ghost != NULL, body->kind);
    body->pose.entity = body->pose.slot = (uint8_t)player;

    /* A learned car can fill a local driver's slot. Its AI still starts
     * from the displayed car pose, like the rest of the field. */
    if (body->kind == STCC_KIND_PROTO_ALT) {
        place_opponent(body, stcc_session.positions[player], (uint8_t)(player + 9));
        stcc_setup_learned_driver(body);
        if (!player)
            stcc_run.special_player = 1;
    } else {
        place_driver(body, player, ghost);
    }

    if (rolling_start)
        stcc_prepare_starting_car(body);
    ++stcc_race.participant_count;
    ++stcc_session.local_player_count;
    stcc_begin_splits(body);
}

void stcc_place_opponents(bool rolling_start) {
    bool rival = stcc_options.game_mode == STCC_MODE_RIVAL;
    for (unsigned position = 0; position < STCC_MAX_CARS; ++position) {
        const StccChampionshipRecord *record = &stcc_race.championship[position];
        unsigned driver = record->entity;
        if (driver >= STCC_MAX_CARS)
            stcc_fatal("Invalid driver in the starting order");
        if (!driver || stcc_race.drivers[driver].result == STCC_DID_NOT_FINISH)
            continue;

        /* Retired drivers leave a gap on the starting line. The simulation
         * still keeps the active cars in consecutive slots. */
        unsigned slot = stcc_race.participant_count;
        if (slot >= STCC_MAX_CARS)
            stcc_fatal("No free slot on the starting grid");
        if (!rival && record->vehicle >= STCC_MAX_CARS)
            stcc_fatal("Championship opponent has no vehicle model");

        StccVehicleBody *body = &stcc_grid.body[slot];
        body->kind =
            rival ? STCC_KIND_PROTO_ALT : stcc_car_variants[opponent_models[record->vehicle]].body;
        body->display_kind = body->kind;
        body->pose.entity = (uint8_t)driver;
        body->pose.slot = (uint8_t)slot;
        place_opponent(body, position, rival ? STCC_DISPLAY_RIVAL : body->kind);

        stcc_setup_opponent(body);
        if (rolling_start)
            stcc_prepare_starting_car(body);
        ++stcc_race.participant_count;
    }
}
