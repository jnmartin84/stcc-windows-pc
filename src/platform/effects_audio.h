#ifndef STCC_EFFECTS_AUDIO_H
#define STCC_EFFECTS_AUDIO_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

typedef struct StccVoice StccVoice;

typedef struct StccPcmFormat {
    uint32_t rate;
    uint16_t channels, bits;
} StccPcmFormat;

/* The caller positions the stream at the first sample and retains the file.
 * Empty slots are silent. Play always starts from the first sample. */
StccVoice *stcc_voice_load(FILE *pcm, StccPcmFormat format, uint32_t frames);
void stcc_voice_free(StccVoice *voice);
void stcc_voice_play(StccVoice *voice, bool loop);
void stcc_voice_stop(StccVoice *voice);
void stcc_voice_frequency(StccVoice *voice, uint32_t hz);
void stcc_voice_volume(StccVoice *voice, int32_t hundredths_db);
int32_t stcc_voice_level(const StccVoice *voice);

#ifdef STCC_DREAMCAST
void stcc_dc_poll_voices(void);
#else
void stcc_sdl_effects_audible(bool audible);
void stcc_sdl_effects_close(void);
#endif

#endif
