#include "car_variants.h"
#include "race_camera.h"
#include "race_ranking.h"
#include "fixed_point.h"
#include "session_control.h"
#include "race_result.h"
#include "race_options.h"
#include "race_records.h"
#include "replay.h"
#include "configuration_file.h"
#include "ghost_files.h"
#include "game_error.h"
#include "vehicle_tuning.h"
#include "vehicle_parameters.h"
#include <stdlib.h>
#include <string.h>

/* The replay file has two 0x16a00-byte slots. Championship can extend
 * across both slots. Time trial may play a ghost while recording, so give
 * the ghost independent storage only when one is actually used. */
enum {
    REPLAY_HEADER = 228
};

_Static_assert(sizeof(StccInputPacket) == 8, "Replay packets must be eight bytes");

StccReplay stcc_recordings[2];
static uint8_t *archive;
static uint8_t *ghost_file;
static size_t ghost_bytes;
static bool ghost_in_session;

void stcc_close_recordings(void) {
    stcc_release_replay_checkpoint();
    free(archive);
    free(ghost_file);
    archive = ghost_file = NULL;
    ghost_bytes = 0;
    ghost_in_session = false;
    memset(stcc_recordings, 0, sizeof stcc_recordings);
}

bool stcc_open_recordings(void) {
    stcc_close_recordings();
    archive = calloc(1, STCC_REPLAY_BACKING_BYTES);
    if (!archive)
        return false;

    stcc_recordings[STCC_MAIN_RECORDING].samples = (StccInputPacket *)(archive + REPLAY_HEADER);
    return true;
}

static bool reserve_ghost(size_t bytes) {
    if (bytes <= ghost_bytes)
        return true;

    uint8_t *storage = realloc(ghost_file, bytes);
    if (!storage)
        return false;

    memset(storage + ghost_bytes, 0, bytes - ghost_bytes);
    ghost_file = storage;
    ghost_bytes = bytes;
    return true;
}

/* Save and restore the file in the same field order. The original header
 * reserves one word for a pointer. It has no meaning in a saved recording. */
static void transfer_header(StccProfile *file, StccReplay *r) {
    uint32_t unused = 0;
    profile_u32(file, &r->reserved);
    profile_u32(file, &r->vehicle);
    profile_u32(file, &r->transmission);
    profile_u32(file, &r->length);
    profile_u32(file, &r->cursor);
    profile_u32(file, &r->capacity);
    profile_u32(file, &unused);

    for (unsigned i = 0; i < 8; ++i)
        profile_u32(file, &r->marks[i]);
    profile_u32(file, &r->mark_count);
    profile_u32(file, &r->course);
    profile_u32(file, &r->time);
    profile_bytes(file, r->reserved_context, sizeof r->reserved_context);
    profile_bytes(file, r->saved_adjustments, sizeof r->saved_adjustments);
    profile_u32(file, &r->impact_wear);

    StccVehicleSnapshot *setup = &r->tuning;
    StccHandling *car = &setup->handling;
    profile_u32(file, &car->velocity_retention);
    profile_u32(file, &car->pitch_gain);
    profile_u32(file, &car->roll_gain);
    profile_u32(file, &car->replay_coefficient);
    profile_u32(file, &car->mass);
    profile_u32(file, &car->yaw_inertia);
    profile_u32(file, &car->yaw_retention);
    profile_u32(file, &car->turn_gain);
    profile_u32(file, &car->front_grip);
    profile_u32(file, &car->rear_grip);
    profile_u32(file, &car->grip_scale);
    profile_u32(file, &car->front_inertia);
    profile_u32(file, &car->rear_inertia);
    profile_u32(file, &car->traction_limit);
    profile_u32(file, &car->engine_force);
    profile_u32(file, &car->brake_force);
    profile_u32(file, &car->front_spring);
    profile_u32(file, &car->front_damping);
    profile_u32(file, &car->rear_spring);
    profile_u32(file, &car->rear_damping);
    profile_u32(file, &car->drive_split);

    profile_bytes(file, &setup->front_type, 1);
    profile_bytes(file, &setup->rear_type, 1);
    profile_bytes(file, &setup->impact_wear, 1);
    profile_bytes(file, &setup->reserved, 1);
    profile_u32(file, &setup->steering);
    profile_u32(file, &setup->gear_coefficient);
}

static bool fits_recording(const StccReplay *r, size_t bytes, size_t offset) {
    return r->cursor <= r->length && r->length <= r->capacity && offset <= bytes &&
           (!r->capacity || offset >= REPLAY_HEADER) &&
           r->capacity <= (bytes - offset) / sizeof(StccInputPacket);
}

static void encode_header(uint8_t *data, StccReplay *r) {
    StccProfile file = {data, REPLAY_HEADER, 0, false};
    transfer_header(&file, r);
}

static bool decode_header(StccReplay *r, uint8_t *data, size_t bytes, size_t offset) {
    if (!data || bytes < REPLAY_HEADER)
        return false;

    StccProfile file = {data, REPLAY_HEADER, 0, true};
    *r = (StccReplay){0};
    transfer_header(&file, r);
    return fits_recording(r, bytes, offset);
}

bool stcc_adopt_recording(uint8_t **storage, size_t bytes, uint32_t offset) {
    StccReplay loaded;
    if (!archive || bytes != STCC_REPLAY_BACKING_BYTES ||
        !decode_header(&loaded, *storage, bytes, offset))
        return false;

    /* Keep padding and unused samples for the next race. A relocated input
     * sequence must not overwrite the file's inline sample area. */
    free(archive);
    archive = *storage;
    *storage = NULL;
    loaded.samples = (StccInputPacket *)(archive + offset);
    stcc_recordings[STCC_MAIN_RECORDING] = loaded;
    ghost_in_session = false;
    return true;
}

/* The course browser reads into slot zero. Those samples survive in the
 * unused tail of the next recording. The selected ghost uses slot one. */
bool stcc_read_ghost_recording(FILE *file, StccRecordingSlot slot, size_t bytes) {
    uint8_t header[REPLAY_HEADER];
    StccReplay loaded;
    if (!archive || (unsigned)slot >= 2 || bytes < sizeof header || bytes > STCC_GHOST_BYTES ||
        fread(header, 1, sizeof header, file) != sizeof header ||
        !decode_header(&loaded, header, bytes, sizeof header))
        return false;

    if (slot == STCC_GHOST_RECORDING && !reserve_ghost(bytes))
        return false;

    uint8_t *storage = slot == STCC_GHOST_RECORDING ? ghost_file : archive;
    if (slot == STCC_GHOST_RECORDING)
        stcc_recordings[STCC_GHOST_RECORDING].samples =
            (StccInputPacket *)(storage + REPLAY_HEADER);
    size_t payload = bytes - sizeof header;
    loaded.samples = (StccInputPacket *)(storage + REPLAY_HEADER);
    if (fread(loaded.samples, 1, payload, file) != payload)
        return false;

    memcpy(storage, header, sizeof header);
    stcc_recordings[slot] = loaded;
    if (slot == STCC_GHOST_RECORDING)
        ghost_in_session = true;
    return true;
}

static size_t record_size(const StccReplay *r) {
    return REPLAY_HEADER + r->capacity * sizeof(StccInputPacket);
}

const uint8_t *stcc_encode_recording(uint32_t *offset) {
    StccReplay *primary = &stcc_recordings[STCC_MAIN_RECORDING];
    if (!archive)
        stcc_fatal("Cannot save a replay before session startup");

    *offset = (uint32_t)((const uint8_t *)primary->samples - archive);
    if (!fits_recording(primary, STCC_REPLAY_BACKING_BYTES, *offset))
        stcc_fatal("Replay has invalid recording bounds");

    encode_header(archive, primary);
    if (ghost_in_session &&
        *offset + primary->capacity * sizeof(StccInputPacket) <= STCC_GHOST_BYTES) {
        encode_header(ghost_file, &stcc_recordings[STCC_GHOST_RECORDING]);
        memcpy(archive + STCC_GHOST_BYTES,
               ghost_file,
               record_size(&stcc_recordings[STCC_GHOST_RECORDING]));
    }
    return archive;
}

void stcc_reset_recording(StccRecordingSlot slot, uint32_t capacity) {
    size_t limit = slot == STCC_GHOST_RECORDING ? STCC_GHOST_BYTES : STCC_REPLAY_BACKING_BYTES;
    if (!archive || (unsigned)slot >= 2 ||
        capacity > (limit - REPLAY_HEADER) / sizeof(StccInputPacket))
        stcc_fatal("Recording exceeds the replay file layout");

    if (slot == STCC_GHOST_RECORDING) {
        if (!reserve_ghost(REPLAY_HEADER + capacity * sizeof(StccInputPacket)))
            stcc_fatal("Cannot allocate ghost recording");
        ghost_in_session = true;
    }

    uint8_t *storage = slot == STCC_GHOST_RECORDING ? ghost_file : archive;
    StccReplay *r = &stcc_recordings[slot];
    *r = (StccReplay){.capacity = capacity,
                      .vehicle = UINT32_MAX,
                      .transmission = UINT32_MAX,
                      .course = UINT32_MAX,
                      .mark_count = 8,
                      .samples = (StccInputPacket *)(storage + REPLAY_HEADER)};

    memcpy(r->saved_adjustments, stcc_options.replay_adjustments, sizeof r->saved_adjustments);
}

const uint8_t *stcc_clone_ghost(uint32_t *size) {
    const StccReplay *primary = &stcc_recordings[STCC_MAIN_RECORDING];
    size_t bytes = record_size(primary);
    if (!archive || bytes > STCC_GHOST_BYTES || !reserve_ghost(bytes))
        stcc_fatal("Cannot copy the time trial recording into the ghost slot");

    stcc_recordings[STCC_GHOST_RECORDING] = *primary;
    stcc_recordings[STCC_GHOST_RECORDING].samples = (StccInputPacket *)(ghost_file + REPLAY_HEADER);
    memcpy(stcc_recordings[STCC_GHOST_RECORDING].samples, primary->samples, bytes - REPLAY_HEADER);
    ghost_in_session = true;
    encode_header(ghost_file, &stcc_recordings[STCC_GHOST_RECORDING]);
    *size = (uint32_t)bytes;
    return ghost_file;
}

void stcc_record_input(const StccInputPacket *packet) {
    StccReplay *r = &stcc_recordings[STCC_MAIN_RECORDING];
    if (stcc_i32(r->vehicle) >= STCC_CAR_PROTO_ALT)
        stcc_apply_camera_input(true);
    if (r->length < r->capacity)
        r->samples[r->length++] = *packet;
}

void stcc_prepare_recording(void) {
    if (stcc_session.paired_active)
        return;
    if (stcc_session.replay_mode == STCC_REPLAY_OFF)
        stcc_session.replay_mode = STCC_REPLAY_RECORD;
    else if (stcc_session.replay_mode == STCC_REPLAY_PLAYBACK) {
        const StccReplay *r = &stcc_recordings[STCC_MAIN_RECORDING];
        stcc_session.selection[0].vehicle = r->vehicle;
        stcc_session.selection[0].transmission = r->transmission;
        if (stcc_i32(r->vehicle) < 0)
            stcc_session.replay_mode = STCC_REPLAY_RECORD;
    }
}

void stcc_capture_trial_setup(void) {
    if (stcc_session.replay_mode != STCC_REPLAY_RECORD)
        return;
    const StccVehicleParameters *car = stcc_vehicle_parameters(stcc_grid.body[0].pose.entity);
    if (!car)
        stcc_fatal("Recording requires a tuned player car");

    StccReplay *replay = &stcc_recordings[STCC_MAIN_RECORDING];
    replay->course = stcc_session.selection[0].course;
    replay->time = stcc_session.total_times[0];
    replay->impact_wear = car->impact_wear_enabled;
    replay->tuning = (StccVehicleSnapshot){
        .handling = car->tuning.handling,
        .front_type = car->front_type,
        .rear_type = car->rear_type,
        .impact_wear = car->impact_wear_enabled,
        .steering = car->steering.scale,
        .gear_coefficient = car->tuning.gear_coefficient,
    };
}

void stcc_save_trial_ghost(void) {
    const StccReplay *replay = &stcc_recordings[STCC_MAIN_RECORDING];
    uint32_t choice = replay->course;
    if (stcc_i32(choice) < 0)
        return;

    StccGhostSave result =
        stcc_save_ghost(choice,
                        replay->time,
                        stcc_result.name,
                        stcc_trial_vehicle_class(stcc_session.selection[0].vehicle));
    if (result == STCC_GHOST_SKIPPED)
        return;

    /* A failed write clears every other availability flag. */
    if (result == STCC_GHOST_SAVE_FAILED)
        for (unsigned i = 0; i < 5; ++i)
            stcc_session.ghost_available[i] = false;
    stcc_session.ghost_available[stcc_course_index(choice)] = true;
}
