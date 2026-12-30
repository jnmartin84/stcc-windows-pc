#include "vehicle_parameters.h"
#include "fixed_point.h"
#include "game_error.h"
#include "sound_events.h"
#include <string.h>

/* Players and replays keep a live binding to their input. Reading the
 * parameters of a ghost must never redirect the active player's controls. */
static StccVehicleParameters cars[8];

StccVehicleParameters *stcc_vehicle_parameters_initialize(unsigned entity,
                                                          const StccDrivingInput *input) {
    if (entity >= 8 || !input)
        stcc_fatal("Vehicle requires a valid driver and input");

    StccVehicleParameters *car = &cars[entity];
    *car = (StccVehicleParameters){.input = input, .entity = entity};
    return car;
}

StccVehicleParameters *stcc_vehicle_parameters(unsigned entity) {
    return entity < 8 && cars[entity].input ? &cars[entity] : NULL;
}

void stcc_vehicle_reset_grip(StccVehicleParameters *parameters) {
    parameters->front_grip = parameters->rear_grip = 0x10000;
    parameters->front_damage = parameters->rear_damage = 0;
}

void stcc_vehicle_update_stall(StccVehicleParameters *parameters, uint32_t force_y) {
    if (stcc_i32(force_y) < 16) {
        ++parameters->timers.stall;
        return;
    }

    if (parameters->control_enabled) {
        if (stcc_i32(force_y) > 0x142e39)
            stcc_trigger_sound(STCC_SFX_LANDING_HEAVY);
        else if (stcc_i32(parameters->timers.stall) > 10)
            stcc_trigger_sound(STCC_SFX_LANDING_LIGHT);
    }
    parameters->timers.stall = 0;
}
