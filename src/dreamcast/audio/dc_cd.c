/* Dreamcast streamed-music owner for STCC's physical CD tracks.
 *
 * Track 1 is the PC data track. Tracks 2..19 are stored as raw interleaved
 * signed PCM8 stereo at 22,050 Hz under Data/DC/Music.
 */
#include "platform/music.h"

#include <kos.h>
#include <dc/sound/stream.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum {
    MUSIC_RATE = 22050,
    MUSIC_BUFFER_BYTES = 8192,
    MUSIC_POLL_MS = 20,
};

static uint8_t transfer_buffer[MUSIC_BUFFER_BYTES] __attribute__((aligned(32)));
static mutex_t music_mutex = MUTEX_INITIALIZER;
static kthread_t *music_thread;
static FILE *music_file;
static snd_stream_hnd_t music_stream = SND_STREAM_INVALID;
static unsigned current_track;
static volatile int thread_running;
static int stream_system_ready;
static bool playing;

static void *music_callback(snd_stream_hnd_t handle, int requested, int *received) {
    size_t amount = 0;

    (void)handle;
    if (requested < 0 || requested > MUSIC_BUFFER_BYTES || !received)
        return NULL;
    if (music_file && requested)
        amount = fread(transfer_buffer, 1, (size_t)requested, music_file);
    if (amount < (size_t)requested)
        memset(transfer_buffer + amount, 0, (size_t)requested - amount);
    *received = requested;
    return transfer_buffer;
}

static void destroy_stream_locked(void) {
    if (music_stream != SND_STREAM_INVALID) {
        snd_stream_stop(music_stream);
        snd_stream_destroy(music_stream);
        music_stream = SND_STREAM_INVALID;
    }
    if (music_file) {
        fclose(music_file);
        music_file = NULL;
    }
}

static FILE *open_track_file(unsigned track) {
    static const char *roots[] = {"/pc", "/cd"};
    char path[96];
    FILE *file;
    unsigned root;

    for (root = 0; root < sizeof roots / sizeof roots[0]; ++root) {
        int length =
            snprintf(path, sizeof path, "%s/Stcc/Data/DC/Music/track%02u.pcm", roots[root], track);

        if (length <= 0 || (size_t)length >= sizeof path)
            continue;
        file = fopen(path, "rb");
        if (file)
            return file;
    }
    return NULL;
}

static int create_stream_locked(unsigned track) {
    music_file = open_track_file(track);
    if (!music_file)
        return 0;
    music_stream = snd_stream_alloc(music_callback, MUSIC_BUFFER_BYTES);
    if (music_stream == SND_STREAM_INVALID) {
        fclose(music_file);
        music_file = NULL;
        return 0;
    }
    snd_stream_volume(music_stream, 255);
    return 1;
}

static void *music_thread_main(void *context) {
    (void)context;
    while (thread_running) {
        mutex_lock(&music_mutex);
        if (playing && music_stream != SND_STREAM_INVALID)
            (void)snd_stream_poll(music_stream);
        mutex_unlock(&music_mutex);
        thd_sleep(MUSIC_POLL_MS);
    }
    return NULL;
}

void stcc_dc_music_open(void) {
    kthread_attr_t attributes = {
        .create_detached = 0,
        .stack_size = 16 * 1024,
        .stack_ptr = NULL,
        .prio = PRIO_DEFAULT,
        .label = "STCC music",
    };

    current_track = 0;
    playing = false;
    stream_system_ready = snd_stream_init_ex(2, MUSIC_BUFFER_BYTES) == 0;
    if (stream_system_ready) {
        thread_running = 1;
        music_thread = thd_create_ex(&attributes, music_thread_main, NULL);
        if (!music_thread) {
            thread_running = 0;
            snd_stream_shutdown();
            stream_system_ready = 0;
        }
    }
    if (!stream_system_ready)
        fprintf(stderr, "STCC music: stream system unavailable; continuing silently\n");
}

void stcc_music_close(void) {
    thread_running = 0;
    if (music_thread) {
        (void)thd_join(music_thread, NULL);
        music_thread = NULL;
    }
    mutex_lock(&music_mutex);
    destroy_stream_locked();
    mutex_unlock(&music_mutex);
    if (stream_system_ready)
        snd_stream_shutdown();
    stream_system_ready = 0;
    playing = false;
    current_track = 0;
}

bool stcc_music_playing(void) {
    mutex_lock(&music_mutex);
    bool active = playing;
    mutex_unlock(&music_mutex);
    return active;
}

static void start_locked(void) {
    if (music_stream != SND_STREAM_INVALID) {
        snd_stream_volume(music_stream, 255);
        snd_stream_start_pcm8(music_stream, MUSIC_RATE, 1);
        snd_stream_volume(music_stream, 255);
    }
    playing = true;
}

void stcc_music_start(unsigned track) {
    mutex_lock(&music_mutex);
    /* Restarting the same stopped stream preserves its file cursor. */
    if (playing || current_track != track || music_stream == SND_STREAM_INVALID) {
        destroy_stream_locked();
        if (stream_system_ready && !create_stream_locked(track))
            fprintf(stderr, "STCC music: track %u unavailable, continuing silently\n", track);
    }
    current_track = track;
    start_locked();
    mutex_unlock(&music_mutex);
}

void stcc_music_continue(void) {
    mutex_lock(&music_mutex);
    start_locked();
    mutex_unlock(&music_mutex);
}

void stcc_music_halt(void) {
    mutex_lock(&music_mutex);
    if (music_stream != SND_STREAM_INVALID)
        snd_stream_stop(music_stream);
    playing = false;
    mutex_unlock(&music_mutex);
}
