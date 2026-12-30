#ifndef STCC_GAME_SOUND_BANK_H
#define STCC_GAME_SOUND_BANK_H

#include "platform/effects_audio.h"

StccVoice *stcc_sound_slot(unsigned index);
void stcc_load_sound(unsigned index, const char *filename);
void stcc_release_sounds(void);
void stcc_stop_all_sounds(void);

#endif
