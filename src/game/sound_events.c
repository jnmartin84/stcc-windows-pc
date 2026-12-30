#include "sound_events.h"
#include "sound_bank.h"
#include "cd_player.h"
#include "game_error.h"
#include "session_control.h"
#include "timer.h"

typedef enum SoundAction {
    UNUSED_COMMAND,
    STOP_ALL,
    STOP_MUSIC,
    STOP_EFFECTS,
    PLAY_EFFECT,
    PLAY_MUSIC,
    SET_VOLUME,
    SET_FREQUENCY,
    SET_ENGINE_PITCH,
    SET_DRIVETRAIN,
    SET_EXHAUST,
    START_MUTED
} SoundAction;

enum {
    VARIABLE_LEVEL = 255
};

typedef struct SoundEvent {
    SoundAction action;
    uint8_t slot;
    uint8_t value;
    bool loop;
    const char *wave;
} SoundEvent;

#include "sound_events_data.h"

StccSoundState stcc_sound;

static const SoundEvent *sound_event(unsigned index) {
    if (index >= sizeof events / sizeof *events)
        stcc_fatal("Invalid sound event");
    return &events[index];
}

void stcc_load_sounds(void) {
    stcc_release_sounds();
    stcc_sound.restart_after_test = false;
    stcc_sound.last_poll = stcc_elapsed_ms();

    for (unsigned i = 0; i < sizeof events / sizeof *events; ++i) {
        const SoundEvent *event = &events[i];
        if (!event->wave)
            continue;

        stcc_load_sound(event->slot, event->wave);
        int32_t level = event->action == SET_FREQUENCY ? -2800 : -1900;
        stcc_voice_volume(stcc_sound_slot(event->slot), level);
    }
}

StccVoice *stcc_event_voice(unsigned index) {
    return stcc_sound_slot(sound_event((uint8_t)index)->slot);
}

/* Both curves use an unsigned byte, truncate the product toward zero, then
 * add a segment offset. The ratios give the same result for every byte as
 * the original coefficients and their single-precision Dreamcast variants. */
static int32_t exhaust_volume(int value) {
    int level;
    if (value < 32)
        level = 120 + value * 5 / 2;
    else if (value < 70)
        level = 200 - value * 15 / 38;
    else
        level = 185 + value * 5 / 58;

    return -2100 - (200 - level) * 4;
}

static int32_t drivetrain_volume(int value) {
    int level;
    if (value < 64)
        level = 40 + value * 45 / 32;
    else if (value < 96)
        level = 130 + value * 15 / 16;
    else
        level = 160 + value * 5 / 8;

    return -2200 - (180 - level) * 4;
}

static const unsigned player_loops[] = {
    STCC_SFX_ENGINE_PITCH, STCC_SFX_EXHAUST, STCC_SFX_DRIVETRAIN};
static const unsigned paired_loops[] = {
    STCC_SFX_P1_EXHAUST, STCC_SFX_P1_ENGINE_PITCH, STCC_SFX_P2_EXHAUST, STCC_SFX_P2_ENGINE_PITCH};

void stcc_start_vehicle_sounds(bool paired) {
    const unsigned *loops = paired ? paired_loops : player_loops;
    unsigned count = paired ? 4 : 3;
    for (unsigned i = 0; i < count; ++i) {
        StccVoice *voice = stcc_event_voice(loops[i]);
        stcc_voice_volume(voice, -10000);
        stcc_voice_play(voice, true);
    }
}

void stcc_save_vehicle_volumes(bool paired) {
    if (paired)
        return;

    for (unsigned i = 0; i < 3; ++i) {
        StccVoice *voice = stcc_event_voice(player_loops[i]);
        if (voice)
            stcc_sound.saved_volume[i] = stcc_voice_level(voice);
    }
}

void stcc_restore_vehicle_volumes(bool paired) {
    if (paired)
        return;

    for (unsigned i = 0; i < 3; ++i) {
        StccVoice *voice = stcc_event_voice(player_loops[i]);
        stcc_voice_volume(voice, stcc_sound.saved_volume[i]);
    }
}

static void dispatch(const SoundEvent *event, int value, bool loop) {
    unsigned slot = event->slot;
    switch (event->action) {
    case STOP_ALL:
        stcc_reset_sounds();
        break;
    case STOP_MUSIC:
        stcc_stop_track();
        break;
    case STOP_EFFECTS:
        stcc_stop_all_sounds();
        break;
    case PLAY_EFFECT:
        stcc_voice_play(stcc_sound_slot(slot), loop);
        break;
    case PLAY_MUSIC:
        if (value)
            stcc_play_track(value, true);
        else
            stcc_stop_track();
        break;
    case SET_VOLUME:
        stcc_voice_volume(stcc_sound_slot(slot), value > 10 ? (value - 207) * 25 : -10000);
        break;
    case SET_FREQUENCY:
        stcc_voice_frequency(stcc_sound_slot(slot), (value + 703) * 30);
        break;
    case SET_ENGINE_PITCH: {
        /* Each car uses consecutive engine, drivetrain and exhaust slots. */
        StccVoice *engine = stcc_sound_slot(slot - 2);
        stcc_voice_volume(engine, -3700);
        stcc_voice_frequency(engine, 22050 + (value - 64) * 70);
        stcc_voice_frequency(stcc_sound_slot(slot), 22050 + (value - 127) * 54);
        break;
    }
    case SET_DRIVETRAIN: {
        StccVoice *drive = stcc_sound_slot(slot);
        stcc_voice_frequency(drive, 22050 + (value - 64) * 64);
        stcc_voice_volume(drive, drivetrain_volume(value));
        break;
    }
    case SET_EXHAUST:
        stcc_voice_volume(stcc_sound_slot(slot + 2), exhaust_volume(value));
        break;
    case START_MUTED: {
        StccVoice *voice = stcc_sound_slot(slot);
        stcc_voice_play(voice, true);
        stcc_voice_volume(voice, -10000);
        break;
    }
    case UNUSED_COMMAND:
        break;
    }
}

/* Continuous controls supply a level when the table leaves it variable. */
void stcc_control_sound(unsigned index, uint32_t value) {
    const SoundEvent *event = sound_event(index);
    if (stcc_session.championship_ending && event->action != STOP_ALL)
        return;

    int level = event->value == VARIABLE_LEVEL ? (uint8_t)value : event->value;
    dispatch(event, level, true);
}

void stcc_trigger_sound(unsigned index) {
    const SoundEvent *event = sound_event(index);
    if (event->action != PLAY_MUSIC && stcc_session.championship_ending && !stcc_sound.testing)
        return;
    dispatch(event, event->value, event->loop);
}

void stcc_send_sound(unsigned index) {
    const SoundEvent *event = sound_event(index);
    dispatch(event, event->value, event->loop);
}

void stcc_reset_sounds(void) {
    stcc_stop_all_sounds();
    stcc_stop_track();
}

void stcc_update_music(void) {
    uint32_t now = stcc_elapsed_ms();
    if (now - stcc_sound.last_poll < 1000u)
        return;

    stcc_sound.last_poll = now;
    if (!stcc_session.paused)
        stcc_repeat_track();
}

void stcc_resume_music(void) {
    if (stcc_sound.restart_after_test) {
        stcc_play_track(stcc_sound.restart_track, false);
        stcc_sound.restart_after_test = false;
    } else {
        stcc_resume_track();
    }
}

void stcc_quiet_menu_sounds(void) {
    static const unsigned paired[] = {112, 110, 118, 116}, single[] = {22, 25, 23};
    bool two = stcc_session.paired_active;
    const unsigned *commands = two ? paired : single;
    for (unsigned i = 0; i < (two ? 4u : 3u); ++i)
        stcc_control_sound(commands[i], 0);
}
