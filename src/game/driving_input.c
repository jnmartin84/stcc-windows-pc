#include "car_variants.h"
#include "display.h"
#include "driving_input.h"
#include "control_settings.h"
#include "fixed_point.h"
#include "race_rules.h"
#include "session_control.h"

StccDrivingInput stcc_driving[2];

void stcc_reset_driving_inputs(void) {
    const StccDrivingInput neutral = {128, 48, 48, 0, 0};
    stcc_driving[0] = stcc_driving[1] = neutral;
}

static void digital_pedal(StccDrivingInput *input, unsigned bits, bool brake, bool half_speed) {
    uint8_t *value = brake ? &input->brake : &input->accelerator;
    unsigned slow = half_speed ? (brake ? STCC_DRIVE_HALF_BRAKE : STCC_DRIVE_HALF_ACCELERATOR) : 0;
    unsigned fast = brake ? STCC_DRIVE_BRAKE : STCC_DRIVE_ACCELERATOR;

    if (bits & slow) {
        if (*value < 96)
            *value = (uint8_t)(*value + (brake ? 24 : 12));
        else
            *value = 96;
    } else if (bits & fast) {
        if (*value < 192)
            *value = (uint8_t)(*value + (brake ? 48 : 24));
    } else {
        if (*value > 48)
            *value = (uint8_t)(*value - (brake ? 32 : 48));
        if (*value < 48)
            *value = 48;
    }
}

static void steer_by_button(StccDrivingInput *input, unsigned bits) {
    uint8_t value = input->steering;
    if (bits & STCC_DRIVE_RIGHT) {
        value = (uint8_t)(value + (value >= 128 ? (value < 144 ? 4 : 3) : 20));
    } else if (bits & STCC_DRIVE_LEFT) {
        value = (uint8_t)(value - (value <= 128 ? (value > 112 ? 4 : 3) : 20));
    } else if (value > 128) {
        value = (uint8_t)(value - 12);
        if (value < 128)
            value = 128;
    } else if (value < 128) {
        value = (uint8_t)(value + 12);
        if (value > 128)
            value = 128;
    }
    if (value < 48)
        value = 48;
    else if (value > 208)
        value = 208;
    input->steering = value;
}

static uint8_t calibration(uint32_t value, uint32_t scale) {
    /* The product wraps at 32 bits before signed division. */
    return (uint8_t)(stcc_i32(value * scale) / 100);
}

static uint8_t analog_steering(const StccControlAxis *axis, uint8_t value) {
    const int low = calibration(axis->response, 144);
    const int high = calibration(axis->sensitivity, 144);
    const int distance = value >= 128 ? value - 128 : 128 - value;
    if (distance == 0 || distance < low)
        return 128;

    /* Quantize in steps of five before scaling. The original clamps the
     * deflection before range expansion and keeps only the low byte. */
    int delta = distance - low;
    if (delta > 105)
        delta = 105;
    int deflection = delta / 5 * 6;
    if (deflection > high)
        deflection = high;
    if (deflection > 80)
        deflection = 80;
    if (high > low)
        deflection = deflection * 80 / (high - low);
    return (uint8_t)(value > 128 ? 128 + deflection : 128 - deflection);
}

static uint8_t analog_pedal(const StccControlAxis *axis, uint8_t value, bool brake) {
    uint8_t low = calibration(axis->response, 160);
    uint8_t high = calibration(axis->sensitivity, 160);
    if (value > high)
        value = high;
    else if (value < low)
        value = low;

    /* Only the accelerator stretches the calibrated range. */
    if (!brake) {
        if (high > low)
            value = (uint8_t)(48 + ((value - 48) * 144) / (high - low));
        if (value > high || value > 192)
            return 192;
        if (value < low)
            return 48;
    }

    if (value > 192)
        return 192;
    return value < 48 ? 48 : value;
}

static void map_analog(StccDrivingInput *input,
                       const StccControlSample *sample,
                       const StccControlAxis calibration[3],
                       const uint32_t *buttons) {
    /* Sticks can use digital pedals. Wheels always use three analog axes. */
    const StccControlAxes *axes = &sample->axes;
    bool analog_throttle = !buttons || stcc_analog_selector(buttons[2]);
    bool analog_brake = !buttons || stcc_analog_selector(buttons[3]);
    if (stcc_display.racing &&
        (!axes->steering.present || (analog_throttle && !axes->accelerator.present) ||
         (analog_brake && !axes->brake.present)))
        stcc_fatal("Controller omitted a required driving axis");

    if (axes->steering.present)
        input->steering = analog_steering(&calibration[0], axes->steering.value);

    if (!analog_throttle)
        digital_pedal(input, sample->held, false, true);
    else if (axes->accelerator.present)
        input->accelerator = analog_pedal(&calibration[1], axes->accelerator.value, false);

    if (!analog_brake)
        digital_pedal(input, sample->held, true, true);
    else if (axes->brake.present)
        input->brake = analog_pedal(&calibration[2], axes->brake.value, true);
}

void stcc_map_driving(unsigned player, unsigned kind, const StccControlSample *sample) {
    StccDrivingInput *input = &stcc_driving[stcc_local_player_index(player)];
    const StccControlSettings *settings = &stcc_controls.player[player];
    uint16_t bits = sample->held;
    uint16_t previous = input->held;
    input->held = 0;
    if (stcc_timing.flipped)
        input->steering = (uint8_t)(256 - input->steering);

    switch (kind) {
    case STCC_KEYBOARD:
    case STCC_SATURN_PAD:
    case STCC_GAME_PAD:
        steer_by_button(input, bits);
        digital_pedal(input, bits, false, kind != STCC_GAME_PAD);
        digital_pedal(input, bits, true, kind != STCC_GAME_PAD);
        break;
    case STCC_SIDEWINDER:
    case STCC_JOYSTICK: {
        const StccControlAnalogMap *stick =
            kind == STCC_SIDEWINDER ? &settings->sidewinder : &settings->joystick;
        map_analog(input, sample, stick->axis, stick->buttons);
        break;
    }
    case STCC_WHEEL:
    case STCC_FORCE_WHEEL:
        map_analog(
            input, sample, kind == STCC_WHEEL ? settings->wheel.axis : settings->force.axis, NULL);
        break;
    }

    /* Gear and camera actions are edge triggered. Steering and pedals
     * above respond continuously and need no second set of button bits. */
    if (kind < STCC_CONTROL_KIND_COUNT) {
        input->held = bits & (STCC_DRIVE_SHIFT_UP | STCC_DRIVE_SHIFT_DOWN);
        if (stcc_i32(stcc_session.selection[0].vehicle) < STCC_CAR_PROTO_ALT)
            input->held |= bits & STCC_DRIVE_CHANGE_VIEW;
    }

    if (stcc_timing.flipped)
        input->steering = (uint8_t)(256 - input->steering);
    input->pressed = input->held & ~previous;
}
