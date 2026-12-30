#include "music.h"
#include <SDL.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <limits.h>

enum {
    SECTOR_BYTES = 2352,
    SAMPLES_PER_SECTOR = 588,
    PCM_WINDOW_BYTES = SECTOR_BYTES * 64
};

typedef struct CdTrack {
    uint64_t start;
    int audio;
} CdTrack;

typedef struct MusicStream {
    bool silent, playing, sdl_audio;
    SDL_mutex *mutex;
    SDL_cond *refill_condition;
    SDL_Thread *refill_thread;
    SDL_AudioDeviceID audio_device;
    char *bin_path;
    SDL_RWops *media;
    uint64_t sectors, position, end_position;
    uint64_t clock_position, clock_started, pcm_offset;
    uint8_t *pcm;
    size_t pcm_bytes, pcm_capacity;
    int closing;
    CdTrack tracks[99];
    uint32_t track_count;
    char error[192];
    SDL_atomic_t failed;
} MusicStream;

static MusicStream music;

static void fault(MusicStream *s, const char *message) {
    if (!s->error[0]) {
        snprintf(s->error, sizeof s->error, "%s", message);
        SDL_AtomicSet(&s->failed, 1);
    }
}

/* The refill worker publishes its first error. No per-key device polling. */
const char *stcc_sdl_music_error(void) {
    return SDL_AtomicGet(&music.failed) ? music.error : NULL;
}

static void update_clock(MusicStream *s) {
    if (!s->silent || !s->playing)
        return;

    uint64_t elapsed = SDL_GetTicks64() - s->clock_started;
    uint64_t remaining = s->end_position - s->clock_position;
    if (elapsed >= (remaining * 1000 + 44099) / 44100) {
        s->position = s->end_position;
        s->playing = false;
    } else {
        s->position = s->clock_position + elapsed * 44100 / 1000;
    }
}

static void SDLCALL render(void *context, Uint8 *output, int length) {
    MusicStream *s = (MusicStream *)context;
    uint64_t samples, offset;
    if (length <= 0)
        return;
    memset(output, 0, (size_t)length);
    SDL_LockMutex(s->mutex);
    if (s->playing && !s->error[0]) {
        samples = (uint64_t)length / 4;
        if (samples > s->end_position - s->position)
            samples = s->end_position - s->position;
        if (samples) {
            offset = s->position * 4 - s->pcm_offset;
            if (offset <= s->pcm_bytes) {
                uint64_t available = (s->pcm_bytes - offset) / 4;
                if (samples > available)
                    samples = available;
            } else
                samples = 0;
            if (samples) {
                memcpy(output, s->pcm + (size_t)offset, (size_t)samples * 4);
                s->position += samples;
            }
            if (s->refill_condition)
                SDL_CondSignal(s->refill_condition);
        }
        if (s->position == s->end_position) {
            s->playing = false;
        }
    }
    SDL_UnlockMutex(s->mutex);
}

static uint64_t file_position(const MusicStream *s) {
    return s->position * 4;
}

static size_t available_pcm(const MusicStream *s) {
    uint64_t position = file_position(s);
    if (position < s->pcm_offset || position - s->pcm_offset > s->pcm_bytes)
        return 0;
    return s->pcm_bytes - (size_t)(position - s->pcm_offset);
}

static int fill_pcm_window(MusicStream *s, uint64_t first) {
    const uint64_t end = s->end_position * 4;
    size_t bytes;
    if (first >= end) {
        s->pcm_offset = first;
        s->pcm_bytes = 0;
        return 1;
    }
    bytes = end - first > s->pcm_capacity ? s->pcm_capacity : (size_t)(end - first);
    if (SDL_RWseek(s->media, (Sint64)first, RW_SEEK_SET) != (Sint64)first ||
        SDL_RWread(s->media, s->pcm, 1, bytes) != bytes)
        return 0;
    s->pcm_offset = first;
    s->pcm_bytes = bytes;
    return 1;
}

static int SDLCALL refill_pcm(void *context) {
    MusicStream *s = (MusicStream *)context;
    SDL_LockMutex(s->mutex);
    while (!s->closing) {
        while (!s->closing &&
               (!s->playing || s->silent || s->position >= s->end_position ||
                available_pcm(s) > (s->pcm_bytes < s->pcm_capacity ? 0u : s->pcm_capacity / 2u)))
            SDL_CondWait(s->refill_condition, s->mutex);
        if (s->closing)
            break;
        if (!fill_pcm_window(s, file_position(s))) {
            fault(s, "CD read-ahead failed");
            s->playing = false;
        }
    }
    SDL_UnlockMutex(s->mutex);
    return 0;
}

static int ensure_pcm(MusicStream *s, uint64_t from, uint64_t to) {
    uint64_t first = from * SECTOR_BYTES;
    s->end_position = to * SAMPLES_PER_SECTOR;
    if (s->silent)
        return 1;
    if (s->pcm && first >= s->pcm_offset && first - s->pcm_offset < s->pcm_bytes)
        return 1;
    if (!s->media) {
        s->media = SDL_RWFromFile(s->bin_path, "rb");
        if (!s->media)
            return 0;
    }
    if (!s->pcm) {
        s->pcm = (uint8_t *)malloc(PCM_WINDOW_BYTES);
        if (!s->pcm)
            return 0;
        s->pcm_capacity = PCM_WINDOW_BYTES;
    }
    if (!fill_pcm_window(s, first))
        return 0;
    if (!s->refill_thread) {
        s->refill_thread = SDL_CreateThread(refill_pcm, "STCC CD read-ahead", s);
        if (!s->refill_thread)
            return 0;
    }
    return 1;
}

static int ensure_audio(MusicStream *s) {
    SDL_AudioSpec request, obtained;
    if (s->silent || s->audio_device)
        return 1;
    if (!s->pcm)
        return 0;
    if (!s->sdl_audio) {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO))
            return 0;
        s->sdl_audio = 1;
    }
    SDL_zero(request);
    SDL_zero(obtained);
    request.freq = 44100;
    request.format = AUDIO_S16LSB;
    request.channels = 2;
    request.samples = 1024;
    request.callback = render;
    request.userdata = s;
    s->audio_device = SDL_OpenAudioDevice(NULL, 0, &request, &obtained, 0);
    if (!s->audio_device)
        return 0;
    if (obtained.freq != request.freq || obtained.format != request.format ||
        obtained.channels != 2) {
        SDL_CloseAudioDevice(s->audio_device);
        s->audio_device = 0;
        return 0;
    }
    SDL_PauseAudioDevice(s->audio_device, 0);
    return 1;
}

static const char *spaces(const char *p) {
    while (isspace((unsigned char)*p))
        ++p;
    return p;
}

static int ending(const char *p) {
    return *spaces(p) == 0;
}

static int number(const char **cursor, uint32_t *value) {
    const char *p = *cursor;
    uint32_t v = 0;
    if (*p < '0' || *p > '9')
        return 0;
    do {
        unsigned digit = (unsigned)(*p - '0');
        if (v > (UINT32_MAX - digit) / 10)
            return 0;
        v = v * 10 + digit;
        ++p;
    } while (*p >= '0' && *p <= '9');
    *cursor = p;
    *value = v;
    return 1;
}

static char *media_path(const char *cue, const char *name) {
    size_t prefix = 0, n = strlen(name), i;
    char *result;
    if (name[0] != '/' && name[0] != '\\' && !(n > 1 && name[1] == ':'))
        for (i = 0; cue[i]; ++i)
            if (cue[i] == '/' || cue[i] == '\\')
                prefix = i + 1;
    if (prefix > SIZE_MAX - n - 1)
        return NULL;
    result = (char *)malloc(prefix + n + 1);
    if (result) {
        memcpy(result, cue, prefix);
        memcpy(result + prefix, name, n + 1);
    }
    return result;
}

static int parse_cue(MusicStream *s, const char *cue) {
    SDL_RWops *file;
    char *text, *line, *end, *filename = NULL;
    size_t bytes;
    int pending = 0, have_file = 0;
    uint32_t n, m, sec, f;
    file = SDL_RWFromFile(cue, "rb");
    if (!file) {
        fault(s, "Cannot open CD CUE");
        return 0;
    }
    text = (char *)SDL_LoadFile_RW(file, &bytes, 1);
    if (!text) {
        fault(s, "Cannot read CD CUE");
        return 0;
    }
    if (memchr(text, 0, bytes)) {
        fault(s, "Embedded NUL in CD CUE");
        SDL_free(text);
        return 0;
    }
    line = text;
    while (*line && !s->error[0]) {
        const char *p;
        end = strchr(line, '\n');
        if (end)
            *end = 0;
        p = spaces(line);
        if (!strncmp(p, "FILE", 4) && isspace((unsigned char)p[4])) {
            const char *start, *quote;
            p = spaces(p + 4);
            if (have_file || s->track_count || *p != '"') {
                fault(s, "Unsupported or malformed CD CUE FILE");
                break;
            }
            start = ++p;
            quote = strchr(start, '"');
            if (!quote || quote == start || !isspace((unsigned char)quote[1])) {
                fault(s, "Malformed CD CUE filename");
                break;
            }
            p = spaces(quote + 1);
            if (strncmp(p, "BINARY", 6) || !ending(p + 6)) {
                fault(s, "Unsupported CD CUE file encoding");
                break;
            }
            filename = (char *)malloc((size_t)(quote - start) + 1);
            if (!filename) {
                fault(s, "CD filename allocation failed");
                break;
            }
            memcpy(filename, start, (size_t)(quote - start));
            filename[quote - start] = 0;
            have_file = 1;
        } else if (!strncmp(p, "TRACK", 5) && isspace((unsigned char)p[5])) {
            p = spaces(p + 5);
            if (!number(&p, &n) || !isspace((unsigned char)*p) || !have_file || pending ||
                n != s->track_count + 1 || n > 99) {
                fault(s, "Invalid/nonsequential CD CUE track");
                break;
            }
            p = spaces(p);
            if (!strcmp(p, "AUDIO") || (!strncmp(p, "AUDIO", 5) && ending(p + 5)))
                s->tracks[s->track_count].audio = 1;
            else if (strncmp(p, "MODE2/2352", 10) || !ending(p + 10)) {
                fault(s, "Unsupported CD CUE track format");
                break;
            }
            ++s->track_count;
            pending = 1;
        } else if (!strncmp(p, "INDEX", 5) && isspace((unsigned char)p[5])) {
            p = spaces(p + 5);
            if (strncmp(p, "01", 2) || !isspace((unsigned char)p[2]) || !pending) {
                fault(s, "Invalid CD CUE index");
                break;
            }
            p = spaces(p + 2);
            if (!number(&p, &m) || *p++ != ':' || !number(&p, &sec) || *p++ != ':' ||
                !number(&p, &f) || !ending(p) || m > 255 || sec >= 60 || f >= 75) {
                fault(s, "Invalid CD CUE index time");
                break;
            }
            s->tracks[s->track_count - 1].start = (uint64_t)m * 4500 + sec * 75 + f;
            pending = 0;
            if (s->track_count > 1 &&
                s->tracks[s->track_count - 1].start <= s->tracks[s->track_count - 2].start) {
                fault(s, "Non-increasing CD CUE indices");
                break;
            }
        } else if (*p) {
            fault(s, "Unsupported CD CUE directive");
            break;
        }
        if (!end)
            break;
        line = end + 1;
    }
    if (!s->error[0] &&
        (!have_file || pending || !s->track_count || s->tracks[0].audio || s->tracks[0].start))
        fault(s, "Incomplete CD CUE or missing initial data track");
    for (n = 1; n < s->track_count; ++n)
        if (!s->tracks[n].audio)
            fault(s, "Unsupported CD data track after audio");
    if (!s->error[0]) {
        s->bin_path = media_path(cue, filename);
        if (!s->bin_path)
            fault(s, "CD media path allocation failed");
    }
    free(filename);
    SDL_free(text);
    return !s->error[0];
}

static int load_header(MusicStream *s) {
    static const uint8_t sync[12] = {0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 0};
    SDL_RWops *file = SDL_RWFromFile(s->bin_path, "rb");
    Sint64 bytes;
    uint8_t header[16];
    unsigned i, value[3];
    if (!file) {
        fault(s, "Cannot open CD BIN");
        return 0;
    }
    bytes = SDL_RWsize(file);
    if (bytes <= 0 || bytes % SECTOR_BYTES ||
        (uint64_t)bytes / SECTOR_BYTES <= s->tracks[s->track_count - 1].start) {
        fault(s, "Invalid/truncated CD BIN length");
        SDL_RWclose(file);
        return 0;
    }
    s->sectors = (uint64_t)bytes / SECTOR_BYTES;
    if (SDL_RWread(file, header, 1, sizeof header) != sizeof header ||
        memcmp(header, sync, sizeof sync) || header[15] != 2) {
        fault(s, "CD BIN initial sector is not raw Mode2");
        SDL_RWclose(file);
        return 0;
    }
    SDL_RWclose(file);
    for (i = 0; i < 3; ++i) {
        uint8_t b = header[12 + i];
        if ((b & 15) > 9 || (b >> 4) > 9) {
            fault(s, "Invalid BCD address in CD header");
            return 0;
        }
        value[i] = (b >> 4) * 10 + (b & 15);
    }
    if (value[1] >= 60 || value[2] >= 75) {
        fault(s, "Invalid CD BIN absolute sector address");
        return 0;
    }
    uint64_t lead_in = (uint64_t)value[0] * 4500 + value[1] * 75 + value[2];
    /* Validate the physical CD address once. Playback uses file-relative sectors. */
    if ((lead_in + s->sectors - 1) / 4500 > 255) {
        fault(s, "CD media exceeds MSF capacity");
        return 0;
    }
    return 1;
}

const char *stcc_sdl_music_open(const char *cue, bool silent) {
    MusicStream *s = &music;
    s->silent = silent;
    s->mutex = SDL_CreateMutex();
    if (!s->mutex)
        fault(s, "CD mutex allocation failed");

    if (!silent && !s->error[0]) {
        s->refill_condition = SDL_CreateCond();
        if (!s->refill_condition)
            fault(s, "CD read-ahead condition allocation failed");
    }

    if (!s->error[0] && parse_cue(s, cue))
        load_header(s);

    return stcc_sdl_music_error();
}

void stcc_music_close(void) {
    MusicStream *s = &music;
    if (s->audio_device)
        SDL_CloseAudioDevice(s->audio_device);
    if (s->mutex) {
        SDL_LockMutex(s->mutex);
        s->closing = 1;
        if (s->refill_condition)
            SDL_CondSignal(s->refill_condition);
        SDL_UnlockMutex(s->mutex);
    }
    if (s->refill_thread)
        SDL_WaitThread(s->refill_thread, NULL);
    if (s->sdl_audio)
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
    if (s->refill_condition)
        SDL_DestroyCond(s->refill_condition);
    if (s->mutex)
        SDL_DestroyMutex(s->mutex);
    if (s->media)
        SDL_RWclose(s->media);
    free(s->bin_path);
    free(s->pcm);
    *s = (MusicStream){0};
}

bool stcc_music_playing(void) {
    MusicStream *s = &music;

    SDL_LockMutex(s->mutex);
    update_clock(s);
    bool active = s->playing;
    SDL_UnlockMutex(s->mutex);
    return active;
}

void stcc_music_halt(void) {
    MusicStream *s = &music;
    SDL_LockMutex(s->mutex);
    update_clock(s);
    s->playing = false;
    SDL_UnlockMutex(s->mutex);
}

/* PCM positions are sample frames. The original last-track playback ends
 * at the start of the final sector. Preserve sub-sector cursors on resume. */
static void start_locked(MusicStream *s, uint64_t position, uint64_t end) {
    s->playing = false;
    if (position >= end || s->error[0])
        return;

    if (!ensure_pcm(s, position / SAMPLES_PER_SECTOR, end / SAMPLES_PER_SECTOR) ||
        !ensure_audio(s)) {
        fprintf(stderr, "STCC music: cannot start CD audio, %s\n", SDL_GetError());
        return;
    }

    s->position = position;
    s->clock_position = position;
    s->clock_started = SDL_GetTicks64();
    s->playing = true;
    if (s->refill_condition)
        SDL_CondSignal(s->refill_condition);
}

void stcc_music_start(unsigned track) {
    MusicStream *s = &music;
    if (track < STCC_FIRST_AUDIO_TRACK || track > s->track_count)
        return;

    uint64_t start = s->tracks[track - 1].start;
    uint64_t end = track < s->track_count ? s->tracks[track].start : s->sectors - 1;

    SDL_LockMutex(s->mutex);
    start_locked(s, start * SAMPLES_PER_SECTOR, end * SAMPLES_PER_SECTOR);
    SDL_UnlockMutex(s->mutex);
}

void stcc_music_continue(void) {
    MusicStream *s = &music;
    SDL_LockMutex(s->mutex);
    start_locked(s, s->position, s->end_position);
    SDL_UnlockMutex(s->mutex);
}
