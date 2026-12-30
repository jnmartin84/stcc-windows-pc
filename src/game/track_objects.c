#include "session_control.h"
#include "track_objects.h"
#include "track_object_spawns.h"
#include "file_bytes.h"
#include "race_ranking.h"
#include "race_rules.h"
#include "vehicle_pose.h"
#include "track_geometry.h"
#include "model_owners.h"
#include "model_geometry.h"
#include "track_scene.h"
#include "matrix.h"
#include "math3d.h"
#include "fixed_trig.h"
#include "fixed_point.h"
#include "sound_events.h"
#include "game_error.h"
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

typedef enum ObjectPhase {
    OBJECT_INACTIVE,
    OBJECT_DISTANT,
    OBJECT_FALLING,
    OBJECT_OFF_TRACK,
    OBJECT_BOUNCING,
    OBJECT_NEAR
} ObjectPhase;

typedef struct TrackObject {
    ObjectPhase phase;
    uint32_t position[3], rotation[3], velocity[3], spin[3];
    uint32_t section, previous_depth;
    uint8_t kind;
    bool struck;
} TrackObject;

typedef struct ObjectCar {
    const StccVehiclePose *pose;
    uint32_t cosine, sine;
    uint32_t lateral_offset, longitudinal_offset;
} ObjectCar;

static TrackObject *objects;
static unsigned capacity, count, remaining;
static const StccModelResource *object_model;
static ObjectCar nearby[3];
static unsigned nearby_count;

static const uint8_t model_headers[] = {0, 28, 29};
static const uint32_t score_intact[] = {0x3851, 0xcccc, 0x2cccc};
static const uint32_t score_struck[] = {0, 0xffff3334, 0xfffd3334};

void stcc_clear_track_objects(void) {
    /* Keep the last score available to the results screen. */
    count = 0;
    object_model = NULL;
}

void stcc_release_track_objects(void) {
    stcc_clear_track_objects();
    free(objects);
    objects = NULL;
    capacity = remaining = nearby_count = 0;
}

void stcc_forget_object_model(const StccModelResource *model) {
    if (object_model == model)
        object_model = NULL;
}

static void start_objects(unsigned required) {
    if (required > capacity) {
        free(objects);
        objects = calloc(required, sizeof *objects);
        if (!objects)
            stcc_fatal("Track object allocation failed");
        capacity = required;
    } else if (required) {
        memset(objects, 0, required * sizeof *objects);
    }

    count = remaining = required;
    nearby_count = 0;
    object_model = stcc_models.frontend;
    if (count && !object_model)
        stcc_fatal("Missing track object model");
}

/* Consecutive placements share the last nonzero height correction. */
static uint32_t place_object(TrackObject *object, const Spawn *spawn, uint32_t correction) {
    if (spawn->kind >= sizeof model_headers / sizeof *model_headers)
        stcc_fatal("Invalid track object kind");
    unsigned header = model_headers[spawn->kind];
    if (!stcc_model_part(object_model, header))
        stcc_fatal("Missing track object mesh");

    object->phase = OBJECT_NEAR;
    object->kind = spawn->kind;
    memcpy(object->position, spawn->position, sizeof object->position);

    StccTrackContact hit;
    stcc_sample_track(&hit, object->position, object->position, 0);
    object->section = hit.segment;
    if (hit.depth)
        correction = hit.depth;
    object->position[1] += correction;
    return correction;
}

void stcc_spawn_course_objects(unsigned course) {
    if (course >= sizeof courses / sizeof *courses || courses[course].count > 30)
        stcc_fatal("Invalid course object list");

    start_objects(courses[course].count);
    uint32_t correction = 0;
    for (unsigned i = 0; i < count; ++i)
        correction = place_object(&objects[i], &courses[course].records[i], correction);
}

void stcc_spawn_pylons(const uint8_t *records, unsigned placements) {
    start_objects(placements);
    uint32_t correction = 0;
    for (unsigned i = 0; i < count; ++i) {
        const uint8_t *record = records + 16 * i;
        Spawn spawn = {
            {stcc_read_le32(record), stcc_read_le32(record + 4), stcc_read_le32(record + 8)},
            stcc_read_le32(record + 12)};
        correction = place_object(&objects[i], &spawn, correction);
    }
}

static void prepare_contacts(void) {
    nearby_count = stcc_race.participant_count;
    if (nearby_count > sizeof nearby / sizeof *nearby)
        nearby_count = sizeof nearby / sizeof *nearby;

    for (unsigned i = 0; i < nearby_count; ++i) {
        const StccVehiclePose *pose = stcc_grid.nearby[i];
        if (!pose)
            stcc_fatal("Missing nearby car for track object contact");

        ObjectCar *car = &nearby[i];
        car->pose = pose;
        car->cosine = stcc_q16_cos(pose->rotation[1]);
        car->sine = stcc_q16_sin(pose->rotation[1]);
        car->lateral_offset = 0u - (stcc_q16_mul(car->sine, pose->position[2]) +
                                    stcc_q16_mul(car->cosine, pose->position[0]));
        car->longitudinal_offset = stcc_q16_mul(car->sine, pose->position[0]) -
                                   stcc_q16_mul(car->cosine, pose->position[2]);
    }
}

/* The car rectangle has rounded ends. Each product is truncated separately.
 * Negate the sine before multiplying to preserve negative fractional terms. */
static bool touches_car(const uint32_t position[3], const ObjectCar *car) {
    const uint32_t *center = car->pose->position;
    if (stcc_i32(stcc_abs32(center[0] - position[0])) > 0xa0000 ||
        stcc_i32(stcc_abs32(center[2] - position[2])) > 0xa0000)
        return false;

    uint32_t x = stcc_abs32(car->lateral_offset + stcc_q16_mul(position[2], car->sine) +
                            stcc_q16_mul(position[0], car->cosine));
    uint32_t z = stcc_abs32(car->longitudinal_offset + stcc_q16_mul(position[2], car->cosine) -
                            0x20000 + stcc_q16_mul(position[0], 0u - car->sine));
    if (stcc_i32(x) < 0xe000 && stcc_i32(z) < 0x16666)
        return true;

    x -= 0xe000;
    if (stcc_i32(x) > 0x40000 || stcc_i32(z) > 0x40000)
        return false;
    return stcc_i32(stcc_q16_mul(z, z) + stcc_q16_mul(x, x)) <= 0x1f5c1;
}

static void draw_model(const TrackObject *object) {
    stcc_scene_rotate(STCC_Y, object->rotation[1]);
    stcc_scene_rotate(STCC_X, object->rotation[0]);
    stcc_scene_scale(0x18000, 0x18000, 0x18000);
    stcc_submit_model(object_model, model_headers[object->kind], STCC_MESH_OBJECT);
}

static void move_with_gravity(TrackObject *object) {
    object->velocity[1] -= 0x85cu;
    for (unsigned axis = 0; axis < 3; ++axis) {
        object->position[axis] += object->velocity[axis];
        object->rotation[axis] = stcc_wrap_angle(object->rotation[axis] + object->spin[axis]);
    }
}

static void bounce(TrackObject *object, const uint32_t normal[3], bool damp) {
    uint32_t amount = stcc_q16_mul(stcc_q16_dot(object->velocity, normal), 0xfffe0000);
    for (unsigned axis = 0; axis < 3; ++axis) {
        object->velocity[axis] += stcc_q16_mul(normal[axis], amount);
        if (damp)
            object->velocity[axis] = stcc_q16_mul(object->velocity[axis], 0xb333);
    }
    if (damp)
        object->velocity[1] -= 0x85cu;
}

static void launch_object(TrackObject *object, const ObjectCar *contact) {
    const StccVehiclePose *car = contact->pose;
    uint32_t speed = stcc_vector_length(car->velocity);

    uint32_t launch = stcc_q16_mul(speed, 0x7333) + 0xcccc;
    uint32_t angle = stcc_i32(launch) > 0x26666
                         ? 0x506c
                         : stcc_q16_mul(stcc_q16_mul(launch - 0x6666, 0x1999) + 0x1999, 0x1921f);
    uint32_t vertical = stcc_scaled_sin(angle, launch);
    uint32_t horizontal = stcc_scaled_cos(angle, launch);

    uint32_t offset[3] = {
        object->position[0] - car->position[0], 0, object->position[2] - car->position[2]};
    stcc_vector_scale_to(object->velocity, offset, horizontal);
    object->phase = OBJECT_BOUNCING;
    object->velocity[1] = vertical;

    uint32_t axis[3] = {0u - contact->sine, 0, contact->cosine};
    object->spin[0] = stcc_q16_mul(launch, 0x1999);
    object->spin[1] = stcc_q16_mul(stcc_q16_dot(object->velocity, axis), 0x1999);
}

static void check_contacts(TrackObject *object) {
    for (unsigned i = 0; i < nearby_count; ++i) {
        if (!touches_car(object->position, &nearby[i]))
            continue;
        if (!object->struck) {
            --remaining;
            object->struck = true;
        }
        launch_object(object, &nearby[i]);
        if (i == 0)
            stcc_trigger_sound(STCC_SFX_FIRST_WALL_IMPACT);
    }
}

static void land_object(TrackObject *object, const uint32_t next[3], const StccTrackContact *hit) {
    object->phase = OBJECT_NEAR;
    for (unsigned i = 0; i < 3; ++i) {
        object->position[i] = next[i] + stcc_q16_mul(hit->normal[i], hit->depth);
        object->velocity[i] = 0;
    }

    uint32_t pitch = object->rotation[0];
    if (stcc_i32(stcc_abs32(pitch)) < 0x860a) {
        object->rotation[0] = 0;
    } else {
        object->rotation[0] = 0x1f6a7;
        if (stcc_i32(pitch) <= 0)
            object->rotation[1] = stcc_wrap_angle(object->rotation[1] + 0x3243f);
        object->position[1] += 0x4ccc;
    }
}

static void step_airborne(TrackObject *object) {
    uint32_t next[3];
    for (unsigned i = 0; i < 3; ++i)
        next[i] = object->position[i] + object->velocity[i];
    next[1] -= stcc_i32(stcc_abs32(object->rotation[0])) < 0x860a ? 0x42eu : 0x50fbu;

    StccTrackContact hit;
    stcc_sample_track(&hit, next, object->position, object->section);
    object->section = hit.segment;
    bool missed = (hit.surface & STCC_SURFACE_MISSING) != 0;

    if (object->phase == OBJECT_OFF_TRACK) {
        if (missed)
            object->phase = OBJECT_FALLING;
        else if (!hit.wall)
            object->phase = OBJECT_BOUNCING;
        move_with_gravity(object);
        return;
    }

    if (missed) {
        object->phase = OBJECT_INACTIVE;
    } else if (stcc_i32(hit.depth) <= 0) {
        object->previous_depth = hit.depth;
        move_with_gravity(object);
    } else if (!hit.wall) {
        bounce(object, hit.normal, true);
        if (stcc_i32(object->velocity[1]) < 0)
            land_object(object, next, &hit);
    } else {
        if (stcc_i32(object->previous_depth) < -0x28000)
            object->phase = OBJECT_OFF_TRACK;
        else
            bounce(object, hit.normal, false);
        for (unsigned i = 0; i < 3; ++i)
            object->position[i] += object->velocity[i];
    }
}

static void advance(TrackObject *object) {
    /* Draw at the pre-update translation, with the updated rotation. */
    stcc_push_matrix();
    stcc_scene_translate(object->position);

    if (object->phase == OBJECT_NEAR || object->phase == OBJECT_DISTANT) {
        int32_t depth = stcc_i32(stcc_current_matrix()[11]);
        object->phase = depth > 0 && depth <= 0x640000 ? OBJECT_NEAR : OBJECT_DISTANT;
        if (object->phase == OBJECT_DISTANT) {
            stcc_pop_matrix();
            return;
        }
        check_contacts(object);
    } else if (object->phase == OBJECT_FALLING) {
        move_with_gravity(object);
        if (stcc_i32(object->position[1]) < -0x50000)
            object->phase = OBJECT_INACTIVE;
    } else {
        step_airborne(object);
        /* A bounce that misses the course exits with its translation
         * still active. Subsequent objects see it until the view resets. */
        if (object->phase == OBJECT_INACTIVE)
            return;
    }

    if (stcc_track_visible(object->section & 0xfff))
        draw_model(object);
    stcc_pop_matrix();
}

/* The first split view prepares contacts for the second view. Motion and
 * scoring advance once per pair, after the second camera is installed. */
void stcc_draw_track_objects(void) {
    if (!count)
        return;
    prepare_contacts();
    for (unsigned i = 0; i < count; ++i) {
        TrackObject *object = &objects[i];
        if (object->phase <= OBJECT_DISTANT || stcc_track_visible(object->section))
            continue;
        stcc_push_matrix();
        stcc_scene_translate(object->position);
        draw_model(object);
        stcc_pop_matrix();
    }
}

void stcc_update_track_objects(void) {
    if (!count)
        return;
    if (!stcc_session.paired_active)
        prepare_contacts();
    for (unsigned i = 0; i < count; ++i)
        if (objects[i].phase != OBJECT_INACTIVE)
            advance(&objects[i]);
}

unsigned stcc_objects_remaining(void) {
    return remaining;
}

uint32_t stcc_pylon_penalty(void) {
    uint32_t sum = 0;
    for (unsigned i = 0; i < count; ++i) {
        const TrackObject *object = &objects[i];
        sum += object->struck ? score_struck[object->kind] : score_intact[object->kind];
    }
    return stcc_q16_mul(sum, 0xeff0);
}
