#include "game_error.h"
#include "race_options.h"
#include "session_control.h"
#include "vehicle_ai.h"
#include "vehicle_contacts.h"
#include "vehicle_learning.h"
#include "vehicle_pose.h"

#include <string.h>

/* PC difficulty coefficients, indexed by driver identity. The arcade
 * profile uses the speed from the course file directly. */
static const uint32_t speed_scales[4][STCC_MAX_CARS] = {
    {0x10560, 0xf5c2, 0xeb85, 0xe666, 0xe147, 0xd999, 0xd1eb, 0xcccc},
    {0x10560, 0x10000, 0xfff9, 0xffb7, 0xf999, 0xf333, 0xe8f5, 0xdeb8},
    {0x10560, 0x1045a, 0x1028f, 0x10000, 0xffb7, 0xf999, 0xf333, 0xe8f5},
    {0x10560, 0x105a1, 0x1051e, 0x1028f, 0x10000, 0xffbe, 0xfb64, 0xf851}};

static void prepare_body(StccVehicleBody *body, bool learned) {
    /* The alternate prototype switches to opponent physics. Its instruments
     * retain the previous engine rate, transmission mode and selected gear. */
    StccOpponentInstruments hud;
    if (body->role == STCC_BODY_PLAYER) {
        const StccVehicleEngine *engine = &body->motion.player.engine;
        hud = (StccOpponentInstruments){
            .rate = engine->rate, .gear = engine->mode, .gear_ticks = engine->gear};
    } else {
        hud = body->motion.opponent.hud;
    }
    body->role = STCC_BODY_OPPONENT;
    body->motion.opponent =
        (StccVehicleOpponentBody){.learned = learned, .difficulty = 0x10000, .hud = hud};

    StccVehiclePose *car = &body->pose;
    memset(body->angular_velocity, 0, sizeof body->angular_velocity);
    memset(body->acceleration, 0, sizeof body->acceleration);
    memcpy(body->position, car->position, sizeof body->position);
    memcpy(body->rotation, car->rotation, sizeof body->rotation);
    memcpy(body->velocity, car->velocity, sizeof body->velocity);

    body->mass = 0x3e80000;
    body->turn_factor[0] = learned ? 21 : 10;
    body->turn_factor[1] = 16;
    body->turn_factor[2] = learned ? 32 : 16;

    for (unsigned i = 0; i < 4; ++i) {
        car->compression[i] = 0x3333;
        car->height[i] = 0;
    }
    car->yaw_velocity = 0;
    car->wheel_angle = 0;
    car->display_turn = 0;
    car->stalled = 0;
    car->section = car->progress = 0;
    stcc_setup_opponent_contacts(car->entity);
}

void stcc_setup_learned_driver(StccVehicleBody *body) {
    bool paired =
        stcc_options.game_mode == STCC_MODE_RIVAL || stcc_options.game_mode == STCC_MODE_PAIRED;
    /* A local learned driver retains the starting contact flags. */
    prepare_body(body, true);
    body->motion.opponent.progress_scaled =
        (paired ? stcc_options.drafting : stcc_options.boost) == 1;
    stcc_init_learned_driver(body->pose.entity, stcc_learning_course());
}

void stcc_setup_opponent(StccVehicleBody *body) {
    body->pose.surfaces = (StccWheelSurfaces){0};
    bool pc = stcc_options.side == STCC_SIDE_PC;
    if (pc && stcc_options.special_opponents && stcc_session.scene == STCC_SCENE_RACE &&
        !stcc_is_challenge(stcc_options.game_mode)) {
        stcc_setup_learned_driver(body);
        return;
    }

    prepare_body(body, false);

    if (pc) {
        unsigned difficulty = stcc_options.difficulty[stcc_active_side()];
        if (difficulty >= 4 || body->pose.entity >= STCC_MAX_CARS)
            stcc_fatal("Opponent has no difficulty coefficient");
        body->motion.opponent.difficulty = speed_scales[difficulty][body->pose.entity];
    }
}
