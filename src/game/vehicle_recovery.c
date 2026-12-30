#include "geometry_view.h"
#include "race_ranking.h"
#include "race_records.h"
#include "cinematic.h"
#include "sound_events.h"
#include "simulation_math.h"
#include "vehicle_body.h"
#include "scene_playback.h"
#include "session_control.h"
#include "track_scene.h"
#include "vehicle_parameters.h"
#include "math3d.h"
#include "game_error.h"
#include "fixed_point.h"
#include "track_geometry.h"
#include "fixed_trig.h"
#include "effect_types.h"

#include "vehicle_recovery.h"

/* Any wheel on a pit entry schedules the first player's recovery. */
void stcc_schedule_recovery(void) {
    const StccWheelSurfaces *surfaces = &stcc_grid.body[0].pose.surfaces;
    for (unsigned wheel = 0; wheel < 4; ++wheel) {
        if ((surfaces->wheel[wheel] & STCC_MATERIAL_MASK) != STCC_MATERIAL_PIT)
            continue;

        EffectData *effect = stcc_effect_add(EFFECT_RECOVERY);
        if (effect)
            effect->recovery.state = RECOVERY_BEGIN;
        return;
    }
}

static void recovery_begin(RecoveryCar *car) {
    static const uint32_t speeds[] = {
        0x2e14, 0x2e14, 0x1eb8, 0x147a, 0x2e14, 0x1eb8, 0x147a, 0x2e14};
    static const int durations[] = {398, 398, 398, 380, 398, 398, 380, 398};

    stcc_session.motion_override = true;
    stcc_session.view[0].active = false;
    stcc_start_cinematic();

    const StccVehicleBody *body = &stcc_grid.body[0];
    unsigned course = stcc_track_scene.course;
    if (course >= sizeof speeds / sizeof speeds[0])
        stcc_fatal("No recovery line for this course");

    /* The pit phase starts with the low half of the player's segment.
     * After a driver handoff that same field held the opponent speed. */
    uint32_t segment =
        body->role == STCC_BODY_PLAYER ? body->motion.player.segment : body->motion.opponent.speed;
    car->phase = segment << 16;
    car->speed = speeds[course];
    car->ticks = durations[course];
    car->state = RECOVERY_ALIGN;
    stcc_quiet_menu_sounds();
}

static StccPathPoint pit_target(const StccPathPoint *path, unsigned segment, uint32_t phase) {
    uint32_t weights[4];
    stcc_spline_weights(phase & 0xffffu, weights);

    /* Recovery truncates each weighted coordinate before addition. */
    StccPathPoint target = {0};
    for (unsigned i = 0; i < 4; ++i) {
        const StccPathPoint *point = &path[(segment + i) % STCC_COURSE_SEGMENTS];
        target.x += stcc_q16_mul(weights[i], point->x);
        target.z += stcc_q16_mul(weights[i], point->z);
    }
    return target;
}

static void
align_with_pit(RecoveryCar *car, StccVehicleBody *body, StccPathPoint target, uint32_t heading) {
    uint32_t yaw = body->rotation[1];
    uint32_t difference = (stcc_i32(heading) < stcc_i32(yaw) ? heading + 0x6487e : heading) - yaw;
    if (stcc_i32(difference) < 0x51e || stcc_i32(difference) > 0x64360)
        body->rotation[1] = heading;
    else
        body->rotation[1] =
            stcc_wrap_angle(yaw + (stcc_i32(difference) < 0x32440 ? 0x51eu : 0u - 0x51e));

    uint32_t x = body->position[0], z = body->position[2];
    body->position[0] = stcc_q16_mul(target.x, 0x51e) + stcc_q16_mul(x, 0xfae1);
    body->position[2] = stcc_q16_mul(target.z, 0x51e) + stcc_q16_mul(z, 0xfae1);
    body->velocity[0] = body->position[0] - x;
    body->velocity[2] = body->position[2] - z;

    const uint32_t gap[3] = {body->position[0] - target.x, 0, body->position[2] - target.z};
    if (car->ticks <= 299 ||
        (body->rotation[1] == heading && stcc_vector_shorter_than(gap, 0x20000)))
        car->state = RECOVERY_FOLLOW;
}

static void recovery_follow(RecoveryCar *car) {
    const StccPathPoint *path = stcc_pit_path();
    int section = stcc_i16((uint16_t)(car->phase >> 16));
    /* A phase up to one lap before the start still wraps onto the circuit. */
    if (section < -STCC_COURSE_SEGMENTS)
        stcc_fatal("Recovery phase precedes the pit path");

    unsigned segment = (unsigned)(section + STCC_COURSE_SEGMENTS) % STCC_COURSE_SEGMENTS;
    StccPathPoint target = pit_target(path, segment, car->phase);
    StccVehicleBody *body = &stcc_grid.body[0];

    if (car->state == RECOVERY_ALIGN) {
        unsigned next = (segment + 1) % STCC_COURSE_SEGMENTS;
        uint32_t heading =
            stcc_q16_atan2(path[segment].x - path[next].x, path[next].z - path[segment].z);
        align_with_pit(car, body, target, heading);
    } else {
        uint32_t dx = target.x - body->position[0];
        uint32_t dz = target.z - body->position[2];
        body->position[0] = target.x;
        body->position[2] = target.z;
        body->velocity[0] = dx;
        body->velocity[2] = dz;
        if (stcc_i32(stcc_q16_sqrt(stcc_q16_mul(dx, dx) + stcc_q16_mul(dz, dz))) > 16)
            body->rotation[1] = stcc_q16_atan2(0u - dx, dz);
    }

    car->phase += car->speed;
    if (stcc_i32(car->phase) >= STCC_COURSE_SEGMENTS << 16)
        car->phase -= STCC_COURSE_SEGMENTS << 16;
    if (car->ticks < 10)
        car->speed = 0x4ccc;
    --car->ticks;
}

int stcc_recovery_update(RecoveryCar *car) {
    if (car->state == RECOVERY_FINISHED)
        return 0;
    if (car->state == RECOVERY_BEGIN) {
        recovery_begin(car);
        return 1;
    }

    StccVehicleParameters *parameters = stcc_vehicle_parameters(0);
    if (!parameters)
        stcc_fatal("Recovery requires the player's vehicle parameters");

    stcc_apply_view_scale();
    recovery_follow(car);
    if (stcc_update_pit() && stcc_session.motion_override)
        return 1;

    stcc_control_sound(STCC_SFX_CROWD_VOLUME, 0);
    stcc_session.motion_override = false;
    stcc_session.view[0].active = true;
    if (stcc_race_stats.hud[0].phase != STCC_HUD_BEGIN)
        --stcc_race_stats.hud[0].phase;

    stcc_vehicle_reset_grip(parameters);
    car->state = RECOVERY_FINISHED;
    return 1;
}
