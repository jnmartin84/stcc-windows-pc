#include "option_form.h"
#include "game_error.h"

int stcc_edit_options(const char *title,
                      const char *heading,
                      StccOptionField *fields,
                      unsigned count,
                      const StccPresetChoices *presets) {
    StccOptionForm form = {.fields = fields, .count = count, .presets = presets};

    if (!count || count > sizeof form.values / sizeof form.values[0])
        stcc_fatal("Invalid number of option fields");
    for (unsigned i = 0; i < count; ++i) {
        if (!fields[i].choices || fields[i].selected >= fields[i].count)
            stcc_fatal("Invalid initial option selection");
        form.values[i] = fields[i].selected;
    }

    int result = stcc_platform_show_options(title, heading, &form);
    if (result == 1) {
        for (unsigned i = 0; i < count; ++i)
            fields[i].selected = form.values[i];
    }
    return result;
}

void stcc_change_option(StccOptionForm *form, unsigned row, bool previous) {
    unsigned choices = form->fields[row].count;
    unsigned value = form->values[row];
    if (previous)
        value = value ? value - 1 : choices - 1;
    else
        value = value + 1 == choices ? 0 : value + 1;
    form->values[row] = value;

    if (!form->presets)
        return;

    /* Changing a binding selects Custom. Choosing Type 1 or Type 2
     * replaces all bindings, including rows scrolled out of view. */
    if (row)
        form->values[0] = 2;
    else if (value < 2) {
        for (unsigned i = 1; i < form->count; ++i)
            form->values[i] = form->presets[i - 1].type[value];
    }
}
