#ifndef STCC_GAME_REPLAY_H
#define STCC_GAME_REPLAY_H
#include "input_packet.h"
#include "vehicle_tuning.h"
#include <stddef.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdint.h>
enum {
    STCC_REPLAY_BACKING_BYTES = 0x2d400,
    STCC_GHOST_BYTES = STCC_REPLAY_BACKING_BYTES / 2,
    STCC_TRIAL_SAMPLES = 7500,
    STCC_RACE_SAMPLES = 23111
};

typedef enum StccRecordingSlot {
    STCC_MAIN_RECORDING,
    STCC_GHOST_RECORDING
} StccRecordingSlot;

typedef struct StccReplay {
    uint32_t vehicle, transmission, course, time;
    uint32_t length, cursor, capacity;
    uint32_t marks[8], mark_count;
    uint32_t impact_wear;
    StccVehicleSnapshot tuning;
    StccInputPacket *samples;

    /* Present in the file, with no known playback consumers. */
    uint32_t reserved;
    uint8_t reserved_context[48], saved_adjustments[8];
} StccReplay;

extern StccReplay stcc_recordings[2];
bool stcc_open_recordings(void);
void stcc_close_recordings(void);
bool stcc_adopt_recording(uint8_t **storage, size_t bytes, uint32_t offset);
void stcc_release_replay_checkpoint(void);
void stcc_finish_credits_replay(void);
void stcc_reset_recording(StccRecordingSlot slot, uint32_t capacity);
bool stcc_read_ghost_recording(FILE *file, StccRecordingSlot slot, size_t bytes);
const uint8_t *stcc_encode_recording(uint32_t *pool_offset);
void stcc_record_input(const StccInputPacket *packet);
const uint8_t *stcc_clone_ghost(uint32_t *size);
void stcc_prepare_recording(void);
void stcc_begin_replay_course(void);
void stcc_begin_replay_session(void);
void stcc_end_replay_course(void);
void stcc_start_replay_scene(void);
void stcc_restore_replay_car(void);
void stcc_capture_trial_setup(void);
void stcc_save_trial_ghost(void);
#endif
