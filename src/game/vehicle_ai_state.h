#ifndef STCC_GAME_VEHICLE_AI_STATE_H
#define STCC_GAME_VEHICLE_AI_STATE_H

#include "vehicle_body.h"
#include "vehicle_contacts.h"

/* Work for one integration step. The race and replay retain their own
 * velocities until the selected driving mode has chosen the new velocity. */
typedef struct StccAiFrame {
    uint32_t velocity[3], planar_velocity[3], angular_velocity[3];
    uint32_t forward[3], force[3];
} StccAiFrame;

void stcc_ai_apply_contacts(StccAiFrame *frame, StccVehicleBody *body);

void stcc_ai_integrate(const StccAiFrame *frame, StccVehicleBody *body, uint32_t damping);

#endif
