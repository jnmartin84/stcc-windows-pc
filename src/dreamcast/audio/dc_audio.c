/* Native Dreamcast sound-effect owner.
 *
 * Uploaded PCM is staged only until KallistiOS has copied it into AICA sound
 * RAM.  Effects which fit one AICA voice are converted to Yamaha ADPCM during
 * that upload.  The three longer effects remain PCM and are divided across
 * adjacent AICA voices.  Every effect remains resident in sound RAM; the SH-4
 * heap retains neither PCM nor a reload cache.
 */
#include "platform/effects_audio.h"

#include <kos.h>
#include <arch/timer.h>
#include <dc/sound/aica_comm.h>
#include <dc/sound/sfxmgr.h>
#include <dc/sound/sound.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    MAX_AICA_FRAMES = 65534,
    MAX_PIECES = 4,
    PIECE_LEAD_MS = 12,
};

struct StccVoice {
    StccPcmFormat format;
    uint32_t frames;
    uint32_t frequency;
    int32_t volume;
    int gain;
    sfxhnd_t piece[MAX_PIECES];
    uint32_t piece_frames[MAX_PIECES];
    unsigned piece_count;
    unsigned next_piece;
    int channel[2];
    uint8_t channel_reserved[2];
    unsigned channel_piece[2];
    uint64_t channel_end[2];
    unsigned next_channel;
    uint64_t clock_ms;
    uint64_t cursor_frames;
    uint32_t clock_remainder;
    bool playing, looping;
    struct StccVoice *next;
};

static StccVoice *active;

static int aica_volume(int32_t volume) {
    if (volume <= -10000)
        return 0;
    float gain = __builtin_powf(10.0f, (float)volume / 2000.0f);
    return gain >= 1.0f ? 255 : (int)(gain * 255.0f + 0.5f);
}

static void stop_channels(StccVoice *voice) {
    unsigned index;

    for (index = 0; index < 2; ++index) {
        if (voice->channel[index] < 0)
            continue;
        snd_sfx_stop(voice->channel[index]);
        if (voice->channel_reserved[index])
            snd_sfx_chn_free(voice->channel[index]);
        if (voice->format.channels == 2) {
            snd_sfx_stop(voice->channel[index] + 1);
            if (voice->channel_reserved[index])
                snd_sfx_chn_free(voice->channel[index] + 1);
        }
        voice->channel[index] = -1;
        voice->channel_reserved[index] = 0;
        voice->channel_piece[index] = 0;
        voice->channel_end[index] = 0;
    }
}

static void unload_voice(StccVoice *voice) {
    unsigned index;

    stop_channels(voice);
    for (index = 0; index < voice->piece_count; ++index) {
        if (voice->piece[index] != SFXHND_INVALID)
            snd_sfx_unload(voice->piece[index]);
        voice->piece[index] = SFXHND_INVALID;
        voice->piece_frames[index] = 0;
    }
    voice->piece_count = 0;
}

static int16_t
pcm_sample(const StccVoice *voice, const uint8_t *pcm, uint32_t frame, unsigned channel) {
    uint32_t sample = frame * voice->format.channels + channel;

    if (voice->format.bits == 8)
        return (int16_t)(((int)pcm[sample] - 128) << 8);
    sample *= 2;
    return (int16_t)((uint16_t)pcm[sample] | ((uint16_t)pcm[sample + 1] << 8));
}

static uint8_t adpcm_code(int16_t sample, int *history, int *step_size) {
    static const int scale[8] = {230, 230, 230, 230, 307, 409, 512, 614};
    int delta = ((int)sample & -8) - *history;
    unsigned magnitude = (unsigned)(delta < 0 ? -delta : delta) * 4u / (unsigned)*step_size;
    uint8_t code;
    int difference;

    if (magnitude > 7)
        magnitude = 7;
    code = (uint8_t)magnitude;
    if (delta < 0)
        code |= 8;
    difference = ((1 + ((int)magnitude << 1)) * *step_size) >> 3;
    if (difference > 32767)
        difference = 32767;
    *history += delta < 0 ? -difference : difference;
    if (*history < -32768)
        *history = -32768;
    else if (*history > 32767)
        *history = 32767;
    *step_size = scale[magnitude] * *step_size >> 8;
    if (*step_size < 127)
        *step_size = 127;
    else if (*step_size > 24576)
        *step_size = 24576;
    return code;
}

static void encode_adpcm_channel(const StccVoice *voice,
                                 const uint8_t *pcm,
                                 uint32_t frames,
                                 unsigned channel,
                                 uint8_t *output) {
    int history = 0;
    int step_size = 127;
    uint32_t frame;

    memset(output, 0, (frames + 1u) / 2u);
    for (frame = 0; frame < frames; ++frame) {
        uint8_t code = adpcm_code(pcm_sample(voice, pcm, frame, channel), &history, &step_size);

        if (frame & 1u)
            output[frame >> 1] |= code;
        else
            output[frame >> 1] = (uint8_t)(code << 4);
    }
}

static sfxhnd_t load_piece(StccVoice *voice, const uint8_t *pcm, uint32_t frames) {
    const int adpcm = voice->frames <= MAX_AICA_FRAMES;
    const unsigned channels = voice->format.channels;
    const unsigned sample_bytes = voice->format.bits / 8u;
    uint8_t *converted = NULL;
    const uint8_t *samples = pcm;
    size_t bytes;
    sfxhnd_t handle;
    unsigned channel;
    uint32_t frame;

    if (adpcm) {
        size_t per_channel = (frames + 1u) / 2u;

        bytes = per_channel * channels;
        converted = malloc(bytes);
        if (!converted)
            return SFXHND_INVALID;
        for (channel = 0; channel < channels; ++channel)
            encode_adpcm_channel(
                voice, pcm, frames, channel, converted + (size_t)channel * per_channel);
        samples = converted;
    } else if (channels > 1 || voice->format.bits == 8) {
        bytes = (size_t)frames * channels * sample_bytes;
        converted = malloc(bytes);
        if (!converted)
            return SFXHND_INVALID;
        for (channel = 0; channel < channels; ++channel)
            for (frame = 0; frame < frames; ++frame) {
                size_t source = ((size_t)frame * channels + channel) * sample_bytes;
                size_t destination = ((size_t)channel * frames + frame) * sample_bytes;

                if (sample_bytes == 1)
                    converted[destination] = pcm[source] ^ 0x80;
                else
                    memcpy(converted + destination, pcm + source, sample_bytes);
            }
        samples = converted;
    } else {
        bytes = (size_t)frames * sample_bytes;
    }
    handle = snd_sfx_load_raw_buf(
        (char *)samples, bytes, voice->format.rate, adpcm ? 4 : voice->format.bits, channels);
    free(converted);
    return handle;
}

/* Decode no more than one AICA piece at a time. Its sample data lives
 * in sound RAM as soon as snd_sfx_load_raw_buf returns. */
StccVoice *stcc_voice_load(FILE *file, StccPcmFormat format, uint32_t frames) {
    if (!frames || frames > MAX_AICA_FRAMES * MAX_PIECES)
        return NULL;

    StccVoice *voice = calloc(1, sizeof *voice);
    if (!voice)
        return NULL;

    voice->format = format;
    voice->frames = frames;
    voice->frequency = format.rate;
    voice->gain = 255;
    voice->channel[0] = voice->channel[1] = -1;

    unsigned align = format.channels * (format.bits / 8u);
    uint32_t capacity = frames > MAX_AICA_FRAMES ? MAX_AICA_FRAMES : frames;
    uint8_t *pcm = malloc(capacity * align);
    if (!pcm) {
        free(voice);
        return NULL;
    }

    while (frames) {
        unsigned piece = voice->piece_count;
        uint32_t count = frames > capacity ? capacity : frames;
        if (fread(pcm, align, count, file) != count)
            goto failed;

        voice->piece[piece] = load_piece(voice, pcm, count);
        if (voice->piece[piece] == SFXHND_INVALID)
            goto failed;

        voice->piece_frames[piece] = count;
        ++voice->piece_count;
        frames -= count;
    }
    free(pcm);
    return voice;

failed:
    free(pcm);
    unload_voice(voice);
    free(voice);
    return NULL;
}

static int start_piece(StccVoice *voice, unsigned piece) {
    sfx_play_data_t data = {0};
    int channel = -1;
    int right_channel = -1;
    int reserved = voice->looping;

    /* Looping engine, exhaust and tire voices need stable channels because
     * their volume, pan and frequency are updated throughout a race. Reserve
     * those channels explicitly. One-shot effects use KOS's rotating direct
     * submission path; reserving every transient until KEYONB cleared could
     * strand all 64 AICA voices over a long race. */
    if (reserved) {
        channel = snd_sfx_chn_alloc();
        if (channel < 0)
            return 0;
        if (voice->format.channels == 2) {
            right_channel = snd_sfx_chn_alloc();
            if (right_channel != channel + 1) {
                if (right_channel >= 0)
                    snd_sfx_chn_free(right_channel);
                snd_sfx_chn_free(channel);
                return 0;
            }
        }
    }
    data.chn = channel;
    data.idx = voice->piece[piece];
    data.vol = voice->gain;
    data.pan = 128;
    data.loop = voice->looping && voice->piece_count == 1;
    data.freq = (int)voice->frequency;
    channel = snd_sfx_play_ex(&data);
    if (channel < 0) {
        if (reserved) {
            snd_sfx_chn_free(data.chn);
            if (right_channel >= 0)
                snd_sfx_chn_free(right_channel);
        }
        return 0;
    }
    voice->channel[voice->next_channel] = channel;
    voice->channel_reserved[voice->next_channel] = (uint8_t)reserved;
    voice->channel_piece[voice->next_channel] = piece;
    voice->channel_end[voice->next_channel] = voice->cursor_frames + voice->piece_frames[piece];
    voice->next_channel ^= 1u;
    return 1;
}

static uint64_t advance_voice(StccVoice *voice, uint64_t now) {
    uint64_t scaled;

    scaled = (now - voice->clock_ms) * voice->frequency + voice->clock_remainder;
    voice->cursor_frames += scaled / 1000u;
    voice->clock_remainder = (uint32_t)(scaled % 1000u);
    voice->clock_ms = now;
    return voice->cursor_frames;
}

static void release_finished_channels(StccVoice *voice) {
    unsigned index;

    if (voice->looping && voice->piece_count == 1)
        return;
    for (index = 0; index < 2; ++index) {
        if (voice->channel[index] < 0 || voice->cursor_frames < voice->channel_end[index])
            continue;
        /* Direct one-shots own no allocator reservation. Reserved looping
         * pieces retain theirs until the hardware has actually keyed off. */
        if (voice->channel_reserved[index]) {
            if (snd_is_playing((unsigned)voice->channel[index]) ||
                (voice->format.channels == 2 &&
                 snd_is_playing((unsigned)(voice->channel[index] + 1))))
                continue;
            snd_sfx_chn_free(voice->channel[index]);
            if (voice->format.channels == 2)
                snd_sfx_chn_free(voice->channel[index] + 1);
        }
        voice->channel[index] = -1;
        voice->channel_reserved[index] = 0;
        voice->channel_piece[index] = 0;
        voice->channel_end[index] = 0;
    }
}

static void update_channel(StccVoice *voice, uint32_t update) {
    unsigned channel_index;

    if (!voice->playing)
        return;
    for (channel_index = 0; channel_index < 2; ++channel_index) {
        int channel = voice->channel[channel_index];
        unsigned piece_index = voice->channel_piece[channel_index];
        unsigned stereo_channel;

        if (channel < 0 || piece_index >= voice->piece_count)
            continue;
        for (stereo_channel = 0; stereo_channel < voice->format.channels; ++stereo_channel) {
            AICA_CMDSTR_CHANNEL(packet, command, parameters);

            command->cmd = AICA_CMD_CHAN;
            command->timestamp = 0;
            command->size = AICA_CMDSTR_CHANNEL_SIZE;
            command->cmd_id = (uint32_t)channel + stereo_channel;
            parameters->cmd = AICA_CH_CMD_UPDATE | update;
            parameters->freq = voice->frequency;
            parameters->vol = (uint32_t)voice->gain;
            parameters->pan = voice->format.channels == 2 ? (stereo_channel ? 255 : 0) : 128;
            snd_sh4_to_aica(packet, command->size);
        }
    }
}

static void unlink_voice(StccVoice *voice) {
    StccVoice **link = &active;
    while (*link != voice)
        link = &(*link)->next;

    *link = voice->next;
    voice->next = NULL;
    voice->playing = false;
}

void stcc_voice_stop(StccVoice *voice) {
    if (voice && voice->playing) {
        stop_channels(voice);
        unlink_voice(voice);
    }
}

void stcc_voice_free(StccVoice *voice) {
    if (voice->playing)
        unlink_voice(voice);
    unload_voice(voice);
    free(voice);
}

void stcc_voice_play(StccVoice *voice, bool loop) {
    if (!voice)
        return;
    stcc_voice_stop(voice);

    voice->looping = loop;
    voice->clock_ms = timer_ms_gettime64();
    voice->cursor_frames = 0;
    voice->clock_remainder = 0;
    if (!start_piece(voice, 0))
        return; /* Temporary channel exhaustion drops this effect. */

    voice->next_piece = 1;
    voice->playing = true;
    voice->next = active;
    active = voice;
}

void stcc_voice_volume(StccVoice *voice, int32_t level) {
    if (!voice || level < -10000 || level > 0 || level == voice->volume)
        return;

    voice->volume = level;
    int gain = aica_volume(level);
    if (voice->gain != gain) {
        voice->gain = gain;
        update_channel(voice, AICA_CH_UPDATE_SET_VOL);
    }
}

int32_t stcc_voice_level(const StccVoice *voice) {
    return voice->volume;
}

void stcc_voice_frequency(StccVoice *voice, uint32_t hz) {
    if (!voice || (hz && (hz < 100 || hz > 100000)))
        return;

    uint32_t rate = hz ? hz : voice->format.rate;
    if (rate == voice->frequency)
        return;

    if (voice->playing)
        advance_voice(voice, timer_ms_gettime64());
    voice->frequency = rate;
    update_channel(voice, AICA_CH_UPDATE_SET_FREQ);
}

static bool poll_voice(StccVoice *voice, uint64_t now) {
    /* The AICA itself repeats a single-piece loop. */
    if (voice->looping && voice->piece_count == 1)
        return true;

    uint64_t elapsed = advance_voice(voice, now);
    release_finished_channels(voice);
    uint64_t boundary = 0;
    for (unsigned i = 0; i < voice->next_piece; ++i)
        boundary += voice->piece_frames[i];

    uint32_t lead = voice->frequency * PIECE_LEAD_MS / 1000u;
    while (voice->next_piece < voice->piece_count && elapsed + lead >= boundary) {
        if (!start_piece(voice, voice->next_piece)) {
            stop_channels(voice);
            return false;
        }
        boundary += voice->piece_frames[voice->next_piece++];
    }

    if (elapsed < voice->frames)
        return true;

    if (!voice->looping)
        return false;

    stop_channels(voice);
    voice->cursor_frames %= voice->frames;
    voice->clock_ms = now;
    if (!start_piece(voice, 0))
        return false;
    voice->next_piece = 1;
    return true;
}

void stcc_dc_poll_voices(void) {
    uint64_t now = timer_ms_gettime64();
    StccVoice **link = &active;
    while (*link) {
        StccVoice *voice = *link;
        if (poll_voice(voice, now)) {
            link = &voice->next;
        } else {
            *link = voice->next;
            voice->next = NULL;
            voice->playing = false;
        }
    }
}
