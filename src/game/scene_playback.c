#include <string.h>
#include "file_path.h"
#include "asset_path.h"
#include "file_bytes.h"
#include "fixed_point.h"
#include "scene_playback.h"
#include "math3d.h"
#include "game_error.h"
#include <stdio.h>
#include <stdlib.h>
#include <limits.h>

/* Pit and VTR scenes take turns owning the recording. All cars in a
 * shot use the same clock, with one VTR sample every four ticks. */
enum {
    POSES_PER_TRACK = 450,
    SHORT_POSE = 92,
    FULL_POSE = 96,
    FIRST_PIT_FRAME = 192,
    LAST_PIT_FRAME = 400,
    PIT_POSE = 88
};

typedef struct PitRecording {
    StccPathPoint path[STCC_COURSE_SEGMENTS];
    uint8_t poses[LAST_PIT_FRAME - FIRST_PIT_FRAME + 1][PIT_POSE];
} PitRecording;

typedef struct RecordedTrack {
    const uint8_t *poses;
    unsigned ticks, stride;
} RecordedTrack;

static PitRecording *pit;
static StccFileData recording;
static RecordedTrack tracks[5];

void stcc_release_recording(void) {
    free(pit);
    pit = NULL;
    free(recording.data);
    recording = (StccFileData){0};
    for (unsigned i = 0; i < 5; ++i)
        tracks[i] = (RecordedTrack){0};
}

static bool read_pit(FILE *file) {
    uint8_t header[8];
    if (fread(header, 1, sizeof header, file) != sizeof header)
        return false;

    /* The recovery controller counts X/Z pairs from the start of the
     * file, even where the last pairs overlap the unused early poses.
     * The second offset is in bytes, relative to the same origin. */
    uint64_t path = (uint64_t)stcc_read_le32(header) * 8;
    uint64_t poses = (uint64_t)stcc_read_le32(header + 4) + FIRST_PIT_FRAME * PIT_POSE;
    if (path > LONG_MAX || poses > LONG_MAX || fseek(file, (long)path, SEEK_SET))
        return false;

    for (unsigned i = 0; i < STCC_COURSE_SEGMENTS; ++i) {
        uint8_t pair[8];
        if (fread(pair, 1, sizeof pair, file) != sizeof pair)
            return false;
        pit->path[i] = (StccPathPoint){stcc_read_le32(pair), stcc_read_le32(pair + 4)};
    }

    return !fseek(file, (long)poses, SEEK_SET) &&
           fread(pit->poses, 1, sizeof pit->poses, file) == sizeof pit->poses;
}

void stcc_load_pit(const char *filename) {
    stcc_release_recording();
    FILE *file = stcc_open_binary(filename);
    if (!file)
        stcc_fatal("Cannot open pit recording");

    pit = malloc(sizeof *pit);
    bool ok = pit && read_pit(file);
    fclose(file);
    if (!ok) {
        stcc_release_recording();
        stcc_fatal("Cannot load pit path and poses");
    }
}

const StccPathPoint *stcc_pit_path(void) {
    if (!pit)
        stcc_fatal("Recovery requires a pit recording");

    return pit->path;
}

/* Pit scenes and track recordings share the first 76 bytes. */
static void read_pose(StccVehiclePose *car, const uint8_t *sample) {
    for (unsigned i = 0; i < 3; ++i) {
        car->position[i] = stcc_read_le32(sample + i * 4);
        car->velocity[i] = stcc_read_le32(sample + 12 + i * 4);
        car->rotation[i] = stcc_read_le32(sample + 24 + i * 4);
    }

    car->display_turn = stcc_read_le32(sample + 36);
    car->wheel_angle = stcc_read_le32(sample + 40);
    for (unsigned i = 0; i < 4; ++i) {
        car->compression[i] = stcc_read_le32(sample + 44 + i * 4);
        car->height[i] = stcc_read_le32(sample + 60 + i * 4);
    }
}

/* Pit poses leave the selected vehicle, its display variant, edge mode
 * and entity unchanged. Their last 12 bytes differ from a VTR record. */
void stcc_sample_pit(StccVehiclePose *car, unsigned frame) {
    if (!pit || frame < FIRST_PIT_FRAME || frame > LAST_PIT_FRAME)
        stcc_fatal("Recovery pose exceeds the pit recording");

    const uint8_t *sample = pit->poses[frame - FIRST_PIT_FRAME];
    read_pose(car, sample);
    car->brake_lamp = sample[76];
    car->slot = 0;
    car->stalled = 1;
    car->surfaces = (StccWheelSurfaces){{2, 2, 2, 2}};
    car->section = stcc_read_le16(sample + 80);
    car->progress = stcc_read_le16(sample + 82);
    car->yaw_velocity = stcc_read_le32(sample + 84);
}

static void load_recording(const char *name) {
    stcc_release_recording();
    FILE *file = stcc_open_binary(name);
    if (!file)
        stcc_fatal("Cannot open scene recording");

    bool ok = stcc_read_all(file, &recording);
    fclose(file);
    if (!ok || recording.bytes < 8)
        stcc_fatal("Cannot read scene recording");
}

static RecordedTrack track_at(size_t header, unsigned index, unsigned stride) {
    if (header > recording.bytes || recording.bytes - header < 256)
        stcc_fatal("Missing recording header");

    unsigned ticks = stcc_read_le32(recording.data + header + index * 16);
    size_t skip = index * POSES_PER_TRACK * stride;
    size_t available = recording.bytes - header - 256;
    if (!ticks || ticks > POSES_PER_TRACK * 4 || skip > available ||
        (ticks + 3) / 4 > (available - skip) / stride)
        stcc_fatal("Car track exceeds its recording");

    return (RecordedTrack){recording.data + header + 256 + skip, ticks, stride};
}

void stcc_load_garage_recording(void) {
    load_recording("VTR_GRG.BIN");
    for (unsigned shot = 0; shot < 2; ++shot)
        tracks[shot] = track_at(stcc_read_le32(recording.data + shot * 4), 0, FULL_POSE);
}

void stcc_load_attract_playback(unsigned mode) {
    static const char *const names[] = {"VTR1.BIN", "VTR2.BIN", "VTR3.BIN"};
    if (mode < 1 || mode > 3)
        stcc_fatal("Unknown recorded attract mode");

    load_recording(names[mode - 1]);
    unsigned count = mode == 2 ? 5 : 4;
    for (unsigned i = 0; i < count; ++i)
        tracks[i] = track_at(0, i, mode == 2 ? FULL_POSE : SHORT_POSE);
}

static uint32_t blend(uint32_t a, uint32_t difference, uint32_t weight) {
    return a + stcc_q16_mul(difference, weight);
}

void stcc_sample_recording(StccVehiclePose *out, unsigned index, unsigned tick) {
    if (index >= 5 || tick >= tracks[index].ticks)
        stcc_fatal("Recorded scene consumed an exhausted playback track");

    const RecordedTrack *track = &tracks[index];
    unsigned frame = tick / 4;
    unsigned stride = track->stride;
    bool final_pose = (frame + 1) * 4 >= track->ticks;
    const uint8_t *sample = track->poses + frame * stride;
    read_pose(out, sample);
    out->kind = sample[76];
    out->brake_lamp = sample[77];
    out->edge_mode = sample[78];
    out->entity = sample[79];
    out->slot = sample[80];
    out->stalled = sample[82];
    out->display_kind = sample[83];
    memcpy(out->surfaces.wheel, sample + 84, sizeof out->surfaces.wheel);
    out->section = stcc_read_le16(sample + 88);
    out->progress = stcc_read_le16(sample + 90);

    /* Only the last pose in a long recording supplies angular velocity. */
    if (final_pose) {
        if (stride == FULL_POSE)
            out->yaw_velocity = stcc_read_le32(sample + 92);
        return;
    }
    if (tick % 4 == 0)
        return;

    StccVehiclePose next;
    read_pose(&next, sample + stride);
    unsigned i;
    uint32_t weight = (uint32_t)(tick % 4) * 16384u;
    for (i = 0; i < 3; ++i) {
        out->position[i] = blend(out->position[i], next.position[i] - out->position[i], weight);
        out->velocity[i] = blend(out->velocity[i], next.velocity[i] - out->velocity[i], weight);
        out->rotation[i] =
            blend(out->rotation[i], stcc_wrap_angle(next.rotation[i] - out->rotation[i]), weight);
    }
    out->display_turn =
        blend(out->display_turn, stcc_wrap_angle(next.display_turn - out->display_turn), weight);
    out->wheel_angle =
        blend(out->wheel_angle, stcc_wrap_angle(next.wheel_angle - out->wheel_angle), weight);
    for (i = 0; i < 4; ++i) {
        out->compression[i] =
            blend(out->compression[i], next.compression[i] - out->compression[i], weight);
        out->height[i] = blend(out->height[i], next.height[i] - out->height[i], weight);
    }
}
