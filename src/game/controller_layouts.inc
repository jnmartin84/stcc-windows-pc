/* Each button row holds a profile action and the two built-in presets.
 * The editor lists choices in the original per-device order. */

static const ControlAction pad_actions[] = {
    {"Shift UP", {0x8, 0x2000}},
    {"Shift DOWN", {0x80, 0x1000}},
    {"Accel", {0x100, 0x100}},
    {"Brake", {0x200, 0x200}},
    {"Confirm", {0x200, 0x200}},
    {"Cancel", {0x100, 0x100}},
    {"Change View", {0x40, 0x40}},
    {"Half Accel", {0x20, 0x80}},
    {"Half Brake", {0x10, 0x8}},
};

static const ControlChoice pad_choices[] = {
    {0x1000u, "Up"},
    {0x2000u, "Down"},
    {0x400u, "Button A"},
    {0x100u, "Button B"},
    {0x200u, "Button C"},
    {0x40u, "Button X"},
    {0x20u, "Button Y"},
    {0x10u, "Button Z"},
    {0x80u, "Button L"},
    {0x8u, "Button R"},
};

static const ControllerLayout pad = {
    pad_actions, pad_choices, sizeof pad_choices / sizeof pad_choices[0]};

static const ControlAction sidewinder3d_actions[] = {
    {"Shift UP", {0x40000000, 0x40000000}},
    {"Shift DOWN", {0x10000000, 0x10000000}},
    {"Accel", {0x100, 0x100}},
    {"Brake", {STCC_BIND_STICK_DOWN, 0x400}},
    {"Confirm", {0x20, 0x20}},
    {"Cancel", {0x8, 0x8}},
    {"Change View", {0x10, 0x10}},
    {"Start", {0x80, 0x80}},
};

static const ControlChoice sidewinder3d_choices[] = {
    {STCC_BIND_THROTTLE, "Throttle"},
    {STCC_BIND_STICK_UP, "Stick Up"},
    {STCC_BIND_STICK_DOWN, "Stick Down"},
    {0x10000000u, "POV Up"},
    {0x40000000u, "POV Down"},
    {0x400u, "Button1"},
    {0x100u, "Button2"},
    {0x200u, "Button3"},
    {0x40u, "Button4"},
    {0x20u, "Button5"},
    {0x10u, "Button6"},
    {0x80u, "Button7"},
    {0x8u, "Button8"},
    {0x0u, "none"},
};

static const ControllerLayout sidewinder3d = {sidewinder3d_actions,
                                              sidewinder3d_choices,
                                              sizeof sidewinder3d_choices /
                                                  sizeof sidewinder3d_choices[0]};

static const ControlAction sidewinder_actions[] = {
    {"Shift UP", {0x40000000, 0x80}},
    {"Shift DOWN", {0x10000000, 0x8}},
    {"Accel", {0x100, 0x400}},
    {"Brake", {STCC_BIND_STICK_DOWN, 0x100}},
    {"Confirm", {0x10, 0x10}},
    {"Cancel", {0x20, 0x20}},
    {"Change View", {0x200, 0x200}},
    {"Start", {0x20000, 0x20000}},
};

static const ControlChoice sidewinder_choices[] = {
    {STCC_BIND_THROTTLE, "Throttle"},
    {STCC_BIND_STICK_UP, "Stick Up"},
    {STCC_BIND_STICK_DOWN, "Stick Down"},
    {0x10000000u, "POV Up"},
    {0x40000000u, "POV Down"},
    {0x400u, "Button1"},
    {0x100u, "Button2"},
    {0x200u, "Button3"},
    {0x40u, "Button4"},
    {0x20u, "Button A"},
    {0x10u, "Button B"},
    {0x80u, "Button C"},
    {0x8u, "Button D"},
    {0x20000u, "Button9"},
    {0x0u, "none"},
};

static const ControllerLayout sidewinder = {sidewinder_actions,
                                            sidewinder_choices,
                                            sizeof sidewinder_choices /
                                                sizeof sidewinder_choices[0]};

static const ControlAction joystick_actions[] = {
    {"Shift UP", {0x400, STCC_BIND_STICK_DOWN}},
    {"Shift DOWN", {0x100, STCC_BIND_STICK_UP}},
    {"Accel", {STCC_BIND_STICK_UP, 0x400}},
    {"Brake", {STCC_BIND_STICK_DOWN, 0x100}},
    {"Confirm", {0x100, 0x100}},
    {"Cancel", {0x400, 0x400}},
    {"Change View", {0x200, 0x200}},
    {"Start", {0x40, 0x40}},
};

static const ControlChoice joystick_choices[] = {
    {STCC_BIND_THROTTLE, "Throttle"},
    {STCC_BIND_STICK_UP, "Stick Up"},
    {STCC_BIND_STICK_DOWN, "Stick Down"},
    {0x10000000u, "POV Up"},
    {0x40000000u, "POV Down"},
    {0x400u, "Button1"},
    {0x100u, "Button2"},
    {0x200u, "Button3"},
    {0x40u, "Button4"},
    {0x20u, "Button5"},
    {0x10u, "Button6"},
    {0x80u, "Button7"},
    {0x8u, "Button8"},
    {0x10000u, "Button9"},
    {0x0u, "none"},
};

static const ControllerLayout joystick = {
    joystick_actions, joystick_choices, sizeof joystick_choices / sizeof joystick_choices[0]};

static const ControlAction game_pad_actions[] = {
    {"Shift UP", {0x2000, 0x2000}},
    {"Shift DOWN", {0x1000, 0x1000}},
    {"Accel", {0x400, 0x100}},
    {"Brake", {0x100, 0x400}},
    {"Confirm", {0x100, 0x400}},
    {"Cancel", {0x400, 0x100}},
    {"Change View", {0x200, 0x200}},
    {"Start", {0x40, 0x40}},
};

static const ControlChoice game_pad_choices[] = {
    {0x1000u, "Up"},
    {0x2000u, "Down"},
    {0x400u, "Button1"},
    {0x100u, "Button2"},
    {0x200u, "Button3"},
    {0x40u, "Button4"},
};

static const ControllerLayout game_pad = {
    game_pad_actions, game_pad_choices, sizeof game_pad_choices / sizeof game_pad_choices[0]};

static const ControlAction wheel_actions[] = {
    {"Shift UP", {0x100, 0x400}},
    {"Shift DOWN", {0x400, 0x100}},
    {"Change View", {0x200, 0x200}},
    {"Start", {0x40, 0x40}},
};

static const ControlChoice wheel_choices[] = {
    {0x400u, "Up"},
    {0x100u, "Down"},
    {0x200u, "Button1"},
    {0x40u, "Button2"},
};

static const ControllerLayout wheel = {
    wheel_actions, wheel_choices, sizeof wheel_choices / sizeof wheel_choices[0]};

static const ControlAction diforce_actions[] = {
    {"Shift UP", {0x40, 0x40000000}},
    {"Shift DOWN", {0x200, 0x10000000}},
    {"Change View", {0x40000, 0x40000}},
    {"Start", {0x400, 0x400}},
    {"Up", {0x10000000, 0x10000000}},
    {"Down", {0x40000000, 0x40000000}},
};

static const ControlChoice diforce_choices[] = {
    {0x10000000u, "POV Up"},
    {0x20000000u, "POV Right"},
    {0x40000000u, "POV Down"},
    {0x80000000u, "POV Left"},
    {0x400u, "Button 1(START)"},
    {0x100u, "Button 2"},
    {0x200u, "Button 3"},
    {0x40u, "Button 4"},
    {0x20u, "Button 5"},
    {0x10u, "Button 6"},
    {0x80u, "Button 7"},
    {0x8u, "Button 8"},
    {0x10000u, "Button 9"},
    {0x20000u, "Button 10"},
    {0x40000u, "Button 11(SELECT)"},
    {0x80000u, "Button 12(SHIFT)"},
};

static const ControllerLayout diforce = {
    diforce_actions, diforce_choices, sizeof diforce_choices / sizeof diforce_choices[0]};

static const ControlAction per4mer_actions[] = {
    {"Shift UP", {0x40, 0x40000000}},
    {"Shift DOWN", {0x200, 0x10000000}},
    {"Change View", {0x20000, 0x20000}},
    {"Start", {0x400, 0x400}},
    {"Up", {0x10000000, 0x10000000}},
    {"Down", {0x40000000, 0x40000000}},
};

static const ControlChoice per4mer_choices[] = {
    {0x10000000u, "POV Up"},
    {0x20000000u, "POV Right"},
    {0x40000000u, "POV Down"},
    {0x80000000u, "POV Left"},
    {0x400u, "Button 1(START)"},
    {0x100u, "Button 2"},
    {0x200u, "Button 3"},
    {0x40u, "Button 4"},
    {0x20u, "Button 5"},
    {0x10u, "Button 6"},
    {0x80u, "Button 7"},
    {0x8u, "Button 8"},
    {0x10000u, "Button 9"},
    {0x20000u, "Button 10"},
    {0x80000u, "Button 12(SHIFT)"},
};

static const ControllerLayout per4mer = {
    per4mer_actions, per4mer_choices, sizeof per4mer_choices / sizeof per4mer_choices[0]};
