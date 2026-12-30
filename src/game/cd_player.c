#include "cd_player.h"
#include "display.h"
#include "timer.h"
#include "platform/music.h"

#include <stdint.h>

/* These are the game's loop thresholds in milliseconds. They deliberately
 * differ from the exact durations in the disc's table of contents. */
static const uint32_t duration_ms[STCC_LAST_AUDIO_TRACK + 1] = {
    0,    9000,   177000, 183000, 169000, 154000, 175000, 173000, 156000, 185000,
    8000, 179000, 90000,  183000, 183000, 191000, 171000, 43000,  67000,  227000};

typedef struct MusicPlayer {
    unsigned track;
    bool playing, paused, repeat;
    uint32_t started_at, paused_at;
} MusicPlayer;

static MusicPlayer music;

void stcc_stop_track(void) {
    /* The original suppresses a stop sent in the very same millisecond. */
    if (stcc_elapsed_ms() != music.started_at)
        stcc_music_halt();

    music.paused = false;
    music.repeat = false;
    music.playing = false;
}

void stcc_play_track(unsigned track, bool repeat) {
    if (track < STCC_FIRST_AUDIO_TRACK || track > STCC_LAST_AUDIO_TRACK)
        return;

    /* Race playback follows the game's clock. Menus query the live stream. */
    bool playing = stcc_display.racing ? music.playing : stcc_music_playing();
    if (!playing || music.track != track) {
        stcc_stop_track();
        stcc_music_start(track);

        music.started_at = stcc_elapsed_ms();
        music.track = track;
        music.repeat = repeat;
    }
    music.playing = true;
}

void stcc_repeat_track(void) {
    uint32_t elapsed = stcc_elapsed_ms() - music.started_at;
    if (elapsed > duration_ms[music.track])
        music.playing = false;

    if (music.repeat && !music.playing) {
        music.paused = false;
        stcc_play_track(music.track, true);
    }
}

void stcc_pause_track(void) {
    if (!music.playing || stcc_elapsed_ms() == music.started_at)
        return;

    stcc_music_halt();
    music.playing = false;
    music.paused = true;
    music.paused_at = stcc_elapsed_ms();
}

void stcc_resume_track(void) {
    if (!music.paused)
        return;

    stcc_music_continue();
    music.started_at += stcc_elapsed_ms() - music.paused_at;
    music.playing = true;
    music.paused = false;
}

unsigned stcc_current_track(bool include_stopped) {
    return include_stopped || music.playing ? music.track : 0;
}
