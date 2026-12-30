#ifndef STCC_GAME_TRACK_OBJECTS_H
#define STCC_GAME_TRACK_OBJECTS_H
#include <stdint.h>
#include "model_resource.h"

void stcc_spawn_course_objects(unsigned course);
void stcc_spawn_pylons(const uint8_t *records, unsigned count);
void stcc_clear_track_objects(void);
void stcc_release_track_objects(void);
void stcc_forget_object_model(const StccModelResource *model);

void stcc_draw_track_objects(void);
void stcc_update_track_objects(void);
unsigned stcc_objects_remaining(void);
uint32_t stcc_pylon_penalty(void);
#endif
