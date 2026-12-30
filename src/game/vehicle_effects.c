#include "vehicle_effects.h"
#include "effect_types.h"
#include "native_state.h"
#include "fixed_point.h"
#include "game_error.h"
#include "math3d.h"
#include "matrix.h"
#include "model_geometry.h"
#include "model_owners.h"
#include <string.h>

/* The lead vehicle uses the ninth particle flag. A normal track reset
 * clears only the eight competitors. Surface marks belong to racers only. */
static uint8_t occupied[9];
static uint32_t surface_count[8];

void stcc_reset_vehicle_effects(void) {
    memset(occupied, 0, 8 * sizeof occupied[0]);
}

void stcc_reset_surface_effects(void) {
    memset(surface_count, 0, sizeof surface_count);
}

void stcc_vehicle_effects_initialize(void) {
    memset(occupied, 0, sizeof occupied);
    stcc_reset_surface_effects();
}

static unsigned compressed_wheels(const StccVehiclePose *car) {
    unsigned mask = 0;
    for (unsigned wheel = 0; wheel < 4; ++wheel)
        if (stcc_i32(car->compression[wheel]) >= 0x2e14)
            mask |= 1u << wheel;
    return mask;
}

static void spawn_particle(const StccVehiclePose *car, const uint32_t matrix[12], unsigned wheels) {
    EffectData *data = stcc_effect_add(EFFECT_PARTICLE);
    if (!data)
        return;

    VehicleEffect *effect = &data->particle;
    const uint32_t *compression = car->compression;
    uint32_t offset[3];
    if (wheels == 1 || wheels == 4 || wheels == 5) {
        offset[0] = 0xffff4ccdu;
        offset[1] = compression[wheels == 1 ? 0 : 2];
    } else if (wheels == 2 || wheels == 8 || wheels == 10) {
        offset[0] = 0xb333;
        offset[1] = compression[wheels == 2 ? 1 : 3];
    } else {
        unsigned axle = wheels == 3 ? 0 : 2;
        offset[0] = 0;
        offset[1] = stcc_sar32(compression[axle] + compression[axle + 1], 1);
    }
    offset[1] -= 0x8000;
    offset[2] = wheels <= 3 ? 0xc6e9u : 0xffff3917u;
    stcc_transform_point(effect->position, matrix, offset);
    effect->position[1] += 0x1999;

    /* Advance the race RNG exactly once, only after a successful spawn. */
    memcpy(effect->rotation, car->rotation, sizeof effect->rotation);
    effect->rotation[1] += stcc_wrap_angle(stcc_random() << 16);
    for (unsigned i = 0; i < 3; ++i)
        effect->velocity[i] = stcc_sar32(car->velocity[i], 1);
    effect->vehicle = car->slot;
    effect->ticks = 20;
    occupied[car->slot] = 1;
}

static unsigned surface_header(const StccVehiclePose *car, unsigned wheel) {
    /* Both wheels on a side use the rear wheel's complete surface code. */
    unsigned contact = car->surfaces.wheel[2 + (wheel & 1)] & STCC_SURFACE_CODE;
    return contact == 3 ? 1 : contact == 4 ? 2 : 0;
}

static void
spawn_surface_marks(const StccVehiclePose *car, const uint32_t matrix[12], uint32_t speed) {
    StccModelResource *model = stcc_models.frontend;
    for (int wheel = 3; wheel >= 0; --wheel) {
        unsigned header = surface_header(car, wheel);
        uint32_t compression = car->compression[wheel];
        if (!header || !compression)
            continue;

        /* Each successive wheel uses the previous wheel's scaled speed,
         * including when the effect pool is full. */
        if (stcc_i32(speed) > 0x1da12)
            speed = 0x1da12;
        speed = stcc_q16_mul(speed, stcc_q16_mul(compression, 0x27fff) + 0x8000);
        if (!stcc_model_part(model, header))
            stcc_fatal("Missing surface effect model");

        EffectData *data = stcc_effect_add(EFFECT_SURFACE);
        if (!data)
            continue;

        SurfaceEffect *effect = &data->surface;
        uint32_t offset[3] = {
            (wheel & 1) ? 0xb333u : 0xffff4ccdu, compression - 0x8000, wheel < 2 ? 0 : 0xfffeb334u};
        uint32_t point[3];
        stcc_transform_point(point, matrix, offset);
        uint32_t scale = stcc_q16_mul(speed, 0xcf5c);
        for (unsigned row = 0; row < 3; ++row) {
            unsigned base = row * 4;
            effect->matrix[base] = matrix[base];
            effect->matrix[base + 1] = stcc_q16_mul(matrix[base + 1], scale);
            effect->matrix[base + 2] = matrix[base + 2];
            effect->matrix[base + 3] = point[row];
        }
        effect->resource = model;
        effect->header = header;
        effect->vehicle = car->slot;
        effect->ticks = 10;
        ++surface_count[car->slot];
    }
}

void stcc_emit_vehicle_effects(const StccVehiclePose *car) {
    if (!car || car->slot >= 9)
        stcc_fatal("Vehicle effects require a racer or the lead car");

    unsigned wheels = occupied[car->slot] ? 0 : compressed_wheels(car);
    int surface = car->slot < 8 && stcc_i32(surface_count[car->slot]) < 10 &&
                  (surface_header(car, 0) || surface_header(car, 1));
    if (!wheels && !surface)
        return;
    const uint32_t horizontal[3] = {car->velocity[0], 0, car->velocity[2]};
    uint32_t speed = stcc_vector_length(horizontal);
    if (stcc_i32(speed) < 0x7684)
        return;

    uint32_t matrix[12];
    stcc_matrix_from_rotation(matrix, car->rotation);
    for (unsigned i = 0; i < 3; ++i)
        matrix[4 * i + 3] = car->position[i];
    if (wheels)
        spawn_particle(car, matrix, wheels);
    if (surface)
        spawn_surface_marks(car, matrix, speed);
}

void stcc_particle_draw(VehicleEffect *effect) {
    if (!effect->started || effect->frame > 14)
        return;
    StccModelResource *model = stcc_models.frontend;
    if (!model)
        stcc_fatal("Missing vehicle particle model");

    stcc_push_matrix();
    stcc_scene_translate(effect->position);
    stcc_scene_rotate_euler(effect->rotation);
    stcc_scene_scale(0x20000, 0x20000, 0x20000);
    stcc_submit_model(model, effect->frame + 3u, STCC_MESH_OBJECT);
    stcc_pop_matrix();
}

int stcc_particle_update(VehicleEffect *effect) {
    if (effect->ticks < -1)
        return 0;
    effect->started = 1;
    for (unsigned i = 0; i < 3; ++i)
        effect->position[i] += effect->velocity[i];

    if (effect->frame <= 14) {
        stcc_particle_draw(effect);
        ++effect->frame;
    }
    /* Expiration tests the old countdown. The slot remains occupied for
     * this update but the vehicle may spawn a new particle immediately. */
    if (effect->ticks-- < 0)
        occupied[effect->vehicle] = 0;
    return 1;
}

static void draw_mark(SurfaceEffect *effect) {
    static const uint32_t lifetime_scale[11] = {
        0x3333, 0x5999, 0x7333, 0x8ccc, 0xa666, 0xc000, 0xd999, 0xf333, 0x10000, 0x8000, 0};

    stcc_push_matrix();
    stcc_scene_compose(effect->matrix);
    int32_t depth = stcc_i32(stcc_current_matrix()[11]);
    if (depth > 0 && depth < 0x280000) {
        stcc_scene_scale(0x10000, lifetime_scale[effect->ticks], 0x10000);
        if (!effect->resource)
            stcc_fatal("Live surface mark lost its model");
        stcc_submit_model(effect->resource, effect->header, STCC_MESH_OBJECT);
    }
    stcc_pop_matrix();
}

int stcc_surface_update(SurfaceEffect *effect) {
    if (effect->ticks < 0)
        return 0;
    effect->started = 1;
    if (effect->ticks-- > 0)
        draw_mark(effect);
    else
        --surface_count[effect->vehicle];
    return 1;
}

void stcc_surface_draw(SurfaceEffect *effect) {
    if (effect->started && effect->ticks > 0)
        draw_mark(effect);
}
