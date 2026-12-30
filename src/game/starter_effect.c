#include "race_ranking.h"
#include "fixed_point.h"
#include "starter_effect.h"
#include "articulated.h"
#include "effect_types.h"
#include "vehicle_body.h"
#include "session_control.h"
#include "motion_resource.h"
#include "matrix.h"
#include "native_state.h"
#include "game_error.h"
#include <string.h>

static void draw(Starter *s) {
    stcc_push_matrix();
    stcc_scene_translate(s->position);
    stcc_scene_rotate(STCC_Y, s->yaw);
    s->frame = stcc_draw_actor(
        stcc_motion_clip(0), stcc_actor_style(s->variant), s->frame, s->increment, false);
    stcc_pop_matrix();
}

static void finish(Starter *s) {
    if (stcc_run.update_count & 2)
        draw(s);
    else
        s->frame += s->increment;
    if (stcc_i32(s->frame) >= 140)
        s->step = NULL;
}

static void advance(Starter *s) {
    if (!s->delay)
        s->increment = 1;
    else
        --s->delay;
    draw(s);
    if (stcc_i32(s->frame) >= 125)
        s->step = finish;
}

static void initialize(Starter *s) {
    /* Pick the flag motion on the first update, in effect list order. */
    s->variant = (stcc_random() & 1) ? 59 : 56;
    s->step = advance;
}

void stcc_start_flag_signal(void) {
    static const uint32_t offset[3] = {83558, 0, 203160};
    const StccVehicleBody *body = &stcc_grid.body[0];
    EffectData *data = stcc_effect_add(EFFECT_STARTER);
    if (!data)
        stcc_fatal("Starter effect pool exhausted");

    Starter *starter = &data->starter;
    stcc_rotate_horizontal(starter->position, offset, body->rotation[1]);
    starter->position[0] += body->position[0];
    starter->position[2] += body->position[2];
    starter->yaw = 0x3243f;
    starter->delay = 20;
    starter->step = initialize;
}
