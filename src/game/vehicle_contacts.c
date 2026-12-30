#include "vehicle_contacts.h"

#include "collision_numeric.h"
#include "fixed_point.h"
#include "fixed_trig.h"
#include "math3d.h"
#include "game_error.h"
#include "race_options.h"
#include "race_ranking.h"
#include "race_rules.h"
#include "session_control.h"
#include "simulation_math.h"
#include <stdbool.h>
#include <string.h>

/* Pair admission is ordered by entity. Up to 64 contacts are shared across
 * the field, with a separate 11-contact limit on each car. */
enum {
    MAX_CONTACTS = 64,
    CONTACTS_PER_CAR = 11,
    HALF_WIDTH = 0xe20c,
    HALF_LENGTH = 0x25624
};

typedef struct CarContact {
    uint32_t point[2], normal[2], force;
} CarContact;

/* Every model shares the same contact box. Edge and corner order determine
 * the order in which a full contact list accepts impacts. */
static const uint32_t corners[4][2] = {{0u - HALF_WIDTH, HALF_LENGTH},
                                       {HALF_WIDTH, HALF_LENGTH},
                                       {HALF_WIDTH, 0u - HALF_LENGTH},
                                       {0u - HALF_WIDTH, 0u - HALF_LENGTH}};

typedef struct ContactPose {
    uint32_t x, z, heading, cosine, sine;
} ContactPose;

typedef struct CollisionBody {
    uint32_t stiffness, inertia;
    ContactPose current, predicted;
    StccVehicleImpact impact;
    uint8_t active, count, contact_indices[CONTACTS_PER_CAR];
} CollisionBody;

typedef struct RelativePose {
    uint32_t center[2], cosine, sine, heading;
} RelativePose;

typedef struct CollisionSweep {
    RelativePose current, predicted;
    uint32_t penetration, overlap_sine;
} CollisionSweep;

static uint32_t contact_diameter;
static CollisionBody bodies[STCC_MAX_CARS];
static CarContact contacts[MAX_CONTACTS];
static unsigned used;

static CollisionBody *collision_body(unsigned entity) {
    if (entity >= STCC_MAX_CARS)
        stcc_fatal("Collision entity exceeds the race roster");
    return &bodies[entity];
}

StccVehicleImpact *stcc_vehicle_impact(unsigned entity) {
    return &collision_body(entity)->impact;
}

void stcc_reset_vehicle_contacts(void) {
    contact_diameter = 2 * stcc_contact_distance(HALF_WIDTH, HALF_LENGTH);
    memset(bodies, 0, sizeof bodies);
    used = 0;
}

void stcc_clear_race_contacts(void) {
    for (unsigned i = 0; i < STCC_MAX_CARS; ++i)
        bodies[i].active = 0;
}

static void configure(CollisionBody *body, uint32_t stiffness) {
    body->stiffness = stiffness;
    body->inertia = stcc_q16_ratio(stiffness, 0x3e80000);
    body->active = 1;
}

void stcc_setup_opponent_contacts(unsigned entity) {
    CollisionBody *body = collision_body(entity);
    configure(body, 0xfa00000);
    body->impact = (StccVehicleImpact){0};
}

void stcc_initialize_race_contacts(void) {
    stcc_clear_race_contacts();
    for (unsigned i = 0; i < STCC_MAX_CARS; ++i) {
        if (stcc_race.drivers[i].result != STCC_DID_NOT_FINISH) {
            configure(&bodies[i], 0x3200000);
            if (stcc_options.game_mode == STCC_MODE_TIME_TRIAL)
                bodies[i].active = 0;
        }
    }
}

void stcc_disable_vehicle_contacts(uint32_t entity) {
    collision_body(entity)->active = 0;
}

uint32_t stcc_vehicle_contact_count(uint32_t entity) {
    const CollisionBody *body = collision_body(entity);
    return body->active ? body->count : 0;
}

static void capture_pose(const StccVehiclePose *car) {
    CollisionBody *body = collision_body(car->entity);
    body->current.x = car->position[0];
    body->current.z = car->position[2];
    body->predicted.x = body->current.x + car->velocity[0];
    body->predicted.z = body->current.z + car->velocity[2];

    /* The contact box leads the visible car by one yaw step. */
    body->current.heading = car->rotation[1] + car->yaw_velocity;
    body->predicted.heading = stcc_wrap_angle(body->current.heading + car->yaw_velocity);
}

static void prepare_pose(ContactPose *pose) {
    pose->cosine = stcc_q16_cos(pose->heading);
    pose->sine = stcc_q16_sin(pose->heading);
}

static void append_one(unsigned entity, const CarContact *contact) {
    CollisionBody *body = &bodies[entity];
    if (stcc_i32(contact->force) <= 0 || body->count >= CONTACTS_PER_CAR)
        return;

    body->contact_indices[body->count++] = (uint8_t)used;
    contacts[used++] = *contact;
}

static void append(unsigned first, unsigned second, const CarContact *a, const CarContact *b) {
    /* Reserve room for both contacts before accepting either. */
    if (used + 2 > MAX_CONTACTS)
        return;

    append_one(first, a);
    append_one(second, b);
}

static bool on_segment(int32_t numerator, int32_t denominator) {
    if (denominator > 0)
        return numerator >= 0 && numerator <= denominator;
    return numerator <= 0 && numerator >= denominator;
}

static bool crosses_box(const uint32_t start[2], const uint32_t end[2]) {
    const uint32_t travel[2] = {end[0] - start[0], end[1] - start[1]};

    for (unsigned i = 0; i < 4; ++i) {
        const uint32_t *a = corners[i], *b = corners[(i + 1) & 3];
        const uint32_t edge[2] = {b[0] - a[0], b[1] - a[1]};
        int32_t determinant = stcc_i32(stcc_q16_cross_2d(travel, edge));
        if (!determinant)
            continue;

        const uint32_t relative[2] = {start[0] - a[0], start[1] - a[1]};
        if (on_segment(stcc_i32(stcc_q16_cross_2d(edge, relative)), determinant) &&
            on_segment(stcc_i32(stcc_q16_cross_2d(travel, relative)), determinant))
            return true;
    }
    return false;
}

static bool inside(const uint32_t point[2]) {
    return stcc_i32(stcc_abs32(point[0])) <= HALF_WIDTH &&
           stcc_i32(stcc_abs32(point[1])) <= HALF_LENGTH;
}

static void project_corner(uint32_t point[2], const RelativePose *pose, const uint32_t corner[2]) {
    point[0] =
        pose->center[0] + stcc_q16_sum_products(pose->cosine, corner[0], pose->sine, corner[1]);
    point[1] = pose->center[1] +
               stcc_q16_sum_products(0u - pose->sine, corner[0], pose->cosine, corner[1]);
}

static void
opposing_contact(CarContact *other, const CarContact *hit, uint32_t cosine, uint32_t sine) {
    const uint32_t x = hit->normal[0], z = hit->normal[1];
    other->normal[0] = stcc_q16_sum_products(0u - cosine, x, 0u - sine, z);
    other->normal[1] = stcc_q16_sum_products(sine, x, 0u - cosine, z);
}

static uint32_t facing_limit(uint32_t position, uint32_t extent) {
    return stcc_i32(position) < 0 ? 0u - extent : extent;
}

/* With both the corner and center already inside, extend the center line
 * to the side of the box. A coincident pair has no separating normal. */
static bool overlap_contact(const CollisionSweep *sweep, CarContact *hit, CarContact *other) {
    const uint32_t *center = sweep->current.center;
    uint32_t distance = stcc_contact_distance(center[0], center[1]);
    if (stcc_i32(distance) <= 0)
        return false;

    hit->point[0] = facing_limit(center[0], HALF_WIDTH);
    hit->point[1] = facing_limit(center[1], HALF_LENGTH);
    if (!center[1]) {
        hit->point[1] = 0;
    } else if (!center[0]) {
        hit->point[0] = 0;
    } else {
        uint32_t cross = stcc_cross_high(center, hit->point);
        if (stcc_i32(center[0] ^ center[1]) < 0)
            cross = 0u - cross;

        if (stcc_i32(cross) > 0)
            hit->point[1] = stcc_contact_interpolate(center[1], hit->point[0], center[0]);
        else
            hit->point[0] = stcc_contact_interpolate(center[0], hit->point[1], center[1]);
    }

    hit->normal[0] = stcc_q16_ratio(0u - center[0], distance);
    hit->normal[1] = stcc_q16_ratio(0u - center[1], distance);
    hit->force = sweep->penetration << 2;
    opposing_contact(other, hit, sweep->current.cosine, sweep->overlap_sine);
    return true;
}

static uint32_t side_fraction(uint32_t start, uint32_t delta, uint32_t limit) {
    /* The side test deliberately uses the low 32 bits of the product. */
    if (stcc_i32(start * delta) < 0)
        return stcc_q16_ratio(limit - start, delta);
    return 0xffff0000u;
}

static bool edge_contact(const CollisionSweep *sweep,
                         const uint32_t start[2],
                         const uint32_t end[2],
                         CarContact *hit,
                         CarContact *other) {
    const uint32_t travel[2] = {end[0] - start[0], end[1] - start[1]};
    const uint32_t distance = stcc_contact_distance(travel[0], travel[1]);
    if (stcc_i32(distance) <= 0)
        return false;

    const uint32_t limit[2] = {facing_limit(start[0], HALF_WIDTH),
                               facing_limit(start[1], HALF_LENGTH)};
    uint32_t x = side_fraction(start[0], travel[0], limit[0]);
    uint32_t z = side_fraction(start[1], travel[1], limit[1]);
    unsigned axis = stcc_i32(x) >= stcc_i32(z) ? 0 : 1;
    uint32_t delta = travel[axis];
    hit->point[axis] = limit[axis];
    hit->point[1 - axis] = start[1 - axis];
    hit->normal[axis] = stcc_contact_normal(delta, distance);
    hit->normal[1 - axis] = 0;

    uint32_t heading = sweep->current.heading;
    uint32_t turn = sweep->predicted.heading - heading;
    if (stcc_i32(start[axis] * delta) < 0) {
        uint32_t gap = limit[axis] - start[axis];
        hit->force = distance - stcc_contact_penetration(gap, distance, delta);
        heading += stcc_contact_interpolate(gap, turn, delta);
    } else {
        hit->force = distance * 2u;
        heading -= turn;
    }
    heading = stcc_wrap_angle(heading);
    uint32_t cosine = stcc_q16_cos(heading);
    uint32_t sine = stcc_q16_sin(heading);
    opposing_contact(other, hit, cosine, sine);
    return true;
}

static void check_corners(const CollisionSweep *sweep, unsigned first, unsigned second) {
    for (unsigned i = 0; i < 4; ++i) {
        uint32_t corner[2], end[2];
        project_corner(corner, &sweep->current, corners[i]);
        project_corner(end, &sweep->predicted, corners[i]);

        bool doubled = false;
        if (!inside(end)) {
            if (!crosses_box(corner, end))
                continue;
            end[0] = end[1] = 0;
            doubled = true;
        }

        CarContact hit, other;
        other.point[0] = corners[i][0];
        other.point[1] = corners[i][1];

        const uint32_t *start = corner;
        bool overlap = false;
        if (inside(corner)) {
            start = sweep->current.center;
            overlap = inside(start);
            if (!overlap)
                doubled = true;
        }

        if (overlap) {
            if (!overlap_contact(sweep, &hit, &other))
                continue;
        } else if (!edge_contact(sweep, start, end, &hit, &other)) {
            continue;
        }

        if (doubled)
            hit.force <<= 1;
        other.force = hit.force;
        append(first, second, &hit, &other);
    }
}

/* Rotate translations into both local frames. Each product here is
 * truncated separately, unlike the dot products used to project corners. */
static void relative_poses(const ContactPose *a,
                           const ContactPose *b,
                           RelativePose *forward,
                           RelativePose *reverse) {
    uint32_t dx = b->x - a->x;
    uint32_t dz = b->z - a->z;
    forward->center[0] = stcc_q16_mul(a->cosine, dx) + stcc_q16_mul(a->sine, dz);
    forward->center[1] = stcc_q16_mul(a->cosine, dz) - stcc_q16_mul(a->sine, dx);
    forward->sine = stcc_q16_mul(a->sine, b->cosine) - stcc_q16_mul(a->cosine, b->sine);
    forward->cosine = stcc_q16_mul(a->cosine, b->cosine) + stcc_q16_mul(a->sine, b->sine);
    forward->heading = b->heading - a->heading;

    reverse->center[0] = 0u - stcc_q16_mul(b->cosine, dx) - stcc_q16_mul(b->sine, dz);
    reverse->center[1] = stcc_q16_mul(b->sine, dx) - stcc_q16_mul(b->cosine, dz);
    reverse->sine = 0u - forward->sine;
    reverse->cosine = forward->cosine;
    reverse->heading = 0u - forward->heading;
}

static void test_pair(unsigned first, unsigned second) {
    const CollisionBody *a = &bodies[first], *b = &bodies[second];
    uint32_t dx = b->predicted.x - a->predicted.x;
    uint32_t dz = b->predicted.z - a->predicted.z;
    uint32_t penetration = contact_diameter - stcc_contact_distance(dx, dz);
    if (stcc_i32(penetration) <= 0)
        return;

    CollisionSweep forward, reverse;
    relative_poses(&a->current, &b->current, &forward.current, &reverse.current);
    relative_poses(&a->predicted, &b->predicted, &forward.predicted, &reverse.predicted);
    forward.penetration = reverse.penetration = penetration >> 1;

    /* The original overlap response keeps the first direction's sine
     * when testing the second car, even though the corner rotation flips. */
    forward.overlap_sine = reverse.overlap_sine = forward.current.sine;
    check_corners(&forward, first, second);
    check_corners(&reverse, second, first);
}

static void resolve_contacts(CollisionBody *body) {
    uint32_t x = 0, z = 0, torque = 0;
    for (unsigned i = 0; i < body->count; ++i) {
        const CarContact *contact = &contacts[body->contact_indices[i]];
        uint32_t arm = stcc_q16_cross_2d(contact->normal, contact->point);
        uint32_t inertia = stcc_q16_mul(arm, arm) + body->inertia;
        uint32_t scale = stcc_product_ratio(contact->force, body->stiffness, inertia);
        uint32_t force[2] = {stcc_q16_mul(scale, contact->normal[0]),
                             stcc_q16_mul(scale, contact->normal[1])};
        x += force[0];
        z += force[1];
        torque += stcc_q16_cross_2d(contact->point, force);
    }

    uint32_t world_x =
        stcc_q16_mul(x, body->predicted.cosine) - stcc_q16_mul(z, body->predicted.sine);
    uint32_t world_z =
        stcc_q16_mul(z, body->predicted.cosine) + stcc_q16_mul(x, body->predicted.sine);
    body->impact.angular[1] = stcc_q16_mul(torque, 0x4000);
    body->impact.linear[0] = stcc_q16_mul(world_x, 0x2000);
    body->impact.linear[2] = stcc_q16_mul(world_z, 0x2000);
}

void stcc_update_race_contacts(void) {
    for (unsigned slot = 0; slot < stcc_session.classified_count; ++slot)
        capture_pose(&stcc_grid.body[slot].pose);

    used = 0;
    for (unsigned i = 0; i < STCC_MAX_CARS; ++i) {
        bodies[i].count = 0;
        if (bodies[i].active) {
            bodies[i].impact = (StccVehicleImpact){0};
            prepare_pose(&bodies[i].current);
            prepare_pose(&bodies[i].predicted);
        }
    }

    for (unsigned i = 0; i < STCC_MAX_CARS; ++i) {
        if (!bodies[i].active)
            continue;

        for (unsigned j = i + 1; j < STCC_MAX_CARS; ++j)
            if (bodies[j].active)
                test_pair(i, j);

        /* Every pair involving i has now been tested. Resolving the body
         * changes only its own pending impulse. */
        if (bodies[i].count)
            resolve_contacts(&bodies[i]);
    }
}
