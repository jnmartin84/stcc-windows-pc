#include "vehicle_ai_plan.h"

#include "fixed_point.h"
#include "fixed_trig.h"
#include "math3d.h"
#include "game_error.h"
#include "race_options.h"
#include "race_ranking.h"
#include "race_rules.h"
#include "session_control.h"
#include "drafting.h"
#include "vehicle_learning.h"
#include <string.h>

/* Learned speed correction by course and position in the field. */
static const uint32_t learned_scale[5][8] = {
    {0x5555, 0x5555, 0x5555, 0x5b6d, 0x5b6d, 0x5b6d, 0x6666, 0x8000},
    {0x5555, 0x5555, 0x5555, 0x5b6d, 0x5b6d, 0x5b6d, 0x6666, 0x8000},
    {0x5555, 0x5555, 0x5555, 0x5b6d, 0x5b6d, 0x5b6d, 0x6666, 0x8000},
    {0x6666, 0x6f4d, 0x6f4d, 0x8000, 0x8000, 0x8000, 0x8e38, 0xaaaa},
    {0x5555, 0x5b6d, 0x5b6d, 0x6666, 0x6666, 0x6666, 0x6f4d, 0x8000}};

typedef struct DrivingLine {
    uint32_t lane, left_clearance, right_clearance, curvature;
} DrivingLine;

typedef struct DrivingTarget {
    uint32_t base_speed, curve_factor, lane;
} DrivingTarget;

uint32_t stcc_ai_lane(const uint32_t position[3], const StccTrackGuideLine *line) {
    return stcc_q16_mul(line->path.direction[1], position[0] - line->path.center[0]) -
           stcc_q16_mul(line->path.direction[0], position[2] - line->path.center[1]);
}

static const StccTrackGuideLine *
ahead(const StccTrackGuide *guide, unsigned section, unsigned distance) {
    unsigned next = section + distance;
    if (next >= STCC_COURSE_SEGMENTS)
        next -= STCC_COURSE_SEGMENTS;
    return &guide->lines[next];
}

static uint32_t curve(const StccTrackGuideLine *line, const StccTrackGuideLine *next) {
    return stcc_q16_mul(next->path.direction[0], line->path.direction[1]) -
           stcc_q16_mul(line->path.direction[0], next->path.direction[1]);
}

static void aim(uint32_t direction[3],
                const uint32_t position[3],
                const StccTrackGuideLine *line,
                uint32_t lane) {
    direction[0] = stcc_q16_mul(line->path.direction[1], lane) - position[0] + line->path.center[0];
    direction[1] = 0;
    direction[2] = line->path.center[1] - stcc_q16_mul(line->path.direction[0], lane) - position[2];
}

static DrivingLine measure_line(const StccTrackGuideLine *line, const uint32_t position[3]) {
    DrivingLine path = {0};
    path.lane = stcc_ai_lane(position, line);
    path.left_clearance = stcc_q16_mul(line->left_normal[1], position[0] - line->left_origin[0]) -
                          stcc_q16_mul(line->left_normal[0], position[2] - line->left_origin[1]) -
                          0x20000u;
    path.right_clearance =
        stcc_q16_mul(line->right_normal[0], position[2] - line->right_origin[1]) -
        stcc_q16_mul(line->right_normal[1], position[0] - line->right_origin[0]) - 0x20000u;
    return path;
}

static void constrain_lane(StccVehicleOpponentBody *opponent, const DrivingLine *path) {
    uint32_t left = path->lane - path->left_clearance;
    uint32_t right = path->lane + path->right_clearance;
    if (stcc_i32(opponent->lane) < stcc_i32(left))
        opponent->lane = left;
    if (stcc_i32(opponent->lane) > stcc_i32(right))
        opponent->lane = right;
}

static void avoid_traffic(const StccVehiclePose *car,
                          const StccTrackGuide *guide,
                          uint32_t *offset,
                          uint32_t *speed) {
    const uint32_t *direction = guide->lines[car->section].path.direction;
    int32_t count = stcc_i32(stcc_session.classified_count);
    for (int32_t rank = 0; rank < count; ++rank) {
        const StccVehiclePose *other = stcc_session.ranked[rank];
        if (other->entity == car->entity)
            continue;
        if (other->section >= STCC_COURSE_SEGMENTS)
            stcc_fatal("Ranked vehicle has an invalid track section");

        uint32_t delta[3] = {
            other->position[0] - car->position[0], 0, other->position[2] - car->position[2]};
        uint32_t normal[3], distance;
        distance = stcc_vector_normalize(normal, delta);

        uint32_t closing = stcc_q16_mul(normal[0], car->velocity[0] - other->velocity[0]) +
                           stcc_q16_mul(normal[2], car->velocity[2] - other->velocity[2]);
        if (stcc_i32(closing) <= -0xbda || stcc_i32(distance) >= 0x140000)
            continue;

        uint32_t strength =
            stcc_q16_mul(closing + 0x17b4u, 0x10000u - stcc_q16_mul(distance, 0xccc));
        uint32_t side =
            stcc_q16_mul(direction[1], normal[0]) - stcc_q16_mul(direction[0], normal[2]);
        if (stcc_i32(stcc_abs32(side)) > 0x8000) {
            *offset -= stcc_i32(side) < 0 ? 0u - strength : strength;
            continue;
        }

        uint32_t along =
            stcc_q16_mul(direction[0], delta[0]) + stcc_q16_mul(direction[1], delta[2]);
        if (stcc_i32(along) < 0)
            continue;

        uint32_t correction = stcc_ai_lane(other->position, &guide->lines[other->section]);
        if (stcc_i32(stcc_abs32(correction)) < 0x20000)
            correction = side;
        *offset -= stcc_i32(correction) < 0 ? 0u - strength : strength;
        *speed -= strength * 5u;
    }
}

static DrivingTarget learned_target(const StccVehiclePose *car) {
    unsigned index = car->entity;
    if (index >= STCC_MAX_CARS)
        stcc_fatal("Invalid learned opponent");
    const StccLearnedDriver *binding = &stcc_learning.driver[index];
    unsigned course = stcc_learning_course();
    const StccVehiclePose *previous = stcc_previous_grid_pose(index);
    unsigned rank = stcc_grid.rank[previous->slot];
    unsigned sample = car->section / 4u;
    if (!binding->bank || rank >= STCC_MAX_CARS || sample >= STCC_LEARNING_SECTORS)
        stcc_fatal("Learned opponent has no course, sector or rank");

    uint32_t first_lap = stcc_race.course.start_section + STCC_COURSE_SEGMENTS;
    unsigned pass = stcc_i16(car->progress) >= stcc_i32(first_lap);
    uint16_t peak = binding->bank->course[binding->course].peak[pass][sample];
    uint32_t speed = stcc_q16_mul(stcc_extend16(peak) << 8, 0x131eb);
    uint32_t factor = stcc_q16_mul(binding->mean[pass] - speed, learned_scale[course][rank]);
    uint32_t lane = stcc_learned_lane(binding, sample);
    return (DrivingTarget){speed, factor, lane};
}

static DrivingTarget
course_target(const StccTrackGuide *guide, const StccVehiclePose *car, uint32_t difficulty) {
    if (car->entity >= 8)
        stcc_fatal("Opponent has no racing line");

    const StccOpponentProfile *profile = &guide->opponents[car->entity];
    uint32_t speed = profile->base_speed;
    if (stcc_options.side == STCC_SIDE_PC)
        speed = stcc_q16_mul(speed, difficulty);
    return (DrivingTarget){speed, profile->curve_factor, profile->lane[car->section / 4u]};
}

static void follow_edge(StccVehicleOpponentBody *opponent, const DrivingLine *path) {
    int left = stcc_i32(path->lane) < 0;
    uint32_t clearance = left ? path->left_clearance : path->right_clearance;
    opponent->target_speed = stcc_q16_mul(opponent->target_speed, 0xf333);
    if (stcc_i32(clearance) > 0x1999) {
        clearance = 0x1999;
        opponent->target_speed += 0x71c;
    }
    opponent->lane += left ? 0u - clearance : clearance;
    constrain_lane(opponent, path);
}

static void
choose_target(StccVehicleBody *body, const StccTrackGuide *guide, const DrivingLine *path) {
    const StccVehiclePose *car = &body->pose;
    StccVehicleOpponentBody *opponent = &body->motion.opponent;
    if (opponent->learned && car->edge_mode) {
        follow_edge(opponent, path);
        return;
    }

    DrivingTarget target =
        opponent->learned ? learned_target(car) : course_target(guide, car, opponent->difficulty);
    uint32_t offset = 0;
    uint32_t speed =
        stcc_q16_mul(target.curve_factor, stcc_q16_mul(path->curvature, path->curvature));
    avoid_traffic(car, guide, &offset, &speed);

    const StccRaceCourseRules *rules = &stcc_race.course;
    uint32_t finish = rules->start_section + rules->laps * STCC_COURSE_SEGMENTS;
    if (stcc_i16(car->progress) > stcc_i32(finish)) {
        opponent->target_speed = stcc_q16_mul(opponent->target_speed, 0xfd70) + 0x1e5;
    } else {
        opponent->target_speed = target.base_speed + speed;
        if (stcc_options.game_mode == STCC_MODE_GRAND_PRIX)
            opponent->target_speed -= opponent->progress_penalty;
        if (stcc_i32(opponent->target_speed) < 0x8e38)
            opponent->target_speed = 0x8e38;
    }

    if (stcc_i32(stcc_q16_mul(car->compression[0], car->compression[1])) > 0) {
        if (stcc_i32(stcc_abs32(offset)) <= 0x83)
            offset = target.lane - opponent->lane;
        opponent->lane += stcc_limit_magnitude(offset, opponent->learned ? 0x6666 : 0x3333);
    }
    constrain_lane(opponent, path);
}

static uint32_t learned_speed_scale(const StccVehicleBody *body) {
    uint32_t scale = 0xff7c;
    if (body->motion.opponent.progress_scaled) {
        uint32_t gap = stcc_vehicle_drafting_gap(&body->pose);
        scale += stcc_q16_mul(gap, 0x294);
        if (stcc_i32(scale) > 0x18000)
            scale = 0x18000;
    }
    return scale;
}

static uint32_t adjust_speed(StccVehicleBody *body) {
    bool learned = body->motion.opponent.learned;
    StccVehicleOpponentBody *opponent = &body->motion.opponent;
    uint32_t delta = opponent->target_speed - opponent->speed;
    uint32_t rate;
    if (stcc_i32(delta) < 0)
        rate = learned ? 0x1999 : 0xeb8;
    else if (delta > 0x1638e)
        rate = learned ? 0xa3d : 0x5e3;
    else
        rate = learned ? 0x51e : 0x2f1;

    /* Steering uses the speed before acceleration. */
    uint32_t blend = stcc_q16_mul(opponent->speed, 0x170a);
    opponent->speed += stcc_q16_mul(delta, rate);
    if (learned)
        opponent->speed = stcc_q16_mul(opponent->speed, learned_speed_scale(body));
    return stcc_i32(blend) >= 0x3333 ? 0x3333 : blend;
}

void stcc_ai_plan(StccAiFrame *frame, StccVehicleBody *body) {
    StccVehiclePose *car = &body->pose;
    StccVehicleOpponentBody *opponent = &body->motion.opponent;
    const StccTrackGuide *guide = stcc_track_guide;
    if (!guide || (!opponent->learned && !guide->active) || car->section >= STCC_COURSE_SEGMENTS)
        stcc_fatal("Opponent planning requires a track guide");

    uint32_t *velocity = frame->planar_velocity;
    if (stcc_i32(stcc_q16_dot(frame->forward, velocity)) < 0x83)
        memcpy(velocity, frame->forward, sizeof frame->forward);
    else
        stcc_vector_normalize(velocity, velocity);

    const StccTrackGuideLine *line = &guide->lines[car->section];
    const StccTrackGuideLine *near = ahead(guide, car->section, 2);
    DrivingLine path = measure_line(line, car->position);
    uint32_t target[3];
    aim(target, car->position, near, opponent->lane);
    uint32_t best = stcc_vector_project(target, target, frame->planar_velocity);

    if (stcc_i32(best) > 0) {
        /* Aim with the previous lane, then update it for the next step. */
        path.curvature = curve(line, near);
        for (unsigned distance = 3; distance <= 5; ++distance) {
            const StccTrackGuideLine *next = ahead(guide, car->section, distance);
            uint32_t candidate[3];
            aim(candidate, car->position, next, opponent->lane);
            uint32_t projection = stcc_vector_project(candidate, candidate, frame->planar_velocity);
            if (stcc_i32(projection) > stcc_i32(best)) {
                memcpy(target, candidate, sizeof target);
                best = projection;
            }
            path.curvature += curve(line, next);
        }
        choose_target(body, guide, &path);
    } else {
        uint32_t side = stcc_q16_mul(line->path.direction[1], frame->forward[0]) -
                        stcc_q16_mul(line->path.direction[0], frame->forward[2]);
        uint32_t escape = stcc_i32(path.lane) < 0 ? 0u - 0x40000u : 0x40000u;
        if (stcc_i32(stcc_q16_mul(path.lane, side)) <= 0)
            escape = 0u - escape;
        aim(target, car->position, near, escape);
        opponent->lane = escape;
        opponent->target_speed = 0x8e38;
    }

    stcc_vector_normalize(target, target);

    uint32_t blend = adjust_speed(body);
    for (unsigned axis = 0; axis < 3; ++axis) {
        target[axis] = stcc_q16_mul(target[axis] - velocity[axis], blend) + velocity[axis];
        velocity[axis] = stcc_q16_mul(target[axis], opponent->speed);
    }

    if (stcc_i32(opponent->speed) > 0x8e38)
        aim(target, car->position, ahead(guide, car->section, 6), opponent->lane);

    uint32_t angle = stcc_q16_atan2(target[2], target[0]);
    uint32_t change = stcc_wrap_angle(angle - 0x1921fu - car->rotation[1]);
    frame->angular_velocity[1] = stcc_q16_mul(change, 0x3333);
    car->display_turn = frame->angular_velocity[1];
}
