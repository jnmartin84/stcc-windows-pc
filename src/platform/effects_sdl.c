/* SDL effect mixer. Voices retain the original linear interpolation, Q30
 * gain and final rounding. Only the callback and controls share active state. */
#include "effects_audio.h"
#include "game/game_error.h"
#include <SDL.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define OUTPUT_RATE 44100u
#define Q30 INT64_C(1073741824)

struct StccVoice {
    StccPcmFormat format;
    uint32_t frames, frequency;
    uint64_t phase;
    int32_t volume;
    int64_t gain;
    bool looping, playing;
    StccVoice *next;
    uint8_t pcm[];
};

static struct {
    SDL_AudioDeviceID device;
    StccVoice *active;
    bool audible;
    size_t pcm_bytes;
} mixer;

static int32_t sample_at(const StccVoice *voice, uint32_t frame, unsigned channel) {
    uint32_t index = frame * voice->format.channels;
    if (voice->format.channels == 2)
        index += channel;

    if (voice->format.bits == 8)
        return ((int32_t)voice->pcm[index] - 128) * 256;

    index *= 2;
    int32_t word = voice->pcm[index] | (voice->pcm[index + 1] << 8);
    return word < 32768 ? word : word - 65536;
}

static int32_t output_sample(int64_t q16) {
    int64_t value = q16 >= 0 ? (q16 + 32768) / 65536 : -((-q16 + 32768) / 65536);
    if (value > 32767)
        return 32767;
    if (value < -32768)
        return -32768;
    return (int32_t)value;
}

static void SDLCALL mix_effects(void *context, Uint8 *output, int bytes) {
    (void)context;
    if (bytes <= 0)
        return;
    memset(output, 0, (size_t)bytes);

    /* An inaudible effect still advances so restoring focus doesn't replay it. */
    for (int frame = 0; frame < bytes / 4 && mixer.active; ++frame) {
        int64_t mixed[2] = {0};
        StccVoice **link = &mixer.active;
        while (*link) {
            StccVoice *voice = *link;
            uint64_t end = (uint64_t)voice->frames * OUTPUT_RATE;
            if (mixer.audible && voice->gain) {
                uint32_t current = (uint32_t)(voice->phase / OUTPUT_RATE);
                uint32_t part = (uint32_t)(voice->phase % OUTPUT_RATE);
                uint32_t next = current + 1;
                if (next == voice->frames)
                    next = voice->looping ? 0 : current;

                for (unsigned channel = 0; channel < 2; ++channel) {
                    int64_t a = sample_at(voice, current, channel);
                    int64_t b = sample_at(voice, next, channel);
                    int64_t sample = (a * (OUTPUT_RATE - part) + b * part) * 65536 / OUTPUT_RATE;
                    mixed[channel] += sample * voice->gain / Q30;
                }
            }

            voice->phase += voice->frequency;
            if (voice->phase >= end) {
                if (!voice->looping) {
                    *link = voice->next;
                    voice->next = NULL;
                    voice->playing = false;
                    continue;
                }
                voice->phase %= end;
            }
            link = &voice->next;
        }

        for (unsigned channel = 0; channel < 2; ++channel) {
            uint16_t value = (uint16_t)output_sample(mixed[channel]);
            *output++ = (uint8_t)value;
            *output++ = (uint8_t)(value >> 8);
        }
    }
}

static void open_mixer(void) {
    SDL_AudioSpec request = {
        .freq = OUTPUT_RATE,
        .format = AUDIO_S16LSB,
        .channels = 2,
        .samples = 1024,
        .callback = mix_effects,
    };
    if (SDL_InitSubSystem(SDL_INIT_AUDIO))
        stcc_fatal(SDL_GetError());

    /* No format changes allowed. SDL converts the fixed mixer output as needed. */
    mixer.device = SDL_OpenAudioDevice(NULL, 0, &request, NULL, 0);
    if (!mixer.device) {
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        stcc_fatal(SDL_GetError());
    }
    SDL_PauseAudioDevice(mixer.device, 0);
}

void stcc_sdl_effects_close(void) {
    if (mixer.device) {
        SDL_CloseAudioDevice(mixer.device);
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    }
    memset(&mixer, 0, sizeof mixer);
}

void stcc_sdl_effects_audible(bool audible) {
    if (mixer.device)
        SDL_LockAudioDevice(mixer.device);
    mixer.audible = audible;
    if (mixer.device)
        SDL_UnlockAudioDevice(mixer.device);
}

StccVoice *stcc_voice_load(FILE *pcm, StccPcmFormat format, uint32_t frames) {
    size_t bytes = (size_t)frames * format.channels * (format.bits / 8u);
    if (bytes > 96u * 1024u * 1024u - mixer.pcm_bytes)
        return NULL;

    StccVoice *voice = malloc(sizeof *voice + bytes);
    if (!voice)
        return NULL;
    *voice = (StccVoice){.format = format, .frequency = format.rate, .frames = frames, .gain = Q30};
    if (fread(voice->pcm, 1, bytes, pcm) != bytes) {
        free(voice);
        return NULL;
    }

    mixer.pcm_bytes += bytes;
    return voice;
}

void stcc_voice_stop(StccVoice *voice) {
    if (!voice || !mixer.device)
        return;

    SDL_LockAudioDevice(mixer.device);
    if (voice->playing) {
        StccVoice **link = &mixer.active;
        while (*link != voice)
            link = &(*link)->next;
        *link = voice->next;
        voice->next = NULL;
        voice->playing = false;
    }
    SDL_UnlockAudioDevice(mixer.device);
}

void stcc_voice_free(StccVoice *voice) {
    stcc_voice_stop(voice);
    mixer.pcm_bytes -= (size_t)voice->frames * voice->format.channels * (voice->format.bits / 8u);
    free(voice);
}

void stcc_voice_play(StccVoice *voice, bool loop) {
    if (!voice)
        return;
    if (!mixer.device)
        open_mixer();

    SDL_LockAudioDevice(mixer.device);
    voice->phase = 0;
    voice->looping = loop;
    if (!voice->playing) {
        voice->next = mixer.active;
        mixer.active = voice;
        voice->playing = true;
    }
    SDL_UnlockAudioDevice(mixer.device);
}

void stcc_voice_frequency(StccVoice *voice, uint32_t hz) {
    if (!voice || (hz && (hz < 100 || hz > 100000)))
        return;

    if (mixer.device)
        SDL_LockAudioDevice(mixer.device);
    voice->frequency = hz ? hz : voice->format.rate;
    if (mixer.device)
        SDL_UnlockAudioDevice(mixer.device);
}

void stcc_voice_volume(StccVoice *voice, int32_t level) {
    if (!voice || level < -10000 || level > 0 || level == voice->volume)
        return;

    int64_t gain =
        level == -10000 ? 0 : (int64_t)llround(pow(10.0, (double)level / 2000.0) * (double)Q30);
    if (mixer.device)
        SDL_LockAudioDevice(mixer.device);
    voice->volume = level;
    voice->gain = gain;
    if (mixer.device)
        SDL_UnlockAudioDevice(mixer.device);
}

int32_t stcc_voice_level(const StccVoice *voice) {
    return voice->volume;
}
