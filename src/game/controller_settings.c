#include "option_form.h"
#include "control_settings.h"
#include "devices.h"
#include "platform.h"
#include "game_error.h"
#include <stdio.h>
#include <string.h>

typedef struct ControlAction {
    const char *label;
    uint32_t preset[2];
} ControlAction;

typedef struct ControlChoice {
    uint32_t value;
    const char *name;
} ControlChoice;

typedef struct ControllerLayout {
    const ControlAction *actions;
    const ControlChoice *choices;
    unsigned count;
} ControllerLayout;

#include "controller_layouts.inc"

typedef struct ControllerEdit {
    const ControllerLayout *model;
    unsigned kind, rows;
    uint32_t layout, buttons[9];
    StccControlAxis axis[3];
} ControllerEdit;

static const ControllerLayout *layout_for(unsigned kind, StccDeviceProduct product) {
    switch (kind) {
    case STCC_SATURN_PAD:
        return &pad;
    case STCC_SIDEWINDER:
        return product == STCC_DEVICE_SIDEWINDER_3D ? &sidewinder3d : &sidewinder;
    case STCC_JOYSTICK:
        return &joystick;
    case STCC_GAME_PAD:
        return &game_pad;
    case STCC_WHEEL:
        return &wheel;
    case STCC_FORCE_WHEEL:
        return product == STCC_DEVICE_DIFORCE ? &diforce : &per4mer;
    default:
        stcc_fatal("Controller preset kind out of range");
    }
}

void stcc_reset_device_bindings(unsigned player, unsigned kind) {
    StccDeviceBindings bindings = stcc_device_bindings(player, kind);
    *bindings.layout = 0;
    if (bindings.axis)
        for (unsigned i = 0; i < 3; ++i)
            bindings.axis[i] = (StccControlAxis){0, 100};

    /* Initial SideWinder configuration preserves existing button choices.
     * The force wheel starts with its generic preset until a device is assigned. */
    if (kind == STCC_SIDEWINDER)
        return;
    const ControllerLayout *model = layout_for(kind, STCC_DEVICE_NONE);
    for (unsigned i = 0; i < bindings.count; ++i)
        bindings.buttons[i] = model->actions[i].preset[0];
}

void stcc_apply_controller_preset(unsigned player, unsigned kind) {
    StccDeviceBindings bindings = stcc_device_bindings(player, kind);
    unsigned layout = *bindings.layout;
    if (layout == 2)
        return;

    if (layout > 2) {
        layout = 0;
        /* Only the SideWinder preserves an invalid selector in the profile. */
        if (kind != STCC_SIDEWINDER)
            *bindings.layout = 0;
    }

    const ControllerLayout *model = layout_for(kind, stcc_player_device(player));
    for (unsigned i = 0; i < bindings.count; ++i)
        bindings.buttons[i] = model->actions[i].preset[layout];
}

static unsigned choice_index(const ControllerLayout *model, uint32_t value) {
    for (unsigned i = 0; i < model->count; ++i)
        if (model->choices[i].value == value)
            return i;
    return 0;
}

static int edit_buttons(ControllerEdit *edit) {
    static const char *const layouts[] = {"Type 1", "Type 2", "Custom"};
    const ControllerLayout *model = edit->model;
    const char *names[16];
    StccOptionField fields[10];
    StccPresetChoices presets[9];

    if (model->count > sizeof names / sizeof names[0])
        stcc_fatal("Too many choices in controller layout");
    for (unsigned i = 0; i < model->count; ++i)
        names[i] = model->choices[i].name;

    fields[0] = (StccOptionField){"Layout", layouts, 3, edit->layout};
    for (unsigned i = 0; i < edit->rows; ++i) {
        const ControlAction *action = &model->actions[i];
        for (unsigned type = 0; type < 2; ++type)
            presets[i].type[type] = choice_index(model, action->preset[type]);
        fields[i + 1] = (StccOptionField){
            action->label, names, model->count, choice_index(model, edit->buttons[i])};
    }

    int result = stcc_edit_options("Game Device - Buttons", NULL, fields, edit->rows + 1, presets);
    if (result == 1) {
        edit->layout = fields[0].selected;
        for (unsigned i = 0; i < edit->rows; ++i)
            edit->buttons[i] = model->choices[fields[i + 1].selected].value;
    }
    return result;
}

static int edit_calibration(ControllerEdit *edit) {
    static const char *const axes[] = {"Steering", "Acceleration", "Brake"};
    char values[101][8], extra[6][24], labels[6][40];
    const char *names[6][102];
    uint32_t *settings[6];
    unsigned count = 0;
    StccOptionField fields[6];
    for (unsigned i = 0; i <= 100; ++i)
        snprintf(values[i], sizeof values[i], "%u%%", i);

    for (unsigned i = 0; i < 3; ++i) {
        bool stick = edit->kind == STCC_SIDEWINDER || edit->kind == STCC_JOYSTICK;
        if (i && stick && !stcc_analog_selector(edit->buttons[i + 1]))
            continue;

        for (unsigned j = 0; j < 2; ++j) {
            settings[count] = j ? &edit->axis[i].sensitivity : &edit->axis[i].response;
            uint32_t initial = *settings[count];
            for (unsigned k = 0; k <= 100; ++k)
                names[count][k] = values[k];

            /* Keep an existing out-of-range value selectable without
             * exposing it as a new value on the other axes. */
            if (initial > 100) {
                snprintf(extra[count], sizeof extra[count], "%u%%", (unsigned)initial);
                names[count][101] = extra[count];
            }
            snprintf(
                labels[count], sizeof labels[count], "%s - %s", axes[i], j ? "max" : "dead zone");
            fields[count] = (StccOptionField){labels[count],
                                              names[count],
                                              initial <= 100 ? 101 : 102,
                                              initial <= 100 ? initial : 101};
            ++count;
        }
    }

    int result = stcc_edit_options("Control Sensitivity", NULL, fields, count, NULL);
    if (result == 1) {
        for (unsigned i = 0; i < count; ++i)
            if (fields[i].selected <= 100)
                *settings[i] = fields[i].selected;
    }
    return result;
}

void stcc_edit_controller(unsigned player, unsigned kind) {
    static const char *const digital[] = {"Buttons", "OK", "Cancel"};
    static const char *const analog[] = {"Buttons", "Control Sensitivity", "OK", "Cancel"};

    if (player >= 2 || kind < STCC_SATURN_PAD || kind >= STCC_CONTROL_KIND_COUNT)
        stcc_fatal("Controller editor has invalid player or device");

    StccDeviceBindings bindings = stcc_device_bindings(player, kind);
    ControllerEdit edit = {.model = layout_for(kind, stcc_player_device(player)),
                           .kind = kind,
                           .rows = bindings.count,
                           .layout = *bindings.layout};

    /* Keep edits local until OK. Cancel must preserve the active mapping. */
    for (unsigned i = 0; i < edit.rows; ++i)
        edit.buttons[i] =
            edit.layout < 2 ? edit.model->actions[i].preset[edit.layout] : bindings.buttons[i];
    if (bindings.axis)
        memcpy(edit.axis, bindings.axis, sizeof edit.axis);

    int ok = bindings.axis ? 2 : 1;
    int cancel = ok + 1;
    for (;;) {
        int action = stcc_platform_choice("Game Device",
                                          player ? "Player 2" : "Player 1",
                                          bindings.axis ? analog : digital,
                                          cancel + 1,
                                          ok,
                                          cancel);
        if (action < 0)
            stcc_fatal(stcc_platform_error());
        if (action == cancel)
            return;
        if (action == ok)
            break;

        int result = action == 0 ? edit_buttons(&edit) : edit_calibration(&edit);
        if (result < 0)
            stcc_fatal(stcc_platform_error());
    }

    *bindings.layout = edit.layout;
    memcpy(bindings.buttons, edit.buttons, edit.rows * sizeof edit.buttons[0]);
    if (bindings.axis)
        memcpy(bindings.axis, edit.axis, sizeof edit.axis);
}
