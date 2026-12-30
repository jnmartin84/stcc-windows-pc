#include "car_variants.h"
#include "race_ranking.h"
#include "track_scene.h"
#include "fixed_point.h"
#include "simulation_math.h"
#include "effect_types.h"
#include "race_options.h"
#include "cinematic.h"
#include "scene_playback.h"
#include "articulated.h"
#include "native_state.h"
#include "driving_input.h"
#include "fixed_trig.h"
#include "matrix.h"
#include "math3d.h"
#include "model_geometry.h"
#include "model_owners.h"
#include "scene_frame.h"
#include "session_control.h"
#include "sky.h"
#include "sound_events.h"
#include "vehicle_draw.h"
#include "view_direction.h"
#include "game_error.h"
#include <string.h>
#include "cinematic_tables.inc"

typedef enum ScenePhase {
    CINEMATIC_START,
    GARAGE_WAIT,
    GARAGE_EXIT,
    PIT_APPROACH,
    PIT_LIFT,
    PIT_LOWER,
    PIT_DEPART
} ScenePhase;

typedef struct CrewAnimation {
    unsigned frame;
    bool moving;
} CrewAnimation;

static struct {
    ScenePhase phase;
    unsigned ticks, pit_frame, lift_tick;
    const PitLayout *layout;
    bool moving_camera, follow_car;
    uint32_t camera_speed, recovery_roll, recovery_height;
    uint32_t position[3], camera_yaw;
    CrewAnimation crew[6];
    StccVehiclePose vehicle;
    const StccActorStyle *actor_style, *extra_style;
} scene;

void stcc_reset_cinematics(void) {
    memset(&scene, 0, sizeof scene);
}

void stcc_start_cinematic(void) {
    /* Both scenes consume a random delay before choosing the crew. */
    (void)stcc_random();
    scene.phase = CINEMATIC_START;
}

static void begin_shot(ScenePhase phase) {
    scene.phase = phase;
    scene.ticks = 0;

    unsigned model = stcc_grid.body[0].kind;
    if (model >= 9)
        model -= 9;
    scene.actor_style = stcc_actor_style(model * 4);
}

static void aim_at(const uint32_t target[3]) {
    stcc_aim_camera((uint32_t[]){target[0] - scene.position[0],
                                 target[1] - scene.position[1],
                                 target[2] - scene.position[2]});

    uint32_t negative[3];
    for (unsigned i = 0; i < 3; ++i)
        negative[i] = 0u - scene.position[i];
    stcc_scene_translate(negative);
}

static void draw_props(const PropPlacement *props, size_t count, StccMeshKind kind) {
    if (!stcc_models.frontend)
        stcc_fatal("Cinematic props have no model");

    for (size_t i = 0; i < count; ++i) {
        const PropPlacement *prop = &props[i];
        uint32_t point[3];
        for (unsigned j = 0; j < 3; ++j)
            point[j] = (uint32_t)prop->position[j] << 8;

        stcc_push_matrix();
        stcc_scene_translate(point);
        stcc_scene_rotate(STCC_Y, (uint32_t)prop->yaw << 8);
        stcc_submit_model(stcc_models.frontend, prop->header, kind);
        stcc_pop_matrix();
    }
}

static void position_actor(const CrewPlacement *place) {
    stcc_push_matrix();
    stcc_scene_translate(place->position);
    if (place->yaw)
        stcc_scene_rotate(STCC_Y, place->yaw);
}

static void garage_interior(void) {
    if (scene.ticks == 1)
        scene.camera_yaw = 0;

    /* Steering pans the camera outside the controller's dead zone. */
    uint32_t steer = stcc_driving[0].steering;
    if (steer < 122 || steer > 133) {
        uint32_t offset = (steer - (steer < 122 ? 122u : 133u)) << 16;
        uint32_t delta = stcc_q16_mul(stcc_q16_mul(offset, 0x1333), 0x6d);
        scene.camera_yaw = stcc_wrap_angle(scene.camera_yaw + delta);
    }

    stcc_scene_rotate(STCC_Z, 0u - scene.vehicle.rotation[2]);
    stcc_scene_rotate(STCC_X, 0u - scene.vehicle.rotation[0]);
    stcc_scene_rotate(STCC_Y, stcc_wrap_angle(scene.camera_yaw - scene.vehicle.rotation[1]));

    uint32_t eye[3];
    for (unsigned i = 0; i < 3; ++i)
        eye[i] = 0u - scene.vehicle.position[i];
    eye[1] -= 0x8000;
    stcc_scene_translate(eye);
}

static void garage_camera(bool departing) {
    if (departing && scene.ticks <= 150) {
        garage_interior();
        return;
    }

    if (scene.ticks == (departing ? 151u : 1u)) {
        scene.position[1] = 0x10000;
        scene.camera_yaw = 0x1921f;
    }

    scene.position[1] += departing ? 0x19f : 0x33e;
    scene.camera_yaw = stcc_wrap_angle(scene.camera_yaw - (departing ? 0x202 : 0x405));
    scene.position[0] = garage_camera_origin[0] + stcc_scaled_cos(scene.camera_yaw, 0x60000);
    scene.position[2] = garage_camera_origin[2] + stcc_scaled_sin(scene.camera_yaw, 0x20000);

    uint32_t target[3] = {scene.vehicle.position[0] + 0x13333,
                          scene.vehicle.position[1] + 0x10000,
                          scene.vehicle.position[2]};
    aim_at(target);
}

static void garage_actor(unsigned index, unsigned clip, bool moving) {
    position_actor(&garage_crew[index]);
    CrewAnimation *actor = &scene.crew[index];
    actor->frame =
        stcc_draw_actor(stcc_motion_clip(clip), scene.actor_style, actor->frame, moving, false);
    stcc_pop_matrix();
}

static void draw_garage_crew(bool departing) {
    garage_actor(0, 1, scene.ticks >= 25);
    garage_actor(1, 3, true);

    /* The signal changes on the last interior frame. */
    if (departing && scene.ticks >= 150) {
        garage_actor(4, 1, true);
        return;
    }

    position_actor(departing ? &departing_crew : &garage_crew[2]);
    scene.crew[2].frame = stcc_draw_prop_actor(scene.extra_style, scene.crew[2].frame, 1);
    stcc_pop_matrix();

    if (departing && scene.crew[3].frame < 67)
        garage_actor(3, 4, true);
}

static void begin_garage_shot(ScenePhase phase) {
    begin_shot(phase);
    scene.extra_style = stcc_actor_style((stcc_random() & 3) + 60);

    memset(scene.crew, 0, sizeof scene.crew);
    scene.crew[1].frame = 60;
    if (phase == GARAGE_WAIT)
        stcc_control_sound(STCC_SFX_CROWD_START, 0);
}

static void draw_garage(bool departing) {
    /* Both shots begin drawing on tick one. The first skips twelve
     * recording ticks and the second starts inside the car. */
    unsigned tick = scene.ticks - 1 + (departing ? 0 : 12);
    stcc_sample_recording(&scene.vehicle, departing ? 1 : 0, tick);
    scene.vehicle.kind = stcc_grid.body[0].kind;
    scene.vehicle.display_kind = STCC_DISPLAY_PLAYER;
    if (departing)
        scene.vehicle.brake_lamp = scene.ticks > 270;

    stcc_scene_identity();
    garage_camera(departing);
    stcc_draw_course(STCC_COURSE_CINEMATIC);
    stcc_update_sky(0);
    stcc_scene.sort_limit = 0x80000;
    draw_props(room_props, sizeof room_props / sizeof *room_props, STCC_MESH_COURSE);
    if (!departing || scene.ticks > 150)
        stcc_draw_vehicle(&scene.vehicle, 1);
    draw_garage_crew(departing);

    if (scene.ticks == 1)
        stcc_control_sound(STCC_SFX_CROWD_VOLUME, departing ? 118 : 127);
    else if (departing && scene.ticks == 150)
        stcc_control_sound(STCC_SFX_CROWD_VOLUME, 127);
    if (scene.ticks == 1 || scene.ticks == (departing ? 30u : 60u))
        stcc_trigger_sound(85);
}

void stcc_update_garage(void) {
    switch (scene.phase) {
    case CINEMATIC_START:
        begin_garage_shot(GARAGE_WAIT);
        break;
    case GARAGE_WAIT:
        draw_garage(false);
        if (scene.ticks == 142)
            begin_garage_shot(GARAGE_EXIT);
        break;
    case GARAGE_EXIT:
        if (scene.ticks == 300) {
            stcc_control_sound(STCC_SFX_CROWD_VOLUME, 0);
            scene.phase = CINEMATIC_START;
        }
        draw_garage(true);
        break;
    default:
        stcc_fatal("Garage animation entered a pit scene");
    }
    ++scene.ticks;
}

static void place_wheel(unsigned actor, bool returning) {
    StccModelResource *model = stcc_models.players[0];
    if (!stcc_model_part(model, 2))
        stcc_fatal("Recovery prop has no wheel mesh");

    EffectData *data = stcc_effect_add(EFFECT_RECOVERY_PROP);
    if (data) {
        data->prop.actor = actor;
        data->prop.returning = returning;
        data->prop.model = model;
        data->prop.stage = PROP_ATTACH;
    }
}

int stcc_recovery_prop_update(RecoveryProp *prop) {
    static const uint32_t offsets[2][2][3] = {{{8519, 0, 0}, {32768, 0, 0xffffb334}},
                                              {{0xffffd47b, 0, 0}, {6553, 0, 0xffff3334}}};
    if (prop->stage == PROP_FINISHED)
        return 0;

    if (!prop->model)
        stcc_fatal("Pit wheel model released during recovery");

    if (prop->stage == PROP_ATTACH) {
        unsigned frame = prop->returning ? 200 : 238;
        prop->grip = stcc_wheel_grip(stcc_motion_frame(stcc_motion_clip(2), frame));
        prop->ticks = prop->returning ? 180 : 169;
        prop->stage = PROP_VISIBLE;
        return 1;
    }

    bool mirrored = scene.layout->mirrored;
    if (!prop->returning || mirrored || scene.ticks >= 203) {
        position_actor(&scene.layout->crew[prop->actor]);
        stcc_draw_pit_wheel(prop->model, &prop->grip, offsets[prop->returning][!mirrored], 0x1921f);
        stcc_pop_matrix();
    }

    if (!prop->ticks || scene.phase == CINEMATIC_START)
        prop->stage = PROP_FINISHED;
    else
        --prop->ticks;
    return 1;
}

static void update_pit_crew(void) {
    if (scene.crew[0].frame == 90)
        scene.crew[0].moving = false;
    if (scene.crew[1].frame == 95)
        scene.crew[1].moving = false;

    switch (scene.ticks) {
    case 13:
    case 209:
        scene.crew[1].moving = true;
        break;
    case 18:
    case 204:
        scene.crew[0].moving = true;
        break;
    case 107:
        for (unsigned i = 2; i < 6; ++i)
            scene.crew[i].moving = true;
        break;
    }

    bool raised = scene.layout->mirrored ? scene.pit_frame >= 270 && scene.pit_frame <= 314
                                         : scene.pit_frame == 332;
    bool tilted = scene.phase == PIT_LIFT || scene.phase == PIT_LOWER;
    uint32_t roll = raised && tilted ? stcc_q16_sin(scene.vehicle.rotation[2]) : 0;
    for (unsigned i = 0; i < 4; ++i) {
        unsigned frame = scene.crew[i + 2].frame;
        if (frame == 80 || frame == 400)
            stcc_trigger_sound(91);
        else if (frame == 60 || frame == 380)
            stcc_trigger_sound(90);
        else if (frame == 89)
            place_wheel(i + 2, true);

        if (raised) {
            scene.vehicle.height[i] = 0u - 0x1eb8 - scene.vehicle.position[1];
            if (tilted) {
                uint32_t compression = 0x51f + ((i & 1) ? roll : 0u - roll);
                scene.vehicle.compression[i] = stcc_i32(compression) < 0xccc ? 0xccc : compression;
            }
        }
    }
}

static void draw_pit_crew(void) {
    bool mirrored = scene.layout->mirrored;
    for (unsigned i = 0; i < 6; ++i) {
        CrewAnimation *actor = &scene.crew[i];
        if ((i == 2 || i == 3) && scene.ticks <= 20)
            continue;

        if ((!mirrored && (i == 0 || i == 2) && scene.ticks < 175) ||
            (i == 1 && scene.ticks >= 53)) {
            actor->frame += actor->moving;
            continue;
        }

        /* Hidden mechanics still advance to the point where the wheel
         * changes hands. One holds the handoff pose while catching up. */
        if (!mirrored && i == 4 && scene.ticks > 173) {
            actor->frame += actor->moving;
            if (actor->frame == 90)
                actor->frame = 322;
            continue;
        }

        position_actor(&scene.layout->crew[i]);
        if (i == 0) {
            actor->frame =
                stcc_draw_turning_actor(scene.actor_style, actor->frame, actor->moving, mirrored);
        } else if (i == 1) {
            actor->frame = stcc_draw_actor(
                stcc_motion_clip(0), scene.actor_style, actor->frame, actor->moving, mirrored);
        } else if (!mirrored && i == 3 && scene.ticks > 112 && actor->frame < 322) {
            actor->frame += actor->moving;
            stcc_draw_recovery_mechanic(scene.actor_style, 322, 0, stcc_models.players[0]);
            if (actor->frame == 90)
                actor->frame = 322;
        } else {
            actor->frame = stcc_draw_recovery_mechanic(
                scene.actor_style, actor->frame, actor->moving, stcc_models.players[0]);
        }
        stcc_pop_matrix();
    }
}

static void side_camera(uint32_t target[3]) {
    uint32_t x = scene.vehicle.position[0] - 0x14ccc;

    if (scene.ticks == 0) {
        scene.position[1] = stcc_options.alternate_camera ? 0x44ac0 : 0x4978d;
        scene.camera_yaw = 0xc90f;
    }

    if (scene.ticks <= 107) {
        scene.position[1] -= 0x4c8;
    } else if (scene.ticks <= 314) {
        scene.camera_yaw = stcc_wrap_angle(scene.camera_yaw - 0x2e9);
        scene.position[1] += 0x13c;
        x -= (scene.ticks - 107) * 0x5e;
    } else if (scene.ticks <= 521) {
        scene.camera_yaw = stcc_wrap_angle(scene.camera_yaw - 0x12a);
        scene.position[1] += 0x1da;
        x = scene.vehicle.position[0] + (scene.ticks - 314) * 0x5e - 0x19999;
    } else {
        scene.camera_yaw = stcc_wrap_angle(stcc_q16_quotient(scene.camera_yaw - 0x3243f, 0xcf0000));
    }

    scene.position[0] = x + stcc_scaled_cos(scene.camera_yaw, 0xb333);
    scene.position[2] = scene.vehicle.position[2] + stcc_scaled_sin(scene.camera_yaw, 0x18000);
    aim_at(target);
}

static void pit_camera(void) {
    uint32_t target[3] = {
        scene.vehicle.position[0], scene.vehicle.position[1] + 0x10000, scene.vehicle.position[2]};
    if (!scene.layout->mirrored) {
        side_camera(target);
        return;
    }

    if (scene.ticks == 0) {
        scene.position[1] = 0x2c5a1;
        scene.camera_yaw = 0x25b2f;
    }

    if (scene.follow_car) {
        if (scene.moving_camera) {
            scene.camera_speed += 0x164;
            scene.position[0] += scene.camera_speed;
            scene.position[2] += scene.vehicle.velocity[2] - 0x1da12;
            aim_at(target);
        } else {
            const uint32_t *stage = scene.layout->stage_origin;
            scene.position[0] = stage[0] + 0x30000;
            scene.position[1] = stage[1] + 0x1ae14;
            scene.position[2] = stage[2] + 0x10000;
            aim_at(scene.vehicle.position);
        }
        return;
    }

    uint32_t z = scene.vehicle.position[2];
    if (scene.ticks <= 107) {
        scene.camera_yaw = stcc_wrap_angle(scene.camera_yaw - 0x5a3);
        scene.position[1] -= 0x132;
        z += 0x20000;
    } else if (scene.ticks <= 201) {
        scene.camera_yaw = stcc_wrap_angle(scene.camera_yaw - 0x447);
        z += 0x20000;
        target[0] += 0x219;
    } else {
        scene.camera_yaw = stcc_wrap_angle(scene.camera_yaw + 0x606);
        target[0] -= 0x219;
    }

    scene.position[0] =
        scene.vehicle.position[0] - 0x18000 + stcc_scaled_cos(scene.camera_yaw, 0x28000);
    scene.position[2] = z + stcc_q16_sin(scene.camera_yaw);
    aim_at(target);

    if (scene.ticks == 201)
        scene.camera_yaw = 0u - scene.camera_yaw;

    if (scene.ticks > 201 && scene.pit_frame == 315) {
        uint32_t forward = stcc_scaled_cos(scene.camera_yaw, 0x30000);
        uint32_t lateral = stcc_q16_sin(scene.camera_yaw);
        uint32_t length =
            stcc_q16_sqrt(stcc_q16_mul(lateral, lateral) + stcc_q16_mul(forward, forward));
        scene.camera_speed = (uint32_t)(((int64_t)stcc_i32(length) * 0x2182a) / 0x590000);
        scene.follow_car = true;
    }
}

static void draw_pit(void) {
    scene.vehicle.kind = stcc_grid.body[0].kind;
    scene.vehicle.display_kind = STCC_DISPLAY_PLAYER;
    update_pit_crew();

    stcc_scene_identity();
    pit_camera();
    stcc_draw_course(STCC_COURSE_CINEMATIC);
    stcc_update_sky(0);

    scene.vehicle.position[1] += 0x2e14;
    for (unsigned i = 0; i < 4; ++i)
        scene.vehicle.height[i] -= 0x2e14;
    stcc_draw_vehicle(&scene.vehicle, 1);

    stcc_scene_translate(scene.layout->stage_origin);
    stcc_scene_rotate(STCC_Y, scene.layout->yaw);
    if (scene.layout->mirrored)
        draw_props(pit_props, sizeof pit_props / sizeof *pit_props, STCC_MESH_OBJECT);
    if (scene.vehicle.kind < STCC_KIND_PROTO_ALT)
        draw_pit_crew();
}

static void pit_pose(void) {
    stcc_sample_pit(&scene.vehicle, scene.pit_frame);
    scene.vehicle.position[0] += scene.layout->car_origin[0];
    scene.vehicle.position[2] += scene.layout->car_origin[2];
    scene.vehicle.velocity[2] += 0x1da12;
    if (!scene.layout->mirrored || scene.phase == PIT_APPROACH) {
        scene.vehicle.compression[1] = 0x3e80000;
        scene.vehicle.compression[3] = 0x3e80000;
    }
}

static void approach(void) {
    pit_pose();
    if (!scene.ticks)
        stcc_trigger_sound(89);

    unsigned stop = scene.layout->mirrored ? 270 : 332;
    if (scene.pit_frame >= stop) {
        scene.lift_tick = 0;
        scene.phase = PIT_LIFT;
        memset(scene.vehicle.velocity, 0, sizeof scene.vehicle.velocity);
    } else {
        ++scene.pit_frame;
    }

    draw_pit();
    if (scene.crew[1].frame == 95)
        scene.crew[1].moving = false;
}

static void begin_pit(void) {
    unsigned course = stcc_active_course();
    if (course >= sizeof course_layout / sizeof *course_layout)
        stcc_fatal("Unknown pit layout");

    begin_shot(PIT_APPROACH);
    scene.layout = &pit_layouts[course_layout[course]];
    scene.moving_camera = !scene.moving_camera;
    scene.follow_car = false;
    scene.recovery_roll = scene.recovery_height = 0;
    scene.pit_frame = scene.layout->mirrored ? 192 : 254;

    scene.crew[0] = (CrewAnimation){53, false};
    scene.crew[1] = (CrewAnimation){30, false};
    for (unsigned i = 2; i < 6; ++i) {
        scene.crew[i] = (CrewAnimation){(stcc_random() >> 2) & 15, false};
        place_wheel(i, false);
    }

    if ((course >= 1 && course <= 3) || course == 6)
        stcc_control_sound(STCC_SFX_CROWD_VOLUME, 127);
    approach();
}

static void apply_recovery_offset(void) {
    scene.vehicle.position[1] += scene.recovery_height;
    scene.vehicle.rotation[2] += scene.recovery_roll;
}

static void lift_car(void) {
    unsigned tick;
    pit_pose();
    tick = scene.lift_tick;
    if (tick < 5) {
        if (!tick)
            stcc_trigger_sound(92);
        scene.recovery_height += 0x28f;
    } else if (tick >= 7 && tick < 27) {
        if (tick == 7)
            stcc_trigger_sound(92);
        scene.recovery_roll -= 0xe4;
        scene.recovery_height += 0x20c;
    } else if (tick < 32) {
        scene.recovery_roll += 0xe4;
        scene.recovery_height -= 0x83;
    } else if (tick >= 40 && tick < 60) {
        if (tick == 40)
            stcc_trigger_sound(92);
        scene.recovery_roll += 0xc8;
        scene.recovery_height += 0x1eb;
    } else if (tick < 65) {
        scene.recovery_roll -= 0x157;
        scene.recovery_height -= 0x83;
    } else if (tick >= 67 && tick < 72) {
        scene.recovery_roll += 0xe4;
        scene.recovery_height += 0x106;
    }
    apply_recovery_offset();
    scene.lift_tick += 1;
    draw_pit();
    if (scene.crew[1].frame == 185) {
        scene.lift_tick = 0;
        scene.phase = PIT_LOWER;
    }
}

static void lower_car(void) {
    unsigned tick = scene.lift_tick;
    if (tick < 5) {
        if (!tick)
            stcc_trigger_sound(93);
        scene.recovery_roll -= 0x23b;
        scene.recovery_height -= 0x7ae;
        if (scene.layout->mirrored)
            scene.pit_frame = 300;
    } else if (tick < 10) {
        if (tick == 5)
            stcc_trigger_sound(93);
        scene.recovery_roll += 0x23b;
        scene.recovery_height -= 0x7ae;
        if (scene.layout->mirrored)
            scene.pit_frame = 307;
    } else if (tick < 12) {
        scene.recovery_roll = 0;
        scene.recovery_height -= 0x51e;
        if (scene.layout->mirrored)
            scene.pit_frame = 315;
    } else {
        stcc_trigger_sound(81);
        scene.phase = PIT_DEPART;
    }
    scene.lift_tick += 1;
    pit_pose();
    apply_recovery_offset();
    draw_pit();
}

static void depart(void) {
    pit_pose();
    if (scene.pit_frame >= 400) {
        stcc_control_sound(STCC_SFX_CROWD_VOLUME, 0);
        scene.phase = CINEMATIC_START;
    } else
        scene.pit_frame += 1;
    draw_pit();
}

bool stcc_update_pit(void) {
    switch (scene.phase) {
    case CINEMATIC_START:
        begin_pit();
        break;
    case PIT_APPROACH:
        approach();
        break;
    case PIT_LIFT:
        lift_car();
        break;
    case PIT_LOWER:
        lower_car();
        break;
    case PIT_DEPART:
        depart();
        break;
    default:
        stcc_fatal("Recovery entered the qualifying garage");
    }

    ++scene.ticks;
    return scene.phase != CINEMATIC_START;
}
