#ifndef STCC_GAME_SELECTION_ASSETS_H
#define STCC_GAME_SELECTION_ASSETS_H

#include <stdint.h>

void stcc_load_car_choices(void);
void stcc_load_name_entry(void);
void stcc_load_course_choices(void);
void stcc_release_selection(void);
void stcc_load_garage(void);
void stcc_release_garage(void);
void stcc_load_rankings(void);
void stcc_load_demo_rankings(void);
void stcc_load_paired_modes(void);
void stcc_release_paired_modes(void);
void stcc_load_paired_choices(void);
void stcc_load_selection_transition(void);
void stcc_release_paired_choices(void);
void stcc_load_trophy(unsigned slot);
void stcc_load_paired_results(void);

#endif
