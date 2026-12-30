#ifndef STCC_GAME_SOUND_EVENTS_H
#define STCC_GAME_SOUND_EVENTS_H

#include <stdbool.h>
#include <stdint.h>

/* The event table maps these commands to sound bank slots. A command
 * number and its slot can differ even for the same tire or engine. */
enum {
    STCC_SFX_EXHAUST = 22,
    STCC_SFX_DRIVETRAIN = 23,
    STCC_SFX_SKID_START = 24,
    STCC_SFX_ENGINE_PITCH = 25,
    STCC_SFX_ROAD_NOISE = 28,
    STCC_SFX_SKID_LOOP = 29,
    STCC_SFX_CROWD_VOLUME = 30,
    STCC_SFX_CROWD_START = 31,
    STCC_SFX_CAR_IMPACT = 51,
    STCC_SFX_FIRST_WALL_IMPACT = 52,
    STCC_SFX_GEAR_SHIFT = 82,
    STCC_SFX_LANDING_LIGHT = 87,
    STCC_SFX_LANDING_HEAVY = 88,
    STCC_SFX_P1_EXHAUST = 110,
    STCC_SFX_P1_ENGINE_PITCH = 112,
    STCC_SFX_P1_SKID_LOOP = 114,
    STCC_SFX_P2_EXHAUST = 116,
    STCC_SFX_P2_ENGINE_PITCH = 118,
    STCC_SFX_P2_SKID_LOOP = 120
};

typedef struct StccTireLoops {
    bool skid, road_noise, paired_skid[2];
} StccTireLoops;

typedef struct StccSoundState {
    StccTireLoops tires;
    bool testing;
    bool restart_after_test;
    unsigned restart_track;
    uint32_t last_poll;
    int32_t saved_volume[3];
} StccSoundState;

extern StccSoundState stcc_sound;

void stcc_load_sounds(void);
void stcc_trigger_sound(unsigned event);
void stcc_send_sound(unsigned event);
void stcc_control_sound(unsigned event, uint32_t value);
struct StccVoice;
struct StccVoice *stcc_event_voice(unsigned index);
void stcc_quiet_menu_sounds(void);
void stcc_reset_sounds(void);
void stcc_start_vehicle_sounds(bool paired);
void stcc_save_vehicle_volumes(bool paired);
void stcc_restore_vehicle_volumes(bool paired);
void stcc_update_music(void);
void stcc_resume_music(void);

#endif
