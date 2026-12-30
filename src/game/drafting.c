#include "drafting.h"
#include "simulation_math.h"
#include "session_control.h"
#include "race_ranking.h"
#include "math3d.h"
#include "game_error.h"

uint32_t stcc_vehicle_drafting_gap(const StccVehiclePose *following) {
    const StccVehiclePose *leader = stcc_session.ranked[0];
    if (!leader || !following)
        stcc_fatal("Cannot measure drafting gap to the race leader");

    int32_t gap = stcc_i16(leader->progress) - stcc_i16(following->progress);
    if (gap <= 0)
        return 0;
    if (gap > 35)
        gap = 35;
    return stcc_q16_sqrt((uint32_t)gap * 0x1b7u);
}

/* Each fixed-point product truncates separately. */
static uint32_t slipstream_strength(uint32_t speed, uint32_t distance) {
    uint32_t ratio = stcc_q16_ratio(speed, distance);
    uint32_t square = stcc_q16_mul(speed, speed);
    uint32_t strength = stcc_q16_mul(square, square);
    strength = stcc_q16_mul(strength, ratio);
    strength = stcc_q16_mul(strength, square);
    return stcc_q16_mul(strength, stcc_sar32(speed, 2));
}

uint32_t stcc_vehicle_slipstream(const StccVehiclePose *source) {
    unsigned rank = stcc_grid.rank[source->slot];
    uint32_t total = 0;
    if (rank > stcc_session.classified_count)
        stcc_fatal("Slipstream requires a ranked vehicle");

    /* Begin with the car immediately ahead. The first distant car ends the search. */
    while (rank) {
        const StccVehiclePose *other = stcc_session.ranked[--rank];

        uint32_t separation[3], velocity[3], distance;
        for (unsigned axis = 0; axis < 3; ++axis)
            separation[axis] = other->position[axis] - source->position[axis];
        distance = stcc_vector_normalize(separation, separation);

        if (stcc_i32(distance) > 0x1e0000)
            break;
        if (stcc_i32(distance) <= 0x30000)
            continue;

        for (unsigned axis = 0; axis < 3; ++axis)
            velocity[axis] = stcc_sar32(other->velocity[axis], 1);
        uint32_t speed = stcc_q16_dot(separation, velocity);
        if (stcc_i32(speed) > 16) {
            uint32_t magnitude = stcc_vector_length(velocity);
            total += stcc_q16_mul(slipstream_strength(speed, distance), magnitude);
        }
    }

    return stcc_i32(total) > 0xe49b ? 0xe49b : total;
}
