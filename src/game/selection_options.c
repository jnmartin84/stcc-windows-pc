#include "car_selection.h"
#include "devices.h"
#include "fixed_point.h"
#include "game_error.h"
#include "image_queue.h"
#include "installation.h"
#include "menu_preview.h"
#include "name_draw.h"
#include "platform.h"
#include "player_input.h"
#include "race_options.h"
#include "race_records.h"
#include "race_result.h"
#include "race_rules.h"
#include "render.h"
#include "scene_frame.h"
#include "selection_assets.h"
#include "selection_draw.h"
#include "session_control.h"
#include "sound_events.h"
#include "timer.h"
#include "vehicle_learning.h"
#include <stdbool.h>
#include <string.h>

typedef struct CarChoice {
    unsigned repeat_ticks, transmission;
} CarChoice;

static CarChoice choices[2];
static StccMenuRepeat repeat;

static struct {
    bool variant;
    unsigned remembered_car;
} trial;

static struct {
    bool can_go_back, rival_available;
} paired;

void stcc_reset_race_choices(void) {
    memset(&trial, 0, sizeof trial);
    memset(&paired, 0, sizeof paired);
    memset(&repeat, 0, sizeof repeat);
    memset(choices, 0, sizeof choices);
}

/* Time trial, paired selection and paired results use this slower repeat. */
static void sample_selection_input(bool first) {
    if (first) {
        stcc_begin_menu_repeat(&repeat);
        return;
    }

    if (stcc_player_device(0) != STCC_DEVICE_SATURN_PAD && stcc_sample_key(STCC_KEY_CTRL).pressed)
        stcc_player_inputs[0].pressed |= STCC_MENU_PAGE_UP;

    for (unsigned player = 0; player < 2; ++player)
        stcc_repeat_menu_keys(&repeat, player, stcc_elapsed_ms(), 500);

    stcc_run.update_count += 2;
}

static bool trial_ghost_available(void) {
    return stcc_session.ghost_available[stcc_course_index(stcc_options.trial_course)] &&
           stcc_options.trial_variant != 1;
}

static void trial_ghost_choice(void) {
    stcc_options.ghost = trial_ghost_available() ? stcc_options.ghost_preference : 0;
}

static void reset_options(void) {
    stcc_session.selection[0].flags &= 7u;
    for (unsigned player = 0; player < 2; ++player) {
        stcc_selection.setup_prompt[player] = STCC_SETUP_HIDDEN;
        stcc_selection.rows[player] = STCC_PICK_CAR;
        stcc_selection.alternate[player] = false;
        stcc_session.saved_selection[player] = UINT8_MAX;
        stcc_selection.previous_saved_choice[player] = false;
        choices[player] = (CarChoice){0};
    }
    stcc_selection.saved_choice[0] = false;
    stcc_timing.flipped = false;
    stcc_scene.view_flip = 0;
    stcc_race.setup.reversed = 0;
}

static void trial_initialize(void) {
    reset_options();
    stcc_selection.special[0] = stcc_selection.special[1] = false;
    stcc_selection.allow_special = stcc_progression.pc_progress > 1;
    trial_ghost_choice();
}

static void choose_livery(unsigned player, bool time_trial) {
    bool alternate = stcc_player_inputs[player].held & (STCC_MENU_DOWN | STCC_MENU_UP);
    stcc_selection.alternate[player] = alternate && !(time_trial && stcc_selection.special[player]);

    if (repeat.keys[player] & 0x40) {
        if (stcc_selection.special[player])
            stcc_selection.special[player] = false;
        else if (stcc_selection.allow_special) {
            stcc_selection.special[player] = true;
            if (time_trial)
                stcc_selection.alternate[player] = false;
        }
    }
}

static void confirm_vehicle(unsigned player) {
    switch (stcc_selection.rows[player]) {
    case STCC_PICK_CAR:
        if (stcc_selection.special[player] && stcc_selection.alternate[player]) {
            stcc_selection.rows[player] = STCC_PICK_COURSE;
        } else {
            stcc_find_saved_setups(player, false);
            stcc_selection.rows[player] =
                stcc_selection.garage[player].count ? STCC_USE_SETUP : STCC_PICK_GEARBOX;
        }
        break;
    case STCC_USE_SETUP:
        if (stcc_selection.saved_choice[player]) {
            stcc_session.saved_selection[player] = stcc_selection.garage[player].first;
            stcc_selection.rows[player] = STCC_PICK_SETUP;
        } else {
            stcc_selection.setup_prompt[player] = STCC_SETUP_HIDDEN;
            stcc_selection.rows[player] = STCC_PICK_GEARBOX;
        }
        break;
    case STCC_PICK_SETUP:
    case STCC_PICK_GEARBOX:
        stcc_selection.rows[player] = STCC_PICK_COURSE;
        break;
    case STCC_PICK_COURSE:
    case STCC_PICK_VARIANT:
    case STCC_PICK_GHOST_OR_DRAFT:
    case STCC_PICK_HANDICAP:
        break;
    }
}

static void trial_back(StccOptionRow row) {
    switch (row) {
    case STCC_PICK_CAR:
        stcc_set_presentation(false);
        stcc_selection.step = STCC_SELECT_RETURN;
        stcc_trigger_sound(98);
        stcc_reset_sounds();
        break;
    case STCC_USE_SETUP:
        stcc_selection.rows[0] = STCC_PICK_CAR;
        break;
    case STCC_PICK_SETUP:
        stcc_selection.rows[0] = STCC_USE_SETUP;
        break;
    case STCC_PICK_GEARBOX:
        if (!stcc_selection.garage[0].count)
            stcc_selection.rows[0] = STCC_PICK_CAR;
        else
            stcc_selection.rows[0] =
                stcc_selection.saved_choice[0] ? STCC_PICK_SETUP : STCC_USE_SETUP;
        break;
    case STCC_PICK_COURSE:
        if (stcc_selection.special[0] && stcc_selection.alternate[0])
            stcc_selection.rows[0] = STCC_PICK_CAR;
        else
            stcc_selection.rows[0] =
                stcc_selection.saved_choice[0] ? STCC_PICK_SETUP : STCC_PICK_GEARBOX;
        break;
    case STCC_PICK_VARIANT:
    case STCC_PICK_GHOST_OR_DRAFT:
    case STCC_PICK_HANDICAP:
        break;
    }
}

static void trial_confirm(void) {
    StccOptionRow row = stcc_selection.rows[0];
    uint16_t keys = repeat.keys[0];
    StccPlayerSelection *selection = &stcc_session.selection[0];
    if (row == STCC_PICK_CAR)
        choose_livery(0, true);

    if (keys & STCC_MENU_CONFIRM) {
        trial.variant = stcc_selection.alternate[0];
        trial.remembered_car = selection->vehicle + 1;
        stcc_trigger_sound(99);
        if (row < STCC_PICK_COURSE) {
            confirm_vehicle(0);
        } else {
            stcc_selection.ticks = 10;
            stcc_selection.step = STCC_SELECT_CONFIRM;
        }
    } else if (keys & STCC_MENU_CANCEL) {
        trial_back(row);
    } else if (keys & STCC_MENU_DOWN) {
        if (row == STCC_PICK_COURSE || (row == STCC_PICK_VARIANT && trial_ghost_available())) {
            stcc_trigger_sound(97);
            ++stcc_selection.rows[0];
        }
    } else if ((keys & STCC_MENU_UP) && row > STCC_PICK_COURSE) {
        stcc_trigger_sound(97);
        --stcc_selection.rows[0];
    }
}

void stcc_update_paired_results(void) {
    switch (stcc_run.result_sequence) {
    case STCC_PAIR_RESULT_RESET:
        stcc_result_ui.record_variant = stcc_session.race_modifier != 0;
        stcc_run.result_sequence_status = STCC_RESULT_IDLE;
        stcc_run.result_sequence = STCC_PAIR_RESULT_START;
        break;
    case STCC_PAIR_RESULT_START:
        stcc_session.result_phase = STCC_PAIR_RANKING_BEGIN;
        stcc_session.result_status = STCC_RESULT_IDLE;
        stcc_run.result_sequence = STCC_PAIR_RESULT_SHOW;
        break;
    case STCC_PAIR_RESULT_SHOW:
        sample_selection_input(stcc_session.result_phase == STCC_PAIR_RANKING_BEGIN);
        if (stcc_session.result_phase == STCC_PAIR_RANKING_BEGIN) {
            stcc_reset_sounds();
            stcc_load_paired_results();
            stcc_draw_paired_results();
            stcc_set_presentation(true);
            stcc_session.result_phase = STCC_PAIR_RANKING_ACTIVE;
        } else {
            stcc_draw_paired_results();
            if (STCC_MENU_CONFIRM & repeat.keys[0]) {
                stcc_set_presentation(false);
                stcc_session.result_status = STCC_RESULT_COMPLETE;
                stcc_run.result_sequence = STCC_PAIR_RESULT_FINISHED;
            }
        }
        break;
    case STCC_PAIR_RESULT_FINISHED:
        stcc_run.result_sequence_status = STCC_RESULT_COMPLETE;
        break;
    default:
        stcc_run.result_sequence = STCC_PAIR_RESULT_RESET;
        break;
    }
}

static bool course_unlocked(unsigned course) {
    if (course == 4)
        return stcc_progression.pc_progress > 0;
    if (course == 3)
        return stcc_progression.course_unlock[STCC_SIDE_ARCADE] == 1 ||
               stcc_progression.course_unlock[STCC_SIDE_PC] == 1;
    return course < 3;
}

static void choose_course(uint8_t *course, int direction) {
    if (!direction)
        return;

    stcc_trigger_sound(97);
    int index = *course;
    for (unsigned attempt = 0; attempt < 5; ++attempt) {
        index += direction;
        if (index < 0)
            index = 4;
        else if (index > 4)
            index = 0;
        if (course_unlocked(index)) {
            *course = (uint8_t)index;
            return;
        }
    }
    stcc_fatal("No selectable course");
}

static bool adjust_option(uint8_t *value, int step, int minimum, int maximum) {
    int current = stcc_i8(*value);
    if (!step || (step < 0 && current <= minimum) || (step > 0 && current >= maximum))
        return false;
    stcc_trigger_sound(97);
    *value = (uint8_t)(current + step);
    return true;
}

static void edit_option(unsigned player, bool time_trial) {
    uint16_t keys = repeat.keys[player];
    int direction = keys & STCC_MENU_LEFT ? -1 : keys & STCC_MENU_RIGHT ? 1 : 0;
    StccPlayerSelection *selection = &stcc_session.selection[player];
    CarChoice *choice = &choices[player];

    switch (stcc_selection.rows[player]) {
    case STCC_PICK_CAR:
        stcc_session.saved_selection[player] = UINT8_MAX;
        stcc_selection.setup_prompt[player] = STCC_SETUP_HIDDEN;
        if (direction && !choice->repeat_ticks && !stcc_selection.special[player]) {
            selection->vehicle = (selection->vehicle - direction) & 3u;
            /* The old selector stepped a 90-degree turn by 8 degrees per
             * update. The flat car badges only use the 12-tick input delay. */
            choice->repeat_ticks = 12;
            stcc_send_sound(61);
        }
        break;
    case STCC_USE_SETUP:
        stcc_selection.setup_prompt[player] = STCC_SETUP_OFFER;
        stcc_session.saved_selection[player] = UINT8_MAX;
        if (direction)
            stcc_selection.saved_choice[player] = direction > 0;
        if (stcc_selection.saved_choice[player] != stcc_selection.previous_saved_choice[player])
            stcc_trigger_sound(97);
        stcc_selection.previous_saved_choice[player] = stcc_selection.saved_choice[player];
        break;
    case STCC_PICK_SETUP:
        stcc_selection.setup_prompt[player] = STCC_SETUP_CHOOSE;
        if (direction && stcc_selection.garage[player].count > 1)
            stcc_trigger_sound(97);
        stcc_select_saved_setup(player, direction);
        choice->transmission = selection->transmission;
        break;
    case STCC_PICK_GEARBOX:
        if (direction)
            selection->transmission = direction > 0;
        if (selection->transmission != choice->transmission)
            stcc_send_sound(60);
        choice->transmission = selection->transmission;
        break;
    case STCC_PICK_COURSE:
        if (!player)
            choose_course(time_trial ? &stcc_options.trial_course : &stcc_options.course,
                          direction);
        break;
    case STCC_PICK_VARIANT:
        adjust_option(time_trial ? &stcc_options.trial_variant : &stcc_options.course_variant,
                      direction,
                      0,
                      1);
        break;
    case STCC_PICK_GHOST_OR_DRAFT:
        if (time_trial) {
            if (adjust_option(&stcc_options.ghost, -direction, 0, 1))
                stcc_options.ghost_preference -= direction;
        } else {
            adjust_option(&stcc_options.drafting, -direction, 0, 1);
        }
        break;
    case STCC_PICK_HANDICAP:
        adjust_option(&stcc_options.handicap, direction, -30, 30);
        break;
    }
}

static void paired_initialize(void) {
    reset_options();
    paired.rival_available = stcc_progression.pc_progress > 1;
    paired.can_go_back = !(stcc_player_inputs[1].unavailable && paired.rival_available);
    stcc_selection.pair_mode = paired.can_go_back ? STCC_PAIR_STACKED : STCC_PAIR_RIVAL;
}

static void paired_highlight(void) {
    static const uint8_t labels[2][3][2] = {{{38, 39}, {40, 41}, {36, 37}},
                                            {{32, 33}, {34, 35}, {30, 31}}};
    int rows = paired.rival_available ? 3 : 2;
    for (int row = 0; row < rows; ++row) {
        bool selected = stcc_selection.pair_mode == (unsigned)row;
        stcc_queue_image(57, 0, 18);
        stcc_queue_image(labels[!stcc_japanese][row][!selected], 52, row * 120 + 104);
    }
}

static void draw_options(bool time_trial) {
    stcc_draw_choice_sheet(time_trial);
    for (unsigned i = 0; i < (time_trial ? 1u : 2u); ++i)
        if (choices[i].repeat_ticks)
            --choices[i].repeat_ticks;
}

/* Rival mode has a single local entrant. Two-player mode waits for both
 * drivers to finish choosing their car before advancing. */
static void paired_confirm(void) {
    unsigned count = stcc_selection.pair_mode == STCC_PAIR_RIVAL ? 1 : 2;
    for (unsigned i = 0; i < count; ++i) {
        StccOptionRow row = stcc_selection.rows[i];
        uint16_t keys = repeat.keys[i];
        if (row == STCC_PICK_CAR)
            choose_livery(i, false);

        if (keys & STCC_MENU_CONFIRM) {
            if (row < STCC_PICK_COURSE) {
                stcc_trigger_sound(99);
                confirm_vehicle(i);
            } else if (stcc_selection.rows[0] >= STCC_PICK_COURSE &&
                       (stcc_selection.rows[1] >= STCC_PICK_COURSE ||
                        stcc_options.game_mode == STCC_MODE_RIVAL)) {
                stcc_trigger_sound(99);
                stcc_selection.ticks = 10;
                stcc_selection.step = STCC_SELECT_CONFIRM;
            }
        } else if (keys & STCC_MENU_CANCEL) {
            stcc_trigger_sound(98);
            stcc_selection.step = STCC_SELECT_BEGIN;
            stcc_reset_sounds();
        } else if (keys & STCC_MENU_DOWN) {
            if (i == 0 && row >= STCC_PICK_COURSE && row < STCC_PICK_HANDICAP) {
                stcc_trigger_sound(97);
                ++stcc_selection.rows[0];
            }
        } else if ((keys & STCC_MENU_UP) && row > STCC_PICK_COURSE) {
            stcc_trigger_sound(97);
            --stcc_selection.rows[i];
        }
    }
}

static void paired_mode_choice(void) {
    uint16_t keys = stcc_player_inputs[0].pressed;
    if (keys & STCC_MENU_UP) {
        if (paired.can_go_back && stcc_selection.pair_mode != STCC_PAIR_STACKED) {
            --stcc_selection.pair_mode;
            stcc_trigger_sound(0x79);
        }
    } else if (keys & STCC_MENU_DOWN) {
        StccPairMode last = paired.rival_available ? STCC_PAIR_RIVAL : STCC_PAIR_DIAGONAL;
        if (stcc_selection.pair_mode < last) {
            ++stcc_selection.pair_mode;
            stcc_trigger_sound(0x79);
        }
    } else if (STCC_MENU_CONFIRM & keys) {
        if (stcc_selection.pair_mode == STCC_PAIR_RIVAL) {
            if (!stcc_import_rival())
                return;
            stcc_options.game_mode = STCC_MODE_RIVAL;
        } else
            stcc_options.game_mode = STCC_MODE_PAIRED;
        stcc_trigger_sound(0x64);
        stcc_wait_menu_ticks(0x28);
        stcc_set_presentation(false);
        stcc_selection.step = STCC_SELECT_LOAD_TRANSITION;
    } else if (STCC_MENU_CANCEL & keys) {
        stcc_trigger_sound(0x62);
        stcc_set_presentation(false);
        stcc_session.return_to_menu = true;
        stcc_session.phase = STCC_SESSION_BEGIN;
        stcc_session.scene = STCC_SCENE_TITLE;
    }
    if (stcc_selection.step == STCC_SELECT_PAIR_MODE && stcc_session.scene == STCC_SCENE_RACE) {
        paired_highlight();
        return;
    }
    stcc_release_paired_modes();
}

static void update_options(bool time_trial) {
    edit_option(0, time_trial);
    if (time_trial)
        trial_ghost_choice();
    else
        edit_option(1, false);

    draw_options(time_trial);
    if (time_trial) {
        trial_confirm();
        if (stcc_selection.step == STCC_SELECT_CONFIRM)
            stcc_release_paired_choices();
    } else {
        paired_confirm();
        if (stcc_selection.step != STCC_SELECT_OPTIONS)
            stcc_release_paired_choices();
    }
}

static void start_choice_transition(void) {
    stcc_load_selection_transition();
    stcc_start_checker_wipe();
    stcc_send_sound(77);
    stcc_set_presentation(true);
    stcc_selection.step = STCC_SELECT_COVER;
}

static void show_choices(bool time_trial) {
    StccPlayerSelection *first = &stcc_session.selection[0];
    StccPlayerSelection *second = &stcc_session.selection[1];
    first->transmission = 0;
    first->course = UINT32_MAX;
    unsigned remembered = time_trial ? trial.remembered_car : stcc_options.preferred_car;
    first->vehicle = (remembered ? remembered - 1 : stcc_run.update_count >> 1) & 3;

    if (time_trial) {
        if (remembered)
            stcc_selection.alternate[0] = trial.variant;
        stcc_load_paired_choices();
    } else {
        second->transmission = 0;
        second->vehicle = first->vehicle;
        if (stcc_selection.pair_mode == STCC_PAIR_RIVAL) {
            stcc_selection.special[1] = true;
            stcc_selection.alternate[1] = true;
        }
    }

    stcc_draw_choice_sheet(time_trial);
    stcc_reset_sounds();
    stcc_trigger_sound(0x2d);
    stcc_reset_preview_car();
    stcc_reset_panel_animation();
    stcc_selection.step = STCC_SELECT_REVEAL;
}

static void accept_choices(bool time_trial) {
    StccPlayerSelection *first = &stcc_session.selection[0];
    StccPlayerSelection *second = &stcc_session.selection[1];
    first->course_layout = time_trial ? stcc_options.trial_variant : stcc_options.course_variant;
    first->course = stcc_extend8(time_trial ? stcc_options.trial_course : stcc_options.course);
    second->course_layout = first->course_layout;
    second->course = first->course;
    stcc_set_presentation(false);
    first->vehicle = stcc_selected_model(0, false);

    if (!time_trial) {
        first->course_option = second->course_option = stcc_options.drafting;
        second->vehicle = stcc_selected_model(1, false);
        int handicap = stcc_i8(stcc_options.handicap);
        first->handicap_side = handicap < 0;
        second->handicap_side = handicap >= 0;
        first->handicap = handicap < 0 ? -handicap : 0;
        second->handicap = handicap < 0 ? 0 : handicap;
    }
    stcc_selection.step = STCC_SELECT_FINISHED;
}

/* Both selectors use the same cover, reveal and ten-tick confirmation.
 * Paired play also chooses a screen layout and spends one extra update
 * loading the choice sheet before it initializes both cars. */
void stcc_update_race_choices(bool time_trial) {
    sample_selection_input(stcc_selection.step == STCC_SELECT_BEGIN);
    switch (stcc_selection.step) {
    case STCC_SELECT_BEGIN:
        if (time_trial) {
            stcc_session.race_layout = STCC_RACE_LAYOUT_TRIAL;
            trial_initialize();
            stcc_set_presentation(false);
            start_choice_transition();
        } else {
            stcc_session.race_layout = STCC_RACE_LAYOUT_STANDARD;
            paired_initialize();
            stcc_load_paired_modes();
            paired_highlight();
            stcc_set_presentation(true);
            stcc_selection.step = STCC_SELECT_PAIR_MODE;
        }
        break;

    case STCC_SELECT_PAIR_MODE:
        paired_mode_choice();
        break;

    case STCC_SELECT_LOAD_TRANSITION:
        stcc_selection.allow_special =
            stcc_options.game_mode == STCC_MODE_RIVAL && stcc_progression.pc_progress > 1;
        stcc_selection.special[0] = stcc_selection.special[1] = false;
        start_choice_transition();
        break;

    case STCC_SELECT_COVER:
        if (stcc_update_checker_wipe(108) == STCC_WIPE_REVEALING)
            stcc_selection.step = time_trial ? STCC_SELECT_LOAD : STCC_SELECT_LOAD_CHOICES;
        break;

    case STCC_SELECT_LOAD_CHOICES:
        stcc_load_paired_choices();
        stcc_set_presentation(false);
        stcc_selection.step = STCC_SELECT_LOAD;
        break;

    case STCC_SELECT_LOAD:
        if (time_trial)
            stcc_set_presentation(false);
        show_choices(time_trial);
        break;

    case STCC_SELECT_REVEAL:
        stcc_set_presentation(true);
        draw_options(time_trial);
        if (stcc_update_checker_wipe(108) == STCC_WIPE_FINISHED)
            stcc_selection.step = STCC_SELECT_OPTIONS;
        break;

    case STCC_SELECT_OPTIONS:
        update_options(time_trial);
        break;

    case STCC_SELECT_CONFIRM:
        if (--stcc_selection.ticks < 0)
            accept_choices(time_trial);
        break;

    case STCC_SELECT_RETURN:
        stcc_session.return_to_menu = true;
        stcc_session.phase = STCC_SESSION_BEGIN;
        stcc_session.scene = STCC_SCENE_TITLE;
        break;

    default:
        stcc_fatal("Invalid race choice step");
    }
}
