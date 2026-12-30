#include "car_variants.h"
#include "track_geometry.h"
#include "vehicle_draw.h"
#include "session_control.h"
#include "race_options.h"
#include "vehicle_effects.h"
#include "math3d.h"
#include "matrix.h"
#include "fixed_trig.h"
#include "model_resource.h"
#include "model_geometry.h"
#include "model_owners.h"
#include "timer.h"
#include "display.h"
#include "game_error.h"
#include "simulation_math.h"

/* Sector lookup and wheel attachment points from the vehicle models. */
static const uint8_t sectors[4][8] = {
    {24, 22, 20, 16, 12, 0, 17, 13},
    {2, 4, 6, 8, 12, 0, 9, 13},
    {25, 23, 21, 19, 15, 1, 18, 14},
    {3, 5, 7, 11, 15, 1, 10, 14},
};

/* The left and right wheels mirror each other across the car. The front
 * and rear axle widths and distances from the origin can differ. */
typedef struct WheelLayout {
    StccPathPoint front, rear;
    uint32_t height;
} WheelLayout;

static const WheelLayout wheels[] = {
    {{0xb20cu, 0x14c74u}, {0xb20cu, -0x14c74u}, -0x3333u}, /* Alfa */
    {{0xb4fdu, 0x15851u}, {0xb4fdu, -0x15851u}, -0x3333u}, /* Mercedes */
    {{0xb501u, 0x14d70u}, {0xb501u, -0x14d70u}, -0x3333u}, /* Opel */
    {{0xcb85u, 0x14666u}, {0xcb85u, -0x14666u}, -0x3333u}, /* Supra */
    {{0xbac7u, 0x14e3bu}, {0xbac7u, -0x14e3bu}, -0x3333u}, /* Supra alternate */
    {{0xc5e3u, 0x145e3u}, {0xc5e3u, -0x148a7u}, -0x526eu}, /* Lead */
    {{0xc5e3u, 0x145e3u}, {0xc5e3u, -0x148a7u}, -0x3333u}, /* Celica / Delta */
    {{0xae83u, 0x152deu}, {0xb1bdu, -0x149c7u}, -0x3333u}, /* Prototype */
};

static const uint8_t wheel_layout[STCC_KIND_COUNT] = {0, 0, 1, 1, 2, 2, 3, 4, 5, 6, 6, 7, 7};

static uint32_t special_frame, special_slot;

static int detail_level(uint32_t distance) {
    static const uint32_t limits[] = {0x400000, 0x300000, 0x200000, 0x100000, 0};
    unsigned i;
    for (i = 0; i < 5; ++i)
        if (stcc_i32(distance) > stcc_i32(limits[i]))
            return (int)i;
    return -1;
}

static unsigned view_sector(const uint32_t direction[3]) {
    uint32_t x = direction[0], y = direction[1];
    unsigned sign = 0, column;
    const int32_t z = stcc_i32(direction[2]);
    if (stcc_i32(x) < 0) {
        sign = 1;
        x = 0u - x;
    }
    if (stcc_i32(y) < 0) {
        sign += 2;
        y = 0u - y;
    }
    if (stcc_i32(y) < 0x578d) {
        if (z < -0xb504)
            column = stcc_i32(x) > 0x578d ? 2u : stcc_i32(x) < 0x2c71 ? 0u : 1u;
        else
            column = z > 0xb504 ? 4u : 3u;
    } else
        column = z < -0xb504 ? 5u : z > 0xb504 ? 7u : 6u;
    return sectors[sign][column] + 5u;
}

static void translate_vehicle(const StccVehiclePose *car) {
    uint32_t translation[3] = {car->position[0], car->position[1] + 0x1999u, car->position[2]};
    stcc_scene_translate(translation);
}

/* The ranking and rendering paths use the same projected diameter. */
uint32_t stcc_vehicle_screen_size(const StccVehiclePose *car) {
    const uint32_t radius = 0x20000;
    const uint32_t limits[2] = {0x1400000, 0xf00000};
    uint32_t position[3];
    stcc_transform_point(position, stcc_current_matrix(), car->position);
    uint32_t depth = position[2] + radius;
    if (stcc_i32(depth) <= 0)
        return UINT32_MAX;

    uint32_t reciprocal = stcc_q16_ratio(0x10000, depth);
    uint32_t extent = 0;
    for (unsigned axis = 0; axis < 2; ++axis) {
        uint32_t focal = axis ? stcc_run.vehicle_scale.vertical : stcc_run.vehicle_scale.horizontal;
        uint32_t scale = stcc_q16_mul(focal, reciprocal);
        uint32_t offset = stcc_q16_mul(position[axis], scale);
        extent = stcc_q16_mul(radius, scale);
        if (stcc_i32(stcc_abs32(offset)) > stcc_i32(limits[axis] + extent))
            return UINT32_MAX;
    }
    return 2u * extent;
}

static void draw_body(StccModelResource *model, const StccVehiclePose *car) {
    uint32_t direction[3];
    stcc_view_origin(direction, stcc_current_matrix());
    stcc_vector_normalize(direction, direction);

    stcc_submit_model(model, car->brake_lamp ? 33 : 1, STCC_MESH_CAR_BODY);
    stcc_submit_model(model, view_sector(direction), STCC_MESH_CAR_BODY);
}

static void draw_wheels(StccModelResource *model, const StccVehiclePose *car) {
    if (car->kind >= STCC_KIND_COUNT)
        stcc_fatal("Vehicle kind has no wheel attachment points");

    const WheelLayout *layout = &wheels[wheel_layout[car->kind]];
    for (unsigned i = 0; i < 4; ++i) {
        bool front = i < 2;
        bool right = (i & 1u) != 0;
        const StccPathPoint *axle = front ? &layout->front : &layout->rear;
        uint32_t position[3] = {
            right ? axle->x : 0u - axle->x, layout->height + car->compression[i], axle->z};

        stcc_push_matrix();
        stcc_scene_translate(position);
        if (front)
            stcc_scene_rotate(STCC_Y, car->display_turn);
        if (right)
            stcc_scene_rotate(STCC_Y, 0x3243f);
        stcc_scene_rotate(STCC_X, right ? car->wheel_angle : 0u - car->wheel_angle);
        stcc_submit_model(model, front ? 2 : 3, STCC_MESH_OBJECT);
        stcc_pop_matrix();
    }
}

static void draw_shadow(StccModelResource *model, const StccVehiclePose *car) {
    const uint32_t *height = car->height;
    uint32_t angles[3] = {stcc_sar32(height[0] - height[2] - height[3] + height[1], 1),
                          car->rotation[1],
                          stcc_sar32(height[0] - height[1] - height[3] + height[2], 1)};
    uint32_t scales[3] = {stcc_scaled_cos(car->rotation[0], 0x29999),
                          0x10000,
                          stcc_scaled_cos(car->rotation[2], 0x16666)};
    for (unsigned axis = 0; axis < 3; ++axis)
        angles[axis] = stcc_q16_ratio(angles[axis], scales[axis]);

    uint32_t average = stcc_sar32(height[0] + height[1] + height[2] + height[3], 2);
    uint32_t offset[3] = {0, average - 0x1eb7u, 0};
    stcc_push_matrix();
    stcc_scene_translate(offset);
    stcc_scene_rotate_euler(angles);
    stcc_submit_model(model, 0, STCC_MESH_SHADOW);
    stcc_pop_matrix();
}

static void animate_special_car(void) {
    special_frame += 3;
    if (special_frame >= 14)
        special_frame -= 14;
    stcc_submit_model(stcc_car_model(STCC_DISPLAY_LEAD), 34 + special_frame, STCC_MESH_OBJECT);

    if (++special_slot >= 10)
        special_slot = 0;
    stcc_select_lead_frame(special_slot);
}

void stcc_draw_vehicle(const StccVehiclePose *car, int detailed) {
    if (!car)
        stcc_fatal("Vehicle drawing requires display data");

    StccModelResource *model = stcc_car_model(car->display_kind);
    int level = detail_level(stcc_vehicle_screen_size(car));
    if (level < 0)
        return;

    if (stcc_frame_due()) {
        if (stcc_options.game_mode == STCC_MODE_TIME_TRIAL && car->entity == 1 &&
            car->kind != STCC_KIND_LEAD && (stcc_run.update_count & 4u))
            return;

        stcc_push_matrix();
        translate_vehicle(car);
        if (level <= 2 && detailed)
            draw_shadow(model, car);

        stcc_scene_rotate_euler(car->rotation);
        if (level <= 2 && detailed) {
            draw_body(model, car);
            draw_wheels(model, car);
        } else {
            stcc_submit_model(model, level <= 3 ? 4 : 31, STCC_MESH_OBJECT);
        }
        if (car->kind == STCC_KIND_LEAD)
            animate_special_car();
        stcc_pop_matrix();
    }

    stcc_emit_vehicle_effects(car);
}

void stcc_draw_optional_vehicle(const StccVehiclePose *car) {
    if (!car)
        stcc_fatal("Optional vehicle requires display data");
    if (stcc_vehicle_disabled(car))
        return;

    stcc_push_matrix();
    translate_vehicle(car);
    stcc_scene_rotate_euler(car->rotation);
    stcc_submit_model(stcc_car_model(car->display_kind), 32, STCC_MESH_OBJECT);
    stcc_pop_matrix();
}

void stcc_draw_vehicle_marker(const StccVehiclePose *car) {
    if (stcc_vehicle_disabled(car))
        return;

    stcc_push_matrix();
    translate_vehicle(car);
    const uint32_t *matrix = stcc_current_matrix();
    if (stcc_i32(matrix[11]) > 0) {
        uint32_t depth = matrix[11] >> 16;
        if (depth > 31)
            depth = 31;
        StccVehicleMarker marker = {.camera_x = matrix[3],
                                    .outline = stcc_display_color(0x7fff, stcc_display.format),
                                    .fill =
                                        stcc_display_color(depth * 32u + 31u, stcc_display.format)};
        stcc_add_marker(marker);
    }
    stcc_pop_matrix();
}
