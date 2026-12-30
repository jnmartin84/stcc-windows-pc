#include "vehicle_tuning.h"
#include "simulation_math.h"
#include "vehicle_parameters.h"
#include "game_error.h"

typedef struct StccVehicleTemplate {
    StccHandling handling;
    uint8_t front_type, rear_type;
    uint32_t gear_coefficient, steering;
} StccVehicleTemplate;

#include "handling_presets.inc"
#include "vehicle_curves.inc"

static const uint32_t *tyre_curve(unsigned type) {
    static const uint32_t *const curves[] = {tyre_standard, tyre_variant, tyre_variant, tyre_flat};
    if (type >= sizeof curves / sizeof curves[0])
        stcc_fatal("Invalid tyre curve");
    return curves[type];
}

uint32_t stcc_tyre_response(const uint32_t *curve, uint32_t coordinate) {
    unsigned index = stcc_sar32(coordinate, 16);
    if (index >= 101)
        stcc_fatal("Tyre curve has no sample for this slip");

    uint32_t first = curve[index], next = curve[index + 1];
    return first + stcc_q16_mul(next - first, coordinate & 0xffffu);
}

uint32_t stcc_engine_torque(uint32_t rate) {
    /* The engine curve uses 100 rpm intervals. Form the fractional part
     * from whole rpm, after the separate fixed-point index calculation. */
    unsigned index = stcc_sar32(stcc_q16_mul(rate, 0x28f), 16);
    if (index >= sizeof torque / sizeof torque[0] - 1)
        stcc_fatal("Engine speed outside the torque curve");

    int32_t remainder = stcc_i32(stcc_sar32(rate, 16)) % 100;
    uint32_t fraction = stcc_q16_mul((uint32_t)remainder << 16, 0x28f);
    return torque[index] + stcc_q16_mul(torque[index + 1] - torque[index], fraction);
}

static const StccVehicleTemplate *handling_preset(StccCarKind kind, bool pc, bool alternate) {
    switch (kind) {
    case STCC_KIND_ALFA:
    case STCC_KIND_ALFA_ALT:
    case STCC_KIND_OPEL:
    case STCC_KIND_OPEL_ALT:
        if (pc)
            return &pc_alfa_opel;
        return alternate ? &alternate_alfa_opel : &arcade_alfa_opel;
    case STCC_KIND_MERCEDES:
    case STCC_KIND_MERCEDES_ALT:
    case STCC_KIND_SUPRA:
    case STCC_KIND_SUPRA_ALT:
        if (pc)
            return &pc_mercedes_supra;
        return alternate ? &alternate_mercedes_supra : &arcade_mercedes_supra;
    case STCC_KIND_LEAD:
        return &lead;
    case STCC_KIND_CELICA:
    case STCC_KIND_DELTA:
        return &rally;
    case STCC_KIND_PROTO:
        return &arcade_mercedes_supra;
    default:
        /* The alternate prototype always uses opponent physics. */
        stcc_fatal("No player handling preset for this vehicle");
    }
}

void stcc_tune_from_replay(StccVehicleParameters *parameters, const StccVehicleSnapshot *snapshot) {
    parameters->tuning.handling = snapshot->handling;
    parameters->tuning.front = tyre_curve(snapshot->front_type);
    parameters->tuning.rear = tyre_curve(snapshot->rear_type);
    parameters->tuning.gear_coefficient = snapshot->gear_coefficient;
    parameters->steering.scale = snapshot->steering;
    parameters->impact_wear_enabled = snapshot->impact_wear;
}

static void adjust_setup(StccVehicleParameters *parameters, const StccCarSetup *setup) {
    static const int32_t gear_offsets[] = {
        -0x3999, -0x2e14, -0x228f, -0x170a, -0xb85, 0, 0x1ba5, 0x374b, 0x52f1, 0x6e97, 0x8a3d};
    const int8_t *slider = setup->adjustment;
    int gear = slider[STCC_TUNE_GEAR];
    if (gear < -5 || gear > 5)
        stcc_fatal("Gear adjustment outside the saved tuning range");

    parameters->tuning.gear_coefficient += (uint32_t)gear_offsets[gear + 5];
    parameters->steering.scale -= (uint32_t)slider[STCC_TUNE_STEERING] * 0xa3du;

    StccHandling *car = &parameters->tuning.handling;
    car->traction_limit -= (uint32_t)slider[STCC_TUNE_TRACTION] * 0x3e80000u;
    if (stcc_i32(car->traction_limit) <= 0)
        car->traction_limit = 0x1f40000;
    car->front_spring += (uint32_t)slider[STCC_TUNE_FRONT_SPRING] * 0x2e666u;
    car->rear_spring += (uint32_t)slider[STCC_TUNE_REAR_SPRING] * 0x2e666u;
    car->brake_force += (uint32_t)slider[STCC_TUNE_BRAKES] * 0x1900000u;
}

void stcc_tune_car(StccVehicleParameters *parameters,
                   StccCarKind kind,
                   bool pc,
                   bool alternate,
                   const StccCarSetup *setup) {
    const StccVehicleTemplate *source = handling_preset(kind, pc, alternate);
    StccHandling *handling = &parameters->tuning.handling;
    *handling = source->handling;
    parameters->tuning.gear_coefficient = source->gear_coefficient;
    parameters->front_type = source->front_type;
    parameters->rear_type = source->rear_type;
    parameters->tuning.front = tyre_curve(source->front_type);
    parameters->tuning.rear = tyre_curve(source->rear_type);
    parameters->steering.scale = source->steering;

    handling->front_spring -= 0x1eb85u;
    if (pc)
        handling->rear_spring += 0x17333u;
    if (setup)
        adjust_setup(parameters, setup);

    /* Convert the adjusted template to per-tick forces. The two brake
     * products each truncate and wrap independently. */
    handling->pitch_gain = stcc_q16_mul(handling->pitch_gain, 0x2de);
    handling->roll_gain = stcc_q16_mul(handling->roll_gain, 0x2de);
    handling->replay_coefficient = stcc_q16_mul(handling->replay_coefficient, 0x477);
    handling->yaw_inertia = stcc_q16_mul(handling->yaw_inertia, 0x20000);
    handling->traction_limit = stcc_q16_mul(handling->traction_limit, 0x2de);
    handling->engine_force = stcc_q16_mul(handling->engine_force, 0x2de);
    handling->brake_force = stcc_q16_mul(stcc_q16_mul(handling->brake_force, 0x20000), 0x2de);
    handling->front_spring = stcc_q16_mul(handling->front_spring, 0x11f03);
    handling->front_damping = stcc_q16_mul(handling->front_damping, 0xa171c);
    handling->rear_spring = stcc_q16_mul(handling->rear_spring, 0x11f03);
    handling->rear_damping = stcc_q16_mul(handling->rear_damping, 0xa171c);
}

uint32_t stcc_vehicle_steering_value(uint8_t input, uint32_t scale) {
    /* Round the absolute displacement before applying the steering scale. */
    const int32_t delta = (int32_t)input - 128;
    uint32_t magnitude = (uint32_t)(delta < 0 ? -delta : delta), value;
    if (magnitude > 80)
        magnitude = 80;
    value = stcc_scale_float(magnitude << 16, 1.0f / 80.0f);
    value = stcc_q16_mul(scale, value);
    return delta < 0 ? 0u - value : value;
}
