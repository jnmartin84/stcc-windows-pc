#include "track_scene.h"
#include "simulation_math.h"
#include "session_control.h"
#include "sound_events.h"
#include "vehicle_drive.h"
#include "vehicle_motion.h"
#include "player_motion.h"
#include "vehicle_feedback.h"
#include "vehicle_sound.h"
#include "vehicle_tuning.h"
#include "math3d.h"
#include "game_error.h"

/* During the finish sequence, braking is forced to one half
 * and the existing lamp state is left alone. */
static uint32_t brake_control(uint8_t input, StccDriverState status, uint8_t *lamp) {
    uint32_t value = (uint32_t)input - 0x30u;
    value = stcc_sar32(value - (stcc_i32(value) < 0 ? UINT32_MAX : 0u), 1);
    value = stcc_sar32(value << 16, 6);
    if (status == STCC_DRIVER_FINISHING)
        value = 0x8000;
    else
        *lamp = (uint8_t)(stcc_i32(value) > 0x3333);
    return value;
}

static uint32_t
brake_force(uint8_t input, StccDriverState status, uint32_t coefficient, uint8_t *lamp) {
    const uint32_t value = stcc_q16_mul(brake_control(input, status, lamp), coefficient);
    return stcc_i32(value) < 0 ? 0 : value;
}

static uint32_t throttle(uint8_t input, StccDriverState status) {
    if (status == STCC_DRIVER_FINISHING)
        return 0;
    if (status == STCC_DRIVER_ROLLING_START)
        return 0x3333;

    uint32_t displacement = ((uint32_t)input - 0x30u) << 16;
    uint32_t value = stcc_scale_float(displacement, 1.0f / 132.0f);
    if (stcc_i32(value) < 0)
        value = 0;
    if (stcc_i32(value) > 0x10000)
        value = 0x10000;
    return value;
}

static uint32_t manual_gear(uint32_t gear, uint32_t bits, uint32_t *cooldown) {
    if (bits & STCC_DRIVE_SHIFT_DOWN) {
        --gear;
        *cooldown = 1;
        return stcc_i32(gear) < 0 ? 0 : gear;
    }
    if (bits & STCC_DRIVE_SHIFT_UP) {
        ++gear;
        if (stcc_i32(gear) > 6)
            gear = 6;
    }
    return gear;
}

static uint32_t automatic_gear(StccDriverState status,
                               uint32_t rate,
                               uint32_t gear,
                               uint32_t throttle,
                               uint32_t slip,
                               uint32_t brake) {
    if (status == STCC_DRIVER_ON_GRID)
        return 1;
    if (stcc_i32(rate) > 0x27100000 && stcc_i32(slip) < 0x1999 && stcc_i32(brake) < 0xcccc)
        ++gear;
    else if (stcc_i32(rate) < stcc_i32(stcc_q16_mul(0x7d00000, throttle) + 0x13880000u))
        --gear;
    if (stcc_i32(gear) < 1)
        gear = 1;
    if (stcc_i32(gear) > 6)
        gear = 6;
    return gear;
}

static uint32_t gear_ratio(uint32_t gear) {
    static const uint32_t ratios[] = {0x10000, 0x40000, 0x2020c, 0x19999, 0x13333, 0xe666, 0xc083};
    if (gear >= sizeof ratios / sizeof ratios[0])
        stcc_fatal("Gear outside the transmission ratio table");
    return ratios[gear];
}

static uint32_t engine_target(const StccVehicleParameters *parameters,
                              uint32_t rate,
                              uint32_t throttle,
                              uint32_t drafting) {
    uint32_t value = stcc_engine_torque(rate);
    value = stcc_q16_mul(value, stcc_q16_mul(parameters->tuning.handling.engine_force, throttle));
    return stcc_q16_mul(value, stcc_q16_mul(0x6666, drafting) + 0x10000u);
}

static uint32_t clamped_rate(uint32_t value) {
    return stcc_i32(value) < 0 ? 0 : stcc_i32(value) >= 0x3a980000 ? 0x3a980000 : value;
}

static uint32_t
select_gear(StccVehicleEngine *engine, StccVehicleParameters *parameters, StccDriverState status) {
    static const uint32_t rolling_gears[] = {6, 6, 6, 4, 6, 6, 4, 5, 6};
    StccVehicleParameterDrive *drive = &parameters->drive;
    if (stcc_i32(drive->cooldown) > 0)
        --drive->cooldown;

    uint32_t gear;
    if (engine->mode == 1)
        gear = manual_gear(engine->gear, parameters->input->pressed, &drive->cooldown);
    else
        gear = automatic_gear(
            status, engine->rate, engine->gear, engine->throttle, drive->slip, drive->brake);

    if (status == STCC_DRIVER_RACING && gear != engine->gear) {
        engine->gear = gear;
        stcc_trigger_sound(STCC_SFX_GEAR_SHIFT);
    } else if (status == STCC_DRIVER_ROLLING_START) {
        unsigned course = stcc_active_course();
        gear = engine->gear = rolling_gears[course];
    }
    return gear;
}

static uint32_t road_rate(uint32_t forward_speed, uint32_t ratio) {
    if (stcc_i32(forward_speed) < 0)
        return 0;

    uint32_t rate = stcc_q16_mul(stcc_scale_float(forward_speed, 0x1.0fa01cp-1f), ratio);
    return stcc_i32(rate) >= 0x80000 ? 0x3a980000 : stcc_q16_mul(rate, 0x7080000);
}

static void update_wheel_rate(StccVehiclePlayerBody *player,
                              StccVehicleParameterDrive *drive,
                              uint32_t projection,
                              uint32_t gear) {
    StccVehicleEngine *engine = &player->engine;
    player->slip = 0;
    if (!gear) {
        engine->rate = drive->rate;
        engine->wheel_rate = stcc_q16_quotient(projection, 0x4ccc);
        return;
    }

    uint32_t limit = road_rate(projection, drive->ratio);
    drive->rate = clamped_rate(drive->previous + limit);
    uint32_t difference = drive->rate - engine->rate;
    if (stcc_i32(stcc_abs32(difference)) > 0x1900000)
        difference = stcc_i32(difference) > 0 ? 0x1900000 : 0xfe700000;
    engine->rate += difference;

    if (stcc_i32(engine->rate) > stcc_i32(limit)) {
        uint32_t slip = stcc_abs32(stcc_q16_quotient(engine->rate - limit, engine->rate));
        if (stcc_i32(engine->rate) > 0x3e80000 && stcc_i32(projection) > 0)
            player->slip = stcc_i32(slip) > 0x10000 ? 0x10000 : slip;
    }
    engine->wheel_rate = stcc_q16_ratio(engine->previous_rate, drive->ratio);
}

void stcc_vehicle_drive(StccVehicleBody *body,
                        StccVehicleParameters *parameters,
                        const StccWheelMotion *frame) {
    StccVehiclePlayerBody *player = &body->motion.player;
    StccVehicleEngine *engine = &player->engine;
    StccVehicleParameterDrive *drive = &parameters->drive;
    StccDriverState status = stcc_session.player_status[body->pose.entity];
    uint32_t drafting = stcc_player_motion.drafting;

    engine->rate = stcc_q16_mul(engine->previous_rate, 0x11e7a99);
    engine->throttle = throttle(parameters->input->accelerator, status);
    uint32_t response = engine->throttle;
    uint32_t gear = select_gear(engine, parameters, status);
    if (drive->cooldown) {
        gear = 0;
        response = 0x9999;
    }
    if (status == STCC_DRIVER_ON_GRID || status == STCC_DRIVER_INACTIVE)
        gear = 0;

    uint32_t coefficient = parameters->tuning.gear_coefficient - stcc_q16_mul(drafting, 0x9999);
    drive->ratio = stcc_q16_mul(gear_ratio(gear), coefficient);
    uint32_t speed = stcc_vector_component(frame->forward, frame->velocity);
    update_wheel_rate(player, drive, speed, gear);
    drive->slip = player->slip;

    drive->factor = 0x10000;
    if (stcc_i32(engine->rate) < 0x17700000 && stcc_i32(response) > 0xcccc)
        drive->factor -= stcc_scale_float(0x17700000u - engine->rate, 1.0f / 6000.0f);

    uint32_t factor = stcc_drive_response_denominator(drive->ratio);
    uint32_t target = engine_target(parameters, engine->rate, response, drafting);
    uint32_t acceleration = stcc_q16_ratio(target - 0x147au, factor);
    drive->rate = clamped_rate((acceleration << 8) + engine->rate);
    uint32_t difference = drive->rate - engine->rate;
    uint32_t change = stcc_q16_mul(stcc_sar32(stcc_q16_mul(difference, factor), 8), 0xfe76);
    engine->previous_rate = stcc_q16_mul(engine->rate, 0xe4);
    uint32_t force = gear ? stcc_scale_product(drive->ratio, change, 0x1.aaaf1cp-15f) : 0;

    if (parameters->sound_enabled && !(stcc_run.update_count & 1u) && !stcc_session.motion_override)
        stcc_vehicle_engine_sound(
            parameters, engine->rate, response, stcc_q16_mul(0x2147, engine->wheel_rate));

    drive->brake = brake_force(parameters->input->brake,
                               status,
                               parameters->tuning.handling.brake_force,
                               &body->pose.brake_lamp);
    player->brake_force = drive->brake;
    engine->force = force - drive->brake;
}
