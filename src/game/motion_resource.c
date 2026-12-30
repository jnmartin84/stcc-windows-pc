#include "motion_resource.h"
#include "asset_path.h"
#include "file_bytes.h"
#include "fixed_point.h"
#include "game_error.h"
#include "matrix.h"
#include <stdio.h>
#include <stdlib.h>

/* MOT_*.BIN clip offsets count 32-bit words from the start of the file.
 * Each three-word header is followed by 17 independent poses per frame. */
typedef struct ClipLayout {
    unsigned header_word, frames;
} ClipLayout;

typedef struct MotionLayout {
    const char *file;
    unsigned count;
    ClipLayout clips[5];
} MotionLayout;

static const MotionLayout layouts[] = {
    [STCC_MOTION_QUALIFYING] = {"MOT_QFY.BIN",
                                5,
                                {{5, 226}, {11534, 163}, {19850, 151}, {27554, 211}, {38318, 68}}},
    [STCC_MOTION_PIT] = {"MOT_PIT.BIN", 3, {{3, 249}, {12705, 271}, {26529, 478}}},
    [STCC_MOTION_ENDING] = {"MOT_END.BIN", 3, {{3, 100}, {5103, 64}, {6738, 242}}}};

static StccMotionClip clips[5];

void stcc_release_motion(void) {
    for (unsigned i = 0; i < sizeof clips / sizeof *clips; ++i) {
        free(clips[i].frames);
        clips[i] = (StccMotionClip){0};
    }
}

const StccMotionClip *stcc_motion_clip(unsigned index) {
    if (index >= sizeof clips / sizeof *clips || !clips[index].frames)
        stcc_fatal("Requested animation clip is not loaded");

    return &clips[index];
}

const StccMotionFrame *stcc_motion_frame(const StccMotionClip *clip, uint32_t frame) {
    unsigned index = stcc_abs32(frame);
    if (index >= clip->frame_count)
        stcc_fatal("Actor frame exceeds its animation clip");

    return &clip->frames[index];
}

static bool read_clip(FILE *file, const ClipLayout *layout, StccMotionClip *clip) {
    enum {
        POSE_BYTES = 12,
        FRAME_BYTES = STCC_JOINT_COUNT * POSE_BYTES,
        BATCH = 20
    };

    uint8_t packed[BATCH][FRAME_BYTES];
    if (fseek(file, (long)(layout->header_word + 3) * 4, SEEK_SET))
        return false;

    clip->frames = malloc(layout->frames * sizeof *clip->frames);
    if (!clip->frames)
        return false;

    clip->frame_count = layout->frames;
    for (unsigned start = 0; start < layout->frames; start += BATCH) {
        unsigned count = layout->frames - start;
        if (count > BATCH)
            count = BATCH;
        if (fread(packed, FRAME_BYTES, count, file) != count)
            return false;

        for (unsigned i = 0; i < count; ++i) {
            StccMotionFrame *frame = &clip->frames[start + i];
            for (unsigned j = 0; j < STCC_JOINT_COUNT; ++j) {
                const uint8_t *bytes = packed[i] + j * POSE_BYTES;
                StccMotionPose *pose = &frame->joints[j];
                for (unsigned axis = 0; axis < 3; ++axis) {
                    pose->translation[axis] = stcc_read_le_s16(bytes + axis * 2);
                    pose->rotation[axis] = stcc_read_le_s16(bytes + 6 + axis * 2);
                }
            }
        }
    }
    return true;
}

void stcc_load_motion(StccMotionSequence sequence) {
    const MotionLayout *layout = &layouts[sequence];
    stcc_release_motion();

    FILE *file = stcc_open_binary(layout->file);
    if (!file)
        stcc_fatal("Cannot open actor animation");

    for (unsigned i = 0; i < layout->count; ++i) {
        if (!read_clip(file, &layout->clips[i], &clips[i])) {
            fclose(file);
            stcc_release_motion();
            stcc_fatal("Cannot load actor animation frames");
        }
    }

    if (fclose(file)) {
        stcc_release_motion();
        stcc_fatal("Cannot close actor animation");
    }

    /* In MOT_END only, headers 1 and 2 overlap poses in the preceding
     * clips. Preserve the values visible after the original loader filled
     * in those two headers. The remaining overlapping poses are read unchanged. */
    if (sequence == STCC_MOTION_ENDING) {
        clips[0].frames[99].joints[16] = (StccMotionPose){{64, 0, STCC_JOINT_COUNT}, {0}};
        clips[1].frames[32].joints[0] = (StccMotionPose){{242, 0, STCC_JOINT_COUNT}, {0}};
    }
}

void stcc_pose_position(const StccMotionPose *pose, uint32_t position[3]) {
    for (unsigned axis = 0; axis < 3; ++axis)
        position[axis] = (uint32_t)pose->translation[axis] << 8;
}

void stcc_apply_pose(const StccMotionPose *pose, bool mirrored) {
    uint32_t position[3];
    stcc_pose_position(pose, position);
    if (mirrored)
        position[0] = 0u - position[0];

    stcc_scene_translate(position);
    stcc_scene_rotate_turns(STCC_Z, mirrored ? -pose->rotation[0] : pose->rotation[0]);
    stcc_scene_rotate_turns(STCC_Y, mirrored ? -pose->rotation[1] : pose->rotation[1]);
    stcc_scene_rotate_turns(STCC_X, pose->rotation[2]);
    if (mirrored)
        stcc_scene_scale(0xffff0000u, 0x10000, 0x10000);
}
