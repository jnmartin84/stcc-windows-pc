#include "vehicle_feedback.h"
#include "simulation_math.h"

uint32_t stcc_drive_response_denominator(uint32_t mass) {
    return stcc_q16_ratio(0x346d, mass) + 0x346du;
}

/* The damping calculation converts to integer before the second division.
 * Combining the two divisions would change the feedback at low speeds. */
static uint32_t response(uint32_t value, uint32_t mass) {
    value = stcc_product_ratio(value, 19660, mass);
    return stcc_q16_ratio(value, stcc_drive_response_denominator(mass)) << 8;
}

void stcc_vehicle_drive_feedback(StccVehicleParameterDrive *drive,
                                 uint32_t speed,
                                 uint32_t engine_force) {
    uint32_t difference = engine_force - stcc_q16_mul(speed, drive->factor);
    uint32_t damped = response(stcc_q16_mul(0x12666, difference), drive->ratio);
    drive->previous = stcc_q16_mul(damped, 0xfe76);
}
