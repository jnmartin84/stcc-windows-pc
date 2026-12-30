#ifndef STCC_GAME_CAR_SELECTION_H
#define STCC_GAME_CAR_SELECTION_H
#include "race_options.h"
#include <stdint.h>
#include <stdbool.h>

typedef enum StccSetupPrompt {
    STCC_SETUP_HIDDEN,
    STCC_SETUP_OFFER,
    STCC_SETUP_CHOOSE
} StccSetupPrompt;

typedef struct StccGarageChoices {
    uint8_t first, count;
    bool available[STCC_GARAGE_SLOTS];
} StccGarageChoices;

typedef enum StccSelectionStep {
    STCC_SELECT_BEGIN,
    STCC_SELECT_COVER,
    STCC_SELECT_SOUND,
    STCC_SELECT_LOAD,
    STCC_SELECT_REVEAL,
    STCC_SELECT_CAR,
    STCC_SELECT_CHECK_GARAGE,
    STCC_SELECT_USE_SETUP,
    STCC_SELECT_SETUP,
    STCC_SELECT_GEARBOX,
    STCC_SELECT_BLINK,
    STCC_SELECT_SLIDE,
    STCC_SELECT_EXIT,
    STCC_SELECT_LOAD_COURSE,
    STCC_SELECT_COURSE,
    STCC_SELECT_PAIR_MODE,
    STCC_SELECT_LOAD_TRANSITION,
    STCC_SELECT_LOAD_CHOICES,
    STCC_SELECT_OPTIONS,
    STCC_SELECT_CONFIRM,
    STCC_SELECT_RETURN,
    STCC_SELECT_FINISHED
} StccSelectionStep;

typedef enum StccOptionRow {
    STCC_PICK_CAR,
    STCC_USE_SETUP,
    STCC_PICK_SETUP,
    STCC_PICK_GEARBOX,
    STCC_PICK_COURSE,
    STCC_PICK_VARIANT,
    STCC_PICK_GHOST_OR_DRAFT,
    STCC_PICK_HANDICAP
} StccOptionRow;

typedef enum StccPairMode {
    STCC_PAIR_STACKED,
    STCC_PAIR_DIAGONAL,
    STCC_PAIR_RIVAL
} StccPairMode;

typedef struct StccSelectionMenu {
    StccSelectionStep step;
    int ticks;
    StccOptionRow rows[2];
    StccPairMode pair_mode;
    bool special[2], alternate[2], variant, allow_special;
    bool trial_arrow;
    bool saved_choice[2], previous_saved_choice[2];
    StccSetupPrompt setup_prompt[2];
    StccGarageChoices garage[2];
    uint16_t car_label, transmission_label;
} StccSelectionMenu;

extern StccSelectionMenu stcc_selection;

void stcc_reset_car_selection(void);
void stcc_update_car_selection(void);
unsigned stcc_selected_model(unsigned player, bool carousel_mode);
void stcc_find_saved_setups(unsigned player, bool carousel_mode);
void stcc_select_saved_setup(unsigned player, int direction);

void stcc_reset_race_choices(void);
void stcc_update_paired_results(void);
void stcc_update_race_choices(bool time_trial);

#endif
