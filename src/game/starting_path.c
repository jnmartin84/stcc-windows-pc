#include "car_variants.h"
#include "asset_path.h"
#include "file_bytes.h"
#include "simulation_math.h"
#include "vehicle_body.h"
#include "session_control.h"
#include "vehicle_parameters.h"
#include "starting_path.h"
#include "game_error.h"
#include "vehicle_motion.h"
#include "fixed_point.h"
#include "vehicle_pose.h"
#include "track_geometry.h"
#include "math3d.h"
#include "fixed_trig.h"
#include "track_guide.h"
#include "effect_types.h"
#include "model_owners.h"
#include "vehicle_draw.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

StccVehiclePose stcc_lead_car;

/* A 300-segment rolling line includes the first three points again so
 * a four-point spline crosses the finish line without special handling. */
enum {
    CENTER_LINE,
    LEFT_LINE,
    RIGHT_LINE,
    LINE_COUNT,
    PATH_POINTS = STCC_COURSE_SEGMENTS + 3
};

typedef struct StartingCar {
    StccVehicleBody *body;
    const StccPathPoint *line;
    uint32_t phase;
    unsigned segment;
} StartingCar;

typedef struct StartingConfig {
    unsigned line_set;
    uint32_t speed;
    unsigned setback;
    StccPathPoint lead_origin;
    int lead_ticks;
} StartingConfig;

/* A zero duration has no lead car. The ranking reel follows one indefinitely. */
static const StartingConfig configurations[] = {
    [1] = {1, 0x3333, 57, {0x45ba5, 0xfffb0000}, 150},
    [2] = {2, 0x4ccc, 54, {0}, 0},
    [3] = {3, 0x3333, 36, {0}, 0},
    [4] = {1, 0x3333, 57, {0x45ba5, 0xfffb0000}, 150},
    [5] = {2, 0x4ccc, 54, {0}, 0},
    [6] = {3, 0x3333, 36, {0}, 0},
    [7] = {7, 0x4ccc, 72, {0}, 0},
    [8] = {5, 0x23d7, 50, {0xec0000, 0}, 150},
    [STCC_RANKING_GRID] = {1, 0x4ccc, 63, {0x45ba5, 0xfffb0000}, -1}};

static const char *const path_names[][LINE_COUNT] = {
    [1] = {"ROLL_C1C.DAT", "ROLL_C1L.DAT", "ROLL_C1R.DAT"},
    [2] = {"ROLL_C1C.DAT", "ROLL_C2L.DAT", "ROLL_C2R.DAT"},
    [3] = {"ROLL_C1C.DAT", "ROLL_C3L.DAT", "ROLL_C3R.DAT"},
    [5] = {"ROLL_C5C.DAT", "ROLL_C5L.DAT", "ROLL_C5R.DAT"},
    [7] = {"ROLL_C1C.DAT", "ROLL_C7L.DAT", "ROLL_C7R.DAT"}};

static StccPathPoint *lines[LINE_COUNT];
static StartingCar cars[STCC_MAX_CARS];
static unsigned car_count;
static const StartingConfig *configuration;

void stcc_close_starting_paths(void) {
    for (unsigned i = 0; i < LINE_COUNT; ++i) {
        free(lines[i]);
        lines[i] = NULL;
    }
    car_count = 0;
    configuration = NULL;
    stcc_session.rolling_speed = 0;
}

static StccPathPoint *load_path(const char *name) {
    FILE *file = stcc_open_binary(name);
    if (!file)
        return NULL;

    StccPathPoint *path = malloc(PATH_POINTS * sizeof *path);
    if (!path) {
        fclose(file);
        stcc_fatal("Starting path coordinate allocation failed");
    }

    unsigned i;
    for (i = 0; i < PATH_POINTS; ++i) {
        uint8_t point[8];
        if (fread(point, 1, sizeof point, file) != sizeof point)
            break;
        path[i] = (StccPathPoint){stcc_read_le32(point), stcc_read_le32(point + 4)};
    }

    bool complete = i == PATH_POINTS && fgetc(file) == EOF && !ferror(file);
    if (fclose(file) || !complete) {
        free(path);
        stcc_fatal("Starting path must contain 303 coordinate pairs");
    }
    return path;
}

void stcc_prepare_rolling_grid(unsigned course) {
    if (course >= sizeof configurations / sizeof configurations[0])
        stcc_fatal("Invalid rolling start course");

    car_count = 0;
    if (!course)
        return; /* Qualifying retains the previous grid settings. */

    configuration = &configurations[course];
    if (!stcc_session.championship_ending) {
        for (unsigned i = 0; i < LINE_COUNT; ++i) {
            free(lines[i]);
            lines[i] = load_path(path_names[configuration->line_set][i]);
        }
    }
    stcc_session.rolling_speed = configuration->speed;
}

/* Rolling starts truncate once per axis after all four products. The
 * recovery and ranking cameras truncate each product before the sum. */
static void project_path(uint32_t position[3], const StccPathPoint points[4], uint32_t phase) {
    uint32_t weights[4];
    stcc_spline_weights(phase, weights);

    uint64_t x = 0, z = 0;
    for (unsigned i = 0; i < 4; ++i) {
        int64_t weight = stcc_i32(weights[i]);
        x += (uint64_t)(weight * stcc_i32(points[i].x));
        z += (uint64_t)(weight * stcc_i32(points[i].z));
    }
    position[0] = (uint32_t)(x >> 16);
    position[2] = (uint32_t)(z >> 16);
}

typedef struct LaneProjection {
    uint32_t direction[3], delta[3], length;
} LaneProjection;

static void
project_lane(LaneProjection *lane, const StccPathPoint *points, uint32_t x, uint32_t z) {
    lane->direction[0] = points[2].x - points[1].x;
    lane->direction[1] = 0;
    lane->direction[2] = points[2].z - points[1].z;
    lane->delta[0] = x - points[1].x;
    lane->delta[1] = 0;
    lane->delta[2] = z - points[1].z;
    lane->length = stcc_vector_normalize(lane->direction, lane->direction);
}

static uint32_t lane_phase(const LaneProjection *lane) {
    uint32_t along = stcc_q16_mul(lane->direction[0], lane->delta[0]) +
                     stcc_q16_mul(lane->direction[2], lane->delta[2]);
    return stcc_q16_quotient(along, lane->length);
}

static unsigned starting_segment(unsigned section) {
    return (section + STCC_COURSE_SEGMENTS - configuration->setback) % STCC_COURSE_SEGMENTS;
}

static void advance_lane(unsigned *segment, uint32_t *phase) {
    *phase += stcc_session.rolling_speed;
    if (stcc_i32(*phase) > 0x10000) {
        *phase -= 0x10000;
        if (++*segment >= STCC_COURSE_SEGMENTS)
            *segment = 0;
    }
}

static void query_position(uint32_t x, uint32_t z, uint32_t segment, StccTrackContact *contact) {
    const uint32_t position[3] = {x, 0, z};
    stcc_sample_track(contact, position, position, segment);
}

void stcc_prepare_starting_car(StccVehicleBody *body) {
    if (car_count >= STCC_MAX_CARS || !configuration || !lines[LEFT_LINE] || !lines[RIGHT_LINE])
        stcc_fatal("Starting car lacks configured paths");

    StccVehiclePose *pose = &body->pose;
    StccTrackContact contact;
    query_position(pose->position[0], pose->position[2], 0, &contact);
    unsigned section = contact.segment & 0xfff;
    if (section >= STCC_COURSE_SEGMENTS)
        stcc_fatal("Invalid starting car section");

    LaneProjection lanes[2];
    uint32_t distance[2];
    for (unsigned side = 0; side < 2; ++side) {
        LaneProjection *lane = &lanes[side];
        project_lane(lane, lines[LEFT_LINE + side] + section, pose->position[0], pose->position[2]);
        distance[side] = stcc_abs32(stcc_q16_determinant_y(lane->direction, lane->delta));
    }

    /* In a tie the right-hand line wins. */
    unsigned side = stcc_i32(distance[0]) < stcc_i32(distance[1]) ? 0 : 1;
    StartingCar *car = &cars[car_count++];
    car->body = body;
    car->line = lines[LEFT_LINE + side];
    car->phase = lane_phase(&lanes[side]);
    car->segment = starting_segment(section);

    project_path(body->position, car->line + car->segment, car->phase);
    query_position(body->position[0], body->position[2], contact.segment, &contact);
    body->position[1] = contact.depth + 0x50000;
    memcpy(pose->position, body->position, sizeof pose->position);
    if (body->role == STCC_BODY_OPPONENT)
        body->motion.opponent.speed = contact.segment;
    else
        body->motion.player.segment = contact.segment;
}

void stcc_advance_grid(void) {
    for (unsigned i = 0; i < car_count; ++i) {
        StartingCar *car = &cars[i];
        StccVehicleBody *body = car->body;
        advance_lane(&car->segment, &car->phase);
        project_path(body->position, car->line + car->segment, car->phase);
        body->velocity[0] = body->position[0] - body->pose.position[0];
        body->velocity[2] = body->position[2] - body->pose.position[2];
        body->rotation[1] =
            stcc_wrap_angle(stcc_q16_atan2(body->velocity[2], body->velocity[0]) - 0x1921f);
    }
}

static void lead_position(uint32_t position[3], const LeadCarMotion *lead) {
    unsigned guide = lead->segment ? lead->segment - 1 : STCC_COURSE_SEGMENTS - 1;
    StccPathPoint points[4];
    for (unsigned i = 0; i < 4; ++i) {
        const StccPathPoint *point = &lines[CENTER_LINE][lead->segment + i];
        const uint32_t *direction = stcc_track_guide->lines[guide].path.direction;
        points[i].x = point->x + stcc_q16_mul(direction[1], lead->lateral);
        points[i].z = point->z - stcc_q16_mul(direction[0], lead->lateral);
        if (++guide >= STCC_COURSE_SEGMENTS)
            guide = 0;
    }
    project_path(position, points, lead->phase);
}

/* The lead car belongs to the effects pool, outside the eight racers. */
bool stcc_start_lead_car(void) {
    if (!configuration)
        stcc_fatal("Lead car has no course configuration");
    if (!configuration->lead_ticks)
        return false;
    if (!stcc_track_guide || !lines[CENTER_LINE])
        stcc_fatal("Lead car has no guide or center line");

    EffectData *effect = stcc_effect_add(EFFECT_LEAD_CAR);
    if (!effect)
        stcc_fatal("Lead car has no free effect node");

    const StccPathPoint *origin = &configuration->lead_origin;
    StccTrackContact contact;
    query_position(origin->x, origin->z, 0, &contact);
    unsigned section = contact.segment & 0xfff;
    if (section >= STCC_COURSE_SEGMENTS)
        stcc_fatal("Invalid lead car section");

    LaneProjection lane;
    project_lane(&lane, lines[CENTER_LINE] + section, origin->x, origin->z);
    LeadCarMotion *lead = &effect->lead;
    lead->phase = lane_phase(&lane);
    lead->lateral = stcc_q16_determinant_y(lane.delta, lane.direction);
    lead->segment = starting_segment(section);
    lead->ticks = configuration->lead_ticks;

    StccVehiclePose *pose = &stcc_lead_car;
    lead_position(pose->position, lead);
    query_position(pose->position[0], pose->position[2], contact.segment, &contact);
    pose->position[1] = contact.depth + 0x50000;
    lead->section = contact.segment;

    memset(pose->velocity, 0, sizeof pose->velocity);
    memset(pose->rotation, 0, sizeof pose->rotation);
    for (unsigned i = 0; i < 4; ++i) {
        pose->compression[i] = 0x3333;
        pose->height[i] = 0;
    }
    pose->kind = STCC_KIND_LEAD;
    pose->display_kind = STCC_DISPLAY_LEAD;
    pose->slot = STCC_MAX_CARS;
    pose->wheel_angle = pose->display_turn = 0;
    pose->section = pose->progress = 0;
    stcc_lead_animation = STCC_LEAD_ANIMATED;
    return true;
}

static uint32_t lead_spring(uint32_t *compression, uint32_t depth) {
    if (stcc_i32(depth) < 0) {
        *compression = 0;
        return stcc_q16_mul(depth, 0x2cd880);
    }

    uint32_t bump = 0;
    if (depth > 0x3333) {
        bump = stcc_q16_mul(0xfa0000, depth - 0x3333);
        depth = 0x3333;
    }
    uint32_t rebound = *compression - depth;
    *compression = depth;
    return bump + stcc_q16_mul(depth, 0x1c0750) - stcc_q16_mul(rebound, 0x285c73);
}

int stcc_lead_update(LeadCarMotion *lead) {
    if (lead->finished)
        return 0;

    static const uint32_t inertia[3] = {0x16, 0x20, 0x20};
    StccVehiclePose *pose = &stcc_lead_car;
    uint32_t position[3] = {0}, velocity[3], forward[3];
    StccChassis chassis;
    if (stcc_session.view[0].active)
        stcc_draw_vehicle(pose, true);

    stcc_chassis_predict(&chassis, pose, lead->angular_velocity, forward);

    uint32_t segment = lead->section;
    for (unsigned wheel = 0; wheel < 4; ++wheel) {
        uint32_t point[3], force[3];
        StccTrackContact contact;
        stcc_transform_point(point, chassis.matrix, stcc_wheel_mounts[wheel]);
        stcc_sample_track(&contact, point, chassis.center, segment);

        segment = contact.segment;
        if (!wheel) {
            lead->section = segment;
            pose->section = segment & 0xfffu;
        }
        /* The pace car retains the road code even when the search misses. */
        pose->surfaces.wheel[wheel] = contact.surface & STCC_SURFACE_CODE;
        pose->height[wheel] = contact.depth + point[1] - pose->position[1];
        uint32_t load = lead_spring(&pose->compression[wheel], contact.depth);
        for (unsigned axis = 0; axis < 3; ++axis)
            force[axis] = stcc_q16_mul(contact.normal[axis], load);
        stcc_chassis_load_wheel(&chassis, wheel, pose->compression[wheel], force);
    }
    stcc_chassis_apply_inertia(&chassis, lead->acceleration);

    /* The spline controls X, Z and yaw. Suspension controls height and tilt. */
    advance_lane(&lead->segment, &lead->phase);
    lead_position(position, lead);
    velocity[0] = position[0] - pose->position[0];
    velocity[1] = pose->velocity[1] + stcc_q16_mul(chassis.force[1], 0x41);
    velocity[2] = position[2] - pose->position[2];
    uint32_t heading = stcc_wrap_angle(stcc_q16_atan2(velocity[2], velocity[0]) - 0x1921f);
    for (unsigned axis = 0; axis < 3; ++axis) {
        uint32_t spin = axis == 1 ? stcc_wrap_angle(heading - pose->rotation[1])
                                  : lead->angular_velocity[axis] +
                                        stcc_q16_mul(chassis.torque[axis], inertia[axis]);
        lead->angular_velocity[axis] = stcc_limit_signed(spin, 0x6666);
        lead->acceleration[axis] = velocity[axis] - pose->velocity[axis];
        pose->rotation[axis] = stcc_wrap_angle(pose->rotation[axis] + lead->angular_velocity[axis]);
        pose->position[axis] += velocity[axis];
        pose->velocity[axis] = velocity[axis];
    }
    pose->velocity[1] -= 734;
    pose->wheel_angle =
        stcc_wrap_angle(pose->wheel_angle + stcc_q16_mul(stcc_q16_dot(forward, velocity), 0x35555));

    if (lead->ticks > 0 && --lead->ticks == 0) {
        lead->finished = true;
        stcc_session.rolling_speed = 0x4ccc;
        stcc_lead_animation = STCC_LEAD_RELEASING;
    }
    return 1;
}
