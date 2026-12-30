#include "controller.h"
#include <SDL.h>
#include <string.h>

typedef struct Controller {
    SDL_Joystick *joystick;
    SDL_Haptic *haptic;
    SDL_HapticEffect effect;
    int effect_id;
    int buttons, has_throttle, has_hat;
} Controller;

static Controller controllers[2];
static unsigned count;
static uint32_t subsystems;

/* The game issues a short directional constant force. An invalid update
 * leaves the previous effect in place and still starts it. */
static void set_force(unsigned index, int enabled, int32_t magnitude) {
    Controller *device = &controllers[index];
    if (!enabled) {
        SDL_HapticStopEffect(device->haptic, device->effect_id);
        return;
    }

    if (magnitude >= -10000 && magnitude <= 10000) {
        SDL_HapticEffect next = device->effect;
        next.constant.direction.type = SDL_HAPTIC_POLAR;
        next.constant.direction.dir[0] = 27000;
        next.constant.level = (int16_t)(magnitude * 32767 / 10000);
        if (SDL_HapticUpdateEffect(device->haptic, device->effect_id, &next) == 0)
            device->effect = next;
    }
    SDL_HapticRunEffect(device->haptic, device->effect_id, 1);
}

static void enable_force(Controller *device, StccControllerInfo *info) {
    device->effect_id = -1;
    if (!(subsystems & SDL_INIT_HAPTIC) || SDL_JoystickIsHaptic(device->joystick) <= 0)
        return;
    device->haptic = SDL_HapticOpenFromJoystick(device->joystick);
    if (!device->haptic)
        return;

    unsigned capabilities = SDL_HapticQuery(device->haptic);
    if (!(capabilities & SDL_HAPTIC_CONSTANT))
        return;
    if (capabilities & SDL_HAPTIC_AUTOCENTER)
        SDL_HapticSetAutocenter(device->haptic, 100);

    device->effect.constant.type = SDL_HAPTIC_CONSTANT;
    device->effect.constant.direction.type = SDL_HAPTIC_CARTESIAN;
    device->effect.constant.length = 30;
    device->effect.constant.level = 32767;
    device->effect_id = SDL_HapticNewEffect(device->haptic, &device->effect);
    if (device->effect_id >= 0)
        info->force = set_force;
}

unsigned stcc_controllers_open(StccControllerInfo devices[2]) {
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (SDL_InitSubSystem(SDL_INIT_JOYSTICK))
        return 0;
    subsystems = SDL_INIT_JOYSTICK;
    SDL_JoystickEventState(SDL_DISABLE);

    int available = SDL_NumJoysticks();
    if (available > 0 && SDL_InitSubSystem(SDL_INIT_HAPTIC) == 0)
        subsystems |= SDL_INIT_HAPTIC;

    for (int i = 0; i < available && count < 2; ++i) {
        if (SDL_JoystickGetDeviceInstanceID(i) < 0)
            continue;
        SDL_Joystick *joystick = SDL_JoystickOpen(i);
        if (!joystick)
            break;
        int axes = SDL_JoystickNumAxes(joystick);
        if (axes < 2) {
            SDL_JoystickClose(joystick);
            break;
        }

        Controller *device = &controllers[count];
        device->joystick = joystick;
        device->buttons = SDL_JoystickNumButtons(joystick);
        device->has_throttle = axes > 2;
        device->has_hat = SDL_JoystickNumHats(joystick) > 0;

        const char *name = SDL_JoystickName(joystick);
        SDL_JoystickType type = SDL_JoystickGetType(joystick);
        devices[count] = (StccControllerInfo){
            .name = name ? name : "SDL joystick",
            .type = type == SDL_JOYSTICK_TYPE_GAMECONTROLLER ? STCC_CONTROLLER_PAD
                    : type == SDL_JOYSTICK_TYPE_WHEEL        ? STCC_CONTROLLER_WHEEL
                                                             : STCC_CONTROLLER_STICK,
            .has_hat = device->has_hat};
        enable_force(device, &devices[count]);
        ++count;
    }
    return count;
}

void stcc_controllers_close(void) {
    for (unsigned i = 0; i < count; ++i) {
        Controller *device = &controllers[i];
        if (device->effect_id >= 0)
            SDL_HapticDestroyEffect(device->haptic, device->effect_id);
        if (device->haptic)
            SDL_HapticClose(device->haptic);
        SDL_JoystickClose(device->joystick);
    }
    memset(controllers, 0, sizeof controllers);
    count = 0;
    if (subsystems)
        SDL_QuitSubSystem(subsystems);
    subsystems = 0;
}

static uint32_t hat_angle(uint8_t hat) {
    switch (hat) {
    case SDL_HAT_UP:
        return 0;
    case SDL_HAT_RIGHTUP:
        return 4500;
    case SDL_HAT_RIGHT:
        return 9000;
    case SDL_HAT_RIGHTDOWN:
        return 13500;
    case SDL_HAT_DOWN:
        return 18000;
    case SDL_HAT_LEFTDOWN:
        return 22500;
    case SDL_HAT_LEFT:
        return 27000;
    case SDL_HAT_LEFTUP:
        return 31500;
    default:
        return UINT32_MAX;
    }
}

int stcc_controller_read(unsigned index, StccControllerSample *sample) {
    if (index >= count)
        return 0;
    const Controller *device = &controllers[index];
    SDL_Joystick *joystick = device->joystick;
    if (!SDL_JoystickGetAttached(joystick))
        return 0;

    SDL_JoystickUpdate();
    sample->horizontal = stcc_controller_axis(SDL_JoystickGetAxis(joystick, 0), 48, 160);
    sample->vertical = stcc_controller_axis(SDL_JoystickGetAxis(joystick, 1), -160, 320);
    sample->throttle =
        device->has_throttle ? stcc_controller_axis(SDL_JoystickGetAxis(joystick, 2), 48, 160) : 0;
    sample->hat = device->has_hat ? hat_angle(SDL_JoystickGetHat(joystick, 0)) : UINT32_MAX;
    sample->buttons = 0;
    for (int i = 0; i < 10 && i < device->buttons; ++i)
        if (SDL_JoystickGetButton(joystick, i))
            sample->buttons |= stcc_controller_button((unsigned)i);
    return SDL_JoystickGetAttached(joystick) != 0;
}
