#ifndef STCC_PLATFORM_MUSIC_H
#define STCC_PLATFORM_MUSIC_H
#include <stdbool.h>

enum { STCC_FIRST_AUDIO_TRACK = 2, STCC_LAST_AUDIO_TRACK = 19 };

/* The data track is never sent to either player. */
void stcc_music_start(unsigned track);
void stcc_music_halt(void);
void stcc_music_continue(void);
bool stcc_music_playing(void);
void stcc_music_close(void);

#ifdef STCC_DREAMCAST
void stcc_dc_music_open(void);
#else
const char *stcc_sdl_music_open(const char *cue, bool silent);
const char *stcc_sdl_music_error(void);
#endif
#endif
