#include "race_ranking.h"
#include "game_error.h"
#include "fixed_point.h"
#include "math3d.h"
#include "race_rules.h"
#include "session_control.h"
#include "track_scene.h"
#include "vehicle_draw.h"
#include <string.h>

StccRaceGrid stcc_grid;

static const StccVehiclePose initial_pose;

void stcc_reset_grid(void) {
    memset(&stcc_grid, 0, sizeof stcc_grid);
    for (unsigned i = 0; i < STCC_MAX_CARS; ++i) {
        stcc_session.ranked[i] = &initial_pose;
        stcc_grid.nearby[i] = &initial_pose;
        stcc_grid.rank[i] = i;
    }

    stcc_session.classified_count = 0;
    stcc_race.participant_count = 0;
}

/* A car can join after the standings were sorted this tick. Its first
 * update sees a zero pose. Subsequent course starts reuse the same slot
 * even if the field was temporarily empty during the transition. */
const StccVehiclePose *stcc_previous_grid_pose(unsigned slot) {
    return slot < stcc_grid.slots_seen ? &stcc_grid.body[slot].pose : &initial_pose;
}

/* In a tie the current leader's section supplies the tangent. Subtract with
 * wraparound and test the sign only after the Q16 dot product is truncated. */
static bool is_ahead(const StccVehiclePose *candidate, const StccVehiclePose *leader) {
    if (candidate->progress != leader->progress)
        return stcc_i16(candidate->progress) > stcc_i16(leader->progress);

    const StccTrackCenter *center = stcc_track_center(stcc_extend16(leader->section));

    uint32_t delta[3];
    for (unsigned axis = 0; axis < 3; ++axis)
        delta[axis] = leader->position[axis] - candidate->position[axis];

    return stcc_i32(stcc_q16_dot(center->direction, delta)) < 0;
}

void stcc_update_standings(void) {
    unsigned count = stcc_race.participant_count;
    if (count > STCC_MAX_CARS)
        stcc_fatal("Race ranking exceeds eight vehicles");

    const StccVehiclePose **ranked = stcc_session.ranked;
    for (unsigned i = 0; i < count; ++i) {
        ranked[i] = &stcc_grid.body[i].pose;
        if (ranked[i]->slot != i)
            stcc_fatal("Car is in the wrong grid slot");

        /* Rules are evaluated later in the tick. Readers of the standings
         * must see the previous finish until the next update. */
        stcc_race.cars[i].previous_finish = stcc_race.cars[i].finish;
    }
    stcc_session.classified_count = count;
    if (count > stcc_grid.slots_seen)
        stcc_grid.slots_seen = count;

    /* The choice of leader determines the next tie break. Keep the original
     * selection sort, including how it swaps equal-progress cars. */
    for (unsigned rank = 0; rank < count; ++rank) {
        unsigned best = rank;
        for (unsigned next = rank + 1; next < count; ++next) {
            if (is_ahead(ranked[next], ranked[best]))
                best = next;
        }

        const StccVehiclePose *winner = ranked[best];
        ranked[best] = ranked[rank];
        ranked[rank] = winner;
        stcc_grid.rank[winner->slot] = rank;
    }
}

void stcc_order_nearby_cars(unsigned player) {
    const int32_t excluded = STCC_NO_TIME;
    int32_t distance[STCC_MAX_CARS];
    unsigned count = stcc_session.classified_count;

    if (count > STCC_MAX_CARS || player >= STCC_MAX_CARS)
        stcc_fatal("Nearby vehicle index exceeds eight slots");

    /* The view car is always first. Prefer larger projected extent, retaining
     * slot order for ties. Offscreen cars get a score of one (0 - UINT32_MAX). */
    stcc_grid.nearby[0] = stcc_previous_grid_pose(player);
    for (unsigned i = 0; i < count; ++i) {
        if (i == player) {
            distance[i] = excluded;
            continue;
        }

        const StccVehiclePose *car = &stcc_grid.body[i].pose;
        distance[i] = stcc_i32(0u - stcc_vehicle_screen_size(car));
    }

    for (unsigned rank = 1; rank < count; ++rank) {
        unsigned selected = 0;
        int32_t minimum = excluded;
        for (unsigned i = 0; i < count; ++i) {
            if (distance[i] < minimum) {
                minimum = distance[i];
                selected = i;
            }
        }

        distance[selected] = excluded;
        stcc_grid.nearby[rank] = &stcc_grid.body[selected].pose;
    }
}
