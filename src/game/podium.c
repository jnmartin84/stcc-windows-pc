#include "car_variants.h"
#include "geometry_view.h"
#include "podium.h"
#include "articulated.h"
#include "effect_nodes.h"
#include "fixed_point.h"
#include "fixed_trig.h"
#include "game_error.h"
#include "math3d.h"
#include "matrix.h"
#include "model_geometry.h"
#include "model_owners.h"
#include "race_ranking.h"
#include "race_rules.h"
#include "render.h"
#include "sky.h"
#include "sound_events.h"
#include "view_direction.h"

typedef struct PodiumDriver {
    const StccActorStyle *style;
    uint32_t pose;
    bool secondary;
} PodiumDriver;

static struct {
    enum {
        PODIUM_START,
        PODIUM_PREROLL,
        PODIUM_SHOW,
        PODIUM_DONE
    } phase;

    unsigned frame, volume;
    PodiumDriver drivers[3];
    uint32_t yaw, height;
} podium;

static void reset_shot(void) {
    podium.drivers[0].pose = 0;
    podium.drivers[1].pose = 31;
    podium.drivers[2].pose = 0;
    stcc_set_view_scale(STCC_DEFAULT_FOCAL_LENGTH);
}

void stcc_begin_podium(void) {
    static const uint8_t styles[] = {0, 1, 2, 3, 3, 0, 0, 1, 2, 3, 2, 2};

    podium.phase = PODIUM_START;
    for (unsigned rank = 0; rank < 3; ++rank) {
        unsigned vehicle = stcc_race.championship[rank].vehicle;
        if (vehicle >= sizeof styles / sizeof *styles)
            stcc_fatal("Podium record has no driver style");

        unsigned variant = styles[vehicle] * 4u + (rank == 1 ? 33u : 35u);
        podium.drivers[rank].style = stcc_actor_style(variant);
        podium.drivers[rank].secondary = vehicle >= STCC_CAR_PROTO;
    }

    if (stcc_grid.body[0].kind >= STCC_KIND_LEAD)
        stcc_grid.body[0].kind = STCC_KIND_ALFA;
    reset_shot();
    stcc_effects_reset();
}

static void orbit_podium(void) {
    static const uint32_t origin[3] = {0xfff60000, 0, 0x140000};
    const uint32_t start_yaw = 0xfffe578a;
    const bool close = podium.frame > 75;
    const uint32_t radius = close ? 0x13333 : 0x1e666;
    const uint32_t horizontal = close ? stcc_q16_mul(radius, 0x48000) : radius * 2u;
    const uint32_t target_height = close ? 0x3cccc : 0x3d999;

    if (podium.phase == PODIUM_PREROLL || podium.frame == 1) {
        podium.yaw = start_yaw;
        podium.height = 0x2d999;
    }

    podium.yaw = stcc_wrap_angle(podium.yaw + 0x98);
    uint32_t offset[3] = {0u - stcc_scaled_cos(podium.yaw, horizontal),
                          0u - podium.height,
                          0u - stcc_scaled_sin(podium.yaw, radius)};
    stcc_aim_camera((uint32_t[]){offset[0], target_height + offset[1], offset[2]});
    stcc_scene_translate(offset);

    /* The camera transform for frame 75 is already installed. The runners-up
     * restart their poses immediately, before this frame's actor draw. */
    if (podium.frame == 75) {
        podium.height = 0x3b333;
        podium.yaw = start_yaw;
        podium.drivers[1].pose = 0;
        podium.drivers[2].pose = 0;
    }
    stcc_scene_translate(origin);
}

static void draw_podium(void) {
    static const uint32_t base_position[3] = {0xa0000, 0x20000, 0xffec0000};
    static const uint32_t placements[3][3] = {
        {0, 0xc000, 0x3333}, {0x10000, 0x87ae, 0x3333}, {0xffff0000, 0x4000, 0x3333}};

    stcc_apply_view_scale();
    stcc_scene_identity();
    orbit_podium();
    stcc_update_sky(0);
    stcc_scene_translate(base_position);
    stcc_submit_model(stcc_models.frontend, 68, STCC_MESH_OBJECT);
    stcc_submit_model(stcc_models.frontend, 69, STCC_MESH_OBJECT);

    for (unsigned rank = 0; rank < 3; ++rank) {
        PodiumDriver *driver = &podium.drivers[rank];
        StccModelResource *model =
            driver->secondary ? stcc_models.driver_secondary : stcc_models.frontend;
        stcc_push_matrix();
        stcc_scene_translate(placements[rank]);
        stcc_scene_rotate(STCC_Y, 0xffff36f1);
        driver->pose = stcc_draw_podium_actor(driver->style, driver->pose, model);
        stcc_pop_matrix();
    }

    stcc_submit_model(stcc_models.frontend, 71, STCC_MESH_FOREGROUND);
}

bool stcc_update_podium(void) {
    switch (podium.phase) {
    case PODIUM_START:
        podium.volume = 127;
        podium.frame = 1;
        podium.phase = PODIUM_PREROLL;
        return false;

    case PODIUM_PREROLL:
        /* Draw six hidden frames from the opening pose. */
        draw_podium();
        reset_shot();
        if (++podium.frame == 7) {
            stcc_set_presentation(true);
            stcc_control_sound(STCC_SFX_CROWD_VOLUME, podium.volume);
            podium.frame = 1;
            podium.phase = PODIUM_SHOW;
        }
        return false;

    case PODIUM_SHOW:
        draw_podium();
        if (podium.frame == 149) {
            stcc_control_sound(STCC_SFX_CROWD_VOLUME, 0);
            stcc_set_presentation(false);
            podium.phase = PODIUM_DONE;
            return true;
        }
        if (podium.frame >= 86)
            stcc_control_sound(STCC_SFX_CROWD_VOLUME, --podium.volume);
        ++podium.frame;
        return false;

    case PODIUM_DONE:
        return true;
    }
    stcc_fatal("Invalid podium phase");
}
