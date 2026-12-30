#include "race_progress.h"
#include "vehicle_ai.h"
#include <string.h>

#include "fixed_point.h"
#include "math3d.h"
#include "game_error.h"
#include "race_options.h"
#include "session_control.h"
#include "track_guide.h"
#include "vehicle_ai_plan.h"
#include "vehicle_ai_state.h"
#include "vehicle_body.h"
#include "vehicle_contacts.h"

static void update_progress(StccVehicleBody *body) {
    StccVehiclePose *car = &body->pose;
    StccVehicleOpponentBody *opponent = &body->motion.opponent;

    /* Count a completed lap from the previous step, before wrapping the
     * first wheel's new track section into the continuous progress value. */
    uint32_t next_lap = opponent->lap + 1u;
    if (stcc_i16(car->progress) >= stcc_i32(next_lap * STCC_COURSE_SEGMENTS)) {
        opponent->lap = next_lap;
        opponent->progress_penalty += 0x71c;
    }

    car->section = (uint16_t)(opponent->segment & 0xfffu);
    car->progress = stcc_wrap_lap_progress(car->section, car->progress);
}

static uint32_t drive_opponent(StccAiFrame *frame, StccVehicleBody *body, uint32_t damping) {
    StccVehiclePose *car = &body->pose;
    StccVehicleOpponentBody *opponent = &body->motion.opponent;

    if (car->stalled) {
        if (stcc_vector_shorter_than(frame->planar_velocity, 0x51e)) {
            car->stalled = 0;
            opponent->speed = 0;
            memset(frame->planar_velocity, 0, sizeof frame->planar_velocity);
        }
        return 0xe70a;
    }

    if (stcc_vehicle_contact_count(car->entity))
        opponent->speed = stcc_vector_length(frame->planar_velocity);

    if (!stcc_vector_shorter_than(frame->force, 0x6667))
        car->stalled = 1;
    else if (stcc_i32(car->compression[0] + car->compression[1]) > 0)
        stcc_ai_plan(frame, body);

    return damping;
}

static void follow_recorded_motion(StccAiFrame *frame, StccVehicleBody *body) {
    StccVehiclePose *car = &body->pose;
    const StccTrackGuide *guide = stcc_track_guide;

    if (!guide || (!body->motion.opponent.learned && !guide->active) ||
        car->section >= STCC_COURSE_SEGMENTS)
        stcc_fatal("Recorded opponent has no track guide for its section");

    frame->planar_velocity[0] = body->velocity[0];
    frame->planar_velocity[1] = 0;
    frame->planar_velocity[2] = body->velocity[2];
    body->motion.opponent.speed = stcc_vector_length(frame->planar_velocity);
    frame->angular_velocity[1] = stcc_wrap_angle(body->rotation[1] - car->rotation[1]);
    body->motion.opponent.lane = stcc_ai_lane(car->position, &guide->lines[car->section]);

    /* Acceleration is measured against the replay's horizontal velocity. */
    car->velocity[0] = body->velocity[0];
    car->velocity[2] = body->velocity[2];
}

void stcc_step_opponent(StccVehicleBody *body) {
    if (!body || body->role != STCC_BODY_OPPONENT)
        stcc_fatal("Opponent update requires an initialized opponent");

    const StccSessionControl *session = &stcc_session;
    bool learned = body->motion.opponent.learned;
    StccAiFrame frame = {0};
    stcc_ai_apply_contacts(&frame, body);

    update_progress(body);

    uint32_t damping = learned ? 0xfefa : 0xfecb;
    unsigned player =
        learned && stcc_options.game_mode == STCC_MODE_RIVAL && body->pose.entity != 0;
    switch (session->player_status[player]) {
    case STCC_DRIVER_RACING:
    case STCC_DRIVER_FINISHING:
        damping = drive_opponent(&frame, body, damping);
        break;
    case STCC_DRIVER_ROLLING_START:
        follow_recorded_motion(&frame, body);
        break;
    case STCC_DRIVER_ON_GRID:
    case STCC_DRIVER_INACTIVE:
        damping = 0;
        break;
    }

    stcc_ai_integrate(&frame, body, damping);
}
