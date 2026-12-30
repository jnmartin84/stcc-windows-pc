#ifndef STCC_GAME_NAME_DRAW_H
#define STCC_GAME_NAME_DRAW_H
#include <stdint.h>
#include <stdbool.h>

typedef enum StccCheckerWipe {
    STCC_WIPE_COVERING,
    STCC_WIPE_FINISHED,
    STCC_WIPE_REVEALING
} StccCheckerWipe;

void stcc_start_checker_wipe(void);
StccCheckerWipe stcc_update_checker_wipe(unsigned image);
void stcc_select_prompt(bool highlighted);
void stcc_reset_panel_animation(void);
void stcc_animate_panel(void);
void stcc_prepare_name_backdrop(uint32_t vehicle);
void stcc_draw_alphabet(void);
void stcc_draw_name_frame(void);
#endif
