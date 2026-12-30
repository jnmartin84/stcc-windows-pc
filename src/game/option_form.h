#ifndef STCC_OPTION_FORM_H
#define STCC_OPTION_FORM_H

#include <stdbool.h>

typedef struct StccOptionField {
    const char *label;
    const char *const *choices;
    unsigned count, selected;
} StccOptionField;

typedef struct StccPresetChoices {
    unsigned type[2];
} StccPresetChoices;

typedef struct StccOptionForm {
    const StccOptionField *fields;
    unsigned count;
    const StccPresetChoices *presets;
    unsigned values[16];
} StccOptionForm;

/* A layout form has a preset selector followed by one row per button.
 * Ordinary forms pass NULL. Only an accepted edit changes selected values. */
int stcc_edit_options(const char *title,
                      const char *heading,
                      StccOptionField *fields,
                      unsigned count,
                      const StccPresetChoices *presets);
void stcc_change_option(StccOptionForm *form, unsigned row, bool previous);
int stcc_platform_show_options(const char *title, const char *heading, StccOptionForm *form);

#endif
